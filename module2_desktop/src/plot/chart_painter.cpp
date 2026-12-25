/**
 * @file chart_painter.cpp
 * @brief Draws a line chart (see chart_painter.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "plot/chart_painter.hpp"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kMarkerDiameter = 5.0;
constexpr std::size_t kManyPoints = 300;
constexpr int kCloudAlpha = 120;
constexpr int kMarkersPerPixel = 3;
constexpr qsizetype kPieceLength = 16;
constexpr double kDashGap = 0.6; /**< Gap / dash */

using Range = std::pair<double, double>;

QFont themeFont(double size, bool bold = false)
{
    QFont font = QGuiApplication::font();
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(size))));
    font.setBold(bold);
    return font;
}

/** A usable range: finite, increasing, not empty. */
Range widened(Range range)
{
    if (!std::isfinite(range.first) || !std::isfinite(range.second)) {
        return {0.0, 1.0};
    }
    if (range.first > range.second) {
        std::swap(range.first, range.second);
    }
    const double smallest = std::max(1e-9, std::abs(range.first) * 1e-9);
    if (range.second - range.first < smallest) {
        const double half = std::max(0.5, std::abs(range.first) * 1e-6);
        return {range.first - half, range.second + half};
    }
    return range;
}

Range dataXRange(const ChartSpec &spec)
{
    double low = kInfinity, high = -kInfinity;
    bool points = false;
    for (const ChartSeries &series : spec.series) {
        points = points || series.points;
        for (const double x : series.x) {
            if (std::isfinite(x)) {
                low = std::min(low, x);
                high = std::max(high, x);
            }
        }
    }
    const Range range = widened({low, high});
    /* Lines may begin at the border, markers would be cut in half. */
    const double margin = points ? 0.02 * (range.second - range.first) : 0.0;
    return {range.first - margin, range.second + margin};
}

double tickStep(const std::vector<double> &ticks)
{
    return ticks.size() > 1 ? ticks[1] - ticks[0] : 1.0;
}

/** "0.25", "-20" with a real minus sign; as many decimals as the step needs. */
QString tickText(double value, double step)
{
    const int decimals =
        std::clamp(static_cast<int>(std::ceil(-std::log10(step) - 1e-9)), 0, 9);
    if (std::abs(value) < step * 1e-6) {
        value = 0.0;
    }
    QString text = std::abs(value) >= 1e7 ? QString::number(value, 'g', 6)
                                          : QString::number(value, 'f', decimals);
    return text.replace(QLatin1Char('-'), QChar(0x2212));
}

/* ------------------------------------------------------------------ frame */

/** Everything around the data: which parts fit, and where they go. */
class Frame {
public:
    Frame(QPainter &painter, const QRectF &area, const ChartSpec &spec, const ChartTheme &theme)
        : painter_(painter), area_(area), spec_(spec), theme_(theme),
          font_(themeFont(theme.fontSize)), titleFont_(themeFont(theme.titleFontSize, true)),
          metrics_(font_, painter.device()), titleMetrics_(titleFont_, painter.device()),
          unit_(theme.fontSize)
    {
    }

