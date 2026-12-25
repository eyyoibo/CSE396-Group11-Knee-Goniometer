/**
 * @file movement_figure.cpp
 * @brief See movement_figure.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/movement_figure.hpp"

#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QStackedLayout>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

#include "view3d/figure3d_widget.hpp"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kRestSeconds = 0.8; ///< Between two repetitions
constexpr int kTimerMs = 33;

const QColor kStage(0x16, 0x1B, 0x20);
const QColor kFloor(0x3A, 0x45, 0x4D);
const QColor kBody(0xC9, 0xD1, 0xD6);
const QColor kFarBody(0x84, 0x8E, 0x95);
const QColor kText(0xE6, 0xEA, 0xED);
const QColor kSideColor[2] = {QColor(0x1A, 0xA3, 0xD9), QColor(0xD9, 0x82, 0x2B)};

/** Lengths in metres, a person of 1.75 m. */
constexpr double kThigh = 0.45;
constexpr double kShank = 0.43;
constexpr double kFoot = 0.20;
constexpr double kTrunk = 0.52;
constexpr double kUpperArm = 0.30;
constexpr double kForearm = 0.27;
constexpr double kHead = 0.11;

/** A step of @p length downwards, turned forwards (to the right) by @p deg. */
QPointF down(double length, double deg)
{
    const double rad = qDegreesToRadians(deg);
    return {length * std::sin(rad), length * std::cos(rad)};
}

kg_side_t viewSide(const kg_movement_t &movement)
{
    if (movement.legs != KG_LEGS_BOTH) {
        return movement.legs == KG_LEGS_LEFT ? KG_LEFT : KG_RIGHT;
    }
    return movement.leg_seen[KG_LEFT] && !movement.leg_seen[KG_RIGHT] ? KG_LEFT : KG_RIGHT;
}

} // namespace

/* ---------------------------------------------------------- the drawn person */

PoseWidget::PoseWidget(QWidget *parent) : QWidget(parent), label_{kNaN, kNaN}
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("Figure from the side"));
}

void PoseWidget::setPose(const kg_side_angles_t &pose)
{
    pose_ = pose;
    update();
}

void PoseWidget::setKneeLabels(double left, double right)
{
    label_[KG_LEFT] = left;
    label_[KG_RIGHT] = right;
    update();
}

void PoseWidget::setNearSide(kg_side_t side)
{
    near_ = side;
    update();
}

void PoseWidget::setMessage(const QString &text)
{
    message_ = text;
    update();
}

void PoseWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const double scale = std::min(height() * 0.80 / 1.80, width() * 0.80 / 1.35);
    const double floor = height() * 0.88;
    const double facing = near_ == KG_LEFT ? -1.0 : 1.0; // the left side near: looks to the left
    QPointF knee[2];
    QPointF ankle[2];
    QPointF heel[2];
    QPointF toe[2];
    double lowest = 0.0;

    painter.fillRect(rect(), kStage);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    for (int s = 0; s < 2; s++) {
        const double shank = pose_.hip[s] - pose_.knee[s];
        const double sole = std::clamp(shank + pose_.ankle[s], -60.0, 60.0); // + toes up

        knee[s] = down(kThigh, pose_.hip[s]);
        ankle[s] = knee[s] + down(kShank, shank);
        heel[s] = ankle[s] + down(0.07, sole - 25.0);
        toe[s] = heel[s] + down(kFoot + 0.05, 90.0 + sole);
        lowest = std::max({lowest, heel[s].y(), toe[s].y()});
    }
    /* the feet stay in place, the body moves above them */
    const double middle = 0.5 * (ankle[0].x() + ankle[1].x()) + 0.05;
    const auto place = [&](const QPointF &p) {
        return QPointF(width() / 2.0 + facing * (p.x() - middle * 0.8) * scale,
                       floor + (p.y() - lowest) * scale);
    };
    const auto line = [&](const QPointF &a, const QPointF &b, const QColor &color, double metres) {
        painter.setPen(QPen(color, metres * scale, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(place(a), place(b));
    };

    painter.setPen(QPen(kFloor, 1.5));
    painter.drawLine(QPointF(width() * 0.08, floor + 2), QPointF(width() * 0.92, floor + 2));

    const QPointF shoulder = -down(kTrunk, -pose_.trunk);
    const QPointF neck = shoulder - down(0.10, -(pose_.trunk + pose_.head));
    for (const int s : {1 - int(near_), int(near_)}) {
        const bool isNear = s == near_;
        const QColor color = isNear ? kBody : kFarBody;
        const QPointF elbow = shoulder + down(kUpperArm, pose_.shoulder[s]);

        if (!isNear) {
            line(shoulder, elbow, color, 0.07);
            line(elbow, elbow + down(kForearm, pose_.shoulder[s] + pose_.elbow[s]), color, 0.06);
        }
        line({0, 0}, knee[s], color, 0.13);
        line(knee[s], ankle[s], color, 0.095);
        line(heel[s], toe[s], color, 0.06);
        if (isNear) {
            line({0, 0}, shoulder, kBody, 0.19);
            line(shoulder, neck, kBody, 0.09);
            painter.setPen(Qt::NoPen);
            painter.setBrush(kBody);
            painter.drawEllipse(place(neck - down(0.10, -(pose_.trunk + pose_.head))),
                                kHead * scale, kHead * 1.15 * scale);
            painter.setPen(QPen(kStage, 2.0));
            line(shoulder, elbow, kFarBody, 0.07);
            line(elbow, elbow + down(kForearm, pose_.shoulder[s] + pose_.elbow[s]), kFarBody,
                 0.06);
        }
        painter.setPen(QPen(kStage, 2.0));
        painter.setBrush(kSideColor[s]);
        painter.drawEllipse(place(knee[s]), 0.045 * scale + 1.0, 0.045 * scale + 1.0);
    }

    QFont font = this->font();
    font.setPixelSize(std::clamp(int(height() / 20.0), 12, 20));
    font.setBold(true);
    painter.setFont(font);
    double y = 8.0;
    for (int s = 0; s < 2; s++) { // in a corner: they never cover the body
        if (std::isfinite(label_[s])) {
            const QString text = (s == KG_LEFT ? tr("Left %1") : tr("Right %1"))
                                     .arg(QString::number(std::lround(label_[s])) + QChar(0x00B0));

            painter.setPen(kSideColor[s]);
            painter.drawText(QRectF(10, y, width() - 20, 28), Qt::AlignLeft | Qt::AlignTop, text);
            y += QFontMetricsF(font).height() + 2.0;
        }
    }
    font.setBold(false);
    painter.setFont(font);
    painter.setPen(kText);
    painter.drawText(QRectF(8, floor + 4, width() - 16, height() - floor - 6),
                     Qt::AlignCenter | Qt::TextWordWrap, message_);
}

/* ------------------------------------------------------------- the figure */

MovementFigure::MovementFigure(const QString &title, const QString &characterFile, bool controls,
                               QWidget *parent)
    : QWidget(parent), title_(new QLabel(title)), stack_(new QStackedLayout),
      drawing_(new PoseWidget)
{
    auto *layout = new QVBoxLayout(this);
    auto *picture = new QWidget;

    picture->setMinimumSize(260, 260);
    picture->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    picture->setLayout(stack_);
    stack_->setContentsMargins(0, 0, 0, 0);
    stack_->addWidget(drawing_);
    if (Figure3DWidget::supported()) {
        figure3D_ = new Figure3DWidget(characterFile);
        if (figure3D_->available()) {
            stack_->addWidget(figure3D_);
            stack_->setCurrentWidget(figure3D_);
            figure3D_->setToolTip(tr("Mouse wheel: closer. Double click: the whole person."));
            connect(figure3D_, &Figure3DWidget::becameUnavailable, this,
                    &MovementFigure::useDrawing, Qt::QueuedConnection);
        } else {
            delete figure3D_;
            figure3D_ = nullptr;
        }
    }
    title_->setProperty("role", "heading");
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(title_);
    layout->addWidget(picture, 1);
    auto *bar = new QWidget;
    auto *row = new QHBoxLayout(bar);
    if (controls) {
        pause_ = new QToolButton;
        pause_->setObjectName("pause");
        pause_->setText(tr("Pause"));
        pause_->setCheckable(true);
        pause_->setToolTip(tr("Stop the figure, or let it go on"));
        slow_ = new QToolButton;
        slow_->setObjectName("slow");
        slow_->setText(tr("Half speed"));
        slow_->setCheckable(true);
        slow_->setToolTip(tr("Show the movement at half its tempo"));
        row->addWidget(pause_);
        row->addWidget(slow_);
        connect(pause_, &QToolButton::toggled, this, &MovementFigure::updateTimer);
    } else { // the same height, so that two figures side by side are equally big
        auto *space = new QToolButton;
        QSizePolicy policy = space->sizePolicy();

        space->setText(QStringLiteral("-"));
        policy.setRetainSizeWhenHidden(true);
        space->setSizePolicy(policy);
        row->addWidget(space);
        space->hide();
    }
    row->setContentsMargins(0, 0, 0, 0);
    row->addStretch(1);
    layout->addWidget(bar);
    timer_.setInterval(kTimerMs);
    connect(&timer_, &QTimer::timeout, this, &MovementFigure::step);
}

bool MovementFigure::is3D() const
{
    return figure3D_ != nullptr;
}

void MovementFigure::useDrawing()
{
    stack_->setCurrentWidget(drawing_);
    if (figure3D_ != nullptr) {
        figure3D_->deleteLater();
        figure3D_ = nullptr;
    }
}

void MovementFigure::setTitle(const QString &title)
{
    title_->setText(title);
}

void MovementFigure::setViewLike(const kg_movement_t &movement)
{
    /* sits during the whole movement: draw something to sit on */
    bool sitting = movement.kind != KG_MOVEMENT_HOLD;

    for (const kg_side_angles_t &pose : movement.pose) {
        sitting = sitting && std::min(pose.hip[0], pose.hip[1]) > 60.0;
    }
    drawing_->setNearSide(viewSide(movement));
    if (figure3D_ != nullptr) {
        figure3D_->setNearSide(viewSide(movement));
        figure3D_->setSitting(sitting);
    }
}

void MovementFigure::apply(const kg_side_angles_t &pose, double left, double right,
                           const QString &message)
{
    if (figure3D_ != nullptr) {
        figure3D_->setPose(pose);
        figure3D_->setKneeLabels(left, right);
        figure3D_->setMessage(message);
        return;
    }
    drawing_->setPose(pose);
    drawing_->setKneeLabels(left, right);
    drawing_->setMessage(message);
}

void MovementFigure::play(const kg_movement_t &movement)
{
    movement_ = movement;
    setViewLike(movement);
    time_ = 0.0;
    clock_.invalidate();
    if (pause_ != nullptr) {
        pause_->setChecked(false);
    }
    step();
    updateTimer();
}

void MovementFigure::showPose(const kg_side_angles_t &pose, const double kneeDeg[2])
{
    movement_.reset();
    updateTimer();
    apply(pose, kneeDeg[KG_LEFT], kneeDeg[KG_RIGHT], QString());
}

void MovementFigure::showNobody(const QString &text)
{
    movement_.reset();
    updateTimer();
    apply(kg_side_angles_t{}, kNaN, kNaN, text);
}

void MovementFigure::step()
{
    if (!movement_) {
        return;
    }
    const double passed = clock_.isValid() ? double(clock_.restart()) / 1000.0 : 0.0;
    const double speed = slow_ != nullptr && slow_->isChecked() ? 0.5 : 1.0;

    if (!clock_.isValid()) {
        clock_.start();
    }
    time_ = std::fmod(time_ + std::min(passed, 0.25) * speed,
                      movement_->duration_s + kRestSeconds);
    fraction_ = std::min(1.0, time_ / movement_->duration_s);
    const kg_side_angles_t pose = kg_movement_pose_at(&*movement_, fraction_);
    double label[2];
    for (int s = 0; s < 2; s++) {
        label[s] = kg_movement_measures(&*movement_, kg_side_t(s)) ? pose.knee[s] : kNaN;
    }
    apply(pose, label[KG_LEFT], label[KG_RIGHT], QString());
}

void MovementFigure::updateTimer()
{
    const bool run = movement_ && movement_->kind != KG_MOVEMENT_HOLD && isVisible()
                     && !(pause_ != nullptr && pause_->isChecked());

    if (run && !timer_.isActive()) {
        clock_.invalidate();
        timer_.start();
    } else if (!run) {
        timer_.stop();
    }
    if (pause_ != nullptr) {
        const bool moves = movement_ && movement_->kind != KG_MOVEMENT_HOLD;

        pause_->setEnabled(moves);
        slow_->setEnabled(moves);
        pause_->setText(pause_->isChecked() ? tr("Go on") : tr("Pause"));
    }
}

void MovementFigure::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateTimer();
}

void MovementFigure::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateTimer();
}
