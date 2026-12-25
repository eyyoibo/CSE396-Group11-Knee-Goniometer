/**
 * @file test_plot_painter.cpp
 * @brief The chart painter: ticks, ranges, gaps, long series and all sizes.
 *
 * With KG_PLOT_DIR set the pictures are saved there, to be looked at.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <cmath>
#include <random>

#include "kg_test.h"
#include "plot/chart_painter.hpp"

namespace {

const QColor kBackground(0x16, 0x1B, 0x20);

void save(const QImage &image, const char *name)
{
    const QString folder = qEnvironmentVariable("KG_PLOT_DIR");
    if (!folder.isEmpty()) {
        CHECK(image.save(folder + QLatin1Char('/') + QLatin1String(name) + ".png"));
    }
}

QImage draw(const ChartSpec &spec, const ChartTheme &theme, int width, int height,
            ChartLayout *layout = nullptr, double ratio = 1.0)
{
    QImage image(static_cast<int>(width * ratio), static_cast<int>(height * ratio),
                 QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::magenta); // what the chart does not cover stays magenta
    QPainter painter(&image);
    const ChartLayout used = paintChart(painter, QRectF(0, 0, width, height), spec, theme);
    painter.end();
    if (layout != nullptr) {
        *layout = used;
    }
    return image;
}

int countNear(const QImage &image, const QRect &area, const QColor &color, int tolerance = 40)
{
    int count = 0;
    const QRect inside = area.intersected(image.rect());
    for (int y = inside.top(); y <= inside.bottom(); y++) {
        for (int x = inside.left(); x <= inside.right(); x++) {
            const QColor pixel = image.pixelColor(x, y);
            count += std::abs(pixel.red() - color.red()) < tolerance
                     && std::abs(pixel.green() - color.green()) < tolerance
                     && std::abs(pixel.blue() - color.blue()) < tolerance;
        }
    }
    return count;
}

ChartSpec kneeAngles(int points)
{
    ChartSpec spec;
    spec.title = "Knee angle";
    spec.xLabel = "Time (s)";
    spec.yLabel = "Angle (°)";
    spec.series = {{"Encoder left", chart_colors::left, false, 2, false, {}, {}},
                   {"Encoder right", chart_colors::right, false, 2, false, {}, {}},
                   {"Camera", chart_colors::camera, true, 2, false, {}, {}}};
    std::mt19937 random(1);
    std::normal_distribution<double> noise;
    for (int i = 0; i < points; i++) {
        const double t = 15.0 * i / (points - 1);
        const double knee = 60 - 60 * std::cos(2 * 3.14159265 * 0.3 * t);
        const double left = knee + 0.3 * noise(random);
        const bool hidden = std::fmod(t, 6.0) > 5.2;
        const double values[] = {left, knee * 0.8 + 6,
                                 hidden ? std::nan("") : knee + 4 + 1.5 * noise(random)};
        for (std::size_t s = 0; s < 3; s++) {
            spec.series[s].x.push_back(t);
            spec.series[s].y.push_back(values[s]);
        }
    }
    return spec;
}

ChartSpec blandAltman(int points)
{
    ChartSpec spec;
    spec.title = "Bland–Altman: SUBJ_01 / SQUAT";
    spec.xLabel = "Mean of encoder and camera (°)";
    spec.yLabel = "Camera − encoder (°)";
    spec.series = {{"Pairs", chart_colors::camera, false, 2, true, {}, {}}};
    const QColor grey(0x8A, 0x93, 0xA1);
    spec.lines = {{2.1, "Bias 2.1°", chart_colors::camera, false},
                  {5.1, "+1.96 SD 5.1°", grey, true},
                  {-0.9, "−1.96 SD −0.9°", grey, true}};
    std::mt19937 random(2);
    std::normal_distribution<double> noise(2.1, 1.5);
    std::uniform_real_distribution<double> angle(0, 120);
    for (int i = 0; i < points; i++) {
        spec.series[0].x.push_back(angle(random));
        spec.series[0].y.push_back(noise(random));
    }
    return spec;
}

void testTicks()
{
    const auto check = [](double low, double high, int most, double first, double step,
                          std::size_t count) {
        const std::vector<double> ticks = chartTicks(low, high, most);
        if (CHECK(ticks.size() == count) && count > 1) {
            CHECK_NEAR(ticks[0], first, 1e-9);
            CHECK_NEAR(ticks[1] - ticks[0], step, 1e-9);
        }
    };
    check(0, 120, 6, 0, 20, 7);
    check(-7, 13, 5, -5, 5, 4);
    check(0, 1, 5, 0, 0.2, 6);
    check(101.3, 116.3, 8, 102, 2, 8);
    check(1, 1, 5, 0, 0, 0);
    check(std::nan(""), 1, 5, 0, 0, 0);
    for (double span = 1e-6; span < 1e7; span *= 1.7) {
        const std::size_t count = chartTicks(3.3 * span, 4.3 * span, 6).size();
        CHECK(count >= 2 && count <= 7);
    }
}

void testRange()
{
    ChartSpec spec;
    CHECK(chartYRange(spec).first < chartYRange(spec).second); // no data at all
    spec.series = {{"a", Qt::red, false, 2, false, {0, 1, 2, 3}, {5, NAN, 20, 1000}}};
    CHECK(chartYRange(spec, {{0.0, 2.5}}).second < 22.0); // x = 3 is not shown
    CHECK(chartYRange(spec, {{0.0, 2.5}}).first < 5.0);
    CHECK(chartYRange(spec).second > 1000.0);
    spec.lines = {{-50, "", Qt::red, false}};
    CHECK(chartYRange(spec, {{0.0, 2.5}}).first < -50.0);
    spec.lines.clear();
    spec.series[0].y = {7, 7, 7, 7};
    CHECK(chartYRange(spec).first < 6.9 && chartYRange(spec).second > 7.1);
}

/** The line is where the numbers say, a NaN leaves a gap, nothing leaves the plot. */
void testLine()
{
    ChartSpec spec;
    spec.series = {{"", chart_colors::left, false, 3, false, {}, {}}};
    for (int i = 0; i <= 100; i++) {
        spec.series[0].x.push_back(i);
        spec.series[0].y.push_back(i > 40 && i < 60 ? NAN : i);
    }
    spec.yRange = {{0.0, 100.0}};
    ChartLayout layout;
    QImage image = draw(spec, ChartTheme::screen(), 600, 400, &layout);
    const auto at = [&](double x, double y) { return layout.toPixel(x, y).toPoint(); };
    CHECK(countNear(image, QRect(at(20, 20) - QPoint(2, 2), QSize(5, 5)), chart_colors::left) > 5);
    CHECK(countNear(image, QRect(at(80, 80) - QPoint(2, 2), QSize(5, 5)), chart_colors::left) > 5);
    CHECK(countNear(image, QRect(at(42, 100), at(58, 0)), chart_colors::left) == 0);
    CHECK_NEAR(layout.xAt(layout.toPixel(33, 0).x()), 33, 1e-9);

    /* A window that begins between two samples: the line reaches both borders. */
    spec.series[0].x = {-1000, 1000};
    spec.series[0].y = {-1000, 1000};
    spec.xRange = {{10.0, 90.0}};
    image = draw(spec, ChartTheme::screen(), 600, 400, &layout);
    CHECK(countNear(image, QRect(at(11, 11) - QPoint(3, 3), QSize(7, 7)), chart_colors::left) > 5);
    CHECK(countNear(image, QRect(at(89, 89) - QPoint(3, 3), QSize(7, 7)), chart_colors::left) > 5);
    CHECK(countNear(image, QRect(0, 0, static_cast<int>(layout.plot.left()) - 3, 400),
                    chart_colors::left) == 0);

    /* One value between two gaps is a dot. */
    spec.xRange.reset();
    spec.series[0].x = {0, 1, 2, 3, 4};
    spec.series[0].y = {NAN, NAN, 50, NAN, NAN};
    image = draw(spec, ChartTheme::screen(), 600, 400, &layout);
    CHECK(countNear(image, QRect(at(2, 50) - QPoint(3, 3), QSize(7, 7)), chart_colors::left) > 5);

    /* Values far away must neither fail nor take long. */
    spec.series[0].y = {1e300, -1e300, 5, 1e18, -1e18};
    draw(spec, ChartTheme::screen(), 600, 400);
    spec.series[0].x = {0, 1}; // lengths that differ
    draw(spec, ChartTheme::screen(), 600, 400);
}

