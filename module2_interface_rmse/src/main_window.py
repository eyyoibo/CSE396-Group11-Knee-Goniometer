"""
Main Window Module — Desktop GUI Application

PyQt6-based main application window for real-time knee goniometer telemetry
acquisition, live angular waveform plotting and session recording.

Current scope: everything needed to bench-test Module 1 (ESP32 firmware,
encoders and Bluetooth link) on its own:

* connect to the ESP32's Bluetooth SPP COM port (or the built-in simulator),
* send the 'S' (start), 'P' (pause) and 'Z' (zero) commands,
* live left/right knee angle and raw count plots,
* link health: packet rate, lost packets, CRC errors, device restarts,
  device timestamp spacing, time since the last packet,
* CSV recording through CSVLogger.

The camera overlay and the live RMSE/MAE panel (Module 3 data) are added
later.

Launch from the repository root:
    python -m module2_interface_rmse.src.main_window

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import sys
import time
from collections import deque
from typing import Deque, Optional

import pyqtgraph as pg
from PyQt6.QtCore import QTimer, pyqtSignal, pyqtSlot
from PyQt6.QtGui import QColor, QFont, QPalette
from PyQt6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QFormLayout,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMainWindow,
    QPushButton,
    QStatusBar,
    QVBoxLayout,
    QWidget,
)

from .bluetooth_receiver import SIMULATOR_PORT, BluetoothReceiver
from .csv_logger import CSVLogger
from .link_stats import LinkStats

PLOT_WINDOW_S = 10.0
BUFFER_LEN = int(PLOT_WINDOW_S * 50 * 1.5)
UI_REFRESH_MS = 33  # ~30 FPS
STALE_AFTER_S = 0.5  # packet age that counts as "no data" while streaming
GAP_BREAK_S = 0.1  # break the plotted line when packets are this far apart

COLOR_LEFT = "#4FC3F7"
COLOR_RIGHT = "#FFB74D"
COLOR_OK = "#81C784"
COLOR_WARN = "#FFD54F"
COLOR_BAD = "#E57373"


def list_serial_ports() -> list:
    """Returns [(device, description)] for every serial port on the PC."""
    try:
        from serial.tools import list_ports
    except ImportError:
        return []
    return [(p.device, p.description or "") for p in list_ports.comports()]


class MainWindow(QMainWindow):
    """
    Main application window class.

    Responsibilities:
    - Construct and manage the layout of control panels and chart widgets
    - Manage the lifecycle of the BluetoothReceiver worker QThread
    - Update live pyqtgraph angle and count curves at a steady refresh rate
    - Trigger Z/S/P hardware commands and control session CSV logging
    """

    command_requested = pyqtSignal(str)

    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("Knee Goniometer — Module 1 Test Console")
        self.resize(1280, 760)

        self._receiver: Optional[BluetoothReceiver] = None
        self._stats = LinkStats()
        self._logger: Optional[CSVLogger] = None
        self._record_path = None
        self._t0: Optional[float] = None
        self._streaming_requested = False
        self._last_packet: Optional[dict] = None
        self._t: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._la: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._ra: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._lc: Deque[int] = deque(maxlen=BUFFER_LEN)
        self._rc: Deque[int] = deque(maxlen=BUFFER_LEN)

        self._init_ui()
        self.refresh_ports()
        self._set_connected_ui(False)

        self._timer = QTimer(self)
        self._timer.timeout.connect(self._refresh_view)
        self._timer.start(UI_REFRESH_MS)

    # ------------------------------------------------------------------
    # UI construction
    # ------------------------------------------------------------------
    def _init_ui(self) -> None:
        central = QWidget(self)
        self.setCentralWidget(central)
        main_layout = QHBoxLayout(central)

        side = QVBoxLayout()
        side.addWidget(self._build_connection_box())
        side.addWidget(self._build_command_box())
        side.addWidget(self._build_values_box())
        side.addWidget(self._build_health_box())
        side.addWidget(self._build_record_box())
        side.addStretch(1)
        side_widget = QWidget()
        side_widget.setLayout(side)
        side_widget.setFixedWidth(330)
        main_layout.addWidget(side_widget)
        main_layout.addWidget(self._build_plots(), 1)

        self.setStatusBar(QStatusBar(self))
        self.statusBar().showMessage("Ready. Select the ESP32 port (or Simulator) and connect.")

    def _build_connection_box(self) -> QGroupBox:
        box = QGroupBox("Connection")
        grid = QGridLayout(box)
        self.port_combo = QComboBox()
        self.port_combo.setToolTip(
            "Windows: use the ESP32_GONIOMETER 'Outgoing' COM port\n"
            "(Settings > Bluetooth > More Bluetooth settings > COM Ports)."
        )
        self.refresh_button = QPushButton("Refresh")
        self.refresh_button.clicked.connect(self.refresh_ports)
        self.connect_button = QPushButton("Connect")
        self.connect_button.clicked.connect(self._toggle_connection)
        self.autostart_check = QCheckBox("Send S (start) after connecting")
        self.autostart_check.setChecked(True)
        grid.addWidget(self.port_combo, 0, 0, 1, 2)
        grid.addWidget(self.refresh_button, 1, 0)
        grid.addWidget(self.connect_button, 1, 1)
        grid.addWidget(self.autostart_check, 2, 0, 1, 2)
        return box

    def _build_command_box(self) -> QGroupBox:
        box = QGroupBox("Device commands")
        row = QHBoxLayout(box)
        self.start_button = QPushButton("Start [S]")
        self.pause_button = QPushButton("Pause [P]")
        self.zero_button = QPushButton("Zero [Z]")
        self.zero_button.setToolTip("Latch the current position of both knees as 0°")
        self.start_button.clicked.connect(lambda: self.send_command("S"))
        self.pause_button.clicked.connect(lambda: self.send_command("P"))
        self.zero_button.clicked.connect(lambda: self.send_command("Z"))
        for b in (self.start_button, self.pause_button, self.zero_button):
            row.addWidget(b)
        return box

    def _build_values_box(self) -> QGroupBox:
        box = QGroupBox("Live values")
        grid = QGridLayout(box)
        big = QFont()
        big.setPointSize(22)
        big.setBold(True)
        self.left_angle_label = QLabel("—")
        self.right_angle_label = QLabel("—")
        for lbl, color in ((self.left_angle_label, COLOR_LEFT),
                           (self.right_angle_label, COLOR_RIGHT)):
            lbl.setFont(big)
            lbl.setStyleSheet(f"color: {color}")
        self.left_count_label = QLabel("counts —")
        self.right_count_label = QLabel("counts —")
        grid.addWidget(QLabel("Left knee"), 0, 0)
        grid.addWidget(QLabel("Right knee"), 0, 1)
        grid.addWidget(self.left_angle_label, 1, 0)
        grid.addWidget(self.right_angle_label, 1, 1)
        grid.addWidget(self.left_count_label, 2, 0)
        grid.addWidget(self.right_count_label, 2, 1)
        return box

    def _build_health_box(self) -> QGroupBox:
        box = QGroupBox("Link health")
        form = QFormLayout(box)
        self.health = {}
        rows = (
            ("rate", "Packet rate", "Target 50 Hz"),
            ("received", "Packets received", ""),
            ("lost", "Lost packets", "Gaps in the sequence number"),
            ("crc", "CRC errors", "Corrupted frames (resynchronised)"),
            ("discarded", "Discarded bytes", "Bytes skipped while searching for a header"),
            ("restarts", "Device restarts", "Sequence number jumped back (ESP32 reboot)"),
            ("dt", "Device Δt mean / max", "ESP32 timestamp spacing, target 20 ms"),
            ("age", "Last packet", "Time since the last valid packet"),
            ("seq", "Last seq", ""),
        )
        for key, label, tip in rows:
            value = QLabel("—")
            value.setToolTip(tip)
            name = QLabel(label)
            name.setToolTip(tip)
            form.addRow(name, value)
            self.health[key] = value
        reset = QPushButton("Reset counters")
        reset.clicked.connect(self._reset_stats)
        form.addRow(reset)
        return box

    def _build_record_box(self) -> QGroupBox:
        box = QGroupBox("Recording (CSV)")
        form = QFormLayout(box)
        self.subject_edit = QLineEdit("SUBJ_01")
        self.task_edit = QLineEdit("BENCH")
        self.record_button = QPushButton("Start recording")
        self.record_button.setCheckable(True)
        self.record_button.toggled.connect(self._toggle_recording)
        self.record_label = QLabel("Not recording")
        self.record_label.setWordWrap(True)
        form.addRow("Subject", self.subject_edit)
        form.addRow("Task", self.task_edit)
        form.addRow(self.record_button)
        form.addRow(self.record_label)
        return box

    def _build_plots(self) -> QWidget:
        pg.setConfigOptions(antialias=True)
        layout = pg.GraphicsLayoutWidget()
        self.angle_plot = layout.addPlot(row=0, col=0, title="Knee angle (°)")
        self.angle_plot.addLegend(offset=(10, 10))
        self.angle_plot.showGrid(x=True, y=True, alpha=0.3)
        self.angle_plot.setLabel("bottom", "time", units="s")
        self.left_curve = self.angle_plot.plot(name="Left", pen=pg.mkPen(COLOR_LEFT, width=2))
        self.right_curve = self.angle_plot.plot(name="Right", pen=pg.mkPen(COLOR_RIGHT, width=2))

        self.count_plot = layout.addPlot(row=1, col=0, title="Raw encoder counts")
        self.count_plot.showGrid(x=True, y=True, alpha=0.3)
        self.count_plot.setLabel("bottom", "time", units="s")
        self.count_plot.setXLink(self.angle_plot)
        self.left_count_curve = self.count_plot.plot(pen=pg.mkPen(COLOR_LEFT, width=1.5))
        self.right_count_curve = self.count_plot.plot(pen=pg.mkPen(COLOR_RIGHT, width=1.5))
        layout.ci.layout.setRowStretchFactor(0, 3)
        layout.ci.layout.setRowStretchFactor(1, 2)
        return layout

    # ------------------------------------------------------------------
    # Connection
    # ------------------------------------------------------------------
    @pyqtSlot()
    def refresh_ports(self) -> None:
        current = self.port_combo.currentData()
        self.port_combo.clear()
        for device, desc in list_serial_ports():
            label = f"{device} — {desc}" if desc and desc != "n/a" else device
            self.port_combo.addItem(label, device)
        self.port_combo.addItem("Simulator (no hardware)", SIMULATOR_PORT)
        idx = self.port_combo.findData(current)
        if idx >= 0:
            self.port_combo.setCurrentIndex(idx)

    @pyqtSlot()
    def _toggle_connection(self) -> None:
        if self._receiver is None:
            self.connect_bluetooth()
        else:
            self.disconnect_bluetooth()

    @pyqtSlot()
    def connect_bluetooth(self) -> None:
        """Opens the selected port in the background receiver thread."""
        port = self.port_combo.currentData()
        if not port:
            return
        self._clear_buffers()
        self._reset_stats()
        self._receiver = BluetoothReceiver(port)
        self._receiver.connected.connect(self._on_connected)
        self._receiver.packet_received.connect(self.on_new_packet_received)
        self._receiver.connection_failed.connect(self._on_connection_failed)
        self._receiver.connection_lost.connect(self._on_connection_lost)
        self.connect_button.setEnabled(False)
        self.port_combo.setEnabled(False)
        self.statusBar().showMessage(
            f"Connecting to {port}… (a Bluetooth port can take up to ~10 s)")
        self._receiver.start()

    @pyqtSlot()
    def disconnect_bluetooth(self) -> None:
        """Pauses the stream, stops the receiver thread and closes the port."""
        if self._receiver is None:
            return
        self._receiver.send_command("P")
        self._receiver.stop()
        self._receiver = None
        self._streaming_requested = False
        if self.record_button.isChecked():
            self.record_button.setChecked(False)
        self._set_connected_ui(False)
        self.statusBar().showMessage("Disconnected.")

    @pyqtSlot()
    def _on_connected(self) -> None:
        self._set_connected_ui(True)
        port = self._receiver.port_name if self._receiver else ""
        self.statusBar().showMessage(f"Connected to {port}.")
        if self.autostart_check.isChecked():
            self.send_command("S")

    @pyqtSlot(str)
    def _on_connection_failed(self, error: str) -> None:
        self._receiver = None
        self._set_connected_ui(False)
        self.statusBar().showMessage(f"Could not open port: {error}")

    @pyqtSlot()
    def _on_connection_lost(self) -> None:
        if self._receiver is not None:
            self._receiver.wait(2000)
        self._receiver = None
        self._streaming_requested = False
        if self.record_button.isChecked():
            self.record_button.setChecked(False)
        self._set_connected_ui(False)
        self.statusBar().showMessage("Connection lost (ESP32 off, out of range or reset).")

    def _set_connected_ui(self, connected: bool) -> None:
        self.connect_button.setEnabled(True)
        self.connect_button.setText("Disconnect" if connected else "Connect")
        self.port_combo.setEnabled(not connected)
        self.refresh_button.setEnabled(not connected)
        for b in (self.start_button, self.pause_button, self.zero_button, self.record_button):
            b.setEnabled(connected)

    # ------------------------------------------------------------------
    # Commands and recording
    # ------------------------------------------------------------------
    def send_command(self, cmd: str) -> None:
        if self._receiver is None:
            return
        if self._receiver.send_command(cmd):
            if cmd == "S":
                self._streaming_requested = True
            elif cmd == "P":
                self._streaming_requested = False
            self.command_requested.emit(cmd)
            self.statusBar().showMessage(f"Sent '{cmd}'.", 3000)
        else:
            self.statusBar().showMessage(f"Could not send '{cmd}'.", 5000)

    @pyqtSlot(bool)
    def _toggle_recording(self, on: bool) -> None:
        if on:
            self.start_recording()
        else:
            self.stop_recording()

    @pyqtSlot()
    def start_recording(self) -> None:
        """Opens a new timestamped CSV session file."""
        self._logger = CSVLogger()
        path = self._logger.start_session(
            self.subject_edit.text().strip() or "SUBJ",
            self.task_edit.text().strip() or "TASK",
        )
        self._record_path = path
        self.record_button.setText("Stop recording")
        self.record_label.setText(f"Recording → {path}")
        if self._receiver is not None and not self._streaming_requested:
            self.send_command("S")

    @pyqtSlot()
    def stop_recording(self) -> None:
        """Flushes and closes the CSV session file."""
        if self._logger is None:
            return
        rows = self._logger.end_session()
        self._logger = None
        self.record_button.setText("Start recording")
        self.record_label.setText(f"Saved {rows} rows → {self._record_path}")

    # ------------------------------------------------------------------
    # Data path
    # ------------------------------------------------------------------
    @pyqtSlot(dict)
    def on_new_packet_received(self, packet: dict) -> None:
        """Buffers a validated packet, updates statistics and the CSV."""
        now = packet["host_time"]
        if self._t0 is None:
            self._t0 = now
        self._stats.update(packet["seq"], packet["timestamp_ms"], now)
        self._last_packet = packet
        t = now - self._t0
        if self._t and t - self._t[-1] > GAP_BREAK_S:
            # NaN point: the curves are drawn with connect="finite", so a
            # pause or a link drop shows up as a visible gap.
            nan = float("nan")
            for d in (self._la, self._ra, self._lc, self._rc):
                d.append(nan)
            self._t.append(self._t[-1] + GAP_BREAK_S / 2)
        self._t.append(t)
        self._la.append(packet["left_angle"])
        self._ra.append(packet["right_angle"])
        self._lc.append(packet["left_count"])
        self._rc.append(packet["right_count"])
        if self._logger is not None:
            self._logger.log_row({
                "timestamp_ms": packet["timestamp_ms"],
                "seq": packet["seq"],
                "left_count": packet["left_count"],
                "right_count": packet["right_count"],
                "left_angle": f"{packet['left_angle']:.4f}",
                "right_angle": f"{packet['right_angle']:.4f}",
                "valid_flag": 1,
            })

    def _clear_buffers(self) -> None:
        for d in (self._t, self._la, self._ra, self._lc, self._rc):
            d.clear()
        self._t0 = None
        self._last_packet = None

    @pyqtSlot()
    def _reset_stats(self) -> None:
        self._stats.reset()
        if self._receiver is not None:
            self._receiver.decoder.reset()

    def _refresh_view(self) -> None:
        if self._t:
            t = list(self._t)
            self.left_curve.setData(t, list(self._la), connect="finite")
            self.right_curve.setData(t, list(self._ra), connect="finite")
            self.left_count_curve.setData(t, list(self._lc), connect="finite")
            self.right_count_curve.setData(t, list(self._rc), connect="finite")
            self.angle_plot.setXRange(max(0.0, t[-1] - PLOT_WINDOW_S), max(PLOT_WINDOW_S, t[-1]),
                                      padding=0)
        pkt = self._last_packet
        if pkt is not None:
            self.left_angle_label.setText(f"{pkt['left_angle']:7.2f}°")
            self.right_angle_label.setText(f"{pkt['right_angle']:7.2f}°")
            self.left_count_label.setText(f"counts {pkt['left_count']:,}")
            self.right_count_label.setText(f"counts {pkt['right_count']:,}")
        self._refresh_health()
        if self._logger is not None:
            self.record_label.setText(
                f"Recording → {self._record_path}  ({self._logger.row_count} rows)")

    def _refresh_health(self) -> None:
        s = self._stats.snapshot(time.perf_counter())
        decoder = self._receiver.decoder if self._receiver else None
        streaming = self._receiver is not None and self._streaming_requested

        def show(key: str, text: str, color: Optional[str] = None) -> None:
            self.health[key].setText(text)
            self.health[key].setStyleSheet(f"color: {color}" if color else "")

        rate = s["rate_hz"] or 0.0
        rate_color = None
        if streaming:
            rate_color = COLOR_OK if rate >= 47 else COLOR_WARN if rate >= 40 else COLOR_BAD
        show("rate", f"{rate:5.1f} Hz", rate_color)
        show("received", f"{s['received']:,}")
        show("lost", f"{s['lost']:,}  ({s['loss_percent']:.2f} %)",
             COLOR_OK if s["lost"] == 0 else COLOR_WARN if s["loss_percent"] < 1 else COLOR_BAD)
        crc = decoder.crc_errors if decoder else 0
        show("crc", f"{crc:,}", COLOR_OK if crc == 0 else COLOR_WARN)
        show("discarded", f"{decoder.bytes_discarded:,}" if decoder else "0")
        show("restarts", f"{s['restarts']}", COLOR_OK if s["restarts"] == 0 else COLOR_BAD)
        if s["device_dt_mean_ms"] is not None:
            dt_bad = s["device_dt_max_ms"] > 40
            show("dt", f"{s['device_dt_mean_ms']:.1f} / {s['device_dt_max_ms']:.0f} ms",
                 COLOR_WARN if dt_bad else COLOR_OK)
        else:
            show("dt", "—")
        age = s["age_s"]
        if age is None:
            show("age", "—")
        else:
            stale = streaming and age > STALE_AFTER_S
            show("age", f"{age:.2f} s ago", COLOR_BAD if stale else None)
        show("seq", "—" if s["last_seq"] is None else f"{s['last_seq']:,}")

    def closeEvent(self, event) -> None:  # noqa: N802 (Qt override)
        if self.record_button.isChecked():
            self.record_button.setChecked(False)
        self.disconnect_bluetooth()
        super().closeEvent(event)


def apply_dark_theme(app: QApplication) -> None:
    app.setStyle("Fusion")
    pal = QPalette()
    base, text = QColor(30, 32, 36), QColor(225, 228, 232)
    pal.setColor(QPalette.ColorRole.Window, QColor(38, 41, 46))
    pal.setColor(QPalette.ColorRole.WindowText, text)
    pal.setColor(QPalette.ColorRole.Base, base)
    pal.setColor(QPalette.ColorRole.AlternateBase, QColor(44, 47, 53))
    pal.setColor(QPalette.ColorRole.Text, text)
    pal.setColor(QPalette.ColorRole.Button, QColor(50, 54, 60))
    pal.setColor(QPalette.ColorRole.ButtonText, text)
    pal.setColor(QPalette.ColorRole.Highlight, QColor(79, 195, 247))
    pal.setColor(QPalette.ColorRole.HighlightedText, QColor(0, 0, 0))
    pal.setColor(QPalette.ColorRole.ToolTipBase, base)
    pal.setColor(QPalette.ColorRole.ToolTipText, text)
    app.setPalette(pal)


def main() -> None:
    app = QApplication(sys.argv)
    apply_dark_theme(app)
    window = MainWindow()
    window.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
