/**
 * @file main_window.cpp
 * @brief See main_window.hpp. The functions that build the widgets are in
 * main_window_layout.cpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/main_window.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QScreen>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QTime>
#include <QToolButton>
#include <cmath>
#include <limits>
#include <utility>

#include "app/camera_guide.hpp"
#include "app/export_dialog.hpp"
#include "app/knee_reading.hpp"
#include "app/panels.hpp"
#include "app/people_dialog.hpp"
#include "app/picture_view.hpp"
#include "app/port_box.hpp"
#include "app/recordings_dialog.hpp"
#include "app/session_list.hpp"
#include "app/settings_dialog.hpp"
#include "app/theme.hpp"
#include "figure/figure2d_widget.hpp"
#include "kg/commands.h"
#include "kg/two_views.h"
#include "movement/movement_store.hpp"
#include "movement/movement_window.hpp"
#include "plot/plot_widget.hpp"
#include "view3d/figure3d_widget.hpp"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kTitleBar = 40;
constexpr int kTickMs = 33;
/* Work that needs no 30 updates per second, in ticks. */
constexpr int kPlotTicks = 2;
constexpr int kComparisonTicks = 5;
constexpr int kStatusTicks = 9;
constexpr int kBlandAltmanTicks = 15;
constexpr std::size_t kBlandAltmanPoints = 3000;
/** Longer without a picture: the camera's angle is not shown as live any more. */
constexpr double kStaleSeconds = 0.5;
constexpr double kLostSeconds = 1.0; // before "Nobody in the picture"
/* Mean absolute error in degrees: good, acceptable (project specification). */
constexpr double kMaeGood = 3.0;
constexpr double kMaeAcceptable = 6.0;

const QChar kNoValue(0x2013);

QString legName(kg_side_t side)
{
    return side == KG_LEFT ? MainWindow::tr("Left")
         : side == KG_RIGHT ? MainWindow::tr("Right")
                            : QString(kNoValue);
}

QString legName(kg_vision::SideMode mode)
{
    return mode == kg_vision::SideMode::Left    ? QStringLiteral("Left")
         : mode == kg_vision::SideMode::Right ? QStringLiteral("Right")
                                              : QStringLiteral("Auto");
}

kg_side_t cameraSide(kg_vision::Side side)
{
    return side == kg_vision::Side::Left    ? KG_LEFT
         : side == kg_vision::Side::Right ? KG_RIGHT
                                          : KG_SIDE_NONE;
}

bool sameSettings(const DeviceSettings &a, const DeviceSettings &b)
{
    return a.rateHz == b.rateHz && a.filterNs == b.filterNs && a.ratio == b.ratio &&
           a.leftDirection == b.leftDirection && a.rightDirection == b.rightDirection &&
           a.clamp == b.clamp;
}

/** Another filter can move the count; ratio and direction change every angle. */
bool sameAngles(const DeviceSettings &a, const DeviceSettings &b)
{
    return a.filterNs == b.filterNs && a.ratio == b.ratio && a.leftDirection == b.leftDirection &&
           a.rightDirection == b.rightDirection;
}

/** "12.3°", or "12.3° | 45.6°" with two cameras. */
QString pairText(const QString &first, const QString &second)
{
    return second.isEmpty() ? first : first + QStringLiteral(" | ") + second;
}

/** The landmarks for libkg; empty if there are none. */
std::vector<kg_landmark_t> points(const std::optional<kg_vision::Landmarks> &landmarks)
{
    std::vector<kg_landmark_t> out;

    if (landmarks) {
        for (const kg_vision::Landmark &p : *landmarks) {
            out.push_back({p.x, p.y, p.z, p.visibility});
        }
    }
    return out;
}

} // namespace

MainWindow::MainWindow(Environment environment, QWidget *parent)
    : QMainWindow(parent), environment_(std::move(environment)),
      iniFile_(environment_.dataFolder + QStringLiteral("/settings.ini")),
      settings_(AppSettings::load(iniFile_)), people_(environment_.dataFolder),
      movements_(std::make_unique<MovementStore>(environment_.dataFolder))
{
    cameras_ = new CameraSet(environment_.openCamera, data_.history(), this);
    connect(cameras_, &CameraSet::opened, this, &MainWindow::onCameraOpened);
    connect(cameras_, &CameraSet::failed, this, &MainWindow::onCameraFailed);
    connect(cameras_, &CameraSet::frameReady, this, &MainWindow::onCameraFrame);
    connect(cameras_, &CameraSet::closed, this, &MainWindow::updateCamera);
    kg_side_pose_init(&pose_);
    kg_agreement_t none{};
    session_ = none;
    setWindowTitle(tr("Knee Goniometer"));

    auto *center = new QWidget;
    auto *rows = new QVBoxLayout(center);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    rows->addWidget(buildHeader());
    auto *work = new QHBoxLayout;
    work->setContentsMargins(0, 0, 0, 0);
    work->setSpacing(0);
    split_ = new QSplitter(Qt::Vertical);
    upper_ = new QWidget;
    auto *above = new QHBoxLayout(upper_);
    above->setContentsMargins(0, 0, 0, 0);
    above->setSpacing(0);
    above->addWidget(buildReadings());
    auto *pictures = new QSplitter(Qt::Horizontal);
    pictures->addWidget(buildFigure());
    pictures->addWidget(buildPicture());
    pictures->setStretchFactor(0, 3);
    pictures->setStretchFactor(1, 2);
    pictures->setChildrenCollapsible(false);
    above->addWidget(pictures, 1);
    split_->addWidget(upper_);
    split_->addWidget(buildPlots());
    split_->setStretchFactor(0, 1);
    split_->setStretchFactor(1, 1);
    split_->setChildrenCollapsible(false);
    split_->setSizes({1000, 1000}); // only the ratio counts
    work->addWidget(split_, 1);
    work->addWidget(buildDrawer());
    rows->addLayout(work, 1);
    rows->addWidget(buildNotice());
    rows->addWidget(buildCommandBar());
    setCentralWidget(center);
    buildStatusBar();
    addShortcuts();

    connect(&recorder_, &Recorder::failed, this, [this](const QString &text) {
        record_->setChecked(false);
        updateConnection();
        showNotice(tr("Recording stopped: %1").arg(text), recorder_.path());
    });

    fillPorts();
    fillPeople();
    applyViewSettings();
    show3D(settings_.show3D);
    showFront(settings_.fromFront);
    updateConnection();
    stopCamera(); // shows that it is off
    resize(1280, 760);
    // The first start on a small screen: all of the window can be seen.
    resize(size().boundedTo(screen()->availableSize() - QSize(0, kTitleBar)));
    if (!settings_.geometry.isEmpty()) {
        restoreGeometry(settings_.geometry);
    }
    if (!settings_.chartSplit.isEmpty()) {
        split_->restoreState(settings_.chartSplit);
    }
    if (!people_.problems().isEmpty()) {
        showNotice(people_.problems().join(QLatin1Char(' ')), {});
    }
    if (environment_.listCameras) {
        scanCameras();
    }

    connect(&timer_, &QTimer::timeout, this, &MainWindow::refresh);
    timer_.start(kTickMs);
}

