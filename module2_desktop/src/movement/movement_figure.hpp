/**
 * @file movement_figure.hpp
 * @brief The small figure of the movement window: repeats a movement at its own
 * tempo, or shows a person live.
 *
 * It is the 3D figure if the computer can show it, otherwise a drawn one. Both are
 * seen from the side and get the same pose, so any movement looks right.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_MOVEMENT_FIGURE_HPP
#define KG_DESKTOP_MOVEMENT_MOVEMENT_FIGURE_HPP

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <optional>

#include "kg/movement.h"

class Figure3DWidget;
class QLabel;
class QStackedLayout;
class QToolButton;

/** A drawn person from the side, for computers without OpenGL. */
class PoseWidget : public QWidget {
    Q_OBJECT

public:
    explicit PoseWidget(QWidget *parent = nullptr);

    void setPose(const kg_side_angles_t &pose);
    void setKneeLabels(double left, double right);
    void setNearSide(kg_side_t side);
    void setMessage(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    kg_side_angles_t pose_{};
    double label_[2];
    kg_side_t near_ = KG_RIGHT;
    QString message_;
};

class MovementFigure : public QWidget {
    Q_OBJECT

public:
    /** @param controls Pause and half speed below the picture. */
    MovementFigure(const QString &title, const QString &characterFile, bool controls,
                   QWidget *parent = nullptr);

    /** Repeats this movement from its start. */
    void play(const kg_movement_t &movement);
    /** The person now; NaN hides the number of a knee. */
    void showPose(const kg_side_angles_t &pose, const double kneeDeg[2]);
    /** Standing, with a text. */
    void showNobody(const QString &text);
    /** The side the figure is seen from, like in @p movement. */
    void setViewLike(const kg_movement_t &movement);
    void setTitle(const QString &title);

    bool is3D() const;
    bool isPlaying() const { return timer_.isActive(); }
    /** 0 .. 1 of the movement that is shown. */
    double fraction() const { return fraction_; }

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void useDrawing();
    void step();
    void apply(const kg_side_angles_t &pose, double left, double right, const QString &message);
    void updateTimer();

    QLabel *title_;
    QStackedLayout *stack_;
    Figure3DWidget *figure3D_ = nullptr;
    PoseWidget *drawing_;
    QToolButton *pause_ = nullptr;
    QToolButton *slow_ = nullptr;
    std::optional<kg_movement_t> movement_;
    QTimer timer_;
    QElapsedTimer clock_;
    double time_ = 0.0; ///< Seconds in the movement and the pause after it
    double fraction_ = 0.0;
};

#endif // KG_DESKTOP_MOVEMENT_MOVEMENT_FIGURE_HPP