    ChartLayout place()
    {
        ChartLayout layout;
        const Range x = widened(spec_.xRange ? *spec_.xRange : dataXRange(spec_));
        const Range y = widened(spec_.yRange ? *spec_.yRange : chartYRange(spec_, x));
        const double line = metrics_.height();
        QRectF plot = area_.adjusted(0.6 * unit_, 0.6 * unit_, -0.9 * unit_, -0.6 * unit_);

        showTitle_ = !spec_.title.isEmpty() && area_.height() > 14 * unit_;
        showXLabel_ = !spec_.xLabel.isEmpty() && area_.height() > 14 * unit_;
        showYLabel_ = !spec_.yLabel.isEmpty() && area_.width() > 18 * unit_
                      && area_.height() > 9 * unit_;
        const double top = plot.top();
        if (showTitle_) {
            plot.setTop(plot.top() + titleMetrics_.height() + 0.4 * unit_);
        }
        titleArea_ = QRectF(plot.left(), top, plot.width(), titleMetrics_.height());
        if (spec_.series.size() >= 2) {
            placeLegend(plot);
        }
        plot.setBottom(plot.bottom() - line - 0.4 * unit_ - (showXLabel_ ? line + 0.2 * unit_ : 0));
        if (showYLabel_) {
            plot.setLeft(plot.left() + line + 0.3 * unit_);
        }

        const int yTicks = std::clamp(static_cast<int>(plot.height() / (2.8 * unit_)), 2, 9);
        yTicks_ = chartTicks(y.first, y.second, yTicks);
        double widest = 0;
        for (const double tick : yTicks_) {
            widest = std::max(widest, width(tickText(tick, tickStep(yTicks_))));
        }
        plot.setLeft(plot.left() + widest + 0.5 * unit_);

        lineLabelWidth_ = 0;
        for (const ChartLine &reference : spec_.lines) {
            lineLabelWidth_ = std::max(lineLabelWidth_, width(reference.label));
        }
        if (lineLabelWidth_ > 0) {
            lineLabelWidth_ = std::min(lineLabelWidth_, 0.3 * area_.width());
            plot.setRight(plot.right() - lineLabelWidth_ - 0.3 * unit_);
        }
        plot.setWidth(std::max(plot.width(), 1.0));
        plot.setHeight(std::max(plot.height(), 1.0));

        const double step = tickStep(chartTicks(x.first, x.second, 8));
        const double label = std::max(width(tickText(x.first, step)),
                                      width(tickText(x.second, step)));
        xTicks_ = chartTicks(x.first, x.second,
                             std::clamp(static_cast<int>(plot.width() / (label + 2.2 * unit_)),
                                        2, 10));
        layout.plot = plot;
        layout.xMin = x.first;
        layout.xMax = x.second;
        layout.yMin = y.first;
        layout.yMax = y.second;
        return layout;
    }