MainWindow::~MainWindow()
{
    // The threads still deliver to this window until they have ended.
    timer_.stop();
    dropLink();
    disconnect(cameras_, nullptr, this, nullptr);
    delete cameras_; // waits for the cameras, also for one that is still closing
    // Their end must not reach a window whose members are gone already.
    for (QThread *thread : findChildren<QThread *>(Qt::FindDirectChildrenOnly)) {
        disconnect(thread, nullptr, this, nullptr);
        delete thread;
    }
}

/* ------------------------------------------------------------------ device */

void MainWindow::fillPorts()
{
    const QString before =
        port_->count() > 0 ? port_->currentData().toString() : settings_.port;
    QString likely;

    port_->clear();
    for (const DeviceLink::PortInfo &p : DeviceLink::ports()) {
        port_->addItem(p.description.isEmpty() ? p.device : p.description, p.device);
        if (p.likely) {
            likely = p.device;
        }
    }
    port_->addItem(tr("Simulator (no board needed)"), DeviceLink::simulatorPort());
    int index = port_->findData(before);
    if (index < 0) {
        index = port_->findData(likely);
    }
    port_->setCurrentIndex(index < 0 ? 0 : index);
}

void MainWindow::connectDevice()
{
    if (link_ != nullptr) {
        disconnectDevice();
        return;
    }
    hideNotice(Topic::Device);
    settings_.port = port_->currentData().toString();
    link_ = new DeviceLink(settings_.port, this);
    connect(link_, &DeviceLink::connected, this, &MainWindow::onConnected);
    connect(link_, &DeviceLink::packetsReceived, this, &MainWindow::onPackets);
    connect(link_, &DeviceLink::connectionFailed, this, &MainWindow::onConnectionFailed);
    connect(link_, &DeviceLink::connectionLost, this, &MainWindow::onConnectionLost);
    link_->start();
    message(tr("Connecting to %1...").arg(port_->currentText()), 0);
    updateConnection();
}

void MainWindow::onConnected()
{
    connected_ = true;
    connectedSince_ = kg_vision::clock_seconds();
    data_.clear();
    kg_side_pose_reset(&pose_);
    session_ = {};
    zeroSince_.clear();
    for (KneeReading *reading : reading_) {
        reading->clearReading();
    }
    message(tr("Connected."));

    // The board keeps settings only until it is switched off, and nobody knows
    // what it was told before.
    QString status;
    if (!sendDeviceSettings(settings_.device, &status)) {
        showNotice(tr("The board did not take all settings. %1").arg(status), {});
    }
    if (settings_.startAfterConnecting) {
        sendCommand("S");
        // A simulated person can be asked to stand still, a real one is asked by the notice.
        if (link_->portName() == DeviceLink::simulatorPort()) {
            toggleZeroing();
        }
    }
    updateConnection();
}

void MainWindow::onPackets(const QVector<TelemetryPacket> &packets)
{
    if (sender() != link_) {
        return; // from a link that was closed meanwhile
    }
    for (const TelemetryPacket &packet : packets) {
        kg_session_camera_t second;
        const kg_session_row_t row = data_.addPacket(packet, &second);
        if (recorder_.isRecording()) {
            recorder_.append(row, second);
        }
        if (isZeroing()) {
            const std::int32_t count[2] = {packet.packet.left_count, packet.packet.right_count};
            const double angle[2] = {packet.packet.left_angle, packet.packet.right_angle};
            followZeroing(kg_zeroing_packet(&zeroing_, packet.hostTime, count, angle));
        }
    }
}

void MainWindow::onConnectionFailed(const QString &text)
{
    dropLink();
    statusBar()->clearMessage();
    showNotice(tr("Could not connect. %1").arg(text), {}, Topic::Device);
}

void MainWindow::onConnectionLost()
{
    const QString recording = busyPath();
    QString text = tr("The connection to the board was lost. Check the cable or Bluetooth and "
                      "connect again.");

    dropLink();
    if (recording.isEmpty()) {
        showNotice(text, {}, Topic::Device);
    } else if (recorder_.error().isEmpty()) {
        showNotice(text + tr(" The recording until then is saved."), recording);
    } else {
        showNotice(text + tr(" The recording has a problem: %1").arg(recorder_.error()), {});
    }
}

void MainWindow::disconnectDevice()
{
    if (connected_) {
        link_->sendCommand("P");
    }
    dropLink();
    message(tr("Disconnected."));
}

/** Closes the link, however it ended. A recording is completed first. */
void MainWindow::dropLink()
{
    if (recorder_.isRecording()) {
        setRecording(false);
    }
    if (link_ != nullptr) {
        disconnect(link_, nullptr, this, nullptr);
        link_->stop();
        link_->deleteLater();
        link_ = nullptr;
    }
    connected_ = false;
    streaming_ = false;
    if (isZeroing()) {
        kg_zeroing_cancel(&zeroing_);
        notice_->hide(); // nobody has to stand still any more
    }
    zeroSince_.clear();
    sentSettings_.reset();
    updateConnection();
}

bool MainWindow::sendCommand(const QString &command)
{
    if (!connected_) {
        return false;
    }
    if (!link_->sendCommand(command)) {
        showNotice(tr("The board did not take the command. Check the connection."), {},
                   Topic::Device);
        return false;
    }
    if (command == "S") {
        streaming_ = true;
        connectedSince_ = kg_vision::clock_seconds();
        message(tr("Stream started."));
    } else if (command == "P") {
        streaming_ = false;
        if (isZeroing()) { // needs the angles that are not sent any more
            cancelZeroing();
        }
        message(tr("Stream paused."));
    }
    updateConnection();
    return true;
}

