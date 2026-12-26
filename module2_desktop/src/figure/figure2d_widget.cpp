/**
 * @file figure2d_widget.cpp
 * @brief The 2D figure (see figure2d_widget.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "figure/figure2d_widget.hpp"

#include "kg/vec3.h"

#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace {

const QColor kBackground(0x16, 0x1B, 0x20);
const QColor kBody(0xC9, 0xD1, 0xD6);
const QColor kLine(0x2B, 0x34, 0x3B);
const QColor kMuted(0x8B, 0x97, 0x9F);
const QColor kCamera(0xE0, 0x50, 0x8C);
const QColor kSide[2] = {QColor(0x1A, 0xA3, 0xD9), QColor(0xD9, 0x82, 0x2B)};

constexpr int kTimerMs = 16;
constexpr double kGrabRadius = 14.0;
constexpr double kMargin = 10.0;

/** Lines of the body without the legs, which are drawn on their own. */
constexpr int kBodyLines[][2] = {
    {9, 10},  {11, 12}, {11, 13}, {13, 15}, {15, 17}, {15, 19}, {15, 21}, {17, 19}, {12, 14},
    {14, 16}, {16, 18}, {16, 20}, {16, 22}, {18, 20}, {11, 23}, {12, 24}, {23, 24},
};

double secondsNow()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

QPointF toPoint(kg_vec2_t p)
{
    return {p.x, p.y};
}

QColor withOpacity(QColor color, double opacity)
{
    color.setAlphaF(static_cast<float>(std::clamp(opacity, 0.0, 1.0)));
    return color;
}

QPen roundPen(const QColor &color, double width)
{
    return {color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin};
}

double distanceToSegment(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const double lengthSquared = QPointF::dotProduct(ab, ab);
    const double along =
        lengthSquared > 0.0
            ? std::clamp(QPointF::dotProduct(p - a, ab) / lengthSquared, 0.0, 1.0)
            : 0.0;
    const QPointF d = p - (a + along * ab);
    return std::hypot(d.x(), d.y());
}

/** "60°", or a dash if nothing is measured. */
QString degrees(double value, bool known)
{
    if (!known || !std::isfinite(value)) {
        return QStringLiteral("\u2013");
    }
    const int rounded = static_cast<int>(std::lround(value));
    return QString::number(rounded) + QChar(0x00B0);
}

} // namespace

Figure2DWidget::Figure2DWidget(QWidget *parent) : QWidget(parent)
{
    kg_figure2d_init(&figure_);
    input_.camera = KG_CAMERA_OFF;
    input_.aspect = 1.0;
    input_.knee_deg[KG_LEFT] = kNaN;
    input_.knee_deg[KG_RIGHT] = kNaN;
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("2D figure"));
    timer_.setInterval(kTimerMs);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] { step(secondsNow()); });
}

/* ------------------------------------------------------------------ data */

void Figure2DWidget::setCamera(const kg_landmark_t *image, const kg_landmark_t *world,
                               double aspect, double t)
{
    if (t == frameTime_) {
        return;
    }
    frameTime_ = t;
    input_.camera = image != nullptr ? KG_CAMERA_PERSON : KG_CAMERA_NO_PERSON;
    if (image != nullptr) {
        std::copy_n(image, image_.size(), image_.begin());
        input_.world = world != nullptr ? world_.data() : nullptr;
        if (world != nullptr) {
            std::copy_n(world, world_.size(), world_.begin());
        }
        input_.aspect = aspect;
    }
}

void Figure2DWidget::clearCamera()
{
    input_.camera = KG_CAMERA_OFF;
    frameTime_ = kNaN;
}

void Figure2DWidget::setKnees(double left, double right, bool fromEncoders)
{
    input_.knee_deg[KG_LEFT] = left;
    input_.knee_deg[KG_RIGHT] = right;
    input_.knees_from_encoders = fromEncoders;
}

