/**
 * @file try_page.cpp
 * @brief See try_page.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/try_page.hpp"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

#include "movement/movement_figure.hpp"
#include "movement/movement_text.hpp"
#include "plot/plot_widget.hpp"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kRecentSeconds = 6.0;
constexpr int kNoDataMs = 1000;
constexpr int kWatchMs = 100;
constexpr int kTextWidth = 250; ///< Narrower columns break every second word

enum Series { Wanted, Lowest, Highest, Left, Right };

QPushButton *button(const QString &text, const QString &tip, const char *name)
{
    auto *result = new QPushButton(text);
    result->setToolTip(tip);
    result->setObjectName(name);
    result->setAutoDefault(false);
    return result;
}

QLabel *label(const char *name, double size, bool bold)
{
    auto *result = new QLabel;
    QFont font = result->font();

    result->setObjectName(name);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    font.setPointSizeF(font.pointSizeF() * size);
    font.setBold(bold);
    result->setFont(font);
    return result;
}

} // namespace

TryPage::TryPage(const QString &characterFile, QWidget *parent)
    : QWidget(parent), scorer_(std::make_unique<kg_scorer_t>()),
      template_(new MovementFigure(tr("Copy this"), characterFile, true)),
      person_(new MovementFigure(tr("You"), characterFile, false)),
      status_(label("tryStatus", 1.2, true)), score_(label("tryScore", 4.0, true)),
      scoreCaption_(label("tryCaption", 1.0, false)), advice_(label("tryAdvice", 1.2, false)),
      match_(label("tryMatch", 1.0, false)), progress_(new QProgressBar), parts_(new QWidget),
      curve_(new PlotWidget),
      cameraButton_(button(tr("Start camera"),
                           tr("The camera checks that you do the same movement"), "tryCamera")),
      start_(button(tr("Start"), tr("Counts down, then every repetition gets points"),
                    "startTry")),
      stop_(button(tr("Stop"), tr("Ends the try and shows the result"), "stopTry"))
{
    auto *partsLayout = new QGridLayout(parts_);

    parts_->setObjectName("tryParts");
    partsLayout->setContentsMargins(0, 0, 0, 0);
    partsLayout->setVerticalSpacing(2);
    partsLayout->setColumnStretch(0, 1);
    for (int p = 0; p < KG_PART_COUNT; p++) {
        partName_[p] = new QLabel;
        partPoints_[p] = new QLabel;
        partPoints_[p]->setAlignment(Qt::AlignRight);
        partsLayout->addWidget(partName_[p], p, 0);
        partsLayout->addWidget(partPoints_[p], p, 1);
    }
    scoreCaption_->setProperty("role", "muted");
    match_->setProperty("role", "muted");
    score_->setWordWrap(false);
    score_->setAccessibleName(tr("Score out of 10"));
    progress_->setObjectName("tryProgress");
    progress_->setRange(0, 100);
    progress_->setTextVisible(false);
    progress_->setMaximumHeight(8);
    progress_->setToolTip(tr("How far you are in this repetition"));
    progress_->setAccessibleName(tr("Progress of this repetition"));
    start_->setProperty("role", "primary");
    curve_->setObjectName(QStringLiteral("tryCurve"));
    curve_->setToolTip(tr("Your knee angle should stay between the two dashed lines"));

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(start_);
    buttons->addWidget(stop_);
    buttons->addWidget(cameraButton_);
    buttons->addStretch(1);
    auto *text = new QWidget;
    auto *side = new QVBoxLayout(text);
    side->setContentsMargins(0, 0, 6, 0);
    side->setSpacing(10);
    side->addWidget(status_);
    side->addWidget(progress_);
    side->addWidget(score_);
    side->addWidget(scoreCaption_);
    side->addWidget(advice_);
    side->addWidget(parts_);
    side->addWidget(match_);
    side->addStretch(1);
    /* a long description must not push the buttons out of the window */
    auto *scroll = new QScrollArea;
    scroll->setObjectName("tryText");
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMinimumWidth(kTextWidth);
    scroll->setWidget(text);
    auto *column = new QVBoxLayout;
    column->addWidget(scroll, 1);
    column->addLayout(buttons);
    auto *figures = new QHBoxLayout;
    figures->addWidget(template_, 1);
    figures->addWidget(person_, 1);
    auto *left = new QVBoxLayout;
    left->addLayout(figures, 5);
    left->addWidget(curve_, 3);
    auto *layout = new QHBoxLayout(this);
    layout->setSpacing(16);
    layout->addLayout(left, 7);
    layout->addLayout(column, 3);

    countdown_.setInterval(1000);
    watch_.setInterval(kWatchMs);
    connect(&countdown_, &QTimer::timeout, this, &TryPage::tick);
    connect(&watch_, &QTimer::timeout, this, &TryPage::refreshData);
    connect(start_, &QPushButton::clicked, this, &TryPage::start);
    connect(stop_, &QPushButton::clicked, this, [this] {
        if (state_ == State::Running) {
            finish();
        } else {
            setState(State::Ready);
        }
    });
    connect(cameraButton_, &QPushButton::clicked, this, &TryPage::cameraRequested);
}