void MainWindow::cancelZeroing()
{
    kg_zeroing_cancel(&zeroing_);
    link_->setStanding(false);
    notice_->hide();
    message(tr("The zero was not changed."));
    updateConnection();
}

void MainWindow::forgetAngles()
{
    data_.forgetAngles();
    session_ = {};
    for (KneeReading *reading : reading_) {
        reading->resetRange();
    }
}

void MainWindow::toggleZeroing()
{
    if (isZeroing()) {
        cancelZeroing();
        return;
    }
    if (!connected_ || recorder_.isRecording()) {
        return;
    }
    if (!streaming_ && !sendCommand("S")) {
        return;
    }
    link_->setStanding(true);
    kg_zeroing_start(&zeroing_, kg_vision::clock_seconds());
    showNotice(tr("Setting zero: stand still with both knees straight..."), {});
    updateConnection();
}

void MainWindow::followZeroing(kg_zero_state_t state)
{
    if (state == KG_ZERO_SEND) {
        if (!link_->sendCommand(QStringLiteral("Z"))) { // else old angles near 0 would look set
            cancelZeroing();
            showNotice(tr("The zero was not changed, because the board did not take the command. "
                          "Check the connection."),
                       {}, Topic::Device);
        }
        return;
    }
    if (isZeroing()) {
        return;
    }
    if (link_ != nullptr) {
        link_->setStanding(false);
    }
    switch (state) {
    case KG_ZERO_DONE:
        zeroSince_ = QTime::currentTime().toString("HH:mm");
        forgetAngles();
        notice_->hide();
        message(tr("Zero set. Both knees read 0 degrees."));
        break;
    case KG_ZERO_MOVED:
        showNotice(tr("The zero was not changed, because a knee moved. Stand still for a second "
                      "with both knees straight and press Zero again."),
                   {});
        break;
    case KG_ZERO_NO_DATA:
        showNotice(tr("The zero was not changed, because the board sends no angles. Check the "
                      "connection."),
                   {});
        break;
    default:
        zeroSince_.clear();
        showNotice(tr("The board does not read 0 degrees after setting the zero. Stand still and "
                      "press Zero again."),
                   {});
        break;
    }
    kg_zeroing_cancel(&zeroing_);
    updateConnection();
}

/**
 * Filter first, because it can move the count, and the rate last: after it the
 * packets come at another speed.
 */
bool MainWindow::sendDeviceSettings(const DeviceSettings &s, QString *status)
{
    char line[5][KG_COMMAND_MAX];
    const kg_status_t built[5] = {
        kg_command_build_filter(s.filterNs, line[0], sizeof line[0]),
        kg_command_build_ratio(s.ratio, line[1], sizeof line[1]),
        kg_command_build_direction(s.leftDirection, s.rightDirection, line[2], sizeof line[2]),
        kg_command_build_clamp(s.clamp, line[3], sizeof line[3]),
        kg_command_build_rate(s.rateHz, line[4], sizeof line[4]),
    };
    QStringList applied;
    QStringList refused;

    if (!connected_) {
        *status = tr("Not connected.");
        return false;
    }
    for (int i = 0; i < 5; i++) {
        char text[96] = "";
        if (built[i] == KG_OK) {
            kg_command_describe(line[i], text, sizeof text);
        }
        if (built[i] == KG_OK && link_->sendCommand(QString::fromLatin1(line[i]).trimmed())) {
            applied << QString::fromUtf8(text);
            if (i == 4) {
                data_.setRate(s.rateHz);
            }
        } else {
            refused << QString::fromUtf8(text);
        }
    }
    if (sentSettings_ && !sameAngles(*sentSettings_, s) && !applied.isEmpty()) {
        zeroSince_.clear();
        forgetAngles();
        updateConnection();
    }
    if (!refused.isEmpty()) {
        *status = tr("Not sent: %1.").arg(refused.join(QStringLiteral(", ")));
        return false;
    }
    sentSettings_ = s;
    *status = tr("Sent: %1.").arg(applied.join(QStringLiteral(", ")));
    return true;
}

void MainWindow::updateConnection()
{
    const bool idle = link_ == nullptr;

    port_->setEnabled(idle);
    connect_->setText(idle ? tr("Connect") : connected_ ? tr("Disconnect") : tr("Cancel"));
    connect_->setProperty("role", idle ? "primary" : "");
    connect_->style()->unpolish(connect_);
    connect_->style()->polish(connect_);
    start_->setEnabled(connected_ && !streaming_);
    pause_->setEnabled(connected_ && streaming_ && !recorder_.isRecording());
    zero_->setEnabled(connected_ && !recorder_.isRecording());
    zero_->setText(isZeroing() ? tr("Cancel zero (Z)") : tr("Zero (Z)"));
    zeroState_->setText(!connected_              ? QStringLiteral("\u2013")
                        : zeroSince_.isEmpty() ? tr("not set")
                                               : tr("set %1").arg(zeroSince_));
    theme::setTextColor(zeroState_,
                        connected_ && zeroSince_.isEmpty() ? theme::warning : QColor());
    record_->setEnabled((connected_ && !isZeroing()) || recorder_.isRecording());
    record_->setChecked(recorder_.isRecording());
    record_->setText(recorder_.isRecording() ? tr("Stop recording (R)") : tr("Record (R)"));
    person_->setEnabled(!recorder_.isRecording());
    task_->setEnabled(!recorder_.isRecording());
    cameraPanel_->setSecondLocked(recorder_.isRecording());
    figure2D_->setDragEnabled(connected_ && link_->portName() == DeviceLink::simulatorPort());
    if (movementWindow_) {
        movementWindow_->setLiveState(connected_ && streaming_, cameraOn());
    }
}

void MainWindow::measureWithSimulator()
{
    port_->setCurrentIndex(port_->findData(DeviceLink::simulatorPort()));
    cameraPanel_->selectSimulated();
    if (link_ == nullptr) {
        connectDevice();
    }
    if (!cameraOn()) {
        startCamera();
    }
}

/* ------------------------------------------------------------------ camera */

void MainWindow::toggleCamera()
{
    if (cameraOn()) {
        stopCamera();
    } else {
        startCamera();
    }
}