void Figure2DWidget::setCameraKnees(double left, double right)
{
    cameraKnee_[KG_LEFT] = left;
    cameraKnee_[KG_RIGHT] = right;
}

void Figure2DWidget::setSitting(bool sitting)
{
    input_.sitting = sitting;
}

void Figure2DWidget::setFromFront(bool front)
{
    if (front == input_.from_front) {
        return;
    }
    input_.from_front = front;
    dragged_ = KG_SIDE_NONE;
    dirty_ = true;
    unsetCursor();
}

void Figure2DWidget::setDragEnabled(bool enabled)
{
    if (enabled == dragEnabled_) {
        return;
    }
    dragEnabled_ = enabled;
    dragged_ = KG_SIDE_NONE;
    dirty_ = true;
    setMouseTracking(enabled); // for the cursor over a leg
    if (!enabled) {
        unsetCursor();
    }
}

void Figure2DWidget::setProportions(double thighCm, double shankCm)
{
    const auto metres = [](double cm) { return cm > 0.0 && std::isfinite(cm) ? cm / 100.0 : 0.0; };
    input_.thigh_m = metres(thighCm);
    input_.shank_m = metres(shankCm);
}

void Figure2DWidget::step(double now)
{
    const kg_figure2d_drawing_t before = drawing_;

    input_.t = now;
    input_.image = image_.data();
    kg_figure2d_update(&figure_, &input_);
    if (input_.camera == KG_CAMERA_PERSON || input_.camera == KG_CAMERA_NO_PERSON) {
        input_.camera = KG_CAMERA_NO_NEW_FRAME;
    }
    updateDrawing();
    moveTags(now - lastStep_);
    lastStep_ = now;
    if (dirty_ || std::memcmp(&before, &drawing_, sizeof(before)) != 0) {
        dirty_ = false;
        update();
    }
}

/* ---------------------------------------------------------------- layout */

/** Lines and letters grow with the widget, less than the figure does. */
double Figure2DWidget::scaleFactor() const
{
    return std::clamp(std::min(width() / 380.0, height() / 340.0), 0.85, 1.9);
}

QFont Figure2DWidget::textFont(double pixels, bool bold) const
{
    QFont result = font();
    result.setPixelSize(std::max(1, static_cast<int>(std::lround(pixels * scaleFactor()))));
    result.setBold(bold);
    return result;
}

QSizeF Figure2DWidget::tagSize() const
{
    const QFontMetricsF metrics(textFont(14, true));
    return {metrics.horizontalAdvance(QStringLiteral("888\u00B0")) + 10.0 * scaleFactor(),
            metrics.height() + 4.0 * scaleFactor()};
}

QStringList Figure2DWidget::captionLines() const
{
    const bool encoders =
        input_.knees_from_encoders
        && (std::isfinite(input_.knee_deg[0]) || std::isfinite(input_.knee_deg[1]));
    const bool camera =
        figure_.presence.state == KG_BODY_TRACKING || figure_.presence.state == KG_BODY_HOLD;
    const QString knees = encoders ? tr("knees from the encoders") : tr("knees from the camera");
    const QString text = camera     ? tr("Body from the camera, ") + knees
                         : encoders ? tr("Pose built from the encoder angles")
                                    : tr("Resting pose, nothing is measured");
    const QFontMetricsF metrics(textFont(12));

    if (camera && metrics.horizontalAdvance(text) > width() - 2.0 * kMargin) {
        return {tr("Body from the camera,"), knees};
    }
    return {text};
}

/** Two lines are always kept free, so the tags do not move with the text. */
double Figure2DWidget::captionHeight() const
{
    return 6.0 + 2.0 * QFontMetricsF(textFont(12)).height();
}

