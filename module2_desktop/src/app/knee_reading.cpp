/**
 * @file knee_reading.cpp
 * @brief See knee_reading.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/knee_reading.hpp"

#include <QLabel>
#include <QLocale>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

#include "app/theme.hpp"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kNumberPixels = 28;

/** Without "-0", which a tiny negative angle would give. */
QString number(double value, int decimals)
{
    const double scale = std::pow(10.0, decimals);
    return QLocale::c().toString(std::round(value * scale) / scale + 0.0, 'f', decimals);
}

} // namespace

KneeReading::KneeReading(const QString &name, const QColor &color, QWidget *parent)
    : QWidget(parent), angleText_(new QLabel), rangeText_(new QLabel), lowest_(kNaN), highest_(kNaN)
{
    auto *title = new QLabel(name);
    auto *layout = new QVBoxLayout(this);
    QFont big = angleText_->font();

    theme::setTextColor(title, color);
    big.setPixelSize(kNumberPixels);
    big.setWeight(QFont::DemiBold);
    // Digits of one width, so the number does not jump about while it changes.
    big.setFeature("tnum", 1);
    angleText_->setFont(big);
    angleText_->setMinimumWidth(QFontMetrics(big).horizontalAdvance(QStringLiteral("188.8°")));
    rangeText_->setProperty("role", "muted");
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(title);
    layout->addWidget(angleText_);
    layout->addWidget(rangeText_);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setToolTip(tr("Knee flexion from the encoder. Below it the smallest and the largest angle\n"
                  "since the last Zero or since connecting."));
    setAccessibleName(name);
    clearReading();
}

void KneeReading::setReading(double angle)
{
    angleText_->setText(std::isfinite(angle) ? number(angle, 1) + QChar(0x00B0)
                                             : QString(QChar(0x2013)));
    if (std::isfinite(angle)) {
        lowest_ = std::isfinite(lowest_) ? std::min(lowest_, angle) : angle;
        highest_ = std::isfinite(highest_) ? std::max(highest_, angle) : angle;
    }
    showRange();
}

void KneeReading::clearReading()
{
    resetRange();
    setReading(kNaN);
}

void KneeReading::resetRange()
{
    lowest_ = highest_ = kNaN;
    showRange();
}

void KneeReading::showRange()
{
    rangeText_->setText(std::isfinite(lowest_) ? tr("%1 to %2%3")
                                                     .arg(number(lowest_, 0), number(highest_, 0),
                                                          QChar(0x00B0))
                                               : QStringLiteral(" "));
}
