"""
Synthetic Data Generator

Utility script generating realistic telemetry packets to enable development and
testing of Module 2 (Desktop Interface) and Module 3 (MediaPipe Pipeline)
without physical ESP32 hardware connected.

Usage:
    python shared/synthetic_data_generator.py --port COM_VIRTUAL --hz 50
    python shared/synthetic_data_generator.py --tcp 127.0.0.1:9000 --hz 50

Features:
    - Sine-wave based knee flexion/extension motion pattern (squat simulation)
    - Configurable Gaussian noise level
    - Standard 28-byte binary telemetry packet format
    - Serial port (COM/tty) and TCP socket streaming modes
"""

import argparse
import math
import socket
import struct
import time
from dataclasses import dataclass
from typing import Callable, Optional

import numpy as np

try:
    from shared.packet_parser import PacketParser
except ModuleNotFoundError:
    from packet_parser import PacketParser


# --- Packet Protocol Constants ---
PACKET_HEADER = bytes([0xAA, 0x55])
COUNTS_PER_REV = 20000  # 5000 PPR x 4 (quadrature decoding)
DEG_PER_COUNT = 360.0 / COUNTS_PER_REV


@dataclass
class GeneratorConfig:
    """Configuration parameters for synthetic telemetry generator."""
    output_hz: int = 50
    motion_freq: float = 0.5
    min_angle: float = 0.0
    max_angle: float = 120.0
    noise_std: float = 0.3
    left_right_offset: float = 2.0

    def __post_init__(self) -> None:
        """Validate configuration values used by the generator."""
        if self.output_hz <= 0:
            raise ValueError("output_hz must be greater than zero")
        if self.motion_freq < 0:
            raise ValueError("motion_freq cannot be negative")
        if self.noise_std < 0:
            raise ValueError("noise_std cannot be negative")
        if self.min_angle > self.max_angle:
            raise ValueError("min_angle cannot exceed max_angle")


class SyntheticDataGenerator:
    """
    Generates synthetic binary telemetry packets mimicking ESP32 firmware.

    Seeded, configurable telemetry source for testing data consumers.
    """

    def __init__(self, config: Optional[GeneratorConfig] = None,
                 seed: Optional[int] = None) -> None:
        """
        Initialize synthetic telemetry generator.

        Args:
            config: Optional configuration instance. Uses defaults if None.
            seed: Optional seed for reproducible noise.
        """
        self.config = config or GeneratorConfig()
        self._seq = 0
        self._start_time = time.monotonic()
        self._rng = np.random.default_rng(seed)
        self._parser = PacketParser()

    def generate_angle(self, elapsed_seconds: float) -> float:
        """
        Generate realistic instantaneous knee flexion angle.

        Args:
            elapsed_seconds: Elapsed time since simulation start.

        Returns:
            Calculated synthetic knee angle in degrees.
        """
        midpoint = (self.config.min_angle + self.config.max_angle) / 2.0
        amplitude = (self.config.max_angle - self.config.min_angle) / 2.0
        phase = 2.0 * math.pi * self.config.motion_freq * elapsed_seconds
        angle = midpoint + amplitude * math.sin(phase - math.pi / 2.0)
        angle += float(self._rng.normal(0.0, self.config.noise_std))
        return min(180.0, max(0.0, angle))

    def angle_to_counts(self, angle_deg: float) -> int:
        """
        Convert joint angle in degrees to incremental encoder count.

        Args:
            angle_deg: Joint angle in degrees.

        Returns:
            Integer encoder pulse count.
        """
        count = round(angle_deg / DEG_PER_COUNT)
        return max(-(2 ** 31), min(2 ** 31 - 1, int(count)))

    def build_packet(self, seq: int, timestamp_ms: int,
                     left_count: int, right_count: int,
                     left_angle: float, right_angle: float) -> bytes:
        """
        Pack telemetry values into the 28-byte firmware binary packet format.

        Structure (must match telemetry_packet.h and packet_parser.py exactly):
            [0:2]   Header (0xAA 0x55)
            [2:6]   uint32 sequence number
            [6:10]  uint32 timestamp (ms)
            [10:14] int32 left encoder count
            [14:18] int32 right encoder count
            [18:22] float32 left angle (deg)
            [22:26] float32 right angle (deg)
            [26:28] uint16 CRC-16/CCITT-FALSE over bytes [0:26]

        """
        frame = struct.pack(
            "<2sIIiiffH",
            PACKET_HEADER,
            seq,
            timestamp_ms,
            left_count,
            right_count,
            left_angle,
            right_angle,
            0,
        )
        crc = self._parser.compute_crc16(frame[:26])
        frame = frame[:26] + struct.pack("<H", crc)
        if len(frame) != 28:
            raise ValueError("Telemetry packet must be exactly 28 bytes")
        return frame

    def run_serial(self, port: str) -> None:
        """
        Stream synthetic packets over virtual/physical serial COM port.

        Args:
            port: Serial port name (e.g., 'COM3' or '/dev/ttyUSB0').

        """
        try:
            import serial
        except ImportError as exc:
            raise RuntimeError(
                "Serial streaming requires pyserial; install it with "
                "'pip install pyserial'."
            ) from exc

        try:
            with serial.Serial(
                port, baudrate=115200, timeout=1
            ) as serial_port:
                self._stream_packets(serial_port.write)
        except KeyboardInterrupt:
            print("\n[SyntheticDataGenerator] Serial streaming stopped.")

    def run_tcp(self, host: str, port: int) -> None:
        """
        Stream synthetic packets over TCP socket.

        Args:
            host: Bind host IP address.
            port: Bind TCP port.

        """
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:
                server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                server.bind((host, port))
                server.listen(1)
                print(f"[SyntheticDataGenerator] Listening on {host}:{port}")
                while True:
                    try:
                        client, address = server.accept()
                    except KeyboardInterrupt:
                        break
                    print(
                        f"[SyntheticDataGenerator] Client connected: {address}"
                    )
                    with client:
                        try:
                            self._stream_packets(client.sendall)
                        except OSError:
                            print(
                                "[SyntheticDataGenerator] Client disconnected."
                            )
        except KeyboardInterrupt:
            pass
        print("\n[SyntheticDataGenerator] TCP streaming stopped.")

    def _next_packet(self) -> bytes:
        """Create the next packet using elapsed monotonic time."""
        elapsed = max(0.0, time.monotonic() - self._start_time)
        left_angle = self.generate_angle(elapsed)
        right_angle = min(
            180.0, max(0.0, left_angle + self.config.left_right_offset)
        )
        timestamp_ms = int(elapsed * 1000.0) & 0xFFFFFFFF
        packet = self.build_packet(
            self._seq,
            timestamp_ms,
            self.angle_to_counts(left_angle),
            self.angle_to_counts(right_angle),
            left_angle,
            right_angle,
        )
        self._seq = (self._seq + 1) & 0xFFFFFFFF
        return packet

    def _stream_packets(self, write: Callable[[bytes], object]) -> None:
        """Write packets at a steady configured rate until interrupted."""
        period = 1.0 / self.config.output_hz
        next_deadline = time.monotonic()
        while True:
            delay = next_deadline - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            write(self._next_packet())
            next_deadline += period
            now = time.monotonic()
            while next_deadline <= now:
                next_deadline += period