void Figure2DWidget::updateDrawing()
{
    const double k = scaleFactor();
    const QSizeF tag = tagSize();
    kg_figure2d_view_t view{};

    view.width = width();
    view.height = height();
    view.caption = captionHeight();
    view.tag = {tag.width(), tag.height()};
    view.arc_radius = 26.0 * k;
    view.tag_distance = 14.0 * k;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        view.knee_deg[s] = input_.knees_from_encoders ? input_.knee_deg[s] : kNaN;
        view.camera_knee_deg[s] = cameraKnee_[s];
    }
    std::memset(&drawing_, 0, sizeof(drawing_)); // also the padding: step() compares the bytes
    kg_figure2d_layout(&figure_, &view, &drawing_);
}

/** The tags glide to a new place, for example when they start to overlap. */
void Figure2DWidget::moveTags(double dt)
{
    const QSizeF size = tagSize();
    const double weight = dt >= 0.0 ? 1.0 - std::exp(-dt / 0.08) : 1.0; // NaN: the first step

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        kg_leg_drawing_t &leg = drawing_.leg[s];
        const kg_vec2_t target = {leg.tag.x - leg.knee.x, leg.tag.y - leg.knee.y};
        kg_vec2_t &shown = tagOffset_[s];

        shown.x += (target.x - shown.x) * weight;
        shown.y += (target.y - shown.y) * weight;
        if (std::hypot(target.x - shown.x, target.y - shown.y) < 0.2) {
            shown = target;
        }
        leg.tag.x = kg_clamp(leg.knee.x + shown.x, size.width() / 2.0 + 2.0,
                             width() - size.width() / 2.0 - 2.0);
        leg.tag.y = kg_clamp(leg.knee.y + shown.y, captionHeight() + size.height() / 2.0,
                             drawing_.ground_y - 2.0 - size.height() / 2.0);
    }
}

/* --------------------------------------------------------------- the mouse */

/** The shank or foot under the pointer; the near leg first. */
kg_side_t Figure2DWidget::legAt(const QPointF &position) const
{
    const kg_side_t near = kg_figure2d_near(&figure_);
    const double radius = kGrabRadius * scaleFactor();

    for (const kg_side_t side : {near, near == KG_LEFT ? KG_RIGHT : KG_LEFT}) {
        const kg_leg_drawing_t &leg = drawing_.leg[side];

        if (std::min(distanceToSegment(position, toPoint(leg.knee), toPoint(leg.ankle)),
                     distanceToSegment(position, toPoint(leg.ankle), toPoint(leg.toe)))
            <= radius) {
            return side;
        }
    }
    return KG_SIDE_NONE;
}

/**
 * The pointer turns about the knee where it was grabbed. The live knee cannot be
 * used: it moves with the angle (squat), so the leg would run away under a pointer
 * that stands still.
 */
void Figure2DWidget::drag(const QPointF &position)
{
    const double deg = kg_flexion_dragged(grabbed_.hip, grabbed_.knee,
                                          {position.x(), position.y()}, grabbed_.sign);

    emit kneeDragged(std::clamp(deg + grabOffset_, 0.0, KG_FIGURE2D_MAX_DRAG_DEG));
}

void Figure2DWidget::updateCursor(const QPointF &position)
{
    if (dragged_ != KG_SIDE_NONE) {
        setCursor(Qt::ClosedHandCursor);
    } else if (canDrag() && legAt(position) != KG_SIDE_NONE) {
        setCursor(Qt::OpenHandCursor);
    } else {
        unsetCursor();
    }
}

void Figure2DWidget::mousePressEvent(QMouseEvent *event)
{
    if (!canDrag() || event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    dragged_ = legAt(event->position());
    if (dragged_ != KG_SIDE_NONE) {
        const QPointF at = event->position();

        grabbed_ = drawing_.leg[dragged_];
        // the leg is grabbed beside its middle line: no jump
        grabOffset_ = grabbed_.angle_deg
                      - kg_flexion_dragged(grabbed_.hip, grabbed_.knee, {at.x(), at.y()},
                                           grabbed_.sign);
        drag(at);
    }
    updateCursor(event->position());
}

void Figure2DWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (dragged_ != KG_SIDE_NONE) {
        drag(event->position());
    }
    updateCursor(event->position());
}