void MainWindow::startCamera()
{
    if (cameras_->isClosing()) {
        return;
    }
    kg_vision::PoseStreamOptions options;
    options.side = cameraPanel_->leg();
    options.smoothing = smoothingFilters(cameraPanel_->smoothing());
    options.backend = settings_.backend.toStdString();
    options.rotate = settings_.rotation;
    if (!settings_.lockControls) {
        options.controls.exposure.mode = kg_vision::ControlSetting::Mode::Auto;
        options.controls.white_balance.mode = kg_vision::ControlSetting::Mode::Auto;
        options.controls.focus.mode = kg_vision::ControlSetting::Mode::Auto;
    }
    std::vector<CameraSet::Source> sources{cameraPanel_->source()};
    if (const auto second = cameraPanel_->secondSource()) {
        sources.push_back(*second);
    }

    hideNotice(Topic::Camera);
    data_.resetComparison();
    session_ = {};
    for (int slot = 0; slot < CameraSet::kMax; slot++) {
        lastFrameTime_[slot] = kNaN;
        cameraInfo_[slot].clear();
        picture_[slot]->setText(tr("Starting the camera..."));
    }
    cameras_->start(sources, options);
    updateCamera();
}

void MainWindow::stopCamera()
{
    cameras_->stop();
    for (int slot = 0; slot < CameraSet::kMax; slot++) {
        data_.forgetCamera(slot);
        newFrame_[slot].reset();
        picture_[slot]->setText(tr("The camera is off.\nPress C to start it."));
        picture_[slot]->setCaption({});
    }
    recorder_.setCamera(std::nullopt);
    cameraPanel_->setStatus({});
    updateCamera();
}

void MainWindow::onCameraOpened(int slot, const QString &info)
{
    cameraInfo_[slot] = info;
    cameraPanel_->setStatus(
        !cameraPanel_->secondSource()
            ? info
            : tr("1: %1\n2: %2").arg(cameraInfo_[0], cameraInfo_[1]));
}

void MainWindow::onCameraFrame(int slot, const PoseFramePtr &frame)
{
    const bool first = !std::isfinite(lastFrameTime_[slot]);

    if (first) {
        lastPersonTime_ = kg_vision::clock_seconds(); // time to find somebody
    }

    lastFrameTime_[slot] = kg_vision::clock_seconds();
    data_.addCamera(slot, frame->sample, settings_.latencyMs / 1000.0, settings_.compareSmoothed,
                    connected_ && streaming_);
    newFrame_[slot] = frame;
    if (settings_.showPicture) {
        picture_[slot]->setFrame(frame);
        if (cameraPanel_->secondSource()) {
            const kg_side_t leg = cameraSide(frame->sample.side);
            picture_[slot]->setCaption(leg == KG_SIDE_NONE
                                           ? QString::number(slot + 1)
                                           : tr("%1: %2 leg").arg(slot + 1).arg(legName(leg)));
        }
    }
    if (first) {
        updateCamera();
    }
}

void MainWindow::onCameraFailed(int slot, const QString &text)
{
    const QString name = cameraPanel_->secondSource() ? tr("Camera %1").arg(slot + 1) : tr("Camera");

    if (cameraOn()) { // the other one goes on
        data_.forgetCamera(slot);
        newFrame_[slot].reset();
        onCameraOpened(slot, text);
        updateCamera();
        showNotice(tr("%1: %2 The other camera goes on alone.").arg(name, text), {}, Topic::Camera);
    } else {
        stopCamera();
        cameraPanel_->setStatus(text);
        showNotice(tr("%1: %2").arg(name, text), {}, Topic::Camera);
    }
    picture_[slot]->setCaption({});
    picture_[slot]->setText(tr("No picture. %1").arg(text));
}

void MainWindow::showSecondCamera()
{
    const bool two = cameraPanel_->secondSource().has_value();

    settings_.secondCamera = cameraPanel_->secondChoice();
    picture_[1]->setVisible(two);
    // A curve without a name is not in the legend.
    for (PlotWidget *plot : {anglePlot_, differencePlot_, anklePlot_, agreementPlot_}) {
        ChartSpec spec = plot->spec();
        spec.series.back().name = two ? tr("Camera 2") : QString();
        plot->setSpec(std::move(spec));
    }
}

bool MainWindow::sees(int slot, double now) const
{
    return cameras_->isRunning(slot) && data_.lastCamera(slot)
           && now - lastFrameTime_[slot] < kStaleSeconds;
}

void MainWindow::updateCamera()
{
    const bool on = cameraOn();

    cameraButton_->setText(on ? tr("Stop camera (C)") : tr("Start camera (C)"));
    cameraButton_->setEnabled(!cameras_->isClosing());
    cameraPanel_->setRunning(on);
    if (on && recorder_.isRecording()) {
        recorder_.setCamera(cameraSettings());
    }
    updateConnection();
}

std::optional<CameraSettings> MainWindow::cameraSettings() const
{
    if (!cameraOn()) {
        return std::nullopt;
    }
    CameraSettings c;
    c.source = cameraPanel_->sourceName();
    c.secondSource = cameraPanel_->secondSourceName();
    c.leg = legName(cameraPanel_->leg());
    c.latencyMs = settings_.latencyMs;
    c.smoothing = smoothingName(cameraPanel_->smoothing());
    c.exposure = settings_.lockControls ? QStringLiteral("locked") : QStringLiteral("automatic");
    c.backend = settings_.backend;
    c.rotation = settings_.rotation;
    return c;
}

void MainWindow::scanCameras()
{
    if (scanner_ != nullptr || cameraOn() || !environment_.listCameras) {
        return;
    }
    scanner_ = new CameraScanner(environment_.listCameras, kg_vision::kMaxCameraIndex, this);
    cameraPanel_->setScanning(true);
    connect(scanner_, &CameraScanner::found, this,
            [this](const std::vector<kg_vision::CameraInfo> &cameras) {
                if (cameraOn()) {
                    return; // started meanwhile: its name and status count, and it is not found
                }
                cameraPanel_->setCameras(cameras);
                cameraPanel_->setStatus(cameras.empty() ? tr("No camera found.") : QString());
            });
    connect(scanner_, &CameraScanner::failed, this, [this](const QString &text) {
        if (!cameraOn()) {
            cameraPanel_->setStatus(text);
        }
    });
    connect(scanner_, &QThread::finished, this, [this] {
        scanner_->deleteLater();
        scanner_ = nullptr;
        cameraPanel_->setScanning(false);
    });
    scanner_->start();
}

/* --------------------------------------------------------------- recording */

