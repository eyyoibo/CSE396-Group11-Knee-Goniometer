/**
 * @file main_window_layout.cpp
 * @brief Builds the widgets of the main window (docs/module2_ui_map.md).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QButtonGroup>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include "app/export_dialog.hpp"
#include "app/knee_reading.hpp"
#include "app/main_window.hpp"
#include "app/panels.hpp"
#include "app/picture_view.hpp"
#include "app/port_box.hpp"
#include "app/session_list.hpp"
#include "app/settings_dialog.hpp"
#include "app/theme.hpp"
#include "figure/figure2d_widget.hpp"
#include "plot/plot_widget.hpp"
#include "view3d/figure3d_widget.hpp"

namespace {

constexpr int kReadingsWidth = 226;
constexpr int kDrawerWidth = 270;

QPushButton *button(const QString &text, const QString &tip)
{
    auto *b = new QPushButton(text);
    b->setToolTip(tip);
    // Space must not press a button that was clicked a while ago.
    b->setFocusPolicy(Qt::TabFocus);
    return b;
}

ChartSpec liveChart(const QString &y, std::vector<ChartSeries> series)
{
    ChartSpec spec;
    spec.xLabel = MainWindow::tr("Time (s)");
    spec.yLabel = y;
    spec.series = std::move(series);
    spec.xRange = std::make_pair(0.0, Measurement::kPlotSeconds);
    return spec;
}

} // namespace

QWidget *MainWindow::buildHeader()
{
    auto *header = new QWidget;
    auto *row = new QHBoxLayout(header);

    header->setObjectName("header");
    header->setAttribute(Qt::WA_StyledBackground);
    row->setContentsMargins(10, 6, 10, 6);
    person_ = new QComboBox;
    person_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    person_->setMinimumContentsLength(13);
    person_->setToolTip(tr("Whose knees are measured. Recordings are stored with this person."));
    task_ = new QLineEdit(settings_.task);
    task_->setMaximumWidth(130);
    task_->setMaxLength(40);
    task_->setToolTip(tr("Name of the exercise, for example SQUAT. It is part of the file name."));
    auto *personLabel = new QLabel(tr("Person"));
    auto *taskLabel = new QLabel(tr("Task"));
    personLabel->setBuddy(person_);
    taskLabel->setBuddy(task_);
    row->addWidget(personLabel);
    row->addWidget(person_);
    row->addSpacing(6);
    row->addWidget(taskLabel);
    row->addWidget(task_);
    row->addStretch(1);

    auto *people = button(tr("People"), tr("Enter, edit and delete persons; history and progress"));
    auto *recordings = button(tr("Recordings"), tr("Open, export and delete recordings"));
    auto *movements = button(tr("Movements"), tr("Record a movement, or copy one and get points"));
    auto *guide = button(tr("Camera guide"), tr("Where to put the camera and what it must see"));
    row->addWidget(people);
    row->addWidget(recordings);
    row->addWidget(movements);
    row->addWidget(guide);
    row->addSpacing(10);

    const QString names[3] = {tr("Camera"), tr("Device"), tr("Analysis")};
    const QString tips[3] = {tr("Panel: which camera, which leg, smoothing"),
                             tr("Panel: health of the link to the board"),
                             tr("Panel: comparison of camera and encoder")};
    for (int i = 0; i < 3; i++) {
        drawerButton_[i] = new QToolButton;
        drawerButton_[i]->setText(names[i]);
        drawerButton_[i]->setToolTip(tips[i]);
        drawerButton_[i]->setCheckable(true);
        drawerButton_[i]->setFocusPolicy(Qt::TabFocus);
        connect(drawerButton_[i], &QToolButton::clicked, this,
                [this, i](bool open) { openDrawer(i, open); });
        row->addWidget(drawerButton_[i]);
    }
    auto *settings = button(tr("Settings"), tr("Device, camera and view: set once"));
    row->addWidget(settings);

    connect(person_, &QComboBox::currentIndexChanged, this, &MainWindow::applyPerson);
    connect(people, &QPushButton::clicked, this, &MainWindow::openPeople);
    connect(recordings, &QPushButton::clicked, this, &MainWindow::openRecordings);
    connect(movements, &QPushButton::clicked, this, &MainWindow::openMovements);
    connect(guide, &QPushButton::clicked, this, &MainWindow::openGuide);
    connect(settings, &QPushButton::clicked, this,
            [this] { openSettings(SettingsDialog::DevicePage); });
    return header;
}

QWidget *MainWindow::buildReadings()
{
    auto *column = new QWidget;
    auto *layout = new QVBoxLayout(column);
    auto *values = new ValueList;

    column->setFixedWidth(kReadingsWidth);
    layout->setContentsMargins(10, 8, 6, 8);
    auto *knees = new QHBoxLayout;
    knees->setSpacing(4);
    reading_[KG_LEFT] = new KneeReading(tr("Left knee"), chart_colors::left);
    reading_[KG_RIGHT] = new KneeReading(tr("Right knee"), chart_colors::right);
    knees->addWidget(reading_[KG_LEFT]);
    knees->addWidget(reading_[KG_RIGHT]);
    layout->addLayout(knees);
    auto *zero = new ValueList;
    zeroState_ = zero->add(tr("Zero"), tr("When both straight knees were taken as 0 degrees.\n"
                                          "Not set: the angles count from where the board was "
                                          "switched on."));
    layout->addWidget(zero);
    layout->addStretch(1);

    auto *heading = new QLabel(tr("Camera and encoder"));
    heading->setProperty("role", "heading");
    compare_[0] = values->add(tr("Leg"), tr("The leg the camera measures"));
    compare_[1] = values->add(tr("Encoder"), tr("Encoder angle of this leg"));
    compare_[2] = values->add(tr("Camera"), tr("Camera angle of this leg"));
    compare_[3] = values->add(tr("Difference"), tr("Camera minus encoder at the same moment"));
    compare_[4] = values->add(tr("MAE, 5 s"), tr("Mean absolute error of the last 5 seconds.\n"
                                                 "Green below 3 degrees, yellow up to 6."));
    compare_[5] = values->add(tr("RMSE, 5 s"), tr("Root mean square error of the last 5 seconds"));
    layout->addWidget(heading);
    layout->addWidget(values);
    layout->addStretch(2);
    return column;
}

QWidget *MainWindow::buildFigure()
{
    auto *box = new QWidget;
    auto *layout = new QVBoxLayout(box);
    auto *row = new QHBoxLayout;
    /* Two buttons that belong together: one of them is always pressed. */
    const auto addSwitch = [&](QPushButton *left, QPushButton *right) {
        auto *group = new QButtonGroup(box);
        left->setProperty("segment", "left");
        right->setProperty("segment", "right");
        for (QPushButton *b : {left, right}) {
            b->setProperty("role", "segment");
            b->setCheckable(true);
            group->addButton(b);
            row->addWidget(b);
        }
    };

    layout->setContentsMargins(6, 8, 4, 4);
    row->setSpacing(0);
    figure2DButton_ = button(tr("2D"), tr("Line figure with the angles drawn in"));
    figure3DButton_ = button(tr("3D"), tr("Body model"));
    sideButton_ = button(tr("Side"), tr("Look at the figure from the side (V)"));
    frontButton_ = button(tr("Front"),
                          tr("Look at the figure from the front (V).\n"
                             "A knee bends towards you there: read the angle from the number.\n"
                             "If the camera stands at the side, the widths are only estimated."));
    addSwitch(figure2DButton_, figure3DButton_);
    posture_ = new QComboBox;
    posture_->addItems({tr("Standing"), tr("Sitting")});
    posture_->setCurrentIndex(settings_.sitting ? 1 : 0);
    posture_->setToolTip(tr("How the figure stands while the camera sees nobody"));
    row->addSpacing(8);
    row->addWidget(posture_);
    row->addStretch(1);
    addSwitch(sideButton_, frontButton_);

    figure2D_ = new Figure2DWidget;
    figures_ = new QStackedWidget;
    figures_->addWidget(figure2D_);
    if (Figure3DWidget::supported(&figure3DProblem_)) {
        figure3D_ = new Figure3DWidget(environment_.characterFile);
        figures_->addWidget(figure3D_);
        connect(figure3D_, &Figure3DWidget::becameUnavailable, this, [this] { show3D(true); });
    }
    layout->addLayout(row);
    layout->addWidget(figures_, 1);

    connect(figure2DButton_, &QPushButton::clicked, this, [this] { show3D(false); });
    connect(figure3DButton_, &QPushButton::clicked, this, [this] { show3D(true); });
    connect(sideButton_, &QPushButton::clicked, this, [this] { showFront(false); });
    connect(frontButton_, &QPushButton::clicked, this, [this] { showFront(true); });
    connect(posture_, &QComboBox::currentIndexChanged, this, [this](int index) {
        settings_.sitting = index == 1;
        applyViewSettings();
    });
    connect(figure2D_, &Figure2DWidget::kneeDragged, this, [this](double degrees) {
        if (connected_) {
            link_->setManualKnee(degrees);
        }
    });
    connect(figure2D_, &Figure2DWidget::automaticRequested, this, [this] {
        if (connected_) {
            link_->setManualKnee(std::nullopt);
        }
    });
    return box;
}

