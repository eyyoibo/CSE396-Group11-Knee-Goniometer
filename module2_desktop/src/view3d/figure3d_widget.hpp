/**
 * @file figure3d_widget.hpp
 * @brief The person in 3D, seen from the side.
 *
 * Shows a pose (kg_side_angles_t) on the character of module2_desktop/assets, the
 * knee angles beside the knees and, as a transparent leg, the knee angle that the
 * camera measures. The view is fixed: the mouse wheel zooms towards the knees and a
 * double click shows the whole person again.
 *
 * It needs OpenGL 3.3 (or OpenGL ES 3.0). Without it, or without a usable character
 * file, available() is false and the widget only shows the reason; the program goes
 * on with the 2D figure. A window should ask supported() before it adds the widget:
 * without OpenGL, Qt may fail to show a window that contains one.
 *
 * Several can be shown at the same time. With Qt::AA_ShareOpenGLContexts, set before the
 * QApplication, all but the first one start much faster.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#pragma once

#include <QImage>
#include <QOpenGLWidget>
#include <QString>
#include <QSurfaceFormat>
#include <QVariantAnimation>
#include <limits>

#include "kg/body.h"
#include "kg/side_pose.h"
#include "view3d/character_model.h"
#include "view3d/figure_rig.h"
#include "view3d/scene_renderer.hpp"
#include "view3d/side_camera.h"

class QLabel;
class QPainter;

class Figure3DWidget : public QOpenGLWidget
{
    Q_OBJECT

public:
    /** @param characterFile Path of character.kgm; a Qt resource works as well. */
    explicit Figure3DWidget(const QString &characterFile, QWidget *parent = nullptr);
    ~Figure3DWidget() override;

    /** True if this computer can show the 3D figure; @p why receives the reason if not. */
    static bool supported(QString *why = nullptr);

    /** The OpenGL format of the widget, also useful as QSurfaceFormat::setDefaultFormat()
     *  before the application is created. */
    static QSurfaceFormat requiredFormat();

    bool available() const { return error_.isEmpty(); }
    QString errorText() const { return error_; }

    kg_side_t nearSide() const { return nearSide_; }
    double zoom() const { return zoom_; }
    bool fromFront() const { return front_; }

    QSize sizeHint() const override { return QSize(460, 560); }
    QSize minimumSizeHint() const override { return QSize(260, 220); }

public slots:
    void setPose(const kg_side_angles_t &angles);
    /** The camera's angles of the knees, drawn as transparent legs; NaN = none. */
    void setCameraKnees(double leftDeg, double rightDeg);
    /** The numbers beside the knees; NaN hides the label and the arc of that knee. */
    void setKneeLabels(double leftDeg, double rightDeg);
    /** The leg nearer to the camera: with KG_RIGHT the person looks to the right. */
    void setNearSide(kg_side_t side);
    void setSitting(bool sitting);
    /** True: the camera goes round to the front of the person; false: back to the side. */
    void setFromFront(bool front);
    /** A line of text at the bottom of the picture; empty = none. */
    void setMessage(const QString &text);
    void resetView();

signals:
    /** The graphics card refused to work after all: available() is now false. */
    void becameUnavailable(const QString &reason);

protected:
    void initializeGL() override;
    void paintGL() override;
    void wheelEvent(QWheelEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    /** Everything that depends on the side the person is seen from. */
    struct Picture {
        SceneView view;
        QPointF hip[2];
        QPointF knee[2];
        QPointF ankle[2];
        double metre = 0.0; ///< Pixels
        bool front = false; ///< Nearer to the view from the front
    };

    void loadCharacter(const QString &file);
    void fail(const QString &reason);
    void releaseGL();
    void setZoom(double zoom);
    Picture picture(kg_side_t nearSide, const kg_rig_pose_t &pose,
                    const kg_rig_pose_t *cameraPose) const;
    void paintOverlay(QPainter &painter, const Picture &picture, double opacity);
    void paintArc(QPainter &painter, const Picture &picture, int side) const;
    void paintLabels(QPainter &painter, const Picture &picture);
    void paintMessage(QPainter &painter) const;

    kg_character_model_t model_{};
    kg_rig_t rig_{};
    SceneRenderer renderer_;
    QString error_;
    QLabel *notice_ = nullptr;

    QImage labels_; ///< Arcs and labels, laid over the 3D picture

    kg_side_angles_t angles_{};
    double cameraKnee_[2] = {std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::quiet_NaN()};
    double label_[2] = {std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::quiet_NaN()};
    kg_side_t nearSide_ = KG_RIGHT;
    kg_side_t oldSide_ = KG_RIGHT;
    kg_side_t upperLabel_ = KG_LEFT;
    bool sitting_ = false;
    bool front_ = false;
    double zoom_ = 1.0;
    QString message_;
    QVariantAnimation sideChange_;   ///< 0 = the old side, 1 = the new one
    QVariantAnimation sitDown_;      ///< 0 = standing, 1 = on the stool
    QVariantAnimation turn_;         ///< 0 = at the old place of the camera, 1 = at the new one
    QVariantAnimation labelChange_;  ///< Labels that changed places appear again softly
};
