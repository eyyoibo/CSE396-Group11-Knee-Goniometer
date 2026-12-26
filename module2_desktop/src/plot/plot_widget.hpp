/**
 * @file plot_widget.hpp
 * @brief A live chart: paintChart() in a widget, with a calm y axis and a value
 * box under the mouse.
 *
 * New data only marks the widget for repainting, so several calls between two
 * frames cost one repaint, and a hidden chart costs nothing.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_PLOT_PLOT_WIDGET_HPP
#define KG_DESKTOP_PLOT_PLOT_WIDGET_HPP

#include <QWidget>
#include <optional>
#include <utility>
#include <vector>

#include "plot/chart_painter.hpp"

/**
 * An automatic axis range that does not flicker: it grows at once when the data
 * leave it, and shrinks only when they fill less than half of it.
 */
class CalmRange {
public:
    /** @param needed Range of the data; returns the range to show, on round numbers. */
    std::pair<double, double> update(const std::pair<double, double> &needed);
    void reset() { range_.reset(); }

private:
    std::optional<std::pair<double, double>> range_;
};

class PlotWidget : public QWidget {
    Q_OBJECT

public:
    explicit PlotWidget(QWidget *parent = nullptr);

    /** Replaces everything. A yRange in the spec is kept fixed. */
    void setSpec(ChartSpec spec);
    const ChartSpec &spec() const { return spec_; }

    /** x and y must have the same length; an index without a series is ignored. */
    void setSeriesData(int index, std::vector<double> x, std::vector<double> y);
    void setLines(std::vector<ChartLine> lines);
    void setXRange(double low, double high);
    /** Empty: automatic. */
    void setYRange(std::optional<std::pair<double, double>> range);
    void setTheme(const ChartTheme &theme);
    /** Shown in the middle while no series has a value: what is missing. */
    void setEmptyText(const QString &text);
    /** Removes the data and forgets the automatic y range. */
    void clearData();

    /** Duration of the last repaint, for measurements. */
    double lastPaintMs() const { return lastPaintMs_; }
    /** The y range of the last repaint. */
    std::pair<double, double> shownYRange() const;

    QSize sizeHint() const override { return {640, 320}; }
    QSize minimumSizeHint() const override { return {160, 100}; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void paintCursor(QPainter &painter);
    bool isEmpty() const;

    ChartSpec spec_;
    ChartTheme theme_ = ChartTheme::screen();
    ChartLayout layout_;
    CalmRange calmRange_;
    QString emptyText_;
    std::optional<QPointF> mouse_;
    double lastPaintMs_ = 0;
};

#endif /* KG_DESKTOP_PLOT_PLOT_WIDGET_HPP */
