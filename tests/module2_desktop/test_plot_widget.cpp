/**
 * @file test_plot_widget.cpp
 * @brief The live chart: calm axis, value box, no work while hidden, and the
 * time of one repaint.
 *
 * With KG_PLOT_DIR set the pictures are saved there, to be looked at.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QApplication>
#include <QMouseEvent>
#include <QPixmap>
#include <algorithm>
#include <cmath>
#include <random>

#include "kg_test.h"
#include "plot/plot_widget.hpp"

namespace {

class CountingPlot : public PlotWidget {
public:
    int paints = 0;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        paints++;
        PlotWidget::paintEvent(event);
    }
};

void save(QWidget &widget, const char *name)
{
    const QString folder = qEnvironmentVariable("KG_PLOT_DIR");
    if (!folder.isEmpty()) {
        CHECK(widget.grab().save(folder + QLatin1Char('/') + QLatin1String(name) + ".png"));
    }
}

ChartSpec fiveSeries()
{
    ChartSpec spec;
    spec.title = "Knee angle";
    spec.xLabel = "Time (s)";
    spec.yLabel = "Angle (°)";
    spec.series = {{"Encoder left", chart_colors::left, false, 2, false, {}, {}},
                   {"Encoder right", chart_colors::right, false, 2, false, {}, {}},
                   {"Camera", chart_colors::camera, true, 2, false, {}, {}},
                   {"Camera raw", QColor(0x7E, 0x9C, 0x6B), true, 2, false, {}, {}},
                   {"Ankle", QColor(0x9A, 0x7F, 0xD1), false, 2, false, {}, {}}};
    return spec;
}

void setWindow(PlotWidget &plot, double end)
{
    static std::mt19937 random(1);
    std::normal_distribution<double> noise(0, 0.4);
    for (int s = 0; s < 5; s++) {
        std::vector<double> x, y;
        for (int i = 0; i < 750; i++) {
            const double t = end - 15 + i * 0.02;
            x.push_back(t);
            y.push_back(60 - 55 * std::cos(2 * t) * (1 - 0.15 * s) + noise(random));
        }
        plot.setSeriesData(s, std::move(x), std::move(y));
    }
    plot.setXRange(end - 15, end);
}

/** The first repaint comes with the expose event. */
void showNow(QWidget &widget)
{
    widget.show();
    QApplication::processEvents();
}

void testPaintTime()
{
    CountingPlot plot;
    plot.setSpec(fiveSeries());
    plot.resize(1000, 400);
    showNow(plot);
    std::vector<double> times;
    for (int frame = 0; frame < 90; frame++) {
        setWindow(plot, 100 + frame / 30.0);
        plot.repaint();
        times.push_back(plot.lastPaintMs());
    }
    std::sort(times.begin(), times.end());
    printf("5 x 750 points at 1000 x 400: median %.2f ms, worst %.2f ms\n", times[45], times[89]);
    CHECK(plot.paints >= 90 && times[0] > 0.0);
    CHECK(times[45] < 20.0); // 30 Hz leaves 33 ms
    save(plot, "widget_live");
}

void testHidden()
{
    CountingPlot plot;
    plot.setSpec(fiveSeries());
    plot.resize(600, 300);
    for (int i = 0; i < 20; i++) {
        setWindow(plot, 20 + i);
        QApplication::processEvents();
    }
    CHECK(plot.paints == 0);
    plot.show();
    QApplication::processEvents();
    const int shown = plot.paints;
    CHECK(shown >= 1);
    setWindow(plot, 50); // six calls, one repaint
    QApplication::processEvents();
    CHECK(plot.paints == shown + 1);
}

void testCalmRange()
{
    CalmRange range;
    std::pair<double, double> shown = range.update({0, 100});
    CHECK(shown.first <= 0 && shown.second >= 100);

    /* Noise at both ends does not move the axis. */
    std::mt19937 random(3);
    std::uniform_real_distribution<double> noise(-4, 0);
    int changes = 0;
    for (int i = 0; i < 1000; i++) {
        const auto next = range.update({3 - noise(random), 97 + noise(random)});
        changes += next != shown;
        shown = next;
    }
    CHECK(changes == 0);

    shown = range.update({0, 130}); // grows at once
    CHECK(shown.second >= 130);
    CHECK(range.update({0, 80}) == shown); // more than half is used
    shown = range.update({0, 10});
    CHECK(shown.second <= 20);
    CHECK(range.update({0, 10}) == shown);

    /* After every update the data fit in, and at least 45 % of the axis is used. */
    std::uniform_real_distribution<double> value(-200, 200);
    for (int i = 0; i < 2000; i++) {
        double low = value(random), high = value(random);
        if (low > high) {
            std::swap(low, high);
        }
        high += 0.01;
        shown = range.update({low, high});
        const double slack = 1e-6 * (high - low);
        CHECK(shown.first <= low + slack && shown.second >= high - slack);
        CHECK((high - low) / (shown.second - shown.first) > 0.44);
    }
}

void testAutomaticRange()
{
    CountingPlot plot;
    plot.setSpec(fiveSeries());
    plot.resize(600, 300);
    showNow(plot);
    setWindow(plot, 20);
    plot.repaint();
    auto shown = plot.shownYRange();
    CHECK(shown.first <= 5 && shown.second >= 115);
    CHECK(!plot.spec().yRange.has_value()); // an export of the spec stays automatic
    int changes = 0;
    for (int i = 1; i < 60; i++) {
        setWindow(plot, 20 + i / 30.0);
        plot.repaint();
        const auto next = plot.shownYRange();
        CHECK(next.first <= shown.first && next.second >= shown.second); // never shrinks here
        changes += next != shown;
        shown = next;
    }
    CHECK(changes <= 1); // a new peak may need more room once
    plot.setYRange({{-10.0, 10.0}});
    plot.repaint();
    CHECK(plot.shownYRange() == std::make_pair(-10.0, 10.0));
    plot.clearData();
    plot.setYRange(std::nullopt);
    plot.repaint();
    plot.setSeriesData(7, {1}, {1}); // no such series
    plot.setSeriesData(-1, {1}, {1});
}

void moveMouse(QWidget &widget, const QPointF &position)
{
    QMouseEvent event(QEvent::MouseMove, position, widget.mapToGlobal(position), Qt::NoButton,
                      Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}

void testCursor()
{
    CountingPlot plot;
    plot.setSpec(fiveSeries());
    plot.resize(700, 320);
    showNow(plot);
    setWindow(plot, 20);
    const QImage plain = plot.grab().toImage();
    moveMouse(plot, {350, 150});
    const QImage hovered = plot.grab().toImage();
    CHECK(hovered != plain);
    save(plot, "widget_cursor");
    moveMouse(plot, {670, 60}); // at the right border the box opens to the left
    save(plot, "widget_cursor_right");
    moveMouse(plot, {2, 2}); // outside of the data
    CHECK(plot.grab().toImage() == plain);
    moveMouse(plot, {350, 150});
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(&plot, &leave);
    CHECK(plot.grab().toImage() == plain);

    ChartSpec points;
    points.xLabel = "Mean (°)";
    points.yLabel = "Camera − encoder (°)";
    points.series = {{"", chart_colors::camera, false, 2, true, {10, 50, 90}, {1, -2, 3}}};
    plot.setSpec(points);
    plot.repaint();
    moveMouse(plot, {365, 230});
    save(plot, "widget_cursor_points");
    plot.clearData();
    plot.repaint(); // the mouse is still there, the data are not
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testPaintTime();
    testHidden();
    testCalmRange();
    testAutomaticRange();
    testCursor();
    return kg_test_result("test_plot_widget");
}
