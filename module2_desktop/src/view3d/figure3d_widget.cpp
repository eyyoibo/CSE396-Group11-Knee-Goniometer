/**
 * @file figure3d_widget.cpp
 * @brief Implementation of figure3d_widget.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "view3d/figure3d_widget.hpp"

#include <QFile>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLabel>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

const QColor kSideColor[2] = {QColor(0x1A, 0xA3, 0xD9), QColor(0xD9, 0x82, 0x2B)};
const QColor kText(0xC9, 0xD1, 0xD6);
const QColor kLabelBox(0x12, 0x17, 0x1B, 0xDC);
constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;
constexpr double kZoomStep = 1.15; // one notch of the mouse wheel

void setUpAnimation(QVariantAnimation &animation, int duration)
{
    animation.setDuration(duration);
    animation.setStartValue(0.0);
    animation.setEndValue(1.0);
    animation.setEasingCurve(QEasingCurve::InOutSine);
}

/** The value of an animation that is at its end while it does not run. */
double progress(const QVariantAnimation &animation)
{
    return animation.state() == QAbstractAnimation::Running ? animation.currentValue().toDouble()
                                                            : 1.0;
}

} // namespace

/* ------------------------------------------------------------------- life cycle */

Figure3DWidget::Figure3DWidget(const QString &characterFile, QWidget *parent)
    : QOpenGLWidget(parent)
{
    setFormat(requiredFormat());
    setMinimumSize(minimumSizeHint());
    setAccessibleName(QStringLiteral("3D figure"));

    setUpAnimation(sideChange_, 260);
    setUpAnimation(sitDown_, 420);
    setUpAnimation(turn_, 600);
    setUpAnimation(labelChange_, 180);
    for (QVariantAnimation *animation : {&sideChange_, &sitDown_, &turn_, &labelChange_}) {
        connect(animation, &QVariantAnimation::valueChanged, this, [this] { update(); });
        connect(animation, &QVariantAnimation::finished, this, [this] { update(); });
    }

    notice_ = new QLabel(this);
    notice_->setAlignment(Qt::AlignCenter);
    notice_->setWordWrap(true);
    notice_->setMargin(16);
    notice_->setStyleSheet(QStringLiteral("background: %1; color: %2;")
                               .arg(SceneRenderer::kBackground.name(), kText.name()));
    notice_->hide();

    QString why;
    loadCharacter(characterFile);
    if (available() && !supported(&why)) {
        fail(why);
    }
}

Figure3DWidget::~Figure3DWidget()
{
    releaseGL();
    kg_character_model_free(&model_);
}

QSurfaceFormat Figure3DWidget::requiredFormat()
{
    QSurfaceFormat format;
    // Without an application Qt cannot be asked; it crashes.
    if (qGuiApp != nullptr && QOpenGLContext::openGLModuleType() == QOpenGLContext::LibGLES) {
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(3, 0);
    } else {
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
    }
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    format.setSamples(4);
    return format;
}

bool Figure3DWidget::supported(QString *why)
{
    static const QString reason = [] {
        const QString missing = QStringLiteral("The 3D figure needs OpenGL 3.3. ");
        QOpenGLContext context;
        context.setFormat(requiredFormat());
        if (!context.create()) {
            return missing + QStringLiteral("This computer does not offer OpenGL.");
        }
        const QSurfaceFormat format = context.format();
        const QPair<int, int> needed = context.isOpenGLES() ? qMakePair(3, 0) : qMakePair(3, 3);
        if (format.version() < needed) {
            return missing
                   + QStringLiteral("The graphics driver only offers version %1.%2.")
                         .arg(format.majorVersion())
                         .arg(format.minorVersion());
        }
        QOffscreenSurface surface;
        surface.setFormat(format);
        surface.create();
        if (!surface.isValid() || !context.makeCurrent(&surface)) {
            return missing + QStringLiteral("The graphics driver does not work.");
        }
        context.doneCurrent();
        return QString();
    }();

    if (why != nullptr) {
        *why = reason;
    }
    return reason.isEmpty();
}

void Figure3DWidget::loadCharacter(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(QStringLiteral("The 3D character is missing: %1").arg(path));
        return;
    }
    // One byte more than allowed is enough to see that a file is too large.
    const QByteArray data = file.read(KG_MODEL_MAX_BYTES + 1);
    char error[200];
    if (!kg_character_model_parse(&model_, reinterpret_cast<const uint8_t *>(data.constData()),
                                  size_t(data.size()), error, sizeof(error))) {
        fail(QStringLiteral("The 3D character cannot be used. %1").arg(QLatin1String(error)));
        return;
    }
    kg_rig_init(&rig_, &model_);
}

void Figure3DWidget::fail(const QString &reason)
{
    error_ = reason;
    notice_->setText(reason);
    notice_->setGeometry(rect());
    notice_->show();
    notice_->raise();
}