void MainWindow::setRecording(bool on)
{
    if (on == recorder_.isRecording()) {
        updateConnection();
        return;
    }
    if (on) {
        RecordingOptions options;
        const auto person = people_.find(settings_.personId);

        if (!connected_ || isZeroing()) {
            updateConnection();
            return;
        }
        options.folder = people_.sessionsFolder(person ? person->id : QString());
        if (person) {
            options.profileId = person->id;
            options.profileCode = person->code;
        }
        settings_.task = task_->text().trimmed();
        options.task = settings_.task;
        options.device = sentSettings_ ? *sentSettings_ : settings_.device;
        options.device->port = link_->portName();
        options.camera = cameraSettings();
        options.twoCameras = cameraPanel_->secondSource().has_value();
        if (!recorder_.start(options)) {
            showNotice(tr("Could not record. %1").arg(recorder_.error()), {});
            updateConnection();
            return;
        }
        notice_->hide();
        if (!recorder_.error().isEmpty()) {
            showNotice(recorder_.error(), {});
        }
        if (!streaming_) {
            sendCommand("S");
        }
        message(tr("Recording."));
    } else {
        const auto rows = recorder_.rowCount();
        const auto info = recorder_.stop();
        if (info) {
            showNotice(tr("Saved %1 rows: %2")
                           .arg(QLocale::c().toString(quint64(rows)),
                                QFileInfo(info->csvPath).fileName()) +
                           (recorder_.error().isEmpty() ? QString()
                                                        : QStringLiteral(". ") + recorder_.error()),
                       info->csvPath);
        } else {
            showNotice(tr("The recording could not be completed. %1").arg(recorder_.error()), {});
        }
    }
    updateConnection();
}

/* ----------------------------------------------------------------- dialogs */

QString MainWindow::busyPath() const
{
    return recorder_.isRecording() ? recorder_.path() : QString();
}

void MainWindow::openPeople()
{
    PeopleDialog dialog(&people_, settings_.personId, busyPath(), &settings_.exportFolder, this);

    if (dialog.exec() == QDialog::Accepted && !dialog.chosen().isEmpty() &&
        !recorder_.isRecording()) {
        settings_.personId = dialog.chosen();
    }
    fillPeople();
    if (!noticePath_.isEmpty() && !QFileInfo::exists(noticePath_)) {
        notice_->hide(); // the recording it is about was deleted
    }
}

void MainWindow::openRecordings()
{
    RecordingsDialog(&people_, &settings_, busyPath(), this).exec();
    if (!noticePath_.isEmpty() && !QFileInfo::exists(noticePath_)) {
        notice_->hide(); // the recording it is about was deleted
    }
}

void MainWindow::openGuide()
{
    CameraGuide(this).exec();
}

void MainWindow::openMovements()
{
    if (!movementWindow_) {
        movementWindow_ = new MovementWindow(movements_.get(), environment_.characterFile, this);
        movementWindow_->setAttribute(Qt::WA_DeleteOnClose);
        movementWindow_->setLiveState(connected_ && streaming_, cameraOn());
        connect(movementWindow_, &MovementWindow::cameraRequested, this, [this] {
            if (!cameraOn()) {
                startCamera();
            }
        });
    }
    movementWindow_->show();
    movementWindow_->raise();
    movementWindow_->activateWindow();
}

void MainWindow::openSettings(int page)
{
    SettingsDialog dialog(settings_, connected_, cameraOn(), SettingsDialog::Page(page), this);

    if (recorder_.isRecording()) {
        dialog.lockDevice(tr("Not possible during a recording: a file has one set of values."));
    }
    connect(&dialog, &SettingsDialog::applyToDevice, this, [&](const DeviceSettings &device) {
        QString status;
        const bool sent = sendDeviceSettings(device, &status);
        if (sent) {
            settings_.device = device;
        }
        if (zeroSince_.isEmpty()) {
            status += QLatin1Char('\n') + tr("Stand with both knees straight and press Zero.");
        }
        dialog.setDeviceStatus(status, !sent);
    });
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const bool metric = settings_.compareSmoothed;
    const int latency = settings_.latencyMs;
    const AppSettings chosen = dialog.settings();
    const bool unsent = connected_ && !recorder_.isRecording() && sentSettings_ &&
                        !sameSettings(*sentSettings_, chosen.device);
    const DeviceSettings now = settings_.device;
    settings_.startAfterConnecting = chosen.startAfterConnecting;
    settings_.device = chosen.device;
    settings_.latencyMs = chosen.latencyMs;
    settings_.lockControls = chosen.lockControls;
    settings_.backend = chosen.backend;
    settings_.rotation = chosen.rotation;
    settings_.compareSmoothed = chosen.compareSmoothed;
    settings_.kneesFromEncoders = chosen.kneesFromEncoders;
    settings_.showPicture = chosen.showPicture;
    if (unsent) {
        const bool hadZero = !zeroSince_.isEmpty();
        QString status;
        if (!sendDeviceSettings(settings_.device, &status)) {
            settings_.device = now;
            showNotice(status, {}, Topic::Device);
        } else if (hadZero && zeroSince_.isEmpty()) {
            showNotice(tr("The new settings change the angles. Stand with both knees straight and "
                          "press Zero."),
                       {}, Topic::Device);
        }
    }
    if (metric != settings_.compareSmoothed || latency != settings_.latencyMs) {
        data_.resetComparison();
        session_ = {};
    }
    if (recorder_.isRecording()) {
        recorder_.setCamera(cameraSettings());
    }
    applyViewSettings();
    settings_.save(iniFile_);
}

void MainWindow::openDrawer(int page, bool open)
{
    for (int i = 0; i < 3; i++) {
        drawerButton_[i]->setChecked(open && i == page);
    }
    pages_->setCurrentIndex(page);
    drawer_->setVisible(open);
}

/* -------------------------------------------------------------------- view */

void MainWindow::show3D(bool on)
{
    const bool possible = figure3D_ != nullptr && figure3D_->available();

    settings_.show3D = on;
    if (on && !possible) {
        message(tr("The 3D figure is not available: %1")
                    .arg(figure3D_ != nullptr ? figure3D_->errorText() : figure3DProblem_));
    }
    on = on && possible;
    figure2DButton_->setChecked(!on);
    figure3DButton_->setChecked(on);
    figures_->setCurrentWidget(on ? static_cast<QWidget *>(figure3D_) : figure2D_);
}