QWidget *MainWindow::buildPicture()
{
    pictureBox_ = new QWidget;
    auto *layout = new QHBoxLayout(pictureBox_);

    layout->setContentsMargins(4, 8, 8, 4);
    for (PictureView *&picture : picture_) {
        picture = new PictureView;
        layout->addWidget(picture);
    }
    picture_[1]->hide();
    return pictureBox_;
}

QWidget *MainWindow::buildPlots()
{
    const ChartSeries left{tr("Left"), chart_colors::left, false, 2, false, {}, {}};
    const ChartSeries right{tr("Right"), chart_colors::right, false, 2, false, {}, {}};
    const ChartSeries camera{tr("Camera"), chart_colors::camera, true, 2, false, {}, {}};
    const ChartSeries camera2{{}, chart_colors::camera2, true, 2, false, {}, {}};
    ChartSeries difference = camera;
    ChartSeries difference2 = camera2;
    ChartSeries pairs = camera;
    ChartSeries pairs2 = camera2;

    difference.dashed = false;
    difference2.dashed = false;
    pairs.name = tr("Pairs");
    pairs.dashed = false;
    pairs.points = true;
    pairs2.dashed = false;
    pairs2.points = true;
    plots_ = new QTabWidget;
    plots_->setDocumentMode(true);
    plots_->setUsesScrollButtons(true);
    const auto add = [this](const QString &name, const QString &tip, ChartSpec spec) {
        auto *plot = new PlotWidget;
        plot->setSpec(std::move(spec));
        plots_->setTabToolTip(plots_->addTab(plot, name), tip);
        return plot;
    };

    anglePlot_ = add(tr("Angles"), tr("Knee flexion of both legs and of the camera"),
                     liveChart(tr("Knee angle (degrees)"), {left, right, camera, camera2}));
    ChartSpec differenceSpec = liveChart(tr("Camera minus encoder (degrees)"),
                                         {difference, difference2});
    differenceSpec.lines = {{0.0, QString(), theme::muted, false}};
    differencePlot_ = add(tr("Difference"), tr("Camera minus encoder over time"), differenceSpec);
    anklePlot_ = add(tr("Ankle"), tr("From the camera: + toes up, - toes down"),
                     liveChart(tr("Ankle (degrees)"), {difference, difference2}));
    countPlot_ = add(tr("Counts"), tr("Raw counts of the encoders"),
                     liveChart(tr("Counts"), {left, right}));
    speedPlot_ = add(tr("Speed"), tr("Counts from one packet to the next"),
                     liveChart(tr("Counts per packet"), {left, right}));
    ChartSpec agreement;
    agreement.xLabel = tr("Mean of camera and encoder (degrees)");
    agreement.yLabel = tr("Camera minus encoder (degrees)");
    agreement.series = {pairs, pairs2};
    agreementPlot_ = add(tr("Bland-Altman"), tr("Agreement of camera and encoder"), agreement);

    for (PlotWidget *plot : {anglePlot_, countPlot_, speedPlot_}) {
        plot->setEmptyText(tr("Connect the board or the simulator to see values here."));
    }
    anklePlot_->setEmptyText(tr("Start the camera to see values here."));
    for (PlotWidget *plot : {differencePlot_, agreementPlot_}) {
        plot->setEmptyText(tr("Connect the board and start the camera: this chart compares them."));
    }

    enlarge_ = new QToolButton;
    enlarge_->setText(tr("Large (G)"));
    enlarge_->setToolTip(tr("The charts fill the window; again shows the figure and the picture"));
    enlarge_->setCheckable(true);
    enlarge_->setFocusPolicy(Qt::TabFocus);
    plots_->setCornerWidget(enlarge_);
    connect(enlarge_, &QToolButton::toggled, this, [this](bool on) { upper_->setHidden(on); });
    return plots_;
}

