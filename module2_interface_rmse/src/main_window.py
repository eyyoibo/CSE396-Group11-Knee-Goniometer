"""
Main Window Module — Desktop GUI Application

PyQt6-based main application window for real-time knee goniometer telemetry
acquisition, live angular waveform plotting and session recording.

Features:

* Encoder side (Module 1): connect to the ESP32's Bluetooth SPP COM port (or
  the built-in simulator), Z / S / P commands, live knee angles and raw
  counts, link health (rate, lost packets, CRC errors, restarts, timing).
* Camera side (Module 3): runs the MediaPipe pose stream in a background
  thread, with a live annotated preview, knee and ankle angles. The usable
  camera indices are detected by probing them (Rescan), because OpenCV
  cannot enumerate devices by name.
* Device settings: changes the encoder settings of the running firmware -
  stream rate, PCNT glitch filter width, brace ratio, per-encoder direction
  and angle clamping - which used to be #define values needing a reflash
  (shared/device_commands.py).
* Comparison: the camera knee angle is paired with the encoder angle of the
  same leg at the same moment (comparison.py); live 5 s MAE / RMSE / bias,
  session Bland–Altman bias and limits of agreement, difference plot.
* Stick figure: side-view figure animated by the encoder knees, with a 2D | 3D switch, the
  camera leg (knee + ankle) drawn dashed on top.
* CSV recording through CSVLogger (one row per encoder packet, latest
  camera sample attached).

Launch from the repository root:
    python -m module2_interface_rmse.src.main_window

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import math
import sys
import time
from collections import deque
from pathlib import Path
from typing import Deque, Optional, Sequence

import numpy as np
import pyqtgraph as pg
from PyQt6.QtCore import Qt, QTimer, pyqtSignal, pyqtSlot
from PyQt6.QtGui import QColor, QFont, QImage, QKeySequence, QPalette, QPixmap, QShortcut
from PyQt6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QDoubleSpinBox,
    QFormLayout,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMainWindow,
    QPushButton,
    QScrollArea,
    QSizePolicy,
    QSpinBox,
    QStatusBar,
    QTabWidget,
    QVBoxLayout,
    QWidget,
)

from shared import device_commands

from .analysis_engine import AnalysisEngine
from .bluetooth_receiver import SIMULATOR_PORT, BluetoothReceiver
from .camera_worker import CameraScanner, CameraWorker
from .comparison import CameraPairer, EncoderHistory, LiveComparison
from .csv_logger import CSVLogger, file_label
from .figure3d import encoder_pose
from .link_stats import LinkStats
from .body_motion import synthetic_world_landmarks
from .pose_retarget import synthetic_landmarks
from .figure_panel import FigurePanel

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
COLOR_CAMERA = "#E040FB"
COLOR_ANKLE = "#26C6DA"
NAN = float("nan")
SIM_CAMERA = "sim"
SIM_ASPECT = 16.0 / 9.0  # frame shape of the simulated camera
CAMERA_MATCH_S = 0.05  # max age of the camera sample attached to a CSV row
MAX_CAMERA_INDEX = 5  # highest index the camera scan probes
# Shown until the first camera scan finishes, and if the scan finds nothing:
# the index numbering is the only thing OpenCV guarantees.
FALLBACK_CAMERA_COUNT = 4


def list_serial_ports() -> list:
    """Returns [(device, description)] for every serial port on the PC."""
    try:
        from serial.tools import list_ports
    except ImportError:
        return []
    return [(p.device, p.description or "") for p in list_ports.comports()]


def reserve_lines(label: QLabel, lines: int) -> None:
    """
    Gives a word-wrapped status label room for ``lines`` lines from the start.

    A wrapped label grows and shrinks with its text (for example "Camera on · 9 FPS"
    becomes "... · 17 FPS" and breaks into a second line); everything below it in the
    side panel then jumps up and down. With a fixed minimum height the panel stays
    still, and the text starts at the top of its space.
    """
    label.setWordWrap(True)
    label.setAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop)
    label.setMinimumHeight(lines * label.fontMetrics().lineSpacing() + 2)
    # A long word (a file path) must never widen the side panel, which would push
    # every box and button sideways: the label takes the width it is given instead.
    label.setMinimumWidth(1)
    label.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
    label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)


# Section titles (the group box captions) in bold, everything inside them in normal weight,
# so the panel reads as headings over their controls.
SECTION_STYLE = """
QGroupBox { font-weight: bold; }
QGroupBox QWidget { font-weight: normal; }
QLabel[emphasis="true"] { font-weight: bold; }
QPushButton[segment="left"] { border-top-right-radius: 0; border-bottom-right-radius: 0; }
QPushButton[segment="right"] { border-top-left-radius: 0; border-bottom-left-radius: 0; }
QPushButton[segment]:checked { background-color: #2f6fed; color: white; }
"""


def keep_width(label: QLabel) -> None:
    """
    A label whose text changes while the program runs must not change the width of the side
    panel: it takes the width it is given and clips a text that does not fit.
    """
    label.setMinimumWidth(1)
    label.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)


ALIGNED_BOXES = ("Device settings (Module 1)", "Camera (Module 3)", "Recording (CSV)")


def align_form_labels(boxes: Sequence[QGroupBox]) -> None:
    """
    Gives the label column of the forms in ``boxes`` the same width.

    Each form sizes its labels to its own longest one ("Stream rate" in one box, "Smoothing"
    in the next), so the entry fields of the boxes start at different x positions. With one
    common width they line up in a single column. Only boxes with short labels belong
    together: one long label ("Peak Δ at max flexion") would push every field to the right.
    """
    labels = []
    for box in boxes:
        for form in box.findChildren(QFormLayout):
            for row in range(form.rowCount()):
                item = form.itemAt(row, QFormLayout.ItemRole.LabelRole)
                if item is not None and item.widget() is not None:
                    labels.append(item.widget())
    if not labels:
        return
    width = max(label.sizeHint().width() for label in labels)
    for label in labels:
        label.setMinimumWidth(width)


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
        self.setWindowTitle("Knee Goniometer — Encoder vs Camera")
        self.resize(1440, 900)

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
        # Inter-sample count deltas, the angular velocity indicator of
        # issue_07; kept in lockstep with _t so they share the time axis.
        self._ld: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._rd: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._session_t0: Optional[float] = None  # status-bar elapsed timer

        # camera + comparison state
        self._camera: Optional[CameraWorker] = None
        self._scanner: Optional[CameraScanner] = None
        self._stopping_cameras: list = []  # workers still shutting down
        self._sim_camera_timer: Optional[QTimer] = None
        self._sim_rng = np.random.default_rng(7)
        self._enc_hist = EncoderHistory()
        self._cmp = LiveComparison(window_s=5.0)
        self._pairer = CameraPairer(self._enc_hist, self._cmp)
        self._dt: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._last_cam: Optional[dict] = None
        self._ct: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._ck: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._ca: Deque[float] = deque(maxlen=BUFFER_LEN)
        self._cd: Deque[float] = deque(maxlen=BUFFER_LEN)  # differences, times in _dt
        self._tick = 0

        self._init_ui()
        self.refresh_ports()
        self._set_connected_ui(False)
        self._init_shortcuts()
        self.fit_side_panel()
        self.scan_cameras()  # background probe; the UI stays usable meanwhile

        self._timer = QTimer(self)
        self._timer.timeout.connect(self._refresh_view)
        self._timer.start(UI_REFRESH_MS)

    def fit_side_panel(self) -> None:
        """
        Makes the side column as wide as its content needs (at least 350 px).

        A fixed 350 px clipped the right side of the boxes on screens with a display scale
        above 100 % (bigger fonts), because the horizontal scroll bar is off.
        """
        scroll = self._side_scroll
        need = (self._side_widget.minimumSizeHint().width()
                + scroll.verticalScrollBar().sizeHint().width() + 2 * scroll.frameWidth())
        scroll.setFixedWidth(max(350, need))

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
        side.addWidget(self._build_device_settings_box())
        side.addWidget(self._build_values_box())
        side.addWidget(self._build_camera_box())
        side.addWidget(self._build_compare_box())
        side.addWidget(self._build_health_box())
        side.addWidget(self._build_record_box())
        side.addStretch(1)
        side_widget = QWidget()
        side_widget.setLayout(side)
        align_form_labels([box for box in side_widget.findChildren(QGroupBox)
                           if box.title() in ALIGNED_BOXES])
        scroll = QScrollArea()
        scroll.setWidget(side_widget)
        scroll.setWidgetResizable(True)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        scroll.setFixedWidth(350)  # replaced by fit_side_panel() once the window is built
        scroll.horizontalScrollBar().rangeChanged.connect(
            lambda _lo, _hi: scroll.horizontalScrollBar().setValue(0))  # never slide sideways
        self._side_scroll = scroll
        self._side_widget = side_widget
        for combo in side_widget.findChildren(QComboBox):
            # The longest entry (a COM port description) must not decide the panel width.
            combo.setSizeAdjustPolicy(
                QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
            combo.setMinimumContentsLength(10)
        self.camera_combo.setMinimumContentsLength(13)
        main_layout.addWidget(scroll)

        right = QVBoxLayout()
        top = QHBoxLayout()
        top.addWidget(self._build_figure_box(), 1)
        top.addWidget(self._build_preview_box(), 1)
        right.addLayout(top, 4)
        right.addWidget(self._build_plots(), 5)
        main_layout.addLayout(right, 1)

        central.setStyleSheet(SECTION_STYLE)
        self.setStatusBar(QStatusBar(self))
        # Permanent indicators on the right of the status bar (issue_05):
        # link state and throughput, session length, disk logging.
        self.session_label = QLabel("")
        self.session_label.setToolTip(
            "Link state and packet rate · time since connecting · recording state")
        # Wide enough for the longest text ("Streaming 50 Hz · session 59:59 · REC 999,999
        # rows"), so the status-bar message on its left does not move when the text changes.
        self.session_label.setMinimumWidth(self.session_label.fontMetrics().horizontalAdvance(
            "Streaming 50 Hz   ·   session 59:59   ·   REC 999,999 rows") + 12)
        self.session_label.setAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        self.statusBar().addPermanentWidget(self.session_label)
        self._refresh_status_indicators()
        self.statusBar().showMessage(
            "Ready. Keys: S start · P pause · Z zero · C camera · R record · Esc stop camera")

    def _init_shortcuts(self) -> None:
        """
        Single-key shortcuts (inactive while typing in a text field):
        S start, P pause, Z zero, C camera on/off, R recording on/off,
        Esc stop camera.
        """
        keys = (
            ("S", lambda: self.send_command("S")),
            ("P", lambda: self.send_command("P")),
            ("Z", lambda: self.send_command("Z")),
            ("C", self._toggle_camera),
            ("R", self._shortcut_record),
            ("Esc", self.stop_camera),
        )
        self._shortcuts = []
        for key, fn in keys:
            sc = QShortcut(QKeySequence(key), self)
            sc.setContext(Qt.ShortcutContext.WindowShortcut)
            sc.activated.connect(fn)
            self._shortcuts.append(sc)

    def _shortcut_record(self) -> None:
        if self.record_button.isEnabled():
            self.record_button.toggle()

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

    def _build_device_settings_box(self) -> QGroupBox:
        """
        Encoder settings of the running firmware.

        These are the values config.h only supplies power-on defaults for;
        "Apply" sends them as the R / F / G / D / C command lines of
        shared/device_commands.py. Nothing is stored on the ESP32, so a
        power cycle returns to the config.h defaults - whatever the bench
        settles on should be written back into that file.
        """
        box = QGroupBox("Device settings (Module 1)")
        form = QFormLayout(box)

        self.rate_spin = QSpinBox()
        self.rate_spin.setRange(device_commands.RATE_MIN_HZ, device_commands.RATE_MAX_HZ)
        self.rate_spin.setValue(50)
        self.rate_spin.setSuffix(" Hz")
        self.rate_spin.setToolTip(
            "Packets per second (firmware TX_FREQ_HZ). 50 Hz is the project\n"
            "default; lower it if the Bluetooth link cannot keep up.")

        self.filter_spin = QSpinBox()
        self.filter_spin.setRange(device_commands.FILTER_MIN_NS, device_commands.FILTER_MAX_NS)
        self.filter_spin.setValue(1000)
        self.filter_spin.setSingleStep(100)
        self.filter_spin.setSuffix(" ns")
        self.filter_spin.setToolTip(
            "PCNT glitch filter: pulses shorter than this are rejected by the\n"
            "counter hardware (contact bounce, HF noise). 0 turns it off.\n"
            "Press Zero [Z] afterwards: changing it can shift the raw count.")

        self.ratio_spin = QDoubleSpinBox()
        self.ratio_spin.setRange(device_commands.RATIO_MIN, device_commands.RATIO_MAX)
        self.ratio_spin.setValue(1.0)
        self.ratio_spin.setSingleStep(0.1)
        self.ratio_spin.setDecimals(2)
        self.ratio_spin.setSuffix(" x")
        self.ratio_spin.setToolTip(
            "Knee angle per encoder shaft angle: 1.0 for a single-axis hinge\n"
            "brace, 2.0 for a geared two-joint (polycentric) brace.")

        self.dir_left_combo = QComboBox()
        self.dir_right_combo = QComboBox()
        for combo in (self.dir_left_combo, self.dir_right_combo):
            combo.addItem("+1 (normal)", 1)
            combo.addItem("-1 (reversed)", -1)
            combo.setToolTip(
                "The encoders are mirror-mounted, so one of them usually counts\n"
                "negative during flexion. Reverse that side so both knees read\n"
                "a positive angle when the knee bends.")

        self.clamp_check = QCheckBox("Clamp angle to 0-180 deg")
        self.clamp_check.setToolTip(
            "Off by default: small negative angles (hyperextension, zero drift)\n"
            "must stay visible while the encoder is the camera's reference.")

        self.apply_settings_button = QPushButton("Apply to device")
        self.apply_settings_button.clicked.connect(self.apply_device_settings)
        self.settings_status = QLabel("Not connected")
        reserve_lines(self.settings_status, 2)

        form.addRow("Stream rate", self.rate_spin)
        form.addRow("Glitch filter", self.filter_spin)
        form.addRow("Brace ratio", self.ratio_spin)
        form.addRow("Direction L", self.dir_left_combo)
        form.addRow("Direction R", self.dir_right_combo)
        form.addRow(self.clamp_check)
        form.addRow(self.apply_settings_button)
        form.addRow(self.settings_status)
        return box

    @pyqtSlot()
    def apply_device_settings(self) -> None:
        """
        Sends every setting in the panel to the device, in a safe order.

        The rate goes last: if an earlier line is rejected the stream is
        still running at the old rate, which makes the failure obvious in
        Link health instead of silently changing two things at once.
        """
        if self._receiver is None:
            self.settings_status.setText("Not connected: connect to the ESP32 first.")
            return
        try:
            commands = [
                device_commands.build_filter(self.filter_spin.value()),
                device_commands.build_ratio(self.ratio_spin.value()),
                device_commands.build_direction(self.dir_left_combo.currentData(),
                                                self.dir_right_combo.currentData()),
                device_commands.build_clamp(self.clamp_check.isChecked()),
                device_commands.build_rate(self.rate_spin.value()),
            ]
        except device_commands.CommandError as exc:  # spin boxes should prevent this
            self.settings_status.setText(f"Not sent: {exc}")
            return

        sent, failed = [], []
        for command in commands:
            if self._receiver.send_command(command):
                sent.append(device_commands.describe(command))
            else:
                failed.append(device_commands.describe(command))
        if failed:
            self.settings_status.setText(f"Failed: {', '.join(failed)}")
            self.statusBar().showMessage(f"Device settings not fully applied: {failed}", 8000)
            return
        self.settings_status.setText("Applied: " + ", ".join(sent))
        self.statusBar().showMessage(
            f"Device settings applied ({len(sent)} commands). "
            "Press Zero [Z] if the glitch filter changed.", 6000)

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
            lbl.setProperty("emphasis", True)  # stays bold under SECTION_STYLE
            # Room for the widest reading from the start: a label that grows when the numbers
            # arrive widens the whole side panel and pushes it sideways.
            lbl.setMinimumWidth(lbl.fontMetrics().horizontalAdvance("-188.88°") + 4)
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

    def _build_camera_box(self) -> QGroupBox:
        box = QGroupBox("Camera (Module 3)")
        form = QFormLayout(box)
        self.camera_combo = QComboBox()
        self.camera_combo.setToolTip(
            "Only the cameras that actually returned a frame are listed.\n"
            "Rescan after plugging a camera in, or if another application\n"
            "was holding it (Zoom, Teams, the Windows Camera app).")
        self.camera_scan_button = QPushButton("Rescan")
        self.camera_scan_button.setToolTip("Probe camera indices 0-5 again (takes a few seconds)")
        self.camera_scan_button.clicked.connect(self.scan_cameras)
        self._populate_cameras([])  # index fallback until the first scan returns
        source_row = QHBoxLayout()
        source_row.addWidget(self.camera_combo, 1)
        source_row.addWidget(self.camera_scan_button)
        source_row.setContentsMargins(0, 0, 0, 0)  # the camera list lines up with the fields below
        source_widget = QWidget()
        source_widget.setLayout(source_row)
        self.side_combo = QComboBox()
        for label, data in (("Auto (facing camera)", "auto"), ("Left", "left"), ("Right", "right")):
            self.side_combo.addItem(label, data)
        self.side_combo.currentIndexChanged.connect(self._on_side_changed)
        self.latency_spin = QSpinBox()
        self.latency_spin.setRange(0, 300)
        self.latency_spin.setSingleStep(10)
        self.latency_spin.setSuffix(" ms")
        self.latency_spin.setToolTip(
            "Camera delay compensation: shifts camera samples earlier before pairing\n"
            "them with the encoder. Increase it until the RMSE is lowest.")
        self.smooth_combo = QComboBox()
        # (low-pass cutoff Hz, median frames, landmark smoothing, adaptive
        # angle filter cutoff Hz (0 = off), its beta). Swing of the shown
        # angle per second while standing still / lag in squats, measured on
        # the baseline recordings (Module 3 README):
        #   Light 1.8 deg / 70 ms, Medium 0.8 deg / 120 ms, Strong 0.7 deg / 160 ms
        for label, data in (("Off (raw)", (0.0, 1, False, 0.0, 0.05)),
                            ("Light (landmarks)", (0.0, 1, True, 0.0, 0.05)),
                            ("Medium (steady when still)", (0.0, 1, True, 0.2, 0.05)),
                            ("Strong (steadier, more delay)", (0.0, 1, True, 0.1, 0.03))):
            self.smooth_combo.addItem(label, data)
        self.smooth_combo.setCurrentIndex(2)
        self.smooth_combo.setToolTip(
            "Camera display smoothing. Landmarks: each body point is smoothed, more\n"
            "when it is still and less when it moves. Medium and Strong also smooth\n"
            "the angle strongly while the knee is still and let it follow as soon as\n"
            "it moves. Stronger = steadier but more delay. The raw angle is always kept.")
        self.smooth_combo.currentIndexChanged.connect(self._on_smoothing_changed)
        self.exposure_combo = QComboBox()
        self.exposure_combo.addItem("Lock after settling", True)
        self.exposure_combo.addItem("Automatic", False)
        self.exposure_combo.setToolTip(
            "Lock: the camera's automatic exposure, white balance and focus settle\n"
            "for ~1.5 s when it opens and are then held, so the brightness no longer\n"
            "changes while you move. Controls the driver ignores stay automatic;\n"
            "the status line below says which were locked. Takes effect on start.")
        self.rotate_combo = QComboBox()
        for label, degrees in (("None", 0), ("180 (upside down)", 180),
                               ("90 clockwise", 90), ("90 counter-clockwise", 270)):
            self.rotate_combo.addItem(label, degrees)
        self.rotate_combo.setToolTip(
            "Turns the camera image. Use 180 if the picture is upside down: the pose\n"
            "model does not find a person standing on their head. Takes effect on start.")
        self.backend_combo = QComboBox()
        for label, data in (("Default", "auto"), ("Media Foundation", "msmf"),
                            ("DirectShow", "dshow")):
            self.backend_combo.addItem(label, data)
        self.backend_combo.setToolTip(
            "Windows capture backend. Some cameras accept manual exposure only on\n"
            "one of them; Media Foundation can hang on some USB webcams.\n"
            "Takes effect on start.")
        self.metric_combo = QComboBox()
        self.metric_combo.addItem("Raw camera", "raw")
        self.metric_combo.addItem("Smoothed camera", "smooth")
        self.metric_combo.setToolTip(
            "Which camera angle the MAE / RMSE use. Raw = true camera accuracy.\n"
            "Smoothed = less noise but delayed: raise Latency by ~100 ms.")
        self.metric_combo.currentIndexChanged.connect(lambda _i: self._reset_comparison())
        self.camera_button = QPushButton("Start camera [C]")
        self.camera_button.clicked.connect(self._toggle_camera)
        self.camera_status = QLabel("Camera off")
        reserve_lines(self.camera_status, 3)
        form.addRow("Source", source_widget)
        form.addRow("Leg", self.side_combo)
        form.addRow("Latency", self.latency_spin)
        form.addRow("Smoothing", self.smooth_combo)
        form.addRow("Exposure", self.exposure_combo)
        form.addRow("Backend", self.backend_combo)
        form.addRow("Rotate", self.rotate_combo)
        form.addRow("Metrics on", self.metric_combo)
        form.addRow(self.camera_button)
        form.addRow(self.camera_status)
        return box

    def _build_compare_box(self) -> QGroupBox:
        box = QGroupBox("Encoder vs camera")
        form = QFormLayout(box)
        big = QFont()
        big.setPointSize(16)
        big.setBold(True)
        self.cmp = {}
        rows = (
            ("leg", "Leg", ""),
            ("enc", "Encoder", "Encoder knee angle of the camera leg"),
            ("cam", "Camera", "Camera knee angle (causal-filtered)"),
            ("diff", "Difference", "Camera - encoder, current frame (raw camera)"),
            ("mae", "MAE (5 s)", "Mean absolute difference over the last 5 s"),
            ("rmse", "RMSE (5 s)", "Root mean square difference over the last 5 s"),
            ("bias", "Bias (5 s)", "Mean of camera - encoder over the last 5 s"),
            ("valid", "Valid pairs (5 s)", "Frames where both angles were available"),
            ("loa", "Session bias ± LoA", "Bland–Altman bias and 95 % limits of agreement"),
            ("peak", "Peak Δ at max flexion",
             "Camera - encoder at the session's largest encoder angle,\n"
             "i.e. the error at the extreme of the movement (issue_08)"),
            ("ankle", "Ankle (camera)", "+ dorsiflexion / - plantarflexion"),
        )
        for key, label, tip in rows:
            value = QLabel("—")
            value.setToolTip(tip)
            name = QLabel(label)
            name.setToolTip(tip)
            if key in ("mae", "rmse"):
                value.setFont(big)
                value.setProperty("emphasis", True)
            keep_width(value)
            form.addRow(name, value)
            self.cmp[key] = value
        reset = QPushButton("Reset comparison")
        reset.clicked.connect(self._reset_comparison)
        form.addRow(reset)
        return box

    def _build_figure_box(self) -> QGroupBox:
        box = QGroupBox("Stick figure")
        lay = QVBoxLayout(box)
        self.posture_combo = QComboBox()
        self.posture_combo.addItem("Standing", False)
        self.posture_combo.addItem("Sitting", True)
        self.figure = FigurePanel()
        self.posture_combo.currentIndexChanged.connect(
            lambda: self.figure.set_sitting(bool(self.posture_combo.currentData())))
        self.figure.knee_dragged.connect(self._on_figure_dragged)
        self.figure.auto_requested.connect(self._on_figure_auto)
        lay.addWidget(self.posture_combo)
        lay.addWidget(self.figure, 1)
        return box

    def _build_preview_box(self) -> QGroupBox:
        box = QGroupBox("Camera preview")
        lay = QVBoxLayout(box)
        self.preview_label = QLabel("Camera off")
        self.preview_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.preview_label.setMinimumSize(320, 180)
        self.preview_label.setStyleSheet("background: #15171a; color: #8a93a1;")
        lay.addWidget(self.preview_label, 1)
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
            keep_width(value)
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
        self.record_button = QPushButton("Start recording [R]")
        self.record_button.setCheckable(True)
        self.record_button.toggled.connect(self._toggle_recording)
        self.record_label = QLabel("Not recording")
        reserve_lines(self.record_label, 3)
        form.addRow("Subject", self.subject_edit)
        form.addRow("Task", self.task_edit)
        form.addRow(self.record_button)
        form.addRow(self.record_label)
        return box

    def _new_plot(self, title: str, y_label: str) -> "pg.PlotWidget":
        w = pg.PlotWidget(title=title)
        w.showGrid(x=True, y=True, alpha=0.3)
        w.setLabel("bottom", "time", units="s")
        w.setLabel("left", y_label)
        return w

    def _build_plots(self) -> QWidget:
        pg.setConfigOptions(antialias=True)
        tabs = QTabWidget()

        self.angle_widget = self._new_plot("Knee angle", "°")
        self.angle_plot = self.angle_widget.getPlotItem()
        self.angle_plot.addLegend(offset=(10, 10))
        self.left_curve = self.angle_plot.plot(name="Encoder L", pen=pg.mkPen(COLOR_LEFT, width=2))
        self.right_curve = self.angle_plot.plot(name="Encoder R",
                                                pen=pg.mkPen(COLOR_RIGHT, width=2))
        self.cam_curve = self.angle_plot.plot(
            name="Camera", pen=pg.mkPen(COLOR_CAMERA, width=2, style=Qt.PenStyle.DashLine))
        tabs.addTab(self.angle_widget, "Knee angles")

        self.diff_widget = self._new_plot("Camera − encoder (camera leg)", "°")
        self.diff_widget.addLine(y=0, pen=pg.mkPen("#8a93a1", width=1))
        self.diff_curve = self.diff_widget.plot(pen=pg.mkPen(COLOR_CAMERA, width=1.5))
        tabs.addTab(self.diff_widget, "Difference")

        self.ankle_widget = self._new_plot(
            "Ankle angle (camera, + dorsiflexion / − plantarflexion)", "°")
        self.ankle_widget.addLine(y=0, pen=pg.mkPen("#8a93a1", width=1))
        self.ankle_curve = self.ankle_widget.plot(pen=pg.mkPen(COLOR_ANKLE, width=2))
        tabs.addTab(self.ankle_widget, "Ankle")

        self.count_widget = self._new_plot("Raw encoder counts", "counts")
        self.count_plot = self.count_widget.getPlotItem()
        self.left_count_curve = self.count_plot.plot(pen=pg.mkPen(COLOR_LEFT, width=1.5))
        self.right_count_curve = self.count_plot.plot(pen=pg.mkPen(COLOR_RIGHT, width=1.5))
        tabs.addTab(self.count_widget, "Encoder counts")

        # Inter-sample count delta: the angular velocity indicator of
        # issue_07. One sample is 0.018 deg, one interval 20 ms at 50 Hz,
        # so 100 counts/sample is about 90 deg/s.
        self.delta_widget = self._new_plot(
            "Inter-sample count delta  dN(t) = N(t) - N(t-1)", "counts / sample")
        self.delta_plot = self.delta_widget.getPlotItem()
        self.delta_plot.addLegend(offset=(10, 10))
        self.delta_widget.addLine(y=0, pen=pg.mkPen("#8a93a1", width=1))
        self.left_delta_curve = self.delta_plot.plot(
            name="Left dN", pen=pg.mkPen(COLOR_LEFT, width=1.5))
        self.right_delta_curve = self.delta_plot.plot(
            name="Right dN", pen=pg.mkPen(COLOR_RIGHT, width=1.5))
        tabs.addTab(self.delta_widget, "Velocity (dN)")

        for w in (self.diff_widget, self.ankle_widget, self.count_widget, self.delta_widget):
            w.setXLink(self.angle_widget)

        self.ba_widget = pg.PlotWidget(title="Bland–Altman (session)")
        self.ba_widget.showGrid(x=True, y=True, alpha=0.3)
        self.ba_widget.setLabel("bottom", "Mean of encoder and camera (°)")
        self.ba_widget.setLabel("left", "Camera − encoder (°)")
        self.ba_scatter = pg.ScatterPlotItem(size=4, pen=None,
                                             brush=pg.mkBrush(224, 64, 251, 90))
        self.ba_widget.addItem(self.ba_scatter)
        self.ba_bias = self.ba_widget.addLine(y=0, pen=pg.mkPen(COLOR_CAMERA, width=2))
        dash = pg.mkPen("#8a93a1", width=1.5, style=Qt.PenStyle.DashLine)
        self.ba_hi = self.ba_widget.addLine(y=0, pen=dash)
        self.ba_lo = self.ba_widget.addLine(y=0, pen=dash)

        # The live scatter is for watching the session; the PNG export is the
        # figure that goes into the report (issue_09).
        ba_page = QWidget()
        ba_layout = QVBoxLayout(ba_page)
        ba_layout.setContentsMargins(0, 0, 0, 0)
        ba_layout.addWidget(self.ba_widget, 1)
        export_row = QHBoxLayout()
        self.export_ba_button = QPushButton("Export Bland–Altman PNG")
        self.export_ba_button.setToolTip(
            "Writes a Matplotlib figure of the whole session (bias and 95 % limits\n"
            "of agreement annotated) to the recordings folder.")
        self.export_ba_button.clicked.connect(self.export_bland_altman)
        self.export_ba_label = QLabel("")
        self.export_ba_label.setWordWrap(True)
        export_row.addWidget(self.export_ba_button)
        export_row.addWidget(self.export_ba_label, 1)
        ba_layout.addLayout(export_row)
        tabs.addTab(ba_page, "Bland–Altman")
        return tabs

    @pyqtSlot()
    def export_bland_altman(self) -> None:
        """Saves the session's Bland-Altman figure as a PNG (issue_09)."""
        enc, cam = self._cmp.session_arrays()
        if len(enc) < 2:
            self.export_ba_label.setText("Nothing to export yet: no paired samples.")
            return
        subject = self.subject_edit.text().strip() or "SUBJ"
        task = self.task_edit.text().strip() or "TASK"
        stamp = time.strftime("%Y%m%d_%H%M%S")
        path = Path("recordings") / (
            f"bland_altman_{stamp}_{file_label(subject)}_{file_label(task)}.png")
        try:
            written = AnalysisEngine().export_bland_altman_plot(
                enc, cam, path, title=f"Bland–Altman — {subject} / {task} (n = {len(enc)})")
        except Exception as exc:  # matplotlib missing or the path is not writable
            self.export_ba_label.setText(f"Export failed: {exc}")
            return
        if written is None:
            self.export_ba_label.setText("Nothing to export yet: no valid pairs.")
            return
        self.export_ba_label.setText(f"Saved {written}")
        self.statusBar().showMessage(f"Bland–Altman figure saved to {written}", 6000)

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
        self._enc_hist.reset()
        self._session_t0 = time.perf_counter()  # status-bar elapsed timer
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
        self._session_t0 = None
        if self.record_button.isChecked():
            self.record_button.setChecked(False)
        self._set_connected_ui(False)
        self.statusBar().showMessage("Disconnected.")

    @pyqtSlot(float)
    def _on_figure_dragged(self, angle: float) -> None:
        """The simulated knees follow the leg the user drags on the stick figure."""
        if self._receiver is not None:
            self._receiver.set_manual_knee(angle)

    @pyqtSlot()
    def _on_figure_auto(self) -> None:
        """Double click on the figure: back to the automatic squat motion."""
        if self._receiver is not None:
            self._receiver.set_manual_knee(None)

    @pyqtSlot()
    def _on_connected(self) -> None:
        self._set_connected_ui(True)
        port = self._receiver.port_name if self._receiver else ""
        self.figure.set_drag_enabled(port == SIMULATOR_PORT)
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
        self._session_t0 = None
        if self.record_button.isChecked():
            self.record_button.setChecked(False)
        self._set_connected_ui(False)
        self.statusBar().showMessage("Connection lost (ESP32 off, out of range or reset).")

    def _set_connected_ui(self, connected: bool) -> None:
        self.connect_button.setEnabled(True)
        self.connect_button.setText("Disconnect" if connected else "Connect")
        self.port_combo.setEnabled(not connected)
        self.refresh_button.setEnabled(not connected)
        for b in (self.start_button, self.pause_button, self.zero_button, self.record_button,
                  self.apply_settings_button):
            b.setEnabled(connected)
        if not connected:
            self.settings_status.setText("Not connected")
            self.figure.set_drag_enabled(False)

    # ------------------------------------------------------------------
    # Commands and recording
    # ------------------------------------------------------------------
    def send_command(self, cmd: str) -> None:
        if self._receiver is None:
            self.statusBar().showMessage(f"'{cmd}' not sent: not connected to the ESP32.", 4000)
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
        self.record_button.setText("Stop recording [R]")
        self.record_label.setToolTip(str(path))
        self.record_label.setText(f"Recording → {Path(path).name}")
        if self._receiver is not None and not self._streaming_requested:
            self.send_command("S")

    @pyqtSlot()
    def stop_recording(self) -> None:
        """Flushes and closes the CSV session file."""
        if self._logger is None:
            return
        rows = self._logger.end_session()
        self._logger = None
        self.record_button.setText("Start recording [R]")
        self.record_label.setText(f"Saved {rows} rows → {Path(self._record_path).name}")

    # ------------------------------------------------------------------
    # Data path
    # ------------------------------------------------------------------
    @pyqtSlot(dict)
    def on_new_packet_received(self, packet: dict) -> None:
        """Buffers a validated packet, updates statistics and the CSV."""
        now = packet["host_time"]
        self._stats.update(packet["seq"], packet["timestamp_ms"], now)
        self._enc_hist.add(now, packet["timestamp_ms"], packet["left_angle"],
                           packet["right_angle"])
        self._pair_pending(now)
        previous, self._last_packet = self._last_packet, packet
        t = self._rel(now)
        gap = bool(self._t) and t - self._t[-1] > GAP_BREAK_S
        if gap:
            # NaN point: the curves are drawn with connect="finite", so a
            # pause or a link drop shows up as a visible gap.
            nan = float("nan")
            for d in (self._la, self._ra, self._lc, self._rc, self._ld, self._rd):
                d.append(nan)
            self._t.append(self._t[-1] + GAP_BREAK_S / 2)
        self._t.append(t)
        self._la.append(packet["left_angle"])
        self._ra.append(packet["right_angle"])
        # Count delta against the previous packet; NaN for the first packet
        # and across a gap, where the difference would span unknown time.
        if previous is None or gap:
            self._ld.append(NAN)
            self._rd.append(NAN)
        else:
            self._ld.append(float(packet["left_count"] - previous["left_count"]))
            self._rd.append(float(packet["right_count"] - previous["right_count"]))
        self._lc.append(packet["left_count"])
        self._rc.append(packet["right_count"])
        if self._logger is not None:
            row = {
                "timestamp_ms": packet["timestamp_ms"],
                "seq": packet["seq"],
                "left_count": packet["left_count"],
                "right_count": packet["right_count"],
                "left_angle": f"{packet['left_angle']:.4f}",
                "right_angle": f"{packet['right_angle']:.4f}",
                "valid_flag": 0,
            }
            cam = self._last_cam
            if cam is not None and abs(now - cam["t"]) <= CAMERA_MATCH_S:
                row.update({
                    "camera_side": cam["side"],
                    "camera_angle": _fmt_or_blank(cam["knee"]),
                    "camera_ankle": _fmt_or_blank(cam["ankle"]),
                    "visibility": f"{cam['visibility']:.3f}",
                    "valid_flag": int(cam["valid"]),
                })
            self._logger.log_row(row)

    def _rel(self, t: float) -> float:
        """PC time -> seconds since the first sample (shared plot time axis)."""
        if self._t0 is None:
            self._t0 = t
        return t - self._t0

    def _clear_buffers(self) -> None:
        for d in (self._t, self._la, self._ra, self._lc, self._rc, self._ld, self._rd,
                  self._ct, self._ck, self._ca, self._cd, self._dt):
            d.clear()
        self._t0 = None
        self._last_packet = None

    # ------------------------------------------------------------------
    # Camera
    # ------------------------------------------------------------------
    # ------------------------------------------------------------------
    # Camera discovery
    # ------------------------------------------------------------------
    @pyqtSlot()
    def scan_cameras(self) -> None:
        """
        Probes the camera indices in a worker thread and refills the combo.

        OpenCV cannot list capture devices, and on Windows an index can be
        "open" while never delivering a frame (virtual cameras, or a device
        another application is holding). The scan therefore opens each index
        and keeps only those that return a real frame, which is why it runs
        off the UI thread.
        """
        if self._scanner is not None and self._scanner.isRunning():
            return
        if self._camera is not None:
            # The running camera holds its device; probing it would fail.
            self.camera_status.setText("Stop the camera before rescanning.")
            return
        self._scanner = CameraScanner(MAX_CAMERA_INDEX, self)
        self._scanner.found.connect(self._on_cameras_found)
        self._scanner.failed.connect(self._on_camera_scan_failed)
        self.camera_scan_button.setEnabled(False)
        self.camera_status.setText("Scanning cameras...")
        self._scanner.start()

    @pyqtSlot(list)
    def _on_cameras_found(self, cameras: list) -> None:
        self.camera_scan_button.setEnabled(True)
        self._populate_cameras(cameras)
        if cameras:
            names = ", ".join(str(index) for index, _ in cameras)
            self.camera_status.setText(f"Found camera index {names}. Press Start camera [C].")
        else:
            self.camera_status.setText(
                "No camera responded. Close any app using it (Zoom, Teams, Camera), "
                "then Rescan - or use the simulated source.")

    @pyqtSlot(str)
    def _on_camera_scan_failed(self, message: str) -> None:
        self.camera_scan_button.setEnabled(True)
        self.camera_status.setText(message)

    def _populate_cameras(self, cameras: list) -> None:
        """
        Refills the source combo, keeping the current selection if possible.

        Args:
            cameras: ``[(index, label)]`` from the scan. When empty, plain
                index entries are listed so a camera the probe missed can
                still be selected by hand.
        """
        previous = self.camera_combo.currentData()
        self.camera_combo.clear()
        for index, label in cameras:
            self.camera_combo.addItem(label, index)
        if not cameras:
            for index in range(FALLBACK_CAMERA_COUNT):
                self.camera_combo.addItem(f"Camera {index} (not detected)", index)
        self.camera_combo.addItem("Simulated (encoder + noise)", SIM_CAMERA)
        restored = self.camera_combo.findData(previous)
        self.camera_combo.setCurrentIndex(restored if restored >= 0 else 0)

    @pyqtSlot()
    def _toggle_camera(self) -> None:
        if self._camera is None and self._sim_camera_timer is None:
            self.start_camera()
        else:
            self.stop_camera()

    def start_camera(self) -> None:
        source = self.camera_combo.currentData()
        self._cmp.reset()
        self._pairer.reset()
        self.camera_combo.setEnabled(False)
        self.camera_scan_button.setEnabled(False)
        self.exposure_combo.setEnabled(False)
        self.backend_combo.setEnabled(False)
        self.rotate_combo.setEnabled(False)
        self.camera_button.setText("Stop camera [C]")
        if source == SIM_CAMERA:
            self._sim_camera_timer = QTimer(self)
            self._sim_camera_timer.timeout.connect(self._simulated_camera_frame)
            self._sim_camera_timer.start(33)
            self.camera_status.setText("Simulated camera: left encoder + 2° bias + noise")
            self.preview_label.setText("Simulated camera — no image")
            return
        cutoff, median, landmarks, angle_cutoff, angle_beta = self.smooth_combo.currentData()
        self._camera = CameraWorker(camera_index=int(source),
                                    side=self.side_combo.currentData(),
                                    cutoff_hz=cutoff, median_window=median,
                                    landmark_smoothing=landmarks,
                                    angle_min_cutoff_hz=angle_cutoff, angle_beta=angle_beta,
                                    rotate=self.rotate_combo.currentData(),
                                    backend=self.backend_combo.currentData(),
                                    lock_controls=self.exposure_combo.currentData())
        self._camera.started_ok.connect(
            lambda info: self.camera_status.setText(f"Camera on: {info}"))
        self._camera.failed.connect(self._on_camera_failed)
        self._camera.sample.connect(self.on_camera_sample)
        self._camera.preview.connect(self._on_preview)
        self.camera_status.setText("Opening camera and loading the pose model…")
        self._camera.start()

    def stop_camera(self) -> None:
        if self._sim_camera_timer is not None:
            self._sim_camera_timer.stop()
            self._sim_camera_timer = None
        if self._camera is not None:
            worker = self._camera
            self._camera = None  # from now on its signals are ignored
            worker.request_stop()
            if not worker.wait(1500):
                # still opening the camera: let it finish in the background
                self._stopping_cameras.append(worker)
                worker.finished.connect(self._forget_stopped_cameras)
        self._last_cam = None
        self.figure.clear_camera_pose()
        self.camera_combo.setEnabled(True)
        self.camera_scan_button.setEnabled(True)
        self.exposure_combo.setEnabled(True)
        self.backend_combo.setEnabled(True)
        self.rotate_combo.setEnabled(True)
        self.camera_button.setText("Start camera [C]")
        self.camera_status.setText("Camera off")
        self.preview_label.setPixmap(QPixmap())
        self.preview_label.setText("Camera off")

    @pyqtSlot()
    def _forget_stopped_cameras(self) -> None:
        self._stopping_cameras = [w for w in self._stopping_cameras if not w.isFinished()]

    def _from_old_camera(self) -> bool:
        """True if the current slot was triggered by a camera that was stopped."""
        src = self.sender()
        return isinstance(src, CameraWorker) and src is not self._camera

    @pyqtSlot(int)
    def _on_smoothing_changed(self, _index: int) -> None:
        if self._camera is not None:
            self._camera.set_smoothing(*self.smooth_combo.currentData())

    @pyqtSlot(str)
    def _on_camera_failed(self, message: str) -> None:
        if self._from_old_camera():
            return
        self.stop_camera()
        self.camera_status.setText(message)
        self.statusBar().showMessage(f"Camera: {message}", 8000)

    @pyqtSlot(int)
    def _on_side_changed(self, _index: int) -> None:
        if self._camera is not None:
            self._camera.set_side(self.side_combo.currentData())
        self._cmp.reset()
        self._pairer.reset()

    @pyqtSlot(QImage)
    def _on_preview(self, img: QImage) -> None:
        if self._from_old_camera() or (self._camera is None and self._sim_camera_timer is None):
            return
        pix = QPixmap.fromImage(img).scaled(
            self.preview_label.size(), Qt.AspectRatioMode.KeepAspectRatio,
            Qt.TransformationMode.SmoothTransformation)
        self.preview_label.setPixmap(pix)

    def _simulated_camera_frame(self) -> None:
        """Fake camera sample from the left encoder, for trying the UI without a camera."""
        now = time.perf_counter()
        enc = self._enc_hist.value_at(now - 0.04, "left")
        knee = enc + 2.0 + self._sim_rng.normal(0, 1.5) if math.isfinite(enc) else NAN
        ankle = 8.0 * math.sin(now * 1.3) + self._sim_rng.normal(0, 1.0)
        landmarks = world_landmarks = None
        if math.isfinite(knee):  # a fake person whose knees follow the encoders
            enc_right = self._enc_hist.value_at(now - 0.04, "right")
            right = enc_right if math.isfinite(enc_right) else knee
            landmarks = synthetic_landmarks(encoder_pose(knee, right), SIM_ASPECT)
            world_landmarks = synthetic_world_landmarks(knee, right)
        self.on_camera_sample({
            "t": now, "side": "left", "knee": knee, "knee_filtered": knee,
            "ankle": ankle, "ankle_filtered": ankle, "valid": math.isfinite(knee),
            "ankle_valid": True, "visibility": 0.95, "fps": 30.0,
            "landmarks": landmarks, "frame_aspect": SIM_ASPECT,
            "world_landmarks": world_landmarks,
        })

    @pyqtSlot(dict)
    def on_camera_sample(self, sample: dict) -> None:
        """Pairs a camera frame with the encoder and buffers it for display."""
        if self._from_old_camera() or (self._camera is None and self._sim_camera_timer is None):
            return
        self._last_cam = sample
        self.figure.set_camera_pose(sample.get("landmarks"), sample.get("frame_aspect", SIM_ASPECT),
                                    sample.get("world_landmarks"), sample.get("t"))
        side = sample["side"]
        t_meas = sample["t"] - self.latency_spin.value() / 1000.0
        if self._receiver is not None:
            key = "knee_filtered" if self.metric_combo.currentData() == "smooth" else "knee"
            self._pairer.push(t_meas, side, sample[key])
        self._ct.append(self._rel(t_meas))
        self._ck.append(sample["knee_filtered"])
        self._ca.append(sample["ankle_filtered"])
        if self._sim_camera_timer is None:
            self.camera_status.setText(
                f"Camera on · {sample['fps']:.0f} FPS · leg {side or '—'} · "
                f"visibility {sample['visibility']:.2f}")

    def _pair_pending(self, now: float) -> None:
        """Pairs queued camera samples with the encoder (see CameraPairer)."""
        for t, diff in self._pairer.process(now):
            self._dt.append(self._rel(t))
            self._cd.append(diff)

    @pyqtSlot()
    def _reset_comparison(self) -> None:
        self._cmp.reset()
        self._pairer.reset()
        self._cd.clear()
        self._dt.clear()
        for d in (self._ct, self._ck, self._ca):
            d.clear()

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
            self.left_delta_curve.setData(t, list(self._ld), connect="finite")
            self.right_delta_curve.setData(t, list(self._rd), connect="finite")
        if self._ct:
            ct = list(self._ct)
            self.cam_curve.setData(ct, list(self._ck), connect="finite")
            self.ankle_curve.setData(ct, list(self._ca), connect="finite")
        if self._dt:
            self.diff_curve.setData(list(self._dt), list(self._cd), connect="finite")
        latest = max(self._t[-1] if self._t else 0.0, self._ct[-1] if self._ct else 0.0)
        if self._t or self._ct:
            self.angle_plot.setXRange(max(0.0, latest - PLOT_WINDOW_S),
                                      max(PLOT_WINDOW_S, latest), padding=0)
        pkt = self._last_packet
        if pkt is not None:
            self.left_angle_label.setText(f"{pkt['left_angle']:7.2f}°")
            self.right_angle_label.setText(f"{pkt['right_angle']:7.2f}°")
            self.left_count_label.setText(f"counts {pkt['left_count']:,}")
            self.right_count_label.setText(f"counts {pkt['right_count']:,}")
        self._refresh_health()
        self._refresh_status_indicators()
        self._pair_pending(time.perf_counter())
        self._refresh_comparison()
        if self._logger is not None:
            self.record_label.setText(
                f"Recording → {Path(self._record_path).name}  ({self._logger.row_count} rows)")

    def _refresh_comparison(self) -> None:
        pkt, cam = self._last_packet, self._last_cam
        side = cam["side"] if cam else ""
        enc_l = pkt["left_angle"] if pkt else NAN
        enc_r = pkt["right_angle"] if pkt else NAN
        cam_knee = cam["knee_filtered"] if cam else NAN
        cam_ankle = cam["ankle_filtered"] if cam else NAN
        self.figure.set_values(enc_l, enc_r, side, cam_knee, cam_ankle)

        enc = {"left": enc_l, "right": enc_r}.get(side, NAN)
        w = self._cmp.window_stats()
        sess = self._cmp.session_stats()
        last_diff = self._cd[-1] if self._cd else NAN
        values = {
            "leg": side or "—",
            "enc": _deg(enc),
            "cam": _deg(cam_knee),
            "diff": _deg(last_diff, signed=True),
            "mae": _deg(w["mae"]),
            "rmse": _deg(w["rmse"]),
            "bias": _deg(w["bias"], signed=True),
            "valid": f"{w['n']}  ({100 * w['valid_fraction']:.0f} %)" if w["n"] else "—",
            "loa": (f"{sess['bias']:+.1f}° [{sess['lower_loa']:+.1f}, {sess['upper_loa']:+.1f}]"
                    f"  n={sess['n']}") if sess["n"] > 1 else "—",
            "peak": (f"{sess['peak_discrepancy']:+.1f}° @ {sess['peak_flexion']:.1f}°"
                     if math.isfinite(sess["peak_flexion"]) else "—"),
            "ankle": _deg(cam_ankle, signed=True),
        }
        for key, text in values.items():
            self.cmp[key].setText(text)
        mae = w["mae"]
        color = None
        if math.isfinite(mae):
            # issue_08 tolerance bands: green < 3 deg, amber 3-6 deg, red > 6.
            color = COLOR_OK if mae < 3 else COLOR_WARN if mae <= 6 else COLOR_BAD
        for key in ("mae", "rmse"):
            self.cmp[key].setStyleSheet(f"color: {color}" if color else "")

        self._tick += 1
        if self._tick % 15 == 0 and sess["n"] > 1:  # Bland–Altman at ~2 Hz
            enc_a, cam_a = self._cmp.session_arrays()
            if len(enc_a) > 3000:
                idx = np.linspace(0, len(enc_a) - 1, 3000).astype(int)
                enc_a, cam_a = enc_a[idx], cam_a[idx]
            self.ba_scatter.setData((enc_a + cam_a) / 2, cam_a - enc_a)
            self.ba_bias.setValue(sess["bias"])
            self.ba_hi.setValue(sess["upper_loa"])
            self.ba_lo.setValue(sess["lower_loa"])

    def _refresh_status_indicators(self) -> None:
        """
        Keeps the permanent status-bar block current: connection state and
        throughput, elapsed session time and the disk logging indicator
        (issue_05). Called from the same ~30 Hz timer as the plots.
        """
        if self._receiver is None:
            state = "Disconnected"
        elif self._streaming_requested:
            state = f"Streaming {self._stats.rate_hz(time.perf_counter()):.0f} Hz"
        else:
            state = "Connected (paused)"
        parts = [state]
        if self._session_t0 is not None:
            elapsed = int(time.perf_counter() - self._session_t0)
            parts.append(f"session {elapsed // 60:02d}:{elapsed % 60:02d}")
        if self._logger is not None:
            parts.append(f"REC {self._logger.row_count:,} rows")
        self.session_label.setText("   ·   ".join(parts))
        if self._logger is not None:
            color = COLOR_BAD  # recording: the same red as a video recorder
        elif self._receiver is None:
            color = None
        else:
            color = COLOR_OK if self._streaming_requested else COLOR_WARN
        self.session_label.setStyleSheet(f"color: {color}" if color else "")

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
        self.stop_camera()
        self.disconnect_bluetooth()
        # A camera scan can still be opening a device; wait for it, or Qt
        # tears the QThread down while it is running.
        if self._scanner is not None and self._scanner.isRunning():
            self._scanner.wait(5000)
        super().closeEvent(event)


def _deg(value: float, signed: bool = False) -> str:
    if value is None or not math.isfinite(value):
        return "—"
    return f"{value:+.1f}°" if signed else f"{value:.1f}°"


def _fmt_or_blank(value: float) -> str:
    return f"{value:.3f}" if value is not None and math.isfinite(value) else ""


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