void MainWindow::showFront(bool on)
{
    settings_.fromFront = on;
    sideButton_->setChecked(!on);
    frontButton_->setChecked(on);
    figure2D_->setFromFront(on);
    if (figure3D_ != nullptr) {
        figure3D_->setFromFront(on);
    }
}

void MainWindow::fillPeople()
{
    const QSignalBlocker block(person_);

    person_->clear();
    person_->addItem(tr("Anonymous"), QString());
    for (const Profile &p : people_.profiles()) {
        person_->addItem(p.name.isEmpty() ? p.code : p.code + QStringLiteral("  ") + p.name, p.id);
    }
    const int index = person_->findData(settings_.personId);
    person_->setCurrentIndex(index < 0 ? 0 : index);
    applyPerson();
}

void MainWindow::applyPerson()
{
    settings_.personId = person_->currentData().toString();
    const auto person = people_.find(settings_.personId);

    figure2D_->setProportions(person ? person->thighCm.value_or(0.0) : 0.0,
                              person ? person->shankCm.value_or(0.0) : 0.0);
    personState_->setText(person ? person->code : tr("Anonymous"));
}

void MainWindow::applyViewSettings()
{
    kg_side_pose_set_sitting(&pose_, settings_.sitting);
    figure2D_->setSitting(settings_.sitting);
    if (figure3D_ != nullptr) {
        figure3D_->setSitting(settings_.sitting);
    }
    pictureBox_->setVisible(settings_.showPicture);
}

void MainWindow::refresh()
{
    const double now = kg_vision::clock_seconds();

    if (isZeroing()) {
        followZeroing(kg_zeroing_tick(&zeroing_, now));
    }
    data_.processPairs(now);
    refreshFigure(now);
    if (tick_ % kPlotTicks == 0) {
        refreshPlots();
    }
    if (tick_ % kComparisonTicks == 0) {
        refreshComparison(now);
    }
    if (tick_ % kStatusTicks == 0) {
        refreshStatus(now);
    }
    if (tick_ % kBlandAltmanTicks == 0) {
        refreshBlandAltman();
    }
    tick_++;
}

bool MainWindow::showsAngles(double now) const
{
    // Pause keeps the last numbers; a board that falls silent does not.
    return connected_ && data_.lastPacket() && (!streaming_ || data_.isFresh(now));
}

void MainWindow::refreshFigure(double now)
{
    const auto &packet = data_.lastPacket();
    const bool shown = showsAngles(now);
    const bool measured = shown && streaming_;
    const int main = std::max(0, cameras_->mainSlot());
    const PoseFramePtr frame = std::exchange(newFrame_[main], nullptr);
    const bool stands = cameraOn() && now - lastFrameTime_[main] > kLostSeconds;
    // While the board is paused the figure follows the person in the picture, if there is one.
    const bool live = measured || (shown && !(cameraOn() && !stands
                                              && now - lastPersonTime_ < kLostSeconds));
    const double knee[2] = {live ? packet->left_angle : kNaN, live ? packet->right_angle : kNaN};

    for (int leg = 0; leg < 2; leg++) {
        if (!connected_) {
            reading_[leg]->clearReading();
        } else {
            reading_[leg]->setReading(!shown           ? kNaN
                                      : leg == KG_LEFT ? packet->left_angle
                                                       : packet->right_angle);
        }
    }

    kg_side_input_t input = kg_side_input(now);
    std::vector<kg_landmark_t> world;
    std::vector<kg_landmark_t> image;
    std::vector<kg_landmark_t> seen; // the picture, with what the second camera sees as well
    input.knee_deg[0] = knee[0];
    input.knee_deg[1] = knee[1];
    input.knees_from_encoders = settings_.kneesFromEncoders;
    if (!cameraOn()) {
        input.camera = KG_CAMERA_OFF;
    } else if (!frame) {
        input.camera = KG_CAMERA_NO_NEW_FRAME;
    } else {
        const kg_vision::PoseSample &sample = frame->sample;
        world = points(sample.world_landmarks);
        image = points(sample.landmarks);
        input.world = world.empty() ? nullptr : world.data();
        input.image = image.empty() ? nullptr : image.data();
        input.aspect = sample.frame_aspect;
        input.camera = input.image != nullptr ? KG_CAMERA_PERSON : KG_CAMERA_NO_PERSON;
        if (main == 0 && input.image != nullptr && input.world != nullptr && sees(1, now)) {
            const kg_vision::PoseSample &other = *data_.lastCamera(1);
            const std::vector<kg_landmark_t> view = points(other.world_landmarks);
            const kg_side_t leg = cameraSide(other.side);
            if (other.valid && !view.empty() && kg_take_leg(world.data(), view.data(), leg)) {
                seen = image;
                for (int i = KG_L_HIP + leg; i < KG_LANDMARK_COUNT; i += 2) {
                    seen[i].visibility = std::max(seen[i].visibility, view[i].visibility);
                }
                input.image = seen.data();
            }
        }
    }
    const kg_side_output_t out = kg_side_pose_update(&pose_, &input);

    /* The camera's leg is drawn beside the encoder's, not instead of it. */
    double ghost[2] = {kNaN, kNaN};
    for (int slot = CameraSet::kMax - 1; slot >= 0; slot--) { // the first camera has the last word
        if (settings_.kneesFromEncoders && live && sees(slot, now)) {
            const kg_vision::PoseSample &camera = *data_.lastCamera(slot);
            const kg_side_t leg = cameraSide(camera.side);
            if (camera.valid && leg != KG_SIDE_NONE) {
                ghost[leg] = camera.knee_filtered;
            }
        }
    }
    double label[2];
    for (int leg = 0; leg < 2; leg++) {
        label[leg] = settings_.kneesFromEncoders && live ? knee[leg] : out.camera_knee_deg[leg];
    }

    if (figures_->currentWidget() == figure2D_) {
        if (!cameraOn()) {
            figure2D_->clearCamera();
        } else if (frame) {
            figure2D_->setCamera(image.empty() ? nullptr : image.data(), input.world, input.aspect, now);
        } else if (stands) {
            figure2D_->setCamera(nullptr, nullptr, 1.0, now); // the old picture says nothing
        }
        figure2D_->setKnees(knee[0], knee[1], settings_.kneesFromEncoders);
        figure2D_->setCameraKnees(ghost[KG_LEFT], ghost[KG_RIGHT]);
    } else {
        figure3D_->setNearSide(out.near_side);
        figure3D_->setPose(out.angles);
        figure3D_->setCameraKnees(ghost[KG_LEFT], ghost[KG_RIGHT]);
        figure3D_->setKneeLabels(label[0], label[1]);
    }

    if (out.state == KG_BODY_TRACKING) {
        lastPersonTime_ = now;
    }
    const bool lost =
        cameraOn() && std::isfinite(lastFrameTime_[main]) && now - lastPersonTime_ > kLostSeconds;
    const QString note = !lost ? QString()
                         : cameras_->isSimulated(main) && !measured
                             ? tr("The simulated camera follows the board: connect it and press "
                                  "Start.")
                         : stands ? tr("The camera sends no pictures.")
                             : tr("Nobody in the picture. Head to feet must be visible.");
    picture_[main]->setNote(note);
    if (figure3D_ != nullptr) {
        figure3D_->setMessage(note);
    }

    if (movementWindow_) {
        kg_movement_sample_t sample{};
        sample.t = now;
        sample.pose = out.angles;
        sample.pose_from_camera = out.state == KG_BODY_TRACKING;
        for (int leg = 0; leg < 2; leg++) {
            sample.leg_seen[leg] = sample.pose_from_camera && out.seen[leg];
            sample.knee_deg[leg] = measured ? knee[leg] : out.camera_knee_deg[leg];
            sample.knee_source[leg] = measured ? KG_KNEE_ENCODER : KG_KNEE_CAMERA;
        }
        movementWindow_->addSample(sample);
    }
}

