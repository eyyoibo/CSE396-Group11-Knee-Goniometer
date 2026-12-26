/**
 * @file picture_view.cpp
 * @brief See picture_view.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/picture_view.hpp"

#include <QPainter>

#include "app/theme.hpp"

PictureView::PictureView(QWidget *parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(tr("Camera picture"));
}

void PictureView::setFrame(const PoseFramePtr &frame)
{
    frame_ = frame;
    text_ = frame && frame->preview.rgb.empty() ? tr("The simulated camera has no picture.")
                                                : QString();
    update();
}

void PictureView::setText(const QString &text)
{
    frame_.reset();
    note_.clear();
    text_ = text;
    update();
}

void PictureView::setCaption(const QString &caption)
{
    if (caption != caption_) {
        caption_ = caption;
        update();
    }
}

void PictureView::setNote(const QString &note)
{
    if (note != note_) {
        note_ = note;
        update();
    }
}

void PictureView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QRect noteArea = rect();

    p.fillRect(rect(), theme::stage);
    if (text_.isEmpty() && frame_) {
        const kg_vision::PreviewImage &picture = frame_->preview;
        const QImage image(picture.rgb.data(), picture.width, picture.height, picture.width * 3,
                           QImage::Format_RGB888);
        QRect target(QPoint(), image.size().scaled(size(), Qt::KeepAspectRatio));
        target.moveCenter(rect().center());
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(target, image);
        noteArea = target;
    } else {
        p.setPen(theme::muted);
        p.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap, text_);
    }
    if (!caption_.isEmpty()) {
        const QRect line = p.fontMetrics()
                               .boundingRect(noteArea, Qt::AlignLeft | Qt::AlignTop, caption_)
                               .adjusted(0, 0, 12, 6);
        QColor back = theme::stage;
        back.setAlpha(210);
        p.fillRect(line, back);
        p.setPen(theme::text);
        p.drawText(line, Qt::AlignCenter, caption_);
    }
    if (!note_.isEmpty()) {
        const QRect lines = p.fontMetrics().boundingRect(
            noteArea.adjusted(6, 0, -6, 0), Qt::AlignCenter | Qt::TextWordWrap, note_);
        noteArea.setTop(noteArea.bottom() - lines.height() - 9);
        QColor back = theme::stage;
        back.setAlpha(210);
        p.fillRect(noteArea, back);
        p.setPen(theme::text);
        p.drawText(noteArea.adjusted(6, 0, -6, 0), Qt::AlignCenter | Qt::TextWordWrap, note_);
    }
}