void Figure2DWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        dragged_ = KG_SIDE_NONE;
        updateCursor(event->position());
    }
}

void Figure2DWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (canDrag() && event->button() == Qt::LeftButton) {
        dragged_ = KG_SIDE_NONE;
        emit automaticRequested();
    }
}

/* -------------------------------------------------------------- the picture */

void Figure2DWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    step(secondsNow());
    timer_.start();
}

void Figure2DWidget::hideEvent(QHideEvent *event)
{
    timer_.stop();
    dragged_ = KG_SIDE_NONE;
    QWidget::hideEvent(event);
}

void Figure2DWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateDrawing();
    moveTags(kNaN); // at once
}

void Figure2DWidget::paintBody(QPainter &painter) const
{
    const double k = scaleFactor();
    const auto opacity = [this](int i) { return figure_.opacity[i]; };
    const auto at = [this](int i) { return toPoint(drawing_.point[i]); };

    for (const auto &line : kBodyLines) {
        const double visible = std::min(opacity(line[0]), opacity(line[1]));
        const bool hand = line[0] >= 15 && line[0] <= 18 && line[1] >= 17 && line[1] <= 22;
        const bool mouth = line[0] == 9;

        if (visible > 0.02) {
            painter.setPen(roundPen(withOpacity(kBody, 0.75 * visible),
                                    (hand || mouth ? 1.8 : 3.0) * k));
            painter.drawLine(at(line[0]), at(line[1]));
        }
    }
    const double head = opacity(KG_NOSE);
    if (head > 0.02) {
        // The nose lies on the front of the skull; its middle is half way to the ears.
        const QPointF ears = (at(KG_L_EAR) + at(KG_R_EAR)) / 2.0;
        const QPointF centre = toPoint(drawing_.head);
        const QPointF shoulders = (at(KG_L_SHOULDER) + at(KG_R_SHOULDER)) / 2.0;
        const QPointF neck = shoulders - centre;
        const double distance = std::hypot(neck.x(), neck.y());

        painter.setBrush(Qt::NoBrush);
        painter.setPen(roundPen(withOpacity(kBody, 0.75 * head), 2.6 * k));
        painter.drawEllipse(centre, drawing_.head_radius, drawing_.head_radius);

        // Nose and eyes show where the person looks, also when the head nods.
        const QPointF ahead = at(KG_NOSE) - ears;
        const double reach = std::hypot(ahead.x(), ahead.y());
        if (reach > 0.4 * drawing_.head_radius) {
            const QPointF unit = ahead / reach;
            painter.drawLine(centre + unit * drawing_.head_radius,
                             centre + unit * drawing_.head_radius * 1.3);
        }
        painter.setPen(Qt::NoPen);
        for (const int eye : {2, 5}) {
            painter.setBrush(withOpacity(kBody, 0.75 * opacity(eye)));
            painter.drawEllipse(at(eye), 1.6 * k, 1.6 * k);
        }
        painter.setPen(roundPen(withOpacity(kBody, 0.75 * head), 2.6 * k));
        if (distance > drawing_.head_radius) {
            painter.drawLine(centre + neck * (drawing_.head_radius / distance), shoulders);
        }
    }
}

void Figure2DWidget::paintStool(QPainter &painter) const
{
    if (figure_.seat <= 0.0) {
        return;
    }
    const double k = scaleFactor();
    const QPointF hip = toPoint(drawing_.leg[figure_.near_side].hip);
    const double forward = figure_.near_side == KG_RIGHT ? 1.0 : -1.0;
    const double top = hip.y() + 7.0 * k;
    // From the front the seat lies evenly about the middle of the hips.
    const double middle = (drawing_.leg[KG_LEFT].hip.x + drawing_.leg[KG_RIGHT].hip.x) / 2.0;
    const double side = middle + forward * 0.02 * (1.0 - drawing_.front) * drawing_.scale;
    const double back = side - forward * 0.15 * drawing_.scale;
    const double front = side + forward * 0.15 * drawing_.scale;
    const double inset = forward * 0.03 * drawing_.scale;

    painter.setPen(roundPen(withOpacity(kMuted, 0.8 * figure_.seat), 4.0 * k));
    painter.drawLine(QPointF(back, top), QPointF(front, top));
    painter.setPen(roundPen(withOpacity(kMuted, 0.5 * figure_.seat), 2.5 * k));
    painter.drawLine(QPointF(back + inset, top), QPointF(back, drawing_.ground_y));
    painter.drawLine(QPointF(front - inset, top), QPointF(front, drawing_.ground_y));
}