/** A spike of one sample in 200,000 must stay visible. */
void testLongSeries()
{
    ChartSpec spec;
    spec.series = {{"", chart_colors::left, false, 2, false, {}, {}}};
    for (int i = 0; i < 200000; i++) {
        spec.series[0].x.push_back(i * 0.02);
        spec.series[0].y.push_back(i == 123456 ? 100.0 : 10.0 * std::sin(i * 0.05));
    }
    ChartLayout layout;
    QElapsedTimer timer;
    timer.start();
    const QImage image = draw(spec, ChartTheme::screen(), 1000, 400, &layout);
    printf("200000 points: %lld ms\n", static_cast<long long>(timer.elapsed()));
    CHECK(timer.elapsed() < 1000);
    const QPoint top = layout.toPixel(123456 * 0.02, 90).toPoint();
    CHECK(countNear(image, QRect(top - QPoint(3, 3), QSize(7, 7)), chart_colors::left, 60) > 3);
    save(image, "long_series");
}

/** Every pixel belongs to the chart, and the legend uses the text colour. */
void testSizes()
{
    const ChartSpec angles = kneeAngles(750), agreement = blandAltman(4000);
    const struct {
        int width, height;
    } sizes[] = {{1, 1}, {3, 200}, {60, 40}, {160, 100}, {260, 160}, {480, 270}, {900, 420},
                 {1920, 1080}};
    for (const auto &size : sizes) {
        for (const ChartSpec &spec : {angles, agreement, ChartSpec{}}) {
            const QImage image = draw(spec, ChartTheme::screen(), size.width, size.height);
            CHECK(countNear(image, image.rect(), Qt::magenta, 10) == 0);
        }
    }
    save(draw(angles, ChartTheme::screen(), 160, 100), "angles_160x100");
    save(draw(angles, ChartTheme::screen(), 260, 160), "angles_260x160");
    save(draw(angles, ChartTheme::screen(), 900, 420), "angles_900x420");
    save(draw(angles, ChartTheme::screen(), 640, 320, nullptr, 2.0), "angles_640x320_2x");
    save(draw(agreement, ChartTheme::screen(), 900, 420), "agreement_900x420");
    save(draw(agreement, ChartTheme::screen(), 300, 180), "agreement_300x180");
    save(draw(angles, ChartTheme::print().scaled(2.5), 2400, 1200), "print_angles");
    save(draw(agreement, ChartTheme::print().scaled(2.5), 2400, 1400), "print_agreement");
    save(draw(ChartSpec{}, ChartTheme::screen(), 480, 270), "empty");

    const QImage image = draw(angles, ChartTheme::screen(), 900, 420);
    CHECK(countNear(image, image.rect(), kBackground, 6) > 900 * 420 / 2);
    CHECK(countNear(image, image.rect(), chart_colors::left) > 500);
    CHECK(countNear(image, image.rect(), chart_colors::right) > 500);
    CHECK(countNear(image, image.rect(), chart_colors::camera) > 300);
}