def main() -> None:
    """CLI entry point for synthetic telemetry generator."""
    parser = argparse.ArgumentParser(
        description="Synthetic Knee Goniometer Telemetry Packet Generator"
    )
    transport = parser.add_mutually_exclusive_group(required=True)
    transport.add_argument(
        "--port", type=str, help="Serial port name (e.g. COM3 or /dev/ttyUSB0)"
    )
    transport.add_argument(
        "--tcp", type=str, help="TCP server host:port (e.g. 127.0.0.1:9000)"
    )
    parser.add_argument(
        "--hz", type=int, default=50, help="Packet rate in Hz (default: 50)"
    )
    parser.add_argument(
        "--motion-freq",
        type=float,
        default=0.5,
        help="Squat cycle frequency in Hz (default: 0.5)",
    )
    parser.add_argument(
        "--noise", type=float, default=0.3, help="Noise standard deviation"
    )
    parser.add_argument(
        "--min-angle", type=float, default=0.0, help="Minimum angle in degrees"
    )
    parser.add_argument(
        "--max-angle", type=float, default=120.0, help="Maximum angle in degrees"
    )

    args = parser.parse_args()
    try:
        config = GeneratorConfig(
            output_hz=args.hz,
            motion_freq=args.motion_freq,
            noise_std=args.noise,
            min_angle=args.min_angle,
            max_angle=args.max_angle,
        )
    except ValueError as exc:
        parser.error(str(exc))

    generator = SyntheticDataGenerator(config)
    if args.port:
        generator.run_serial(args.port)
    else:
        host, separator, port_text = args.tcp.rpartition(":")
        if not separator or not host:
            parser.error("--tcp must be in host:port format")
        try:
            tcp_port = int(port_text)
            if not 1 <= tcp_port <= 65535:
                raise ValueError
        except ValueError:
            parser.error("--tcp port must be an integer between 1 and 65535")
        generator.run_tcp(host, tcp_port)


if __name__ == "__main__":
    main()