void Figure3DWidget::initializeGL()
{
    if (!available()) {
        return;
    }
    // Qt makes a new context when the widget moves to another window.
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Figure3DWidget::releaseGL,
            Qt::UniqueConnection);
    const QString reason = renderer_.initialize(model_);
    if (!reason.isEmpty()) {
        fail(reason);
        emit becameUnavailable(reason);
    }
}

void Figure3DWidget::releaseGL()
{
    if (context() == nullptr || !renderer_.ready()) {
        return;
    }
    disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Figure3DWidget::releaseGL);
    makeCurrent();
    renderer_.release();
    doneCurrent();
}

/* ------------------------------------------------------------------------ state */

void Figure3DWidget::setPose(const kg_side_angles_t &angles)
{
    if (std::memcmp(&angles, &angles_, sizeof(angles)) != 0) {
        angles_ = angles;
        update();
    }
}

void Figure3DWidget::setCameraKnees(double leftDeg, double rightDeg)
{
    const double values[2] = {leftDeg, rightDeg};
    if (std::memcmp(values, cameraKnee_, sizeof(values)) != 0) {
        std::copy(values, values + 2, cameraKnee_);
        update();
    }
}

void Figure3DWidget::setKneeLabels(double leftDeg, double rightDeg)
{
    const double values[2] = {leftDeg, rightDeg};
    if (std::memcmp(values, label_, sizeof(values)) != 0) {
        std::copy(values, values + 2, label_);
        update();
    }
}

void Figure3DWidget::setNearSide(kg_side_t side)
{
    if (side == nearSide_ || (side != KG_LEFT && side != KG_RIGHT)) {
        return;
    }
    oldSide_ = nearSide_;
    nearSide_ = side;
    sideChange_.stop();
    if (isVisible()) {
        sideChange_.start();
    }
    update();
}

void Figure3DWidget::setSitting(bool sitting)
{
    if (sitting == sitting_) {
        return;
    }
    // A change in the middle of the movement goes back from where it is.
    const double from = 1.0 - progress(sitDown_);
    sitting_ = sitting;
    sitDown_.stop();
    if (isVisible()) {
        sitDown_.setStartValue(from);
        sitDown_.start();
    }
    update();
}

void Figure3DWidget::setFromFront(bool front)
{
    if (front == front_) {
        return;
    }
    const double from = 1.0 - progress(turn_); // as in setSitting()
    front_ = front;
    turn_.stop();
    if (isVisible()) {
        turn_.setStartValue(from);
        turn_.start();
    }
    update();
}

void Figure3DWidget::setMessage(const QString &text)
{
    if (text != message_) {
        message_ = text;
        update();
    }
}

void Figure3DWidget::setZoom(double zoom)
{
    zoom = std::clamp(zoom, 1.0, KG_CAMERA_MAX_ZOOM);
    if (zoom != zoom_) {
        zoom_ = zoom;
        update();
    }
}

void Figure3DWidget::resetView()
{
    setZoom(1.0);
}

void Figure3DWidget::wheelEvent(QWheelEvent *event)
{
    const double before = zoom_;
    setZoom(zoom_ * std::pow(kZoomStep, event->angleDelta().y() / 120.0));
    event->setAccepted(zoom_ != before); // at the limit a scroll area may have it
}

void Figure3DWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    resetView();
    event->accept();
}

void Figure3DWidget::resizeEvent(QResizeEvent *event)
{
    notice_->setGeometry(rect());
    QOpenGLWidget::resizeEvent(event);
}

/* ---------------------------------------------------------------------- drawing */

Figure3DWidget::Picture Figure3DWidget::picture(kg_side_t nearSide, const kg_rig_pose_t &pose,
                                                const kg_rig_pose_t *cameraPose) const
{
    const double part = progress(sitDown_);
    const double seated = sitting_ ? part : 1.0 - part;
    const double turn = front_ ? progress(turn_) : 1.0 - progress(turn_);
    Picture result;
    const auto at = [&](int joint) {
        const kg_picture_point_t p = kg_side_camera_project(&result.view.camera, pose.joint[joint]);
        return QPointF(p.x, p.y);
    };

    result.view.rig = &rig_;
    result.view.pose = &pose;
    result.view.cameraPose = cameraPose;
    for (int side = 0; side < 2; side++) {
        result.view.cameraLeg[side] = std::isfinite(cameraKnee_[side]);
    }
    result.view.nearSide = nearSide;
    result.view.stool = seated;
    result.view.turn = turn;
    result.front = turn >= 0.5;
    kg_side_camera_init(&result.view.camera, &rig_, &pose, nearSide, turn, seated, zoom_, width(),
                        height());
    for (int side = 0; side < 2; side++) {
        result.hip[side] = at(KG_JOINT_THIGH_L + side);
        result.knee[side] = at(KG_JOINT_SHANK_L + side);
        result.ankle[side] = at(KG_JOINT_FOOT_L + side);
    }
    result.metre =
        kg_side_camera_project(&result.view.camera, pose.joint[KG_JOINT_SHANK_L + nearSide]).scale;
    return result;
}

