/**
 * @file picture_view.hpp
 * @brief The camera picture, or a text while there is none.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_PICTURE_VIEW_HPP
#define KG_DESKTOP_APP_PICTURE_VIEW_HPP

#include <QWidget>

#include "device/camera_worker.hpp"

class PictureView : public QWidget {
    Q_OBJECT

public:
    explicit PictureView(QWidget *parent = nullptr);

    void setFrame(const PoseFramePtr &frame);
    /** Removes the picture and shows a text. */
    void setText(const QString &text);
    const QString &text() const { return text_; }
    /** Which camera this is, in the upper left corner; empty with only one. */
    void setCaption(const QString &caption);
    /** A line below the picture, for example "Nobody in the picture". */
    void setNote(const QString &note);

    QSize sizeHint() const override { return {320, 240}; }
    QSize minimumSizeHint() const override { return {200, 150}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    PoseFramePtr frame_; ///< Owns the pixels that are drawn
    QString text_;
    QString note_;
    QString caption_;
};

#endif // KG_DESKTOP_APP_PICTURE_VIEW_HPP
