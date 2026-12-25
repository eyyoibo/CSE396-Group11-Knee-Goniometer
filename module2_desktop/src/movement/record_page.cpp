/**
 * @file record_page.cpp
 * @brief See record_page.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/record_page.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "movement/movement_figure.hpp"
#include "movement/movement_text.hpp"
#include "plot/plot_widget.hpp"

namespace {

constexpr double kCurveSeconds = 15.0;

QPushButton *button(const QString &text, const QString &tip, const char *name)
{
    auto *result = new QPushButton(text);
    result->setToolTip(tip);
    result->setObjectName(name);
    result->setAutoDefault(false);
    return result;
}

} // namespace

RecordPage::RecordPage(MovementStore *store, const QString &characterFile, QWidget *parent)
    : QWidget(parent), store_(store), work_(std::make_unique<kg_movement_work_t>()),
      name_(new QLineEdit), description_(new QPlainTextEdit), kind_(new QComboBox),
      legs_(new QComboBox), repetitions_(new QSpinBox), hold_(new QSpinBox), status_(new QLabel),
      details_(new QLabel),
      cameraButton_(button(tr("Start camera"),
                           tr("With the camera the program can check later that somebody does "
                              "the same movement"),
                           "recordCamera")),
      start_(button(tr("Start"), tr("Counts down, then records"), "startRecording")),
      stop_(button(tr("Stop"), tr("Ends the recording"), "stopRecording")),
      again_(button(tr("Record again"), tr("Forget this recording and make a new one"),
                    "recordAgain")),
      save_(button(tr("Save"), tr("Keep this movement"), "saveMovement")),
      figure_(new MovementFigure(tr("You"), characterFile, true)), curve_(new PlotWidget)
{
    name_->setObjectName("recordName");
    name_->setToolTip(tr("For example: Squat with the arms in front"));
    name_->setMaxLength(KG_MOVEMENT_NAME_CAPACITY - 1);
    description_->setObjectName("recordDescription");
    description_->setToolTip(tr("What somebody else has to know to do it the same way"));
    description_->setTabChangesFocus(true);
    description_->setMaximumHeight(90);
    kind_->setObjectName("recordKind");
    for (const kg_movement_kind_t kind : {KG_MOVEMENT_AUTO, KG_MOVEMENT_CYCLIC, KG_MOVEMENT_HOLD,
                                          KG_MOVEMENT_SINGLE}) {
        kind_->addItem(movement_text::kindName(kind), int(kind));
    }
    kind_->setToolTip(tr("Down and up again: a squat. Hold a pose: sitting against a wall. "
                         "Once from start to end: standing up from a chair."));
    legs_->setObjectName("recordLegs");
    legs_->addItem(tr("The legs that move"), int(KG_LEGS_AUTO));
    legs_->addItem(tr("Both legs"), int(KG_LEGS_BOTH));
    legs_->addItem(tr("Left leg"), int(KG_LEGS_LEFT));
    legs_->addItem(tr("Right leg"), int(KG_LEGS_RIGHT));
    legs_->setToolTip(tr("Which knees count for the points"));
    repetitions_->setObjectName("recordRepetitions");
    repetitions_->setRange(0, KG_MOVEMENT_MAX_REPETITIONS);
    repetitions_->setSpecialValueText(tr("as recorded"));
    repetitions_->setToolTip(tr("How often the movement has to be done in a try"));
    hold_->setObjectName("recordHold");
    hold_->setRange(0, int(KG_MOVEMENT_MAX_HOLD_S));
    hold_->setSpecialValueText(tr("as recorded"));
    hold_->setSuffix(tr(" s"));
    hold_->setToolTip(tr("Only for a pose: how long it has to be held"));
    status_->setObjectName("recordStatus");
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    QFont big = status_->font();
    big.setPointSizeF(big.pointSizeF() * 1.35);
    big.setBold(true);
    status_->setFont(big);
    details_->setObjectName("recordDetails");
    details_->setWordWrap(true);
    details_->setTextFormat(Qt::PlainText);
    details_->setProperty("role", "muted");
    start_->setProperty("role", "primary");
    save_->setProperty("role", "primary");

    ChartSpec spec;
    spec.xLabel = tr("Time (s)");
    spec.yLabel = tr("Knee angle (\u00B0)");
    ChartSeries left;
    left.name = tr("Left");
    left.color = chart_colors::left;
    ChartSeries right;
    right.name = tr("Right");
    right.color = chart_colors::right;
    spec.series = {left, right};
    spec.xRange = {0.0, kCurveSeconds};
    curve_->setSpec(spec);
    curve_->setToolTip(tr("The knee angles that are recorded"));

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(tr("Name"), name_);
    form->addRow(tr("How to do it"), description_);
    form->addRow(tr("Kind"), kind_);
    form->addRow(tr("Legs"), legs_);
    form->addRow(tr("Repetitions"), repetitions_);
    form->addRow(tr("Hold for"), hold_);
    auto *buttons = new QHBoxLayout;
    for (QPushButton *each : {start_, stop_, save_, again_, cameraButton_}) {
        buttons->addWidget(each);
    }
    buttons->addStretch(1);
    auto *left_side = new QVBoxLayout;
    left_side->addLayout(form);
    left_side->addSpacing(6);
    left_side->addWidget(status_);
    left_side->addWidget(details_);
    left_side->addStretch(1);
    left_side->addLayout(buttons);
    auto *right_side = new QVBoxLayout;
    right_side->addWidget(figure_, 3);
    right_side->addWidget(curve_, 2);
    auto *layout = new QHBoxLayout(this);
    layout->setSpacing(16);
    layout->addLayout(left_side, 1);
    layout->addLayout(right_side, 1);

    countdown_.setInterval(1000);
    curveTimer_.setInterval(100);
    connect(&countdown_, &QTimer::timeout, this, &RecordPage::tick);
    connect(&curveTimer_, &QTimer::timeout, this, &RecordPage::refreshCurve);
    connect(start_, &QPushButton::clicked, this, &RecordPage::start);
    connect(stop_, &QPushButton::clicked, this, [this] {
        if (state_ == State::Recording) {
            finish();
        } else {
            setState(State::Form);
        }
    });
    connect(again_, &QPushButton::clicked, this, [this] { setState(State::Form); });
    connect(save_, &QPushButton::clicked, this, &RecordPage::save);
    connect(cameraButton_, &QPushButton::clicked, this, &RecordPage::cameraRequested);
    connect(name_, &QLineEdit::textChanged, this, [this] {
        if (state_ == State::Form) {
            refresh();
        }
    });
    /* another choice: the same recording, seen in another way */
    const auto rebuild = [this] {
        if (state_ == State::Preview) {
            build();
        }
    };
    connect(kind_, &QComboBox::currentIndexChanged, this, rebuild);
    connect(legs_, &QComboBox::currentIndexChanged, this, rebuild);
    connect(repetitions_, &QSpinBox::valueChanged, this, rebuild);
    connect(hold_, &QSpinBox::valueChanged, this, rebuild);
    setState(State::Form);
}