QWidget *MainWindow::buildDrawer()
{
    auto *scroll = new QScrollArea;

    drawer_ = scroll;
    drawer_->setObjectName("drawer");
    drawer_->setFixedWidth(kDrawerWidth);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pages_ = new QStackedWidget;
    cameraPanel_ = new CameraPanel(settings_);
    devicePanel_ = new DevicePanel;
    analysisPanel_ = new AnalysisPanel;
    pages_->addWidget(cameraPanel_);
    pages_->addWidget(devicePanel_);
    pages_->addWidget(analysisPanel_);
    scroll->setWidget(pages_);
    drawer_->hide();
    showSecondCamera();

    connect(cameraPanel_, &CameraPanel::scanRequested, this, &MainWindow::scanCameras);
    connect(cameraPanel_, &CameraPanel::secondSourceChanged, this, &MainWindow::showSecondCamera);
    connect(cameraPanel_, &CameraPanel::guideRequested, this, &MainWindow::openGuide);
    connect(cameraPanel_, &CameraPanel::moreSettings, this,
            [this] { openSettings(SettingsDialog::CameraPage); });
    connect(cameraPanel_, &CameraPanel::legChanged, this, [this] {
        settings_.leg = cameraPanel_->leg();
        cameras_->setSide(settings_.leg);
        data_.resetComparison();
        session_ = {};
        if (recorder_.isRecording()) {
            recorder_.setCamera(cameraSettings());
        }
    });
    connect(cameraPanel_, &CameraPanel::smoothingChanged, this, [this] {
        settings_.smoothing = cameraPanel_->smoothing();
        cameras_->setSmoothing(smoothingFilters(settings_.smoothing));
        if (recorder_.isRecording()) {
            recorder_.setCamera(cameraSettings());
        }
    });
    connect(devicePanel_, &DevicePanel::resetRequested, this, [this] {
        data_.resetLinkStats();
        if (link_ != nullptr) {
            link_->resetCounters();
        }
    });
    connect(devicePanel_, &DevicePanel::moreSettings, this,
            [this] { openSettings(SettingsDialog::DevicePage); });
    connect(analysisPanel_, &AnalysisPanel::resetRequested, this, [this] {
        data_.resetComparison();
        session_ = {};
    });
    connect(analysisPanel_, &AnalysisPanel::exportRequested, this, &MainWindow::saveBlandAltman);
    connect(analysisPanel_, &AnalysisPanel::moreSettings, this,
            [this] { openSettings(SettingsDialog::CameraPage); });
    return drawer_;
}

