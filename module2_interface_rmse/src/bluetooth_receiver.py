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
  hardware. It obeys the same commands as the firmware: 'Z' / 'S' / 'P' and
  the R / F / G / D / C settings lines of shared/device_commands.py.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import struct
import threading
import time
from typing import Any, Dict, Optional

from PyQt6.QtCore import QThread, pyqtSignal

from shared import device_commands
from shared.packet_parser import PacketParser, PacketStreamDecoder

# Packet constants matching telemetry_packet.h
HEADER_BYTE_0 = 0xAA
HEADER_BYTE_1 = 0x55
PACKET_SIZE = 28
STRUCT_FORMAT = "<2sIIiiffH"

SIMULATOR_PORT = "SIMULATOR"
# Kept for callers that only need the three original commands; every command
# the firmware accepts is validated through shared.device_commands instead.
VALID_COMMANDS = device_commands.SINGLE_BYTE_COMMANDS
DEG_PER_COUNT = 360.0 / 20000.0  # telemetry_packet.h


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

    Behaves like the firmware: idle after connecting, packets at the current
    rate after 'S', silent after 'P', and 'Z' latches the current counts as
    zero. The simulated knees move through a 0-120 degree squat cycle.

    It also applies the R / F / G / D / C settings lines the same way the
    firmware does, so the "Device settings" panel can be demonstrated and
    tested without an ESP32:

    * ``R`` changes the packet rate it streams at;
    * ``G`` / ``D`` / ``C`` change the angle maths (ratio, direction, clamp);
    * ``F`` (glitch filter) is accepted and remembered but has no effect,
      since there is no real pulse train to filter.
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
        # Live settings, mirroring the firmware's config.h defaults.
        self._directions = (1, 1)
        self._ratio = 1.0
        self._clamp = False
        self._filter_ns = 1000
        self._line = ""  # accumulates a settings line until its terminator
        # Raw counts held by set_manual_knee(); None = automatic squat motion.
        self._manual_counts: Optional[tuple] = None

    def _sample_counts(self) -> tuple:
        if self._manual_counts is not None:
            return self._manual_counts
        elapsed = time.monotonic() - self._t0
        left = self._gen.generate_angle(elapsed)
        right = left + self._gen.config.left_right_offset
        return (
            self._base_counts[0] + self._gen.angle_to_counts(left),
            self._base_counts[1] + self._gen.angle_to_counts(right),
        )

    def _counts_for(self, angle: float, offset: int, direction: int) -> int:
        """Inverse of _angle(): the raw count that displays ``angle`` degrees."""
        return offset + round(angle / (direction * DEG_PER_COUNT * self._ratio))

    def set_manual_knee(self, angle_deg: Optional[float]) -> None:
        """
        Holds both simulated knees at a displayed angle (None = automatic motion).

        The hold is stored as raw counts, so later 'Z', 'G' and 'D' commands
        affect it exactly as they would a real, stationary leg.
        """
        with self._lock:
            if angle_deg is None:
                self._manual_counts = None
                return
            right_deg = angle_deg + self._gen.config.left_right_offset
            self._manual_counts = (
                self._counts_for(angle_deg, self._offsets[0], self._directions[0]),
                self._counts_for(right_deg, self._offsets[1], self._directions[1]),
            )

    def _angle(self, counts: int, offset: int, direction: int) -> float:
        """Same conversion as calculate_angle_from_counts() in the firmware."""
        angle = direction * (counts - offset) * DEG_PER_COUNT * self._ratio
        if self._clamp:
            angle = min(max(angle, 0.0), 180.0)
        return angle

    def read(self) -> bytes:
        now = time.monotonic()
        if self._next > now:
            time.sleep(self._next - now)
        with self._lock:
            period = self._period
            self._next = max(self._next + period, time.monotonic() - period)
            self._counts = self._sample_counts()
            if not self._streaming:
                return b""
            lc, rc = self._counts
            lo, ro = self._offsets
            left_dir, right_dir = self._directions
            pkt = self._gen.build_packet(
                self._seq,
                int((time.monotonic() - self._t0) * 1000) & 0xFFFFFFFF,
                lc, rc,
                self._angle(lc, lo, left_dir),
                self._angle(rc, ro, right_dir),
            )
            self._seq = (self._seq + 1) & 0xFFFFFFFF
            return pkt

    def write(self, data: bytes) -> None:
        """Consumes host bytes exactly like the firmware's feed_command_byte()."""
        with self._lock:
            for ch in data.decode("ascii", "ignore"):
                if ch in ("\n", "\r"):
                    line, self._line = self._line, ""
                    if line:
                        self._apply_line(line)
                elif ch == "S":
                    self._streaming = True
                elif ch == "P":
                    self._streaming = False
                elif ch == "Z":
                    self._offsets = self._counts
                elif ch.isprintable():
                    self._line += ch

    def _apply_line(self, line: str) -> None:
        """Applies one settings line; unknown or out-of-range lines are ignored."""
        parsed = device_commands.parse(line)
        if parsed is None:
            return
        letter, value = parsed
        if letter == device_commands.CMD_RATE:
            self._period = 1.0 / float(value)
            self._next = time.monotonic()
        elif letter == device_commands.CMD_FILTER:
            self._filter_ns = int(value)
        elif letter == device_commands.CMD_RATIO:
            self._ratio = float(value)
        elif letter == device_commands.CMD_DIRECTION:
            self._directions = value
        elif letter == device_commands.CMD_CLAMP:
            self._clamp = bool(value)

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
        Sends a command to the device.

        Accepts both families of shared/device_commands.py: a single-byte
        'Z' / 'S' / 'P', and a settings line such as ``"R50"`` (the newline
        terminator is added here if it is missing). The command is validated
        against the same limits the firmware enforces, so a bad value never
        reaches the serial link.

        Returns:
            True if the bytes were written.
        """
        if self._serial_handle is None or device_commands.parse(cmd) is None:
            return False
        text = cmd.strip()
        if text not in device_commands.SINGLE_BYTE_COMMANDS:
            text += device_commands.TERMINATOR
        try:
            with self._write_lock:
                self._serial_handle.write(text.encode("ascii"))
            return True
        except Exception:
            return False

    def set_manual_knee(self, angle_deg: Optional[float]) -> bool:
        """
        Simulator only: holds the simulated knees at ``angle_deg`` (None = automatic).

        Returns:
            True if the link is the simulator and accepted the request.
        """
        handle = self._serial_handle
        if not isinstance(handle, SimulatedLink):
            return False
        handle.set_manual_knee(angle_deg)
        return True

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