void Figure3DWidget::paintGL()
{
    if (!available() || !renderer_.ready()) {
        return; // the notice covers the widget
    }
    const double part = progress(sitDown_);
    kg_rig_pose_t pose;
    kg_rig_pose_t cameraPose;
    const bool hasCamera = std::isfinite(cameraKnee_[0]) || std::isfinite(cameraKnee_[1]);

    kg_rig_pose(&rig_, &angles_, sitting_ ? part : 1.0 - part, &pose);
    if (hasCamera) {
        cameraPose = pose;
        for (int side = 0; side < 2; side++) {
            if (std::isfinite(cameraKnee_[side])) {
                kg_rig_bend_knee(&rig_, &cameraPose, kg_side_t(side), cameraKnee_[side]);
            }
        }
    }
    const kg_rig_pose_t *camera = hasCamera ? &cameraPose : nullptr;
    const double change = progress(sideChange_);
    const Picture now = picture(nearSide_, pose, camera);
    const QSize pixels = size() * devicePixelRatioF();

    if (labels_.size() != pixels) {
        labels_ = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
    }
    labels_.setDevicePixelRatio(devicePixelRatioF());
    labels_.fill(Qt::transparent);
    renderer_.draw(now.view, defaultFramebufferObject(), pixels);
    if (change < 1.0) {
        const Picture before = picture(oldSide_, pose, camera);
        QPainter painter(&labels_);
        renderer_.drawOver(before.view, defaultFramebufferObject(), pixels, float(1.0 - change));
        if (change < 0.5) {
            paintOverlay(painter, before, 1.0 - 2.0 * change);
        } else {
            paintOverlay(painter, now, 2.0 * change - 1.0);
        }
    } else {
        QPainter painter(&labels_);
        renderer_.releasePictures();
        paintOverlay(painter, now, 1.0);
    }
    renderer_.drawImage(labels_, defaultFramebufferObject());
}

void Figure3DWidget::paintOverlay(QPainter &painter, const Picture &picture, double opacity)
{
    const int nearSide = picture.view.nearSide;

    painter.setFont(font());
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    // While the camera goes round, the labels go to their new places unseen. The knee
    // bends in the depth when it is seen from the front, so there is no arc to draw.
    const double turn = picture.view.turn;
    painter.setOpacity(opacity * std::max(0.0, 1.0 - 2.0 * turn));
    if (turn < 0.5) {
        paintArc(painter, picture, 1 - nearSide);
        paintArc(painter, picture, nearSide);
    }
    painter.setOpacity(opacity * std::abs(1.0 - 2.0 * turn));
    paintLabels(painter, picture);
    painter.setOpacity(1.0);
    paintMessage(painter);
}

/** The knee angle: from the straight continuation of the thigh to the shank. */
void Figure3DWidget::paintArc(QPainter &painter, const Picture &picture, int side) const
{
    if (!std::isfinite(label_[side])) {
        return;
    }
    const bool isNear = side == picture.view.nearSide;
    const QPointF knee = picture.knee[side];
    const QPointF thigh = knee - picture.hip[side];
    const QPointF shank = picture.ankle[side] - knee;
    const double from = std::atan2(thigh.y(), thigh.x()) * kDegPerRad;
    const double to = std::atan2(shank.y(), shank.x()) * kDegPerRad;
    const double sweep = std::remainder(to - from, 360.0);
    // The far one is a little larger, so both can be seen when the legs are together.
    const double radius = std::clamp(0.135 * picture.metre, 15.0, 90.0) * (isNear ? 1.0 : 1.2);
    const QRectF circle(knee - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
    const auto along = [&](const QPointF &direction, double length) {
        return knee + direction * (length / std::max(1.0, std::hypot(direction.x(),
                                                                    direction.y())));
    };
    QColor color = kSideColor[side];
    QColor filling = color;
    filling.setAlphaF(isNear ? 0.17f : 0.09f);
    color.setAlphaF(isNear ? 1.0f : 0.8f);

    QPainterPath sector(knee);
    sector.arcTo(circle, -from, -sweep); // Qt counts against the clock
    sector.closeSubpath();
    painter.fillPath(sector, filling);

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(color, 1.2, Qt::DashLine, Qt::FlatCap));
    painter.drawLine(knee, along(thigh, radius + 6.0));
    painter.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(knee, along(shank, radius + 6.0));
    QPainterPath arc;
    arc.arcMoveTo(circle, -from);
    arc.arcTo(circle, -from, -sweep);
    painter.setPen(QPen(color, isNear ? 2.0 : 1.6, Qt::SolidLine, Qt::RoundCap));
    painter.drawPath(arc);

    painter.setPen(QPen(kLabelBox, 1.5));
    painter.setBrush(color);
    painter.drawEllipse(knee, 3.6, 3.6);
}

