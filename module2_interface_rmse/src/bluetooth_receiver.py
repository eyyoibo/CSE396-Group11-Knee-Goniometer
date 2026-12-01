"""
Bluetooth Serial Receiver — Background Acquisition Worker

Listens to the Bluetooth SPP serial port in a dedicated QThread worker,
extracts 28-byte binary telemetry frames from the continuous byte stream,
validates CRC-16/CCITT checksums, and emits verified frames to the UI thread.

Two link types are supported:

* a real serial port (the ESP32's Bluetooth SPP "Outgoing" COM port on
  Windows, /dev/rfcomm0 or /dev/tty.ESP32_GONIOMETER on Linux/macOS);
* ``SIMULATOR_PORT``: an in-process ESP32 simulator built on
  shared/synthetic_data_generator.py, so the interface can be tried without
  hardware. It obeys the same 'Z' / 'S' / 'P' commands as the firmware.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import struct
import threading
import time
from typing import Any, Dict, Optional

from PyQt6.QtCore import QThread, pyqtSignal

from shared.packet_parser import PacketParser, PacketStreamDecoder

# Packet constants matching telemetry_packet.h
HEADER_BYTE_0 = 0xAA
HEADER_BYTE_1 = 0x55
PACKET_SIZE = 28
STRUCT_FORMAT = "<2sIIiiffH"

SIMULATOR_PORT = "SIMULATOR"
VALID_COMMANDS = ("Z", "S", "P")


class SerialLink:
    """Thin wrapper around pyserial with the read/write/close interface."""

    def __init__(self, port: str, baud_rate: int = 115200) -> None:
        import serial

        # Opening a Bluetooth SPP port also establishes the radio link, which
        # can take several seconds on Windows; write_timeout keeps a stalled
        # link from freezing the UI thread when a command is sent.
        self._serial = serial.Serial(port, baud_rate, timeout=0.1, write_timeout=1.0)

    def read(self) -> bytes:
        return self._serial.read(self._serial.in_waiting or 1)

    def write(self, data: bytes) -> None:
        self._serial.write(data)

    def close(self) -> None:
        if self._serial.is_open:
            self._serial.close()


class SimulatedLink:
    """
    In-process ESP32 simulator speaking the real byte protocol.

    Behaves like the firmware: idle after connecting, 50 Hz packets after
    'S', silent after 'P', and 'Z' latches the current counts as zero. The
    simulated knees move through a 0-120 degree squat cycle.
    """

    def __init__(self, hz: int = 50) -> None:
        from shared.synthetic_data_generator import GeneratorConfig, SyntheticDataGenerator

        self._gen = SyntheticDataGenerator(GeneratorConfig(output_hz=hz), seed=1)
        self._period = 1.0 / hz
        self._lock = threading.Lock()
        self._streaming = False
        self._seq = 0
        self._t0 = time.monotonic()
        self._next = self._t0
        # Arbitrary power-on position so 'Z' has a visible effect.
        self._base_counts = (1500, -800)
        self._offsets = (0, 0)
        self._counts = self._base_counts

    def _sample_counts(self) -> tuple:
        elapsed = time.monotonic() - self._t0
        left = self._gen.generate_angle(elapsed)
        right = left + self._gen.config.left_right_offset
        return (
            self._base_counts[0] + self._gen.angle_to_counts(left),
            self._base_counts[1] + self._gen.angle_to_counts(right),
        )

    def read(self) -> bytes:
        now = time.monotonic()
        if self._next > now:
            time.sleep(self._next - now)
        self._next = max(self._next + self._period, time.monotonic() - self._period)
        with self._lock:
            self._counts = self._sample_counts()
            if not self._streaming:
                return b""
            lc, rc = self._counts
            lo, ro = self._offsets
            deg = 360.0 / 20000.0
            pkt = self._gen.build_packet(
                self._seq,
                int((time.monotonic() - self._t0) * 1000) & 0xFFFFFFFF,
                lc, rc, (lc - lo) * deg, (rc - ro) * deg,
            )
            self._seq = (self._seq + 1) & 0xFFFFFFFF
            return pkt

    def write(self, data: bytes) -> None:
        with self._lock:
            for ch in data.decode("ascii", "ignore"):
                if ch == "S":
                    self._streaming = True
                elif ch == "P":
                    self._streaming = False
                elif ch == "Z":
                    self._offsets = self._counts

    def close(self) -> None:
        pass


class BluetoothReceiver(QThread):
    """
    Background worker thread for continuous Bluetooth SPP serial reception.

    Signals:
        connected(): The port is open (or the simulator is running).
        packet_received(dict): Verified, unpacked telemetry dictionary with
            keys seq, timestamp_ms, left_count, right_count, left_angle,
            right_angle and host_time (PC perf_counter seconds at arrival).
        connection_failed(str): The port could not be opened.
        connection_lost(): The connection ended unexpectedly.
    """

    connected = pyqtSignal()
    packet_received = pyqtSignal(dict)
    connection_failed = pyqtSignal(str)
    connection_lost = pyqtSignal()

    def __init__(self, port_name: str, baud_rate: int = 115200, parent=None) -> None:
        super().__init__(parent)
        self._port_name = port_name
        self._baud_rate = baud_rate
        self._running = False
        self._serial_handle: Any = None
        self._write_lock = threading.Lock()
        self.decoder = PacketStreamDecoder()
        self._parser = PacketParser()

    @property
    def port_name(self) -> str:
        return self._port_name

    def run(self) -> None:
        """Opens the link, then reads, decodes and emits packets until stopped."""
        try:
            if self._port_name == SIMULATOR_PORT:
                self._serial_handle = SimulatedLink()
            else:
                self._serial_handle = SerialLink(self._port_name, self._baud_rate)
        except Exception as exc:  # pyserial raises SerialException / OSError
            self.connection_failed.emit(str(exc))
            return

        self._running = True
        self.connected.emit()
        try:
            while self._running:
                data = self._serial_handle.read()
                if not data:
                    continue
                now = time.perf_counter()
                for pkt in self.decoder.feed(data):
                    self.packet_received.emit({
                        "seq": pkt.sequence_number,
                        "timestamp_ms": pkt.timestamp_ms,
                        "left_count": pkt.left_count,
                        "right_count": pkt.right_count,
                        "left_angle": pkt.left_angle,
                        "right_angle": pkt.right_angle,
                        "host_time": now,
                    })
        except Exception:
            if self._running:
                self.connection_lost.emit()
        finally:
            self._running = False
            self._close_handle()

    def send_command(self, cmd: str) -> bool:
        """
        Sends a single-byte command ('Z', 'S' or 'P') to the device.

        Returns:
            True if the byte was written.
        """
        if cmd not in VALID_COMMANDS or self._serial_handle is None:
            return False
        try:
            with self._write_lock:
                self._serial_handle.write(cmd.encode("ascii"))
            return True
        except Exception:
            return False

    def stop(self) -> None:
        """Stops worker execution and closes serial handle."""
        self._running = False
        self.wait(2000)
        self._close_handle()

    def _close_handle(self) -> None:
        handle, self._serial_handle = self._serial_handle, None
        if handle is not None:
            try:
                handle.close()
            except Exception:
                pass

    def parse_packet(self, raw_bytes: bytes) -> Optional[Dict[str, Any]]:
        """
        Unpacks and validates a 28-byte raw telemetry slice.

        Returns:
            Dictionary of fields if valid, None otherwise.
        """
        if len(raw_bytes) != PACKET_SIZE or raw_bytes[0] != HEADER_BYTE_0 \
                or raw_bytes[1] != HEADER_BYTE_1:
            return None
        _, seq, ts, lc, rc, la, ra, crc = struct.unpack(STRUCT_FORMAT, raw_bytes)
        if not self.validate_crc(raw_bytes[:26], crc):
            return None
        return {
            "seq": seq, "timestamp_ms": ts, "left_count": lc, "right_count": rc,
            "left_angle": la, "right_angle": ra,
        }

    def validate_crc(self, payload: bytes, expected_crc: int) -> bool:
        """Verifies CRC-16/CCITT checksum over packet payload."""
        return self._parser.compute_crc16(payload) == expected_crc