void TryPage::setMovement(const kg_movement_t &movement)
{
    movement_ = movement;
    template_->play(movement);
    person_->setViewLike(movement);
    person_->showNobody(QString()); // until the next sample
    for (int p = 0; p < KG_PART_COUNT; p++) {
        partName_[p]->setText(movement_text::partName(kg_score_part_t(p), movement.kind));
    }
    prepareChart();
    setState(State::Ready);
}

/** Template and tolerance over the time of one repetition. */
void TryPage::prepareChart()
{
    ChartSpec spec;
    const bool hold = movement_.kind == KG_MOVEMENT_HOLD;
    double highest = 0.0;
    double lowest = 0.0;

    spec.xLabel = tr("Time in the repetition (s)");
    spec.yLabel = tr("Knee angle (\u00B0)");
    spec.series.resize(5);
    spec.series[Wanted].name = tr("Movement to copy");
    spec.series[Wanted].color = QColor(0x9A, 0xA7, 0xB0);
    spec.series[Lowest].name = tr("Allowed");
    spec.series[Left].name = tr("You, left");
    spec.series[Left].color = chart_colors::left;
    spec.series[Right].name = tr("You, right");
    spec.series[Right].color = chart_colors::right;
    for (const int i : {Lowest, Highest}) {
        spec.series[size_t(i)].color = QColor(0x9A, 0xA7, 0xB0);
        spec.series[size_t(i)].dashed = true;
        spec.series[size_t(i)].width = 1.2;
    }
    const double factor = movement_.knee_source == KG_KNEE_CAMERA ? 1.5 : 1.0;
    for (int i = 0; i < KG_MOVEMENT_POINTS; i++) {
        double low = kNaN;
        double high = kNaN;
        double sum = 0.0;
        int count = 0;

        for (int s = 0; s < 2; s++) {
            if (kg_movement_measures(&movement_, kg_side_t(s))) {
                const double knee = movement_.pose[i].knee[s];
                const double room = factor * movement_.tolerance_deg[s][i];

                low = std::fmin(low, knee - room);
                high = std::fmax(high, knee + room);
                sum += knee;
                count++;
            }
        }
        for (ChartSeries *series : {&spec.series[Wanted], &spec.series[Lowest],
                                    &spec.series[Highest]}) {
            series->x.push_back(movement_.duration_s * i / (KG_MOVEMENT_POINTS - 1));
        }
        spec.series[Wanted].y.push_back(sum / count);
        spec.series[Lowest].y.push_back(low);
        spec.series[Highest].y.push_back(high);
        lowest = std::min(lowest, low);
        highest = std::max(highest, high);
    }
    spec.xRange = {0.0, movement_.duration_s * (hold ? 1.0 : 1.4)};
    spec.yRange = {std::floor(lowest / 10.0) * 10.0, std::ceil((highest + 15.0) / 10.0) * 10.0};
    curve_->setSpec(spec);
}

void TryPage::setLiveState(bool device, bool camera)
{
    if (device == device_ && camera == camera_) {
        return;
    }
    device_ = device;
    camera_ = camera;
    if (!device_ && !camera_) {
        measured_ = false;
        person_->showNobody(QString());
    }
    refresh();
}