/** Reference lines at almost the same height keep readable labels. */
void testCloseLines()
{
    ChartSpec spec = blandAltman(200);
    spec.series.push_back({"A series with a very long name that does not fit into the window",
                           chart_colors::left, false, 2, false, {0, 120}, {0, 1}});
    spec.lines[1].y = 2.3;
    spec.lines[2].y = 1.9;
    save(draw(spec, ChartTheme::screen(), 420, 260), "close_lines");
}

/** The state of the caller's painter is not changed. */
void testPainterState()
{
    QImage image(300, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::magenta);
    QPainter painter(&image);
    painter.setPen(Qt::green);
    painter.translate(100, 50);
    const QTransform before = painter.transform();
    paintChart(painter, QRectF(0, 0, 150, 100), kneeAngles(50), ChartTheme::print());
    CHECK(painter.transform() == before);
    CHECK(painter.pen().color() == QColor(Qt::green));
    CHECK(!painter.hasClipping());
    painter.end();
    CHECK(image.pixelColor(99, 60) == QColor(Qt::magenta));
    CHECK(image.pixelColor(251, 60) == QColor(Qt::magenta));
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testTicks();
    testRange();
    testLine();
    testLongSeries();
    testSizes();
    testCloseLines();
    testPainterState();
    return kg_test_result("test_plot_painter");
}