    void drawBehind(const ChartLayout &layout)
    {
        const QRectF &plot = layout.plot;
        painter_.setRenderHint(QPainter::Antialiasing, false);
        painter_.setPen(QPen(theme_.grid, theme_.lineScale));
        for (const double tick : yTicks_) {
            const double y = layout.toPixel(layout.xMin, tick).y();
            painter_.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
        for (const double tick : xTicks_) {
            const double x = layout.toPixel(tick, layout.yMin).x();
            painter_.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
        painter_.setPen(QPen(theme_.axis, theme_.lineScale));
        painter_.drawLine(plot.bottomLeft(), plot.bottomRight());
        painter_.setRenderHint(QPainter::Antialiasing, true);
    }

    void drawText(const ChartLayout &layout)
    {
        const QRectF &plot = layout.plot;
        const double line = metrics_.height();

        painter_.setFont(font_);
        painter_.setPen(theme_.muted);
        for (const double tick : yTicks_) {
            const QString text = tickText(tick, tickStep(yTicks_));
            const double y = layout.toPixel(layout.xMin, tick).y();
            painter_.drawText(QRectF(plot.left() - width(text) - 0.5 * unit_, y - line / 2,
                                     width(text) + 1, line),
                              Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, text);
        }
        for (const double tick : xTicks_) {
            const QString text = tickText(tick, tickStep(xTicks_));
            const double half = width(text) / 2;
            const double x = std::clamp(layout.toPixel(tick, layout.yMin).x(),
                                        area_.left() + half, area_.right() - half);
            painter_.drawText(QRectF(x - half, plot.bottom() + 0.3 * unit_, 2 * half + 1, line),
                              Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, text);
        }
        if (showXLabel_) {
            const QRectF at(plot.left(), area_.bottom() - 0.5 * unit_ - line, plot.width(), line);
            painter_.drawText(at, Qt::AlignCenter, elided(metrics_, spec_.xLabel, at.width()));
        }
        if (showYLabel_) {
            painter_.save();
            painter_.translate(area_.left() + 0.6 * unit_, plot.center().y());
            painter_.rotate(-90);
            const QRectF at(-plot.height() / 2, 0, plot.height(), line);
            painter_.drawText(at, Qt::AlignCenter | Qt::TextDontClip,
                              elided(metrics_, spec_.yLabel, at.width()));
            painter_.restore();
        }
        if (showTitle_) {
            painter_.setFont(titleFont_);
            painter_.setPen(theme_.text);
            painter_.drawText(titleArea_, Qt::AlignLeft | Qt::AlignVCenter,
                              elided(titleMetrics_, spec_.title, titleArea_.width()));
        }
        painter_.setFont(font_);
        drawLegend();
        drawLineLabels(layout);
    }

private:
    struct LegendEntry {
        const ChartSeries *series;
        QRectF area;
        QString text;
    };

    double width(const QString &text) const { return metrics_.horizontalAdvance(text); }

    static QString elided(const QFontMetricsF &metrics, const QString &text, double width)
    {
        return metrics.elidedText(text, Qt::ElideRight, width + 0.5);
    }

    /** Rows from the left. A legend that needs too much of a small chart is left out. */
    void placeLegend(QRectF &plot)
    {
        const double row = metrics_.height() + 0.3 * unit_;
        double x = plot.left(), y = plot.top();
        swatch_ = area_.width() < 30 * unit_ ? 1.2 * unit_ : 1.8 * unit_;
        for (const ChartSeries &series : spec_.series) {
            if (series.name.isEmpty()) {
                continue;
            }
            const double before = swatch_ + 0.6 * unit_;
            const QString text =
                elided(metrics_, series.name, std::max(1.0, plot.width() - before));
            const double wide = before + width(text);
            if (x > plot.left() && x + wide > plot.right()) {
                x = plot.left();
                y += row;
            }
            legend_.push_back({&series, QRectF(x, y, wide, metrics_.height()), text});
            x += wide + 1.5 * unit_;
        }
        if (y + row - plot.top() > 0.3 * area_.height()) {
            legend_.clear();
        }
        if (!legend_.empty()) {
            plot.setTop(y + row + 0.2 * unit_);
        }
    }

    void drawLegend()
    {
        for (const LegendEntry &entry : legend_) {
            const ChartSeries &series = *entry.series;
            const double y = entry.area.center().y(), x = entry.area.left();
            if (series.points) {
                const double radius = 0.3 * unit_;
                painter_.setPen(Qt::NoPen);
                painter_.setBrush(series.color);
                painter_.drawEllipse(QPointF(x + swatch_ / 2, y), radius, radius);
                painter_.setBrush(Qt::NoBrush);
            } else {
                QPen pen(series.color, std::max(2.0, series.width) * theme_.lineScale);
                pen.setCapStyle(Qt::FlatCap);
                if (series.dashed) {
                    const double part = swatch_ / (2 + kDashGap) / pen.widthF();
                    pen.setDashPattern({part, part * kDashGap}); // two dashes
                }
                painter_.setPen(pen);
                painter_.drawLine(QPointF(x, y), QPointF(x + swatch_, y));
            }
            painter_.setPen(theme_.text);
            painter_.drawText(entry.area.adjusted(swatch_ + 0.6 * unit_, 0, 1, 0),
                              Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, entry.text);
        }
    }

    /** Labels to the right of the plot, moved apart where lines are close. */
    void drawLineLabels(const ChartLayout &layout)
    {
        struct Label {
            double y;
            QString text;
        };
        std::vector<Label> labels;
        const double line = metrics_.height();
        for (const ChartLine &reference : spec_.lines) {
            if (!reference.label.isEmpty() && reference.y >= layout.yMin
                && reference.y <= layout.yMax) {
                labels.push_back({layout.toPixel(layout.xMin, reference.y).y(), reference.label});
            }
        }
        std::sort(labels.begin(), labels.end(),
                  [](const Label &a, const Label &b) { return a.y < b.y; });
        for (std::size_t i = 1; i < labels.size(); i++) {
            const double overlap = labels[i - 1].y + line - labels[i].y;
            if (overlap > 0) {
                labels[i].y += overlap; // down ...
            }
        }
        double limit = area_.bottom() - line / 2;
        for (auto label = labels.rbegin(); label != labels.rend(); ++label) {
            label->y = std::min(label->y, limit); // ... and up again from the lower edge
            limit = label->y - line;
        }
        painter_.setPen(theme_.text);
        for (const Label &label : labels) {
            const QRectF at(layout.plot.right() + 0.4 * unit_, label.y - line / 2,
                            lineLabelWidth_ + 1, line);
            painter_.drawText(at, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip,
                              elided(metrics_, label.text, lineLabelWidth_));
        }
    }

    QPainter &painter_;
    const QRectF area_;
    const ChartSpec &spec_;
    const ChartTheme &theme_;
    const QFont font_, titleFont_;
    const QFontMetricsF metrics_, titleMetrics_;
    const double unit_; /**< Font size: every distance grows with it */
    bool showTitle_ = false, showXLabel_ = false, showYLabel_ = false;
    double lineLabelWidth_ = 0, swatch_ = 0;
    QRectF titleArea_;
    std::vector<double> xTicks_, yTicks_;
    std::vector<LegendEntry> legend_;
};

/* ------------------------------------------------------------------- data */

/** Collects the pieces of a line between two gaps and draws them. */
class LinePen {
public:
    /** @param dash Length of a dash, 0 = a solid line. */
    LinePen(QPainter &painter, const ChartLayout &layout, double pixel, bool reduce, double dot,
            double dash)
        : painter_(painter), layout_(layout), pixel_(pixel), reduce_(reduce), dot_(dot),
          dash_(dash)
    {
    }

    void add(double x, double y)
    {
        /* Far outside the picture a line only costs time. */
        QPointF point = layout_.toPixel(x, y);
        const double margin = 10.0 * layout_.plot.height();
        point.setY(std::clamp(point.y(), layout_.plot.top() - margin,
                              layout_.plot.bottom() + margin));
        if (!reduce_) {
            line_.append(point);
            return;
        }
        const double column = std::floor(point.x() / pixel_);
        if (count_ > 0 && column != column_) {
            flushColumn();
        }
        if (count_ == 0) {
            column_ = column;
            first_ = low_ = high_ = point;
            lowIndex_ = highIndex_ = 0;
        } else if (point.y() < low_.y()) {
            low_ = point;
            lowIndex_ = count_;
        } else if (point.y() > high_.y()) {
            high_ = point;
            highIndex_ = count_;
        }
        last_ = point;
        count_++;
    }

    void gap()
    {
        flushColumn();
        if (line_.size() == 1) { // a single value between two gaps would be invisible
            const QPen pen = painter_.pen();
            painter_.setPen(Qt::NoPen);
            painter_.setBrush(pen.color());
            painter_.drawEllipse(line_[0], dot_, dot_);
            painter_.setBrush(Qt::NoBrush);
            painter_.setPen(pen);
        } else if (line_.size() > 1) {
            if (dash_ > 0) {
                drawDashes();
            } else {
                drawPieces(line_);
            }
        }
        line_.clear();
    }

private:
    /** The time of a stroke grows faster than its length, so it is cut in short pieces. */
    void drawPieces(const QPolygonF &line)
    {
        for (qsizetype i = 0; i + 1 < line.size(); i += kPieceLength) {
            painter_.drawPolyline(line.constData() + i,
                                  static_cast<int>(std::min(kPieceLength + 1, line.size() - i)));
        }
    }

    /** Dashes along the line, each one a short piece; much faster than a dashed pen. */
    void drawDashes()
    {
        QPolygonF piece{line_[0]};
        bool on = true;
        double left = dash_;
        for (qsizetype i = 1; i < line_.size(); i++) {
            QPointF from = line_[i - 1];
            const QPointF to = line_[i];
            double length = std::hypot(to.x() - from.x(), to.y() - from.y());
            while (length > left) {
                from += (to - from) * (left / length);
                length -= left;
                if (on) {
                    piece.append(from);
                    drawPieces(piece);
                }
                piece = {from};
                on = !on;
                left = on ? dash_ : dash_ * kDashGap;
            }
            left -= length;
            piece.append(to);
        }
        if (on && piece.size() > 1) {
            drawPieces(piece);
        }
    }

    /** First, lowest, highest and last point of one pixel column, in order. */
    void flushColumn()
    {
        if (count_ == 0) {
            return;
        }
        line_.append(first_);
        const bool lowFirst = lowIndex_ < highIndex_;
        appendNew(lowFirst ? low_ : high_);
        appendNew(lowFirst ? high_ : low_);
        appendNew(last_);
        count_ = 0;
    }

    void appendNew(const QPointF &point)
    {
        if (line_.last() != point) {
            line_.append(point);
        }
    }

    QPainter &painter_;
    const ChartLayout &layout_;
    const double pixel_;
    const bool reduce_;
    const double dot_, dash_;
    QPolygonF line_;
    double column_ = 0;
    std::size_t count_ = 0, lowIndex_ = 0, highIndex_ = 0;
    QPointF first_, low_, high_, last_;
};

void drawSeriesLine(QPainter &painter, const ChartLayout &layout, const ChartSeries &series,
                    double lineScale, double pixel)
{
    const std::size_t count = std::min(series.x.size(), series.y.size());
    const auto inside = std::count_if(series.x.begin(), series.x.end(), [&](double x) {
        return x >= layout.xMin && x <= layout.xMax;
    });
    const double width = series.width * lineScale;
    QPen pen(series.color, width);
    pen.setJoinStyle(Qt::BevelJoin); // miters make spikes in noisy data
    pen.setCapStyle(series.dashed ? Qt::FlatCap : Qt::RoundCap); // round: no notch between pieces
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    LinePen line(painter, layout, pixel,
                 static_cast<double>(inside) * pixel > 2 * layout.plot.width(),
                 std::max(width, 1.2 * lineScale), series.dashed ? 4 * width : 0);
    /* Where the segment from a to b crosses the vertical line at x. */
    const auto crossing = [&](std::size_t a, std::size_t b, double x) {
        const double k = (x - series.x[a]) / (series.x[b] - series.x[a]);
        line.add(x, series.y[a] + k * (series.y[b] - series.y[a]));
    };
    const auto isIn = [&](double x) { return x >= layout.xMin && x <= layout.xMax; };
    bool previous = false; // the point before this one is a valid value
    for (std::size_t i = 0; i < count; i++) {
        const double x = series.x[i];
        if (!std::isfinite(x) || !std::isfinite(series.y[i])) {
            line.gap();
            previous = false;
            continue;
        }
        const bool wasIn = previous && isIn(series.x[i - 1]);
        if (isIn(x)) {
            if (previous && !wasIn) {
                crossing(i - 1, i, series.x[i - 1] < layout.xMin ? layout.xMin : layout.xMax);
            }
            line.add(x, series.y[i]);
        } else if (wasIn) {
            crossing(i - 1, i, x < layout.xMin ? layout.xMin : layout.xMax);
            line.gap();
        } else if (previous && (series.x[i - 1] < layout.xMin) != (x < layout.xMin)) {
            const bool rising = x > series.x[i - 1];
            crossing(i - 1, i, rising ? layout.xMin : layout.xMax);
            crossing(i - 1, i, rising ? layout.xMax : layout.xMin);
            line.gap();
        }
        previous = true;
    }
    line.gap();
}

/** Markers. Where hundreds lie on one another only a few are drawn. */
void drawSeriesPoints(QPainter &painter, const ChartLayout &layout, const ChartSeries &series,
                      double lineScale, double pixel)
{
    const std::size_t count = std::min(series.x.size(), series.y.size());
    const int columns = static_cast<int>(layout.plot.width() / pixel) + 1;
    const int rows = static_cast<int>(layout.plot.height() / pixel) + 1;
    std::vector<std::uint8_t> used(static_cast<std::size_t>(columns)
                                   * static_cast<std::size_t>(rows));
    const double radius = kMarkerDiameter / 2 * lineScale;
    QColor color = series.color;
    if (count > kManyPoints && color.alpha() == 255) {
        color.setAlpha(kCloudAlpha);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    for (std::size_t i = 0; i < count; i++) {
        const double x = series.x[i], y = series.y[i];
        if (!(x >= layout.xMin && x <= layout.xMax && y >= layout.yMin && y <= layout.yMax)) {
            continue; // NaN too
        }
        const QPointF point = layout.toPixel(x, y);
        const int column = static_cast<int>((point.x() - layout.plot.left()) / pixel);
        const int row = static_cast<int>((point.y() - layout.plot.top()) / pixel);
        std::uint8_t &markers = used[static_cast<std::size_t>(row) * columns + column];
        if (markers < kMarkersPerPixel) {
            markers++;
            painter.drawEllipse(point, radius, radius);
        }
    }
    painter.setBrush(Qt::NoBrush);
}

void drawReferenceLines(QPainter &painter, const ChartLayout &layout, const ChartSpec &spec,
                        double lineScale)
{
    for (const ChartLine &reference : spec.lines) {
        if (!(reference.y >= layout.yMin && reference.y <= layout.yMax)) {
            continue;
        }
        QPen pen(reference.color, 1.5 * lineScale);
        pen.setCapStyle(Qt::FlatCap);
        if (reference.dashed) {
            pen.setDashPattern({5, 4});
        }
        painter.setPen(pen);
        const double y = layout.toPixel(layout.xMin, reference.y).y();
        painter.drawLine(QPointF(layout.plot.left(), y), QPointF(layout.plot.right(), y));
    }
}

} // namespace

/* --------------------------------------------------------------- interface */

ChartTheme ChartTheme::screen()
{
    ChartTheme theme;
    theme.background = QColor(0x16, 0x1B, 0x20);
    theme.grid = QColor(0x2B, 0x34, 0x3B);
    theme.axis = QColor(0x4A, 0x55, 0x5E);
    theme.text = QColor(0xC9, 0xD1, 0xD6);
    theme.muted = QColor(0x8B, 0x97, 0x9F);
    return theme;
}

ChartTheme ChartTheme::print()
{
    ChartTheme theme;
    theme.background = Qt::white;
    theme.grid = QColor(0xE1, 0xE5, 0xE8);
    theme.axis = QColor(0x8A, 0x94, 0x9B);
    theme.text = QColor(0x1B, 0x21, 0x26);
    theme.muted = QColor(0x4F, 0x5A, 0x62);
    return theme;
}

ChartTheme ChartTheme::scaled(double factor) const
{
    ChartTheme theme = *this;
    theme.fontSize *= factor;
    theme.titleFontSize *= factor;
    theme.lineScale *= factor;
    return theme;
}

QPointF ChartLayout::toPixel(double x, double y) const
{
    return {plot.left() + (x - xMin) / (xMax - xMin) * plot.width(),
            plot.bottom() - (y - yMin) / (yMax - yMin) * plot.height()};
}

double ChartLayout::xAt(double pixel) const
{
    return xMin + (pixel - plot.left()) / plot.width() * (xMax - xMin);
}

std::vector<double> chartTicks(double low, double high, int maxTicks)
{
    std::vector<double> ticks;
    if (!std::isfinite(low) || !std::isfinite(high) || !(high > low) || maxTicks < 1) {
        return ticks;
    }
    const double raw = (high - low) / maxTicks;
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    double step = 10 * power;
    for (const double factor : {1.0, 2.0, 5.0}) {
        if (factor * power >= raw * (1 - 1e-9)) {
            step = factor * power;
            break;
        }
    }
    const double first = std::ceil(low / step - 1e-9), last = std::floor(high / step + 1e-9);
    for (double i = first; i <= last; i++) {
        ticks.push_back(i * step);
    }
    return ticks;
}

std::pair<double, double> chartYRange(const ChartSpec &spec,
                                      const std::optional<std::pair<double, double>> &xRange)
{
    double low = kInfinity, high = -kInfinity;
    const auto include = [&](double y) {
        if (std::isfinite(y)) {
            low = std::min(low, y);
            high = std::max(high, y);
        }
    };
    for (const ChartSeries &series : spec.series) {
        for (std::size_t i = 0; i < std::min(series.x.size(), series.y.size()); i++) {
            if (std::isfinite(series.x[i])
                && (!xRange || (series.x[i] >= xRange->first && series.x[i] <= xRange->second))) {
                include(series.y[i]);
            }
        }
    }
    for (const ChartLine &line : spec.lines) {
        include(line.y);
    }
    const Range range = widened({low, high});
    const double margin = std::isfinite(low) ? 0.04 * (range.second - range.first) : 0.0;
    return {range.first - margin, range.second + margin};
}

ChartLayout paintChart(QPainter &painter, const QRectF &area, const ChartSpec &spec,
                       const ChartTheme &theme)
{
    painter.save();
    painter.fillRect(area, theme.background);
    if (area.width() < 4 || area.height() < 4) {
        painter.restore();
        return {};
    }
    painter.setClipRect(area, Qt::IntersectClip);

    Frame frame(painter, area, spec, theme);
    const ChartLayout layout = frame.place();
    frame.drawBehind(layout);

    /* One device pixel in the units of the painter; fine detail beyond that is lost. */
    const QTransform device = painter.deviceTransform();
    const double scale = std::hypot(device.m11(), device.m12());
    const double pixel = std::max(1.0 / std::max(scale, 1e-6), layout.plot.width() / 4000);
    painter.save();
    const double edge = theme.lineScale; // a line on the border keeps its full width
    painter.setClipRect(layout.plot.adjusted(-edge, -edge, edge, edge), Qt::IntersectClip);
    for (const ChartSeries &series : spec.series) {
        if (series.points) {
            drawSeriesPoints(painter, layout, series, theme.lineScale, pixel);
        }
    }
    drawReferenceLines(painter, layout, spec, theme.lineScale);
    for (const ChartSeries &series : spec.series) {
        if (!series.points) {
            drawSeriesLine(painter, layout, series, theme.lineScale, pixel);
        }
    }
    painter.restore();
    frame.drawText(layout);
    painter.restore();
    return layout;
}