void MainWindow::refreshPlots()
{
    const double latest = data_.latest();
    const double from = std::max(0.0, latest - Measurement::kPlotSeconds);
    auto *plot = static_cast<PlotWidget *>(plots_->currentWidget());
    const auto &e = data_.encoderCurves();
    const auto &c = data_.cameraCurves(0);
    const auto &c2 = data_.cameraCurves(1);
    const auto &d = data_.differenceCurve(0);
    const auto &d2 = data_.differenceCurve(1);

    if (plot == agreementPlot_) {
        return;
    }
    if (plot == anglePlot_) {
        plot->setSeriesData(0, e.t, e.y[Measurement::LeftAngle]);
        plot->setSeriesData(1, e.t, e.y[Measurement::RightAngle]);
        plot->setSeriesData(2, c.t, c.y[Measurement::Knee]);
        plot->setSeriesData(3, c2.t, c2.y[Measurement::Knee]);
    } else if (plot == differencePlot_) {
        plot->setSeriesData(0, d.t, d.y[0]);
        plot->setSeriesData(1, d2.t, d2.y[0]);
    } else if (plot == anklePlot_) {
        plot->setSeriesData(0, c.t, c.y[Measurement::Ankle]);
        plot->setSeriesData(1, c2.t, c2.y[Measurement::Ankle]);
    } else if (plot == countPlot_) {
        plot->setSeriesData(0, e.t, e.y[Measurement::LeftCount]);
        plot->setSeriesData(1, e.t, e.y[Measurement::RightCount]);
    } else if (plot == speedPlot_) {
        plot->setSeriesData(0, e.t, e.y[Measurement::LeftDelta]);
        plot->setSeriesData(1, e.t, e.y[Measurement::RightDelta]);
    }
    plot->setXRange(from, std::max(from + Measurement::kPlotSeconds, latest));
}

void MainWindow::refreshComparison(double now)
{
    const auto &packet = data_.lastPacket();
    const int count = cameraPanel_->secondSource() ? 2 : 1;
    QString text[6][2];
    kg_agreement_t window[2];
    QString ankle[2];
    double share = 0.0;
    double worst = kNaN; // of the mean absolute errors: it decides the colour

    for (int slot = 0; slot < count; slot++) {
        const auto &camera = data_.lastCamera(slot);
        const bool seen = sees(slot, now);
        const kg_side_t side = camera ? cameraSide(camera->side) : KG_SIDE_NONE;
        double encoder = kNaN;

        if (connected_ && seen) {
            const double valid = data_.windowStats(slot, &window[slot]);
            share = slot == 0 ? valid : std::min(share, valid);
        } else {
            kg_agreement(nullptr, nullptr, 0, &window[slot]); // nothing is compared at the moment
        }
        if (showsAngles(now) && side != KG_SIDE_NONE) {
            encoder = side == KG_LEFT ? packet->left_angle : packet->right_angle;
        }
        text[0][slot] = legName(side);
        text[1][slot] = degreeText(encoder);
        text[2][slot] = degreeText(!seen || !camera->valid ? kNaN
                                   : settings_.compareSmoothed ? camera->knee_filtered
                                                               : camera->knee);
        text[3][slot] = degreeText(
            seen && camera->valid && std::isfinite(encoder) ? data_.lastDifference(slot) : kNaN, true);
        text[4][slot] = degreeText(window[slot].mae);
        text[5][slot] = degreeText(window[slot].rmse);
        ankle[slot] = degreeText(seen ? camera->ankle_filtered : kNaN, true);
        worst = std::isfinite(worst) ? std::fmax(worst, window[slot].mae) : window[slot].mae;
    }
    for (int row = 0; row < 6; row++) {
        compare_[row]->setText(pairText(text[row][0], text[row][1]));
    }
    theme::setTextColor(compare_[4], !std::isfinite(worst)       ? QColor()
                                     : worst < kMaeGood         ? theme::good
                                     : worst <= kMaeAcceptable ? theme::warning
                                                                : theme::bad);
    analysisPanel_->showWindow(
        pairText(degreeText(window[0].bias, true),
                 count == 2 ? degreeText(window[1].bias, true) : QString()),
        window[0].n + (count == 2 ? window[1].n : 0), share, data_.pairCount(),
        pairText(ankle[0], ankle[1]));
}