void TryPage::addSample(const kg_movement_sample_t &sample)
{
    double knee[2];
    unsigned events;

    lastSample_.start();
    measured_ = false;
    for (int s = 0; s < 2; s++) {
        knee[s] = sample.knee_deg[s];
        if (!kg_movement_measures(&movement_, kg_side_t(s))) {
            knee[s] = kNaN;
        }
        measured_ = measured_ || std::isfinite(knee[s]);
    }
    if (device_ || camera_) {
        person_->showPose(sample.pose, knee);
    }
    if (state_ != State::Running || !std::isfinite(sample.t)
        || (!recent_.empty() && !(sample.t > recent_.back().t))) {
        return;
    }
    const double step = recent_.empty() ? 0.0 : sample.t - recent_.back().t;
    recent_.push_back(sample);
    while (sample.t - recent_.front().t > kRecentSeconds) {
        recent_.pop_front();
    }
    events = kg_scorer_push(scorer_.get(), &sample);
    if (events & KG_EVENT_STARTED) {
        startCurve(scorer_->live.elapsed_s, sample.t);
    } else if (scorer_->live.phase == KG_SCORER_MOVING || (events & KG_EVENT_FINISHED)) {
        x_.push_back(x_.empty() ? 0.0 : x_.back() + step);
        for (int s = 0; s < 2; s++) {
            y_[s].push_back(knee[s] - scorer_->live.zero_deg[s]);
        }
    }
    if (events & KG_EVENT_FINISHED) {
        showRepetition();
    } else if (events & KG_EVENT_DROPPED) {
        advice_->setText(tr("This one did not count. ")
                         + movement_text::advice(scorer_->live.advice));
    }
    if (events & KG_EVENT_DONE) {
        finish();
        return;
    }
    showLive();
}

/** The library notices a repetition a little late: its beginning is drawn afterwards. */
void TryPage::startCurve(double elapsed, double now)
{
    x_.clear();
    y_[0].clear();
    y_[1].clear();
    if (!std::isfinite(elapsed)) {
        elapsed = 0.0;
    }
    for (const kg_movement_sample_t &sample : recent_) {
        const double x = elapsed - (now - sample.t);

        if (x >= 0.0) {
            x_.push_back(x);
            for (int s = 0; s < 2; s++) {
                y_[s].push_back(kg_movement_measures(&movement_, kg_side_t(s))
                                    ? sample.knee_deg[s] - scorer_->live.zero_deg[s] : kNaN);
            }
        }
    }
}

void TryPage::start()
{
    if (device_ || camera_) {
        setState(State::Countdown);
    }
}

void TryPage::tick()
{
    if (--left_ > 0) {
        refresh();
        return;
    }
    setState(State::Running);
}

void TryPage::finish()
{
    const unsigned events = kg_scorer_finish(scorer_.get());

    if (events & KG_EVENT_FINISHED) { // a pose that was still held
        showRepetition();
    }
    setState(State::Finished);
}

void TryPage::stop()
{
    setState(State::Ready);
}

void TryPage::setScore(const QString &score, const QString &caption)
{
    score_->setText(score);
    score_->setVisible(!score.isEmpty());
    scoreCaption_->setText(caption);
    scoreCaption_->setVisible(!caption.isEmpty());
}

void TryPage::showRepetition()
{
    const kg_repetition_t &last = scorer_->last;

    setScore(movement_text::score(last.score),
             tr("of 10 for repetition %1").arg(scorer_->repetitions));
    advice_->setText(movement_text::advice(last.advice));
    match_->setText(movement_text::match(last.match.result, movement_));
}

void TryPage::showTotal()
{
    const kg_total_t total = kg_scorer_total(scorer_.get());

    parts_->setVisible(total.repetitions > 0);
    if (total.repetitions == 0) {
        setScore(QString(), QString());
        status_->setText(tr("No repetition was finished"));
        advice_->setText(tr("There is no score. Watch the figure and try again."));
        match_->clear();
        return;
    }
    status_->setText(tr("Your result"));
    setScore(movement_text::score(total.score),
             total.repetitions < total.target
                 ? tr("of 10, for %1 of %2 repetitions").arg(total.repetitions).arg(total.target)
             : total.target == 1
                 ? tr("of 10")
                 : tr("of 10, for all %1 repetitions").arg(total.target));
    advice_->setText(movement_text::advice(total.advice));
    match_->setText(movement_text::match(total.match, movement_));
    for (int p = 0; p < KG_PART_COUNT; p++) {
        partPoints_[p]->setText(total.possible[p] > 0.0
                                    ? tr("%1 of %2").arg(movement_text::score(total.points[p]),
                                                         movement_text::score(total.possible[p]))
                                    : tr("not judged"));
    }
}

