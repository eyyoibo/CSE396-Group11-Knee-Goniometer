/**
 * @file plot_widget.cpp
 * @brief The live chart (see plot_widget.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "plot/plot_widget.hpp"

#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace {

constexpr int kRangeSteps = 20;         /**< The calm range ends on multiples of span / 20 */
constexpr double kShrinkBelow = 0.45;   /**< ... and shrinks when less than this is used  */
constexpr double kSnapPixels = 24.0;    /**< A value further from the mouse is not shown  */

std::pair<double, double> roundedOut(const std::pair<double, double> &range)
{
    const std::vector<double> ticks = chartTicks(range.first, range.second, kRangeSteps);
    if (ticks.size() < 2) {
        return range;
    }
    const double step = ticks[1] - ticks[0];
    return {std::floor(range.first / step + 1e-9) * step,
            std::ceil(range.second / step - 1e-9) * step};
}

} // namespace

std::pair<double, double> CalmRange::update(const std::pair<double, double> &needed)
{
    const auto usedOf = [&](const std::pair<double, double> &range) {
        return (needed.second - needed.first) / (range.second - range.first);
    };
    if (range_ && (needed.first < range_->first || needed.second > range_->second)) {
        range_ = roundedOut({std::min(needed.first, range_->first),
                             std::max(needed.second, range_->second)});
    }
    if (!range_ || usedOf(*range_) < kShrinkBelow) {
        range_ = roundedOut(needed);
    }
    return *range_;
}

