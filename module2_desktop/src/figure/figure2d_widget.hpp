/**
 * @file figure2d_widget.hpp
 * @brief The 2D figure: the whole body follows the camera, the knees the encoders.
 *
 * - Somebody in the picture: all landmarks are redrawn on a clean stage. Each
 *   shank is drawn at the encoder angle, with a protractor and an angle tag; the
 *   camera's own angle is the dashed leg.
 * - Nobody: the figure waits a moment, then turns into a synthetic person who
 *   moves with the encoder knees.
 * - Simulator: a shank can be dragged to hold the simulated knees at an angle;
 *   a double click gives them back to the automatic movement.
 *
 * The calculations are in kg/figure2d.h. The setters only store their values;
 * the figure moves with a timer that runs while the widget is visible.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_FIGURE_FIGURE2D_WIDGET_HPP
#define KG_DESKTOP_FIGURE_FIGURE2D_WIDGET_HPP

#include <QTimer>
#include <QWidget>
#include <array>
#include <limits>

#include "kg/figure2d.h"

class Figure2DWidget : public QWidget {
    Q_OBJECT

public:
    explicit Figure2DWidget(QWidget *parent = nullptr);

    /**
     * A new camera frame.
     * @param image KG_LANDMARK_COUNT image landmarks (copied); nullptr = nobody.
     * @param world The same in metres, for the view from the front; nullptr = none.
     * @param aspect Frame width / height.
     * @param t Time of the frame; a frame with the time of the last one is ignored.
     */
    void setCamera(const kg_landmark_t *image, const kg_landmark_t *world, double aspect, double t);
    /** The camera was switched off: back to the synthetic person without waiting. */
    void clearCamera();
    /** Encoder angles, NaN = none; they are only shown if @p fromEncoders is true. */
    void setKnees(double left, double right, bool fromEncoders);
    /** The knee angles of the camera for the dashed legs; NaN = none. */
    void setCameraKnees(double left, double right);
    void setSitting(bool sitting);
    /** Shows the person from the front instead of as the camera sees them. */
    void setFromFront(bool front);
    void setDragEnabled(bool enabled);
    /** Lengths of the synthetic person, 0 = default. */
    void setProportions(double thighCm, double shankCm);

    /** One step of the movement at time @p now (seconds); called by the timer. */
    void step(double now);
    /** What is drawn now, in widget pixels. */
    const kg_figure2d_drawing_t &drawing() const { return drawing_; }
    kg_body_state_t state() const { return figure_.presence.state; }
    /** Size of the angle tags in this widget size. */
    QSizeF tagSize() const;
    /** Number of times the widget was painted, for tests. */
    int paintCount() const { return paintCount_; }

    QSize sizeHint() const override { return {420, 380}; }
    QSize minimumSizeHint() const override { return {220, 200}; }

signals:
    /** The left button drags a shank to this flexion, 0 .. 140 degrees. */
    void kneeDragged(double kneeDeg);
    /** Double click: the simulated knees may move by themselves again. */
    void automaticRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

    double scaleFactor() const;
    QFont textFont(double pixels, bool bold = false) const;
    QStringList captionLines() const;
    double captionHeight() const;
    /** From the front a shank bends in the depth: there is no way to drag it. */
    bool canDrag() const { return dragEnabled_ && !input_.from_front; }
    void updateDrawing();
    void moveTags(double dt);
    kg_side_t legAt(const QPointF &position) const;
    void drag(const QPointF &position);
    void updateCursor(const QPointF &position);

    void paintBody(QPainter &painter) const;
    void paintStool(QPainter &painter) const;
    void paintLeg(QPainter &painter, kg_side_t side) const;
    void paintTag(QPainter &painter, kg_side_t side) const;
    void paintTexts(QPainter &painter) const;

    kg_figure2d_t figure_{};
    kg_figure2d_input_t input_{};
    kg_figure2d_drawing_t drawing_{};
    std::array<kg_landmark_t, KG_LANDMARK_COUNT> image_{};
    std::array<kg_landmark_t, KG_LANDMARK_COUNT> world_{};
    double frameTime_ = kNaN;
    double cameraKnee_[2] = {kNaN, kNaN};
    bool dragEnabled_ = false;
    kg_side_t dragged_ = KG_SIDE_NONE;
    kg_leg_drawing_t grabbed_{}; ///< The leg when it was grabbed
    double grabOffset_ = 0.0;    ///< Its angle minus the one of the pointer
    kg_vec2_t tagOffset_[2]{};   ///< Shown tags relative to their knees
    double lastStep_ = kNaN;
    bool dirty_ = true; ///< Something besides the figure's points has changed
    int paintCount_ = 0;
    QTimer timer_;
};

#endif // KG_DESKTOP_FIGURE_FIGURE2D_WIDGET_HPP