void Figure3DWidget::paintLabels(QPainter &painter, const Picture &picture)
{
    QFont font = painter.font();
    font.setPixelSize(int(std::lround(std::clamp(0.027 * height(), 13.0, 18.0))));
    font.setBold(true);
    painter.setFont(font);
    const QFontMetricsF metrics(font, painter.device());
    const double padding = 0.45 * metrics.height();

    kg_label_request_t request{};
    for (int side = 0; side < 2; side++) {
        request.knee_x[side] = picture.knee[side].x();
        request.knee_y[side] = picture.knee[side].y();
        request.shown[side] = std::isfinite(label_[side]);
        // Somebody who stands opposite has the left knee on the right.
        const int right = picture.front ? KG_LEFT : KG_RIGHT;
        request.towards[side] = (picture.front ? side : int(picture.view.nearSide)) == right ? 1.0
                                                                                            : -1.0;
    }
    request.distance = std::clamp(0.135 * picture.metre, 15.0, 90.0) * 1.2 + 14.0;
    request.label_width = metrics.horizontalAdvance(QStringLiteral("R 888°")) + 2.0 * padding;
    request.label_height = metrics.height() + 0.5 * padding;
    for (int side = 0; side < 2; side++) {
        // A shank that points forwards would be under the label: go above it.
        const QPointF shank = picture.ankle[side] - picture.knee[side];
        const double level = request.towards[side] * shank.x() / std::max(1.0, std::hypot(shank.x(),
                                                                                  shank.y()));
        request.knee_y[side] -= std::clamp((level - 0.35) / 0.45, 0.0, 1.0)
                                * (0.5 * request.label_height + 0.09 * picture.metre + 4.0);
    }
    request.width = width();
    request.height = height();
    if (sideChange_.state() == QAbstractAnimation::Running) {
        upperLabel_ = picture.view.nearSide == KG_LEFT ? KG_RIGHT : KG_LEFT;
    }

    kg_label_box_t box[2];
    if (kg_place_labels(&request, &upperLabel_, box) && isVisible()) {
        labelChange_.stop();
        labelChange_.start();
    }
    const double opacity = painter.opacity();
    painter.setOpacity(opacity * progress(labelChange_));
    for (const int side : {1 - int(picture.view.nearSide), int(picture.view.nearSide)}) {
        if (!request.shown[side]) {
            continue;
        }
        const QRectF rect(box[side].x, box[side].y, box[side].width, box[side].height);
        const QPointF knee = picture.knee[side];
        const QPointF end(request.towards[side] > 0.0 ? rect.left() : rect.right(), rect.center().y());
        const double reach = std::hypot(end.x() - knee.x(), end.y() - knee.y());
        QColor color = kSideColor[side];

        color.setAlphaF(0.55f);
        if (reach > 8.0 && !rect.contains(knee)) {
            painter.setPen(QPen(color, 1.0));
            painter.drawLine(knee + (end - knee) * (5.0 / reach), end);
        }
        painter.setPen(QPen(color, 1.0));
        painter.setBrush(kLabelBox);
        painter.drawRoundedRect(rect, 5.0, 5.0);
        painter.setPen(kSideColor[side]);
        const QRectF inside = rect.adjusted(padding, 0.0, -padding, 0.0);
        painter.drawText(inside, Qt::AlignLeft | Qt::AlignVCenter,
                         side == KG_LEFT ? QStringLiteral("L") : QStringLiteral("R"));
        painter.drawText(inside, Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1°").arg(std::lround(
                             std::clamp(label_[side], -999.0, 999.0))));
    }
    painter.setOpacity(opacity);
}

void Figure3DWidget::paintMessage(QPainter &painter) const
{
    if (message_.isEmpty()) {
        return;
    }
    QFont font = painter.font();
    font.setPixelSize(13);
    font.setBold(false);
    painter.setFont(font);
    const QFontMetricsF metrics(font, painter.device());
    const QString text = metrics.elidedText(message_, Qt::ElideRight, width() - 40.0);
    const QSizeF size(metrics.horizontalAdvance(text) + 20.0, metrics.height() + 6.0);
    const QRectF rect(QPointF(0.5 * (width() - size.width()), height() - size.height() - 6.0),
                      size);

    painter.setPen(Qt::NoPen);
    painter.setBrush(kLabelBox);
    painter.drawRoundedRect(rect, 0.5 * rect.height(), 0.5 * rect.height());
    painter.setPen(kText);
    painter.drawText(rect, Qt::AlignCenter, text);
}