PlotWidget::PlotWidget(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void PlotWidget::setSpec(ChartSpec spec)
{
    spec_ = std::move(spec);
    calmRange_.reset();
    update();
}

void PlotWidget::setSeriesData(int index, std::vector<double> x, std::vector<double> y)
{
    if (index < 0 || static_cast<std::size_t>(index) >= spec_.series.size()) {
        return;
    }
    ChartSeries &series = spec_.series[static_cast<std::size_t>(index)];
    series.x = std::move(x);
    series.y = std::move(y);
    update();
}

void PlotWidget::setLines(std::vector<ChartLine> lines)
{
    spec_.lines = std::move(lines);
    update();
}

void PlotWidget::setXRange(double low, double high)
{
    spec_.xRange = {low, high};
    update();
}

void PlotWidget::setYRange(std::optional<std::pair<double, double>> range)
{
    spec_.yRange = range;
    update();
}

void PlotWidget::setTheme(const ChartTheme &theme)
{
    theme_ = theme;
    update();
}

void PlotWidget::clearData()
{
    for (ChartSeries &series : spec_.series) {
        series.x.clear();
        series.y.clear();
    }
    calmRange_.reset();
    update();
}

std::pair<double, double> PlotWidget::shownYRange() const
{
    return {layout_.yMin, layout_.yMax};
}

void PlotWidget::setEmptyText(const QString &text)
{
    emptyText_ = text;
    update();
}

bool PlotWidget::isEmpty() const
{
    return std::all_of(spec_.series.begin(), spec_.series.end(), [](const ChartSeries &series) {
        return std::none_of(series.y.begin(), series.y.end(),
                            [](double value) { return std::isfinite(value); });
    });
}

void PlotWidget::paintEvent(QPaintEvent *)
{
    QElapsedTimer timer;
    timer.start();
    QPainter painter(this);
    const bool automatic = !spec_.yRange;
    if (automatic) {
        spec_.yRange = calmRange_.update(chartYRange(spec_, spec_.xRange));
    }
    layout_ = paintChart(painter, QRectF(rect()), spec_, theme_);
    if (automatic) {
        spec_.yRange.reset(); // the spec stays as the caller made it
    }
    if (!emptyText_.isEmpty() && isEmpty()) {
        painter.setPen(theme_.muted);
        painter.setFont(font());
        painter.drawText(layout_.plot, Qt::AlignCenter | Qt::TextWordWrap, emptyText_);
    }
    if (mouse_ && layout_.plot.contains(*mouse_)) {
        paintCursor(painter);
    }
    lastPaintMs_ = static_cast<double>(timer.nsecsElapsed()) / 1e6;
}

void PlotWidget::mouseMoveEvent(QMouseEvent *event)
{
    mouse_ = event->position();
    update();
}

void PlotWidget::leaveEvent(QEvent *)
{
    mouse_.reset();
    update();
}

/** A vertical line at the nearest sample and a box with the values there. */
void PlotWidget::paintCursor(QPainter &painter)
{
    struct Row {
        const ChartSeries *series;
        double x, y;
    };
    std::vector<Row> rows;
    double nearest = kSnapPixels, cursorX = 0;
    const Row *closest = nullptr;

    for (const ChartSeries &series : spec_.series) {
        double best = kSnapPixels;
        Row row = {&series, 0, 0};
        for (std::size_t i = 0; i < std::min(series.x.size(), series.y.size()); i++) {
            if (!std::isfinite(series.x[i]) || !std::isfinite(series.y[i])) {
                continue;
            }
            const QPointF at = layout_.toPixel(series.x[i], series.y[i]);
            const double distance = series.points
                                        ? std::hypot(at.x() - mouse_->x(), at.y() - mouse_->y())
                                        : std::abs(at.x() - mouse_->x());
            if (distance < best && layout_.plot.adjusted(-1, -1, 1, 1).contains(at)) {
                best = distance;
                row.x = series.x[i];
                row.y = series.y[i];
            }
        }
        if (best < kSnapPixels) {
            rows.push_back(row);
            if (best < nearest) {
                nearest = best;
                cursorX = row.x;
            }
        }
    }
    if (rows.empty()) {
        return;
    }
    closest = &rows.front();
    for (const Row &row : rows) {
        if (row.x == cursorX) {
            closest = &row;
        }
    }

    /* One decimal more than the axis: the axis says what precision matters. */
    const auto text = [](double value, double span) {
        const int decimals =
            std::clamp(2 - static_cast<int>(std::floor(std::log10(span / 4))), 0, 6);
        return QString::number(value, 'f', decimals).replace(QLatin1Char('-'), QChar(0x2212));
    };
    painter.setRenderHint(QPainter::Antialiasing);
    const double x = layout_.toPixel(closest->x, 0).x();
    painter.setPen(QPen(theme_.muted, theme_.lineScale));
    painter.drawLine(QPointF(x, layout_.plot.top()), QPointF(x, layout_.plot.bottom()));

    QFont font = this->font();
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(theme_.fontSize))));
    painter.setFont(font);
    const QFontMetricsF metrics(font);
    const double unit = theme_.fontSize, line = metrics.height();
    const QString head =
        (spec_.xLabel.isEmpty() ? QStringLiteral("x") : spec_.xLabel) + QStringLiteral(": ")
        + text(closest->x, layout_.xMax - layout_.xMin);
    std::vector<QString> texts;
    double wide = metrics.horizontalAdvance(head);
    for (const Row &row : rows) {
        const QString name = row.series->name.isEmpty() ? spec_.yLabel : row.series->name;
        texts.push_back((name.isEmpty() ? QString() : name + QStringLiteral(": "))
                        + text(row.y, layout_.yMax - layout_.yMin));
        wide = std::max(wide, 1.4 * unit + metrics.horizontalAdvance(texts.back()));
    }
    for (const Row &row : rows) {
        painter.setPen(QPen(theme_.background, 1.5 * theme_.lineScale));
        painter.setBrush(row.series->color);
        painter.drawEllipse(layout_.toPixel(row.x, row.y), 0.35 * unit, 0.35 * unit);
    }

    QRectF box(0, 0, wide + 1.4 * unit,
               line * static_cast<double>(rows.size() + 1) + 0.9 * unit);
    box.moveTopLeft({x + unit, mouse_->y() - box.height() - 0.5 * unit});
    if (box.right() > width() - 2) {
        box.moveRight(x - unit);
    }
    box.moveLeft(std::max(2.0, box.left()));
    box.moveTop(std::clamp(box.top(), 2.0, std::max(2.0, height() - box.height() - 2)));
    painter.setPen(QPen(theme_.axis, theme_.lineScale));
    painter.setBrush(theme_.background);
    painter.drawRoundedRect(box, 0.4 * unit, 0.4 * unit);

    QRectF at(box.left() + 0.7 * unit, box.top() + 0.45 * unit, wide + 1, line);
    painter.setPen(theme_.muted);
    painter.drawText(at, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, head);
    for (std::size_t i = 0; i < rows.size(); i++) {
        at.translate(0, line);
        painter.setPen(Qt::NoPen);
        painter.setBrush(rows[i].series->color);
        painter.drawRoundedRect(QRectF(at.left(), at.center().y() - 0.35 * unit, 0.7 * unit,
                                       0.7 * unit), 0.15 * unit, 0.15 * unit);
        painter.setPen(theme_.text);
        painter.drawText(at.adjusted(1.4 * unit, 0, 0, 0),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, texts[i]);
    }
}