void RecordPage::begin()
{
    name_->clear();
    description_->clear();
    setState(State::Form);
    kind_->setCurrentIndex(0);
    legs_->setCurrentIndex(0);
    repetitions_->setValue(0);
    hold_->setValue(0);
    name_->setFocus();
}

void RecordPage::stop()
{
    setState(State::Form);
}

void RecordPage::setLiveState(bool device, bool camera)
{
    if (device == device_ && camera == camera_) {
        return;
    }
    device_ = device;
    camera_ = camera;
    if (state_ != State::Preview) {
        refresh();
    }
    if (state_ == State::Form && !device_ && !camera_) {
        figure_->showNobody(QString());
    }
}

void RecordPage::addSample(const kg_movement_sample_t &sample)
{
    if (state_ == State::Preview) {
        return;
    }
    if (device_ || camera_) {
        figure_->showPose(sample.pose, sample.knee_deg);
    }
    if (state_ != State::Recording || !std::isfinite(sample.t)
        || (!samples_.empty() && !(sample.t > samples_.back().t))) {
        return;
    }
    samples_.push_back(sample);
    if (sample.t - samples_.front().t >= KG_MOVEMENT_MAX_RECORD_S - 1.0) {
        finish();
    }
}

bool RecordPage::checkName()
{
    kg_movement_t movement{};
    const QString name = name_->text().trimmed();
    const kg_status_t status = kg_movement_set_text(
        &movement, name.toUtf8().constData(), description_->toPlainText().toUtf8().constData());
    QString problem;

    if (name.isEmpty()) {
        problem = tr("Give the movement a name.");
    } else if (!store_->isNameFree(name)) {
        problem = tr("There is already a movement with this name.");
    } else if (status == KG_ERR_SIZE) {
        problem = tr("The name or the description is too long.");
    } else if (status != KG_OK) {
        problem = tr("The text has characters that cannot be saved.");
    }
    if (!problem.isEmpty()) {
        status_->setText(problem);
        name_->setFocus();
    }
    return problem.isEmpty();
}

void RecordPage::start()
{
    if ((device_ || camera_) && checkName()) {
        setState(State::Countdown);
    }
}

void RecordPage::tick()
{
    if (--left_ > 0) {
        refresh();
        return;
    }
    setState(State::Recording);
}

void RecordPage::finish()
{
    setState(State::Preview);
    build();
}

