/**
 * @file knee_gauge.cpp
 * @brief See knee_gauge.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/knee_gauge.hpp"

#include <QLocale>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <limits>

#include "app/theme.hpp"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kScaleEnd = 150.0; // degrees shown on the scale
constexpr double kPi = 3.14159265358979323846;

/** The thigh points up; a straight leg points down and flexion turns it to the left. */
QPointF onScale(const QPointF &centre, double radius, double flexion)
{
    const double a = flexion * kPi / 180.0;
    return centre + QPointF(-std::sin(a) * radius, std::cos(a) * radius);
}

double clampToScale(double angle)
{
    return std::clamp(angle, -5.0, kScaleEnd);
}

} // namespace

KneeGauge::KneeGauge(const QString &name, const QColor &color, QWidget *parent)
    : QWidget(parent), name_(name), color_(color), angle_(kNaN), lowest_(kNaN), highest_(kNaN)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setToolTip(tr("Knee flexion from the encoder. The coloured band is the range reached\n"
                  "since the last Zero or since connecting."));
    setAccessibleName(name);
}

void KneeGauge::setReading(double angle, qint64 counts)
{
    angle_ = angle;
    counts_ = tr("%1 counts").arg(QLocale::c().toString(counts));
    if (std::isfinite(angle)) {
        lowest_ = std::isfinite(lowest_) ? std::min(lowest_, angle) : angle;
        highest_ = std::isfinite(highest_) ? std::max(highest_, angle) : angle;
    }
    update();
}

void KneeGauge::clearReading()
{
    angle_ = kNaN;
    counts_.clear();
    resetRange();
}

void KneeGauge::resetRange()
{
    lowest_ = highest_ = kNaN;
    update();
}

void KneeGauge::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const double h = height();
    const double radius = std::min(h * 0.40, width() * 0.24);
    const QPointF pivot(radius + 14, h * 0.50);
    const QRectF circle(pivot.x() - radius, pivot.y() - radius, 2 * radius, 2 * radius);

    // Qt measures arcs from 3 o'clock, counter-clockwise; 0 degrees of flexion is 6 o'clock
    // and flexion runs clockwise from there.
    const auto arc = [&](double from, double to) {
        p.drawArc(circle, int(std::lround((270.0 - from) * 16)), int(std::lround((from - to) * 16)));
    };
    p.setPen(QPen(theme::line, 5, Qt::SolidLine, Qt::FlatCap));
    arc(0, kScaleEnd);
    if (std::isfinite(lowest_) && highest_ - lowest_ > 0.5) {
        QColor band = color_;
        band.setAlphaF(0.55f);
        p.setPen(QPen(band, 5, Qt::SolidLine, Qt::FlatCap));
        arc(clampToScale(lowest_), clampToScale(highest_));
    }
    p.setPen(QPen(theme::muted, 1));
    for (int deg = 0; deg <= int(kScaleEnd); deg += 10) {
        const double inner = radius - (deg % 30 == 0 ? 9 : 6);
        p.drawLine(onScale(pivot, inner, deg), onScale(pivot, radius - 3, deg));
    }

    p.setPen(QPen(theme::muted, 5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(pivot, pivot - QPointF(0, radius * 0.92));
    if (std::isfinite(angle_)) {
        p.setPen(QPen(color_, 5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(pivot, onScale(pivot, radius * 0.92, clampToScale(angle_)));
    }
    p.setPen(QPen(theme::panel, 2));
    p.setBrush(theme::text);
    p.drawEllipse(pivot, 5, 5);

    const double left = pivot.x() + radius + 14;
    const QRectF textArea(left, 0, width() - left - 6, h);
    QFont small = font();
    QFont big = font();
    big.setPixelSize(std::clamp(int(std::min(h * 0.27, textArea.width() * 0.27)), 20, 44));
    big.setWeight(QFont::DemiBold);
    const double bigHeight = QFontMetricsF(big).height();
    const double smallHeight = QFontMetricsF(small).height();
    double y = (h - bigHeight - 3 * smallHeight) / 2;
    const auto line = [&](const QFont &f, const QColor &c, double rowHeight, const QString &text) {
        p.setFont(f);
        p.setPen(c);
        p.drawText(QRectF(textArea.left(), y, textArea.width(), rowHeight),
                   Qt::AlignLeft | Qt::AlignVCenter, text);
        y += rowHeight;
    };
    line(small, theme::text, smallHeight, name_);
    line(big, theme::text, bigHeight,
         std::isfinite(angle_) ? QLocale::c().toString(angle_, 'f', 1) + QChar(0x00B0)
                                : QString(QChar(0x2013)));
    line(small, theme::muted, smallHeight,
         std::isfinite(lowest_) ? tr("%1 to %2%3")
                                       .arg(lowest_, 0, 'f', 0)
                                       .arg(highest_, 0, 'f', 0)
                                       .arg(QChar(0x00B0))
                                 : QString());
    line(small, theme::muted, smallHeight, counts_);
}