/** Status line while it runs. */
void TryPage::showLive()
{
    const kg_scorer_live_t &live = scorer_->live;
    const int next = std::min(scorer_->repetitions + 1, movement_.target_repetitions);
    QString text;

    switch (live.phase) {
    case KG_SCORER_WAITING:
        text = live.advice.kind == KG_ADVICE_NO_DATA ? tr("Stand still in the start pose")
                                                     : movement_text::advice(live.advice);
        break;
    case KG_SCORER_READY:
        text = movement_.kind == KG_MOVEMENT_HOLD
                   ? tr("Go into the pose of the figure (%1 of %2)")
                   : tr("Now repetition %1 of %2");
        text = text.arg(next).arg(movement_.target_repetitions);
        break;
    default:
        text = movement_.kind == KG_MOVEMENT_HOLD
                   ? tr("Hold: %1 of %2 s")
                         .arg(int(live.hold_s))
                         .arg(std::lround(movement_.target_hold_s))
                   : tr("Repetition %1 of %2").arg(next).arg(movement_.target_repetitions);
        if (movement_.kind == KG_MOVEMENT_HOLD) {
            advice_->setText(live.advice.kind == KG_ADVICE_GOOD
                                 ? tr("Good, stay like this.")
                                 : movement_text::advice(live.advice));
        }
        break;
    }
    if (status_->text() != text) {
        status_->setText(text);
    }
    progress_->setValue(live.phase == KG_SCORER_MOVING ? int(100.0 * live.progress) : 0);
}

void TryPage::setState(State state)
{
    state_ = state;
    countdown_.stop();
    watch_.stop();
    if (state == State::Ready || state == State::Countdown) {
        x_.clear();
        y_[0].clear();
        y_[1].clear();
        curve_->setSeriesData(Left, {}, {});
        curve_->setSeriesData(Right, {}, {});
        setScore(QString(), QString());
        advice_->clear();
        match_->clear();
        parts_->hide();
        progress_->setValue(0);
    }
    if (state == State::Countdown) {
        left_ = countdownSeconds_;
        countdown_.start();
        if (left_ <= 0) {
            setState(State::Running);
            return;
        }
    } else if (state == State::Running) {
        recent_.clear();
        kg_scorer_init(scorer_.get(), &movement_);
        lastSample_.start();
        watch_.start();
    } else if (state == State::Finished) {
        progress_->setValue(100);
        refreshData();
    }
    refresh();
}

void TryPage::refresh()
{
    const bool live = device_ || camera_;
    const bool busy = state_ == State::Countdown || state_ == State::Running;

    start_->setVisible(!busy);
    start_->setEnabled(live);
    start_->setText(state_ == State::Finished ? tr("Again") : tr("Start"));
    stop_->setVisible(busy);
    stop_->setText(state_ == State::Running ? tr("Stop") : tr("Cancel"));
    cameraButton_->setVisible(!busy && !camera_);
    progress_->setVisible(state_ == State::Running);
    switch (state_) {
    case State::Ready:
        status_->setText(live ? tr("Watch the figure, then press Start")
                              : tr("Connect the device or start the camera first."));
        advice_->setText(QString::fromUtf8(movement_.description));
        if (live && (!camera_ || !movement_.pose_from_camera)) {
            match_->setText(!movement_.pose_from_camera
                                ? movement_text::match(KG_MATCH_NOT_CHECKED, movement_)
                                : tr("The camera is off: it cannot check that you do the same "
                                     "movement, and you get at most %1 of 10.")
                                      .arg(movement_text::score(KG_MOVEMENT_UNCHECKED_LIMIT)));
        } else {
            match_->clear();
        }
        break;
    case State::Countdown:
        status_->setText(tr("Go to the start pose: %1").arg(left_));
        advice_->setText(tr("Stand still until the countdown is over."));
        break;
    case State::Running:
        advice_->clear();
        showLive();
        break;
    case State::Finished:
        showTotal();
        break;
    }
}

void TryPage::refreshData()
{
    curve_->setSeriesData(Left, x_, y_[0]);
    curve_->setSeriesData(Right, x_, y_[1]);
    if (state_ != State::Running) {
        return;
    }
    if (!measured_ || lastSample_.elapsed() > kNoDataMs) {
        status_->setText(tr("Nothing is measured"));
        advice_->setText(movement_text::advice({KG_ADVICE_NO_DATA, 0.0}));
    } else if (advice_->text() == movement_text::advice({KG_ADVICE_NO_DATA, 0.0})) {
        advice_->clear();
    }
}