void Figure2DWidget::paintLeg(QPainter &painter, kg_side_t side) const
{
    const double k = scaleFactor();
    const kg_leg_drawing_t &leg = drawing_.leg[side];
    const kg_protractor_t &arc = leg.arc;
    const QPointF knee = toPoint(leg.knee);
    const double arcOpacity = 1.0 - drawing_.front;

    painter.setPen(roundPen(kSide[side], 5.0 * k));
    painter.drawLine(toPoint(leg.hip), knee);
    painter.drawLine(knee, toPoint(leg.ankle));
    painter.setPen(roundPen(kSide[side], 3.0 * k));
    const QPointF foot[4] = {toPoint(leg.ankle), toPoint(leg.heel), toPoint(leg.toe),
                             toPoint(leg.ankle)};
    painter.drawPolyline(foot, 4);
    if (leg.camera) {
        QPen pen = roundPen(withOpacity(kCamera, arcOpacity), 2.5 * k);
        pen.setDashPattern({2.4, 2.0});
        painter.setPen(pen);
        painter.drawLine(knee, toPoint(leg.camera_ankle));
    }
    if (arc.sweep_deg != 0.0) {
        // Qt counts angles counter-clockwise in 1/16 degree.
        const QRectF circle(knee.x() - arc.radius, knee.y() - arc.radius, 2.0 * arc.radius,
                            2.0 * arc.radius);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(
            QPen(withOpacity(kSide[side], arcOpacity), 1.5 * k, Qt::SolidLine, Qt::FlatCap));
        painter.drawArc(circle, static_cast<int>(std::lround(-16.0 * arc.start_deg)),
                        static_cast<int>(std::lround(-16.0 * arc.sweep_deg)));
    }
    painter.setPen(QPen(withOpacity(kSide[side], arcOpacity), k));
    for (int i = 0; i < arc.tick_count && arcOpacity > 0.0; i++) {
        painter.drawLine(toPoint(arc.tick[i][0]), toPoint(arc.tick[i][1]));
    }
    painter.setBrush(kBackground);
    painter.setPen(QPen(kSide[side], 2.0 * k));
    painter.drawEllipse(knee, 5.0 * k, 5.0 * k);
}

void Figure2DWidget::paintTag(QPainter &painter, kg_side_t side) const
{
    const double k = scaleFactor();
    const kg_leg_drawing_t &leg = drawing_.leg[side];
    const QSizeF size = tagSize();
    const QPointF knee = toPoint(leg.knee);
    const QPointF centre = toPoint(leg.tag);
    const QRectF box(centre.x() - size.width() / 2.0, centre.y() - size.height() / 2.0,
                     size.width(), size.height());
    const QPointF line = centre - knee;
    const double distance = std::hypot(line.x(), line.y());

    if (distance > 5.0 * k) {
        painter.setPen(QPen(withOpacity(kSide[side], 0.6), k));
        painter.drawLine(knee + line * (5.0 * k / distance), centre);
    }
    painter.setBrush(kBackground);
    painter.setPen(QPen(kSide[side], 1.5 * k));
    painter.drawRoundedRect(box, 4.0 * k, 4.0 * k);
    painter.setPen(kSide[side].lighter(115));
    painter.setFont(textFont(14, true));
    painter.drawText(box, Qt::AlignCenter, degrees(leg.angle_deg, leg.known));
}