void RecordPage::build()
{
    const QByteArray name = name_->text().toUtf8();
    const QByteArray description = description_->toPlainText().toUtf8();
    const QByteArray id = MovementStore::newId().toLatin1();
    kg_movement_options_t options{};
    kg_build_report_t report{};
    kg_movement_t movement;

    options.id = id.constData();
    /* the texts are checked again when they are saved */
    options.name = name.trimmed().isEmpty() ? "-" : name.constData();
    options.description = description.constData();
    options.created_s = QDateTime::currentSecsSinceEpoch();
    options.kind = kg_movement_kind_t(kind_->currentData().toInt());
    options.legs = kg_movement_legs_t(legs_->currentData().toInt());
    options.target_repetitions = repetitions_->value();
    options.target_hold_s = hold_->value();
    const kg_build_result_t result = kg_movement_build(work_.get(), samples_.data(),
                                                       samples_.size(), &options, &movement,
                                                       &report);
    if (result != KG_BUILD_OK) {
        movement_.reset();
        status_->setText(tr("This recording cannot be used"));
        details_->setText(movement_text::problem(result, report));
        figure_->setTitle(tr("No movement"));
        figure_->showNobody(QString());
        save_->setEnabled(false);
        return;
    }
    movement_ = movement;
    status_->setText(tr("This is what was recorded"));
    QString text = movement_text::facts(movement);
    if (report.left_out > 0) {
        text += '\n' + tr("%1 of %2 repetitions were left out, they were not like the others")
                           .arg(report.left_out)
                           .arg(report.found);
    }
    if (report.zero_doubtful) {
        text += '\n' + tr("The straight knee did not read 0\u00B0. Set the zero of the device "
                          "while you stand straight, and record again.");
    }
    details_->setText(text);
    figure_->setTitle(tr("The recorded movement"));
    figure_->play(movement);
    save_->setEnabled(true);
}

void RecordPage::save()
{
    if (!movement_ || !checkName()) {
        return;
    }
    kg_movement_t movement = *movement_;
    kg_movement_set_text(&movement, name_->text().toUtf8().constData(),
                         description_->toPlainText().toUtf8().constData());
    if (!store_->create(movement)) {
        status_->setText(store_->lastError());
        return;
    }
    setState(State::Form);
    emit saved(QString::fromLatin1(movement.id));
}

void RecordPage::setState(State state)
{
    state_ = state;
    countdown_.stop();
    curveTimer_.stop();
    if (state != State::Preview) {
        movement_.reset();
    }
    if (state == State::Form || state == State::Countdown) {
        samples_.clear();
        curve_->clearData();
        curve_->setXRange(0.0, kCurveSeconds);
        figure_->setTitle(tr("You"));
        figure_->showNobody(QString());
    } else if (state == State::Preview) {
        refreshCurve();
    }
    if (state == State::Countdown) {
        left_ = countdownSeconds_;
        countdown_.start();
        if (left_ <= 0) {
            setState(State::Recording);
            return;
        }
    } else if (state == State::Recording) {
        curveTimer_.start();
    }
    refresh();
}

void RecordPage::refresh()
{
    const bool live = device_ || camera_;
    const bool busy = state_ == State::Countdown || state_ == State::Recording;

    for (QWidget *field : {static_cast<QWidget *>(name_), static_cast<QWidget *>(description_),
                           static_cast<QWidget *>(kind_), static_cast<QWidget *>(legs_),
                           static_cast<QWidget *>(repetitions_), static_cast<QWidget *>(hold_)}) {
        field->setEnabled(!busy);
    }
    start_->setVisible(state_ == State::Form);
    start_->setEnabled(live);
    stop_->setVisible(busy);
    stop_->setText(state_ == State::Recording ? tr("Stop") : tr("Cancel"));
    again_->setVisible(state_ == State::Preview);
    save_->setVisible(state_ == State::Preview);
    cameraButton_->setVisible(state_ == State::Form && !camera_);
    switch (state_) {
    case State::Form:
        if (!live) {
            status_->setText(tr("Connect the device or start the camera first."));
            details_->setText(tr("A movement is made only from what was really measured."));
        } else {
            status_->setText(tr("Ready to record"));
            details_->setText(
                tr("Stand still in the start pose, do the movement about five times, and stand "
                   "still again before you press Stop.")
                + (camera_ ? QString()
                           : '\n' + tr("The camera is off: the program could not check later "
                                       "that somebody does the same movement.")));
        }
        break;
    case State::Countdown:
        status_->setText(tr("Go to the start pose: %1").arg(left_));
        details_->setText(tr("The recording starts after the countdown."));
        break;
    case State::Recording:
        status_->setText(tr("Recording"));
        details_->setText(live ? tr("Do the movement at a calm, even tempo. Then stand still and "
                                    "press Stop.")
                               : tr("Nothing is measured now. Check the device and the camera."));
        break;
    case State::Preview:
        break;
    }
}

void RecordPage::refreshCurve()
{
    if (samples_.empty()) {
        return;
    }
    const double start = samples_.front().t;
    const double end = samples_.back().t - start;
    /* while recording the last seconds, afterwards everything */
    const double from = state_ == State::Recording ? std::max(0.0, end - kCurveSeconds) : 0.0;
    std::vector<double> x;
    std::vector<double> y[2];

    for (const kg_movement_sample_t &sample : samples_) {
        if (sample.t - start >= from) {
            x.push_back(sample.t - start);
            y[0].push_back(sample.knee_deg[0]);
            y[1].push_back(sample.knee_deg[1]);
        }
    }
    curve_->setSeriesData(0, x, std::move(y[0]));
    curve_->setSeriesData(1, std::move(x), std::move(y[1]));
    curve_->setXRange(from, state_ == State::Recording ? from + kCurveSeconds : std::max(1.0, end));
}