QWidget *MainWindow::buildNotice()
{
    notice_ = new QFrame;
    auto *row = new QHBoxLayout(notice_);

    notice_->setObjectName("notice");
    row->setContentsMargins(10, 5, 10, 5);
    noticeText_ = new QLabel;
    noticeText_->setWordWrap(true);
    noticeText_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    noticeShow_ = button(tr("Show"), tr("Curves and results of this recording"));
    noticeExport_ = button(tr("Export..."), tr("Write this recording as CSV, text or Excel file"));
    auto *close = button(tr("Dismiss"), tr("Hide this message"));
    row->addWidget(noticeText_, 1);
    row->addWidget(noticeShow_);
    row->addWidget(noticeExport_);
    row->addWidget(close);
    notice_->hide();
    connect(noticeShow_, &QPushButton::clicked, this, [this] { showSession(noticePath_, this); });
    connect(noticeExport_, &QPushButton::clicked, this,
            [this] { exportWithDialog(noticePath_, people_, &settings_.exportFolder, this); });
    connect(close, &QPushButton::clicked, notice_, &QWidget::hide);
    return notice_;
}

QWidget *MainWindow::buildCommandBar()
{
    auto *bar = new QWidget;
    auto *row = new QHBoxLayout(bar);

    bar->setObjectName("commandBar");
    bar->setAttribute(Qt::WA_StyledBackground);
    row->setContentsMargins(10, 7, 10, 7);
    port_ = new PortBox;
    port_->setMinimumWidth(210);
    port_->setMaximumWidth(300);
    port_->setToolTip(tr("Where the board is connected. The list is read again when opened."));
    port_->setAccessibleName(tr("Port"));
    connect_ = button(tr("Connect"), tr("Open or close the link to the board"));
    connect_->setMinimumWidth(100);
    start_ = button(tr("Start (S)"), tr("The board sends angles"));
    pause_ = button(tr("Pause (P)"), tr("The board stops sending; not possible while recording"));
    zero_ = button(tr("Zero (Z)"), tr("Stand still with both knees straight; after one second "
                                      "this position is 0 degrees"));
    cameraButton_ = button(tr("Start camera (C)"), tr("Switch the camera on or off; Esc stops it"));
    record_ = button(tr("Record (R)"), tr("Write all measured values to a file"));
    record_->setCheckable(true);
    record_->setProperty("role", "record");
    record_->setMinimumWidth(150);
    row->addWidget(port_);
    row->addWidget(connect_);
    row->addSpacing(12);
    row->addWidget(start_);
    row->addWidget(pause_);
    row->addWidget(zero_);
    row->addSpacing(12);
    row->addWidget(cameraButton_);
    row->addStretch(1);
    row->addWidget(record_);

    connect(port_, &PortBox::aboutToOpen, this, &MainWindow::fillPorts);
    connect(connect_, &QPushButton::clicked, this, &MainWindow::connectDevice);
    connect(start_, &QPushButton::clicked, this, [this] { sendCommand("S"); });
    connect(pause_, &QPushButton::clicked, this, [this] { sendCommand("P"); });
    connect(zero_, &QPushButton::clicked, this, &MainWindow::toggleZeroing);
    connect(cameraButton_, &QPushButton::clicked, this, &MainWindow::toggleCamera);
    connect(record_, &QPushButton::clicked, this, &MainWindow::setRecording);
    return bar;
}