void MainWindow::refreshStatus(double now)
{
    const kg_link_snapshot_t link = data_.link(now);
    const auto &packet = data_.lastPacket();
    const double silence = std::isfinite(link.age_s) ? link.age_s : now - connectedSince_;
    const bool silent = connected_ && streaming_ && silence > 2.0;

    devicePanel_->show(link, link_, streaming_,
                       packet ? std::optional<quint32>(packet->seq) : std::nullopt,
                       sentSettings_ ? sentSettings_->rateHz : settings_.device.rateHz);

    linkState_->setText(link_ == nullptr ? tr("Not connected")
                        : !connected_   ? tr("Connecting...")
                        : silent        ? tr("No data from the board")
                        : !streaming_   ? tr("Paused")
                                        : tr("%1 Hz").arg(link.rate_hz, 0, 'f', 0));
    theme::setTextColor(linkState_, silent ? theme::bad : streaming_ ? theme::good : QColor());

    bool starting = false;
    bool frozen = false;
    QStringList rates;
    for (int slot = 0; slot < CameraSet::kMax; slot++) {
        if (!cameras_->isRunning(slot)) {
            continue;
        }
        const auto &camera = data_.lastCamera(slot);
        starting = starting || !std::isfinite(lastFrameTime_[slot]);
        frozen = frozen || now - lastFrameTime_[slot] > 2.0;
        rates << QString::number(camera ? camera->fps : 0.0, 'f', 0);
    }
    cameraState_->setText(!cameraOn() ? tr("Camera off")
                          : frozen    ? tr("Camera: no pictures")
                          : starting  ? tr("Camera starting...")
                                      : tr("Camera %1 FPS").arg(rates.join(QStringLiteral(" | "))));
    theme::setTextColor(cameraState_, frozen ? theme::bad : QColor());

    if (recorder_.isRecording()) {
        recordState_->setText(tr("Recording, %1 rows")
                                  .arg(QLocale::c().toString(quint64(recorder_.rowCount()))));
        theme::setTextColor(recordState_, theme::bad);
        recordState_->setToolTip(QDir::toNativeSeparators(recorder_.path()));
    } else {
        recordState_->setText(tr("Not recording"));
        theme::setTextColor(recordState_, {});
        recordState_->setToolTip({});
    }
}

ChartSpec MainWindow::blandAltman(std::size_t maxPoints) const
{
    const std::size_t step = data_.pairCount() / maxPoints + 1;
    const QColor colors[] = {chart_colors::camera, chart_colors::camera2};
    ChartSpec spec;

    for (int slot = 0; slot < Measurement::kCameras; slot++) {
        const auto &encoder = data_.pairedEncoder(slot);
        const auto &camera = data_.pairedCamera(slot);
        ChartSeries series{slot == 0 ? tr("Pairs") : camera.empty() ? QString() : tr("Camera 2"),
                           colors[slot], false, 2, true, {}, {}};

        for (std::size_t i = 0; i < encoder.size(); i += step) {
            series.x.push_back((encoder[i] + camera[i]) / 2.0);
            series.y.push_back(camera[i] - encoder[i]);
        }
        spec.series.push_back(std::move(series));
    }
    spec.xLabel = tr("Mean of camera and encoder (degrees)");
    spec.yLabel = tr("Camera minus encoder (degrees)");
    if (session_.n > 1) {
        spec.lines = {
            {session_.bias, tr("Bias %1").arg(degreeText(session_.bias, true)), theme::text, false},
            {session_.upper_loa, tr("+1.96 SD"), theme::muted, true},
            {session_.lower_loa, tr("-1.96 SD"), theme::muted, true},
        };
    }
    return spec;
}

/** Goes over all pairs, so only a few times per second and only if it is seen. */
void MainWindow::refreshBlandAltman()
{
    const bool plot = plots_->currentWidget() == agreementPlot_;

    if (!plot && !analysisPanel_->isVisible()) {
        return;
    }
    data_.sessionStats(&session_);
    analysisPanel_->showSession(session_);
    if (plot) {
        ChartSpec spec = blandAltman(kBlandAltmanPoints);
        agreementPlot_->setLines(std::move(spec.lines));
        for (int i = 0; i < Measurement::kCameras; i++) {
            agreementPlot_->setSeriesData(i, std::move(spec.series[i].x),
                                          std::move(spec.series[i].y));
        }
    }
}

void MainWindow::saveBlandAltman()
{
    data_.sessionStats(&session_);
    if (session_.n < 2) {
        analysisPanel_->setExportStatus(tr("There are no pairs yet. Start the stream and the "
                                           "camera."));
        return;
    }
    const QString name = QStringLiteral("bland_altman_%1.png")
                             .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Bland-Altman plot"), QDir(settings_.exportFolder).filePath(name),
        tr("PNG picture (*.png)"));
    if (path.isEmpty()) {
        return;
    }
    ChartSpec spec = blandAltman(session_.n);
    spec.title = tr("Bland-Altman, %1 pairs").arg(session_.n);
    for (ChartLine &line : spec.lines) {
        line.color = Qt::black;
    }
    QImage image(1600, 1000, QImage::Format_RGB32);
    QPainter painter(&image);
    paintChart(painter, image.rect(), spec, ChartTheme::print().scaled(2.0));
    painter.end();
    analysisPanel_->setExportStatus(image.save(path)
                                        ? tr("Saved %1").arg(QFileInfo(path).fileName())
                                        : tr("Could not write %1").arg(QDir::toNativeSeparators(path)));
}

void MainWindow::showNotice(const QString &text, const QString &csvPath, Topic topic)
{
    noticePath_ = QFileInfo::exists(csvPath) ? csvPath : QString();
    noticeText_->setText(text);
    noticeText_->setToolTip(text);
    noticeShow_->setVisible(!noticePath_.isEmpty());
    noticeExport_->setVisible(!noticePath_.isEmpty());
    noticeTopic_ = topic;
    notice_->show();
}

void MainWindow::hideNotice(Topic topic)
{
    if (noticeTopic_ == topic) {
        notice_->hide();
    }
}

void MainWindow::message(const QString &text, int milliseconds)
{
    statusBar()->showMessage(text, milliseconds);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (movementWindow_ && !movementWindow_->close()) {
        event->ignore(); // there is a movement that is not saved, and the person wants to keep it
        return;
    }
    if (recorder_.isRecording()) {
        QMessageBox question(QMessageBox::Question, tr("Knee Goniometer"),
                             tr("Stop the recording and close?"), QMessageBox::Cancel, this);
        question.setInformativeText(tr("The recording is saved."));
        auto *stop = question.addButton(tr("Stop and close"), QMessageBox::AcceptRole);
        question.exec();
        if (question.clickedButton() != stop) {
            event->ignore();
            return;
        }
    }
    timer_.stop();
    stopCamera();
    if (connected_) {
        link_->sendCommand("P");
    }
    dropLink();
    settings_.task = task_->text().trimmed();
    settings_.geometry = saveGeometry();
    if (!enlarge_->isChecked()) {
        settings_.chartSplit = split_->saveState();
    }
    settings_.save(iniFile_);
    event->accept();
}
