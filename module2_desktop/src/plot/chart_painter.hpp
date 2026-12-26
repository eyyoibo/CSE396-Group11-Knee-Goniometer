/**
 * @file chart_painter.hpp
 * @brief Draws one line chart with a QPainter: on the screen, in a picture or
 * in a PDF.
 *
 * The painter keeps no state, so a chart in an exported report looks the same
 * as the chart in the window. Only the theme differs.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_PLOT_CHART_PAINTER_HPP
#define KG_DESKTOP_PLOT_CHART_PAINTER_HPP

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <optional>
#include <utility>
#include <vector>

class QPainter;

/** One line. x must not decrease; a NaN in x or y breaks the line. */
struct ChartSeries {
    QString name;
    QColor color;
    bool dashed = false;
    double width = 2;
    bool points = false; /**< Markers instead of a line. x may be in any order. */
    std::vector<double> x, y;
};

/** A horizontal reference line with its label at the right end. */
struct ChartLine {
    double y;
    QString label;
    QColor color;
    bool dashed;
};

struct ChartSpec {
    QString title, xLabel, yLabel;
    std::vector<ChartSeries> series;
    std::vector<ChartLine> lines;
    std::optional<std::pair<double, double>> xRange, yRange; /**< Empty: from the data. */
};

/** Colours and sizes. Lengths are in the units of the painter. */
struct ChartTheme {
    QColor background, grid, axis, text, muted;
    double fontSize = 12;      /**< Tick labels, axis titles, legend. Pixels. */
    double titleFontSize = 14; /**< Pixels. */
    double lineScale = 1;      /**< Factor for all line widths and markers. */

    static ChartTheme screen(); /**< Dark, for the window. */
    static ChartTheme print();  /**< White paper. */
    /** The same theme with fonts and lines enlarged by @p factor, for big pictures. */
    ChartTheme scaled(double factor) const;
};

/** The colours of the measured signals, equal in every chart. */
namespace chart_colors {
inline const QColor left{0x1A, 0xA3, 0xD9};
inline const QColor right{0xD9, 0x82, 0x2B};
inline const QColor camera{0xE0, 0x50, 0x8C}; /**< Drawn dashed. */
inline const QColor camera2{0x7D, 0x6B, 0xE8}; /**< The second camera, dashed too. */
} // namespace chart_colors

/** Where the data are on the paper: for a crosshair on top of the chart. */
struct ChartLayout {
    QRectF plot; /**< The data area. */
    double xMin = 0, xMax = 1, yMin = 0, yMax = 1;

    QPointF toPixel(double x, double y) const;
    double xAt(double pixel) const;
};

/** Tick values inside [low, high] with a step of 1, 2 or 5 times a power of ten. */
std::vector<double> chartTicks(double low, double high, int maxTicks);

/** Smallest and largest finite y of all series and lines, with a small margin.
 *  Points outside @p xRange do not count. */
std::pair<double, double>
chartYRange(const ChartSpec &spec,
            const std::optional<std::pair<double, double>> &xRange = std::nullopt);

/** Draws the chart into @p area and returns where the data went. */
ChartLayout paintChart(QPainter &painter, const QRectF &area, const ChartSpec &spec,
                       const ChartTheme &theme);

#endif /* KG_DESKTOP_PLOT_CHART_PAINTER_HPP */