void Figure2DWidget::paintTexts(QPainter &painter) const
{
    const QFontMetricsF small(textFont(12));
    const kg_leg_drawing_t *legs = drawing_.leg;
    const double available = width() - 2.0 * kMargin;

    painter.setPen(kMuted);
    painter.setFont(textFont(12));
    double y = 4.0 + small.ascent();
    for (const QString &line : captionLines()) {
        painter.drawText(QPointF(kMargin, y),
                         small.elidedText(line, Qt::ElideRight, available));
        y += small.height();
    }

    // The read-out strip under the ground line; short names if it is narrow.
    struct Item {
        QString name;
        QString shortName;
        QString value;
        QColor color;
    };
    QList<Item> items = {
        {tr("Left knee"), tr("Left"), degrees(legs[0].angle_deg, legs[0].known), kSide[0]},
        {tr("Right knee"), tr("Right"), degrees(legs[1].angle_deg, legs[1].known), kSide[1]},
    };
    if (input_.from_front) {
        items.swapItemsAt(0, 1); // in the order of the legs above
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (legs[s].camera) {
            const QString name = !(legs[0].camera && legs[1].camera) ? tr("Camera")
                                 : s == KG_LEFT                      ? tr("Camera L")
                                                                     : tr("Camera R");
            items.append({name, name, degrees(cameraKnee_[s], true), kCamera});
        }
    }
    const auto text = [](const Item &item, bool shortened) {
        return (shortened ? item.shortName : item.name) + " " + item.value;
    };
    const auto widthOf = [&items, &text](const QFont &face, bool shortened) {
        const QFontMetricsF metrics(face);
        double sum = 0.0;
        for (const Item &item : items) {
            sum += metrics.horizontalAdvance(text(item, shortened));
        }
        return sum;
    };
    const double gap = 10.0 * scaleFactor();
    const double room = available - gap * static_cast<double>(items.size() - 1);
    QFont bold = textFont(14, true);
    const bool shortened = widthOf(bold, false) > room;
    if (widthOf(bold, shortened) > room) {
        bold.setPixelSize(std::max(
            8, static_cast<int>(bold.pixelSize() * room / widthOf(bold, shortened))));
    }
    const QFontMetricsF metrics(bold);
    const double spare = available - widthOf(bold, shortened);
    const double top = drawing_.ground_y + 5.0 * scaleFactor();
    const double bottom = top + metrics.height();
    double x = kMargin + spare / (2.0 * static_cast<double>(items.size()));

    painter.setFont(bold);
    for (const Item &item : items) {
        painter.setPen(item.color.lighter(115));
        painter.drawText(QPointF(x, top + metrics.ascent()), text(item, shortened));
        x += metrics.horizontalAdvance(text(item, shortened))
             + spare / static_cast<double>(items.size());
    }
    if (canDrag() && bottom + small.height() <= height()) {
        const QRectF rest(kMargin, bottom, available, height() - bottom);
        QString hint = tr("Drag a shank to bend, double click: automatic");

        if (small.horizontalAdvance(hint) > available) {
            hint = tr("Drag a shank, double click: auto");
        }
        painter.setPen(kMuted);
        painter.setFont(textFont(12));
        painter.drawText(rest, Qt::AlignCenter,
                         small.elidedText(hint, Qt::ElideRight, available));
    }
}

void Figure2DWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const kg_side_t near = kg_figure2d_near(&figure_);
    const kg_side_t far = near == KG_LEFT ? KG_RIGHT : KG_LEFT;

    paintCount_++;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), kBackground);
    if (width() < 20 || height() < 20) {
        return;
    }
    painter.setPen(QPen(kLine, scaleFactor()));
    painter.drawLine(QPointF(16.0, drawing_.ground_y), QPointF(width() - 16.0, drawing_.ground_y));
    paintStool(painter);
    paintBody(painter);
    paintLeg(painter, far);
    paintLeg(painter, near);
    paintTag(painter, far);
    paintTag(painter, near);
    paintTexts(painter);
}