void MainWindow::buildStatusBar()
{
    for (QLabel **label : {&linkState_, &cameraState_, &recordState_, &personState_}) {
        *label = new QLabel;
        (*label)->setContentsMargins(8, 0, 8, 0);
        statusBar()->addPermanentWidget(*label);
    }
    linkState_->setToolTip(tr("Link to the board"));
    cameraState_->setToolTip(tr("Camera"));
    personState_->setToolTip(tr("The person who is measured"));
}

/** The buttons decide whether a key does something at the moment. */
void MainWindow::addShortcuts()
{
    const std::pair<Qt::Key, QAbstractButton *> keys[] = {
        {Qt::Key_S, start_},        {Qt::Key_P, pause_},  {Qt::Key_Z, zero_},
        {Qt::Key_C, cameraButton_}, {Qt::Key_R, record_}, {Qt::Key_G, enlarge_},
    };
    for (const auto &[key, target] : keys) {
        auto *shortcut = new QShortcut(key, this);
        shortcut->setAutoRepeat(false);
        connect(shortcut, &QShortcut::activated, target, [target = target] { target->click(); });
    }
    auto *turn = new QShortcut(Qt::Key_V, this);
    turn->setAutoRepeat(false);
    connect(turn, &QShortcut::activated, this, [this] { showFront(!settings_.fromFront); });
    connect(new QShortcut(Qt::Key_Escape, this), &QShortcut::activated, this, [this] {
        if (cameraOn()) {
            stopCamera();
        }
    });
}
