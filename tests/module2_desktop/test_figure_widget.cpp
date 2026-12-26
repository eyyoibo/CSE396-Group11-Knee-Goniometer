/**
 * @file test_figure_widget.cpp
 * @brief Tests of the 2D figure widget. Pictures are saved in the folder given as
 * the first argument.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "figure/figure2d_widget.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPixmap>

#include "kg_test.h"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
QString pictureFolder;

void save(QWidget &widget, const char *name)
{
    const QImage image = widget.grab().toImage();
    CHECK(!image.isNull());
    if (!pictureFolder.isEmpty()) {
        CHECK(image.save(pictureFolder + "/" + name + ".png"));
    }
}

/** Lets the figure move for some seconds, 30 steps per second. */
class Clock {
public:
    explicit Clock(Figure2DWidget &widget) : widget_(widget) {}

    void run(double seconds, const kg_landmark_t *image = nullptr, double aspect = 16.0 / 9.0,
             const kg_landmark_t *world = nullptr)
    {
        for (int i = 0; i < std::lround(seconds * 30.0); i++) {
            t_ += 1.0 / 30.0;
            if (image != nullptr) {
                widget_.setCamera(image, world, aspect, t_);
            }
            widget_.step(t_);
        }
    }
    void nobody(double seconds)
    {
        for (int i = 0; i < std::lround(seconds * 30.0); i++) {
            t_ += 1.0 / 30.0;
            widget_.setCamera(nullptr, nullptr, 1.0, t_);
            widget_.step(t_);
        }
    }

private:
    Figure2DWidget &widget_;
    double t_ = 10.0;
};

void sendMouse(QWidget &widget, QEvent::Type type, const QPointF &at, Qt::MouseButton button)
{
    QMouseEvent event(type, at, widget.mapToGlobal(at), button,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}

/** The tags lie wholly in the free area and do not cover each other. */
void checkTags(const Figure2DWidget &widget)
{
    const QSizeF size = widget.tagSize();
    QRectF tag[2];

    for (int s = 0; s < 2; s++) {
        const kg_vec2_t centre = widget.drawing().leg[s].tag;
        tag[s] = QRectF(QPointF(centre.x - size.width() / 2, centre.y - size.height() / 2), size);
        CHECK(tag[s].left() >= 1.0 && tag[s].right() <= widget.width() - 1.0);
        CHECK(tag[s].top() >= 20.0 && tag[s].bottom() <= widget.drawing().ground_y);
    }
    CHECK(!tag[0].intersects(tag[1]));
}

void person(double left, double right, bool sitting, kg_side_t near, kg_landmark_t *image)
{
    kg_person_options_t options = kg_person_options();
    options.sitting = sitting;
    options.near_side = near;
    kg_synthetic_person(left, right, &options, 16.0 / 9.0, image, nullptr);
}

void testSizes()
{
    const QSize sizes[] = {{260, 220}, {220, 260}, {420, 380}, {1200, 900}, {900, 240}};

    for (const QSize &size : sizes) {
        for (int sitting = 0; sitting < 2; sitting++) {
            Figure2DWidget widget;
            Clock clock(widget);
            char name[64];

            widget.resize(size);
            widget.setSitting(sitting != 0);
            widget.setDragEnabled(true);
            for (int knee = 0; knee <= 130; knee += 13) {
                widget.setKnees(knee, knee * 0.7, true);
                widget.setCameraKnees(knee + 6.0, kNaN);
                clock.run(0.6); /* the tags glide to their places */
                widget.grab();
                checkTags(widget);
            }
            widget.setKnees(sitting ? 35.0 : 95.0, sitting ? 90.0 : 80.0, true);
            widget.setCameraKnees(sitting ? 42.0 : 103.0, kNaN);
            clock.run(1.0);
            std::snprintf(name, sizeof(name), "%s_%dx%d", sitting ? "sitting" : "squat",
                          size.width(), size.height());
            save(widget, name);
        }
    }
    Figure2DWidget tiny;
    tiny.resize(5, 5);
    Clock(tiny).run(0.1);
    tiny.grab();
}

void testCamera()
{
    kg_landmark_t image[KG_LANDMARK_COUNT];
    Figure2DWidget widget;
    Clock clock(widget);

    widget.resize(420, 380);
    clock.run(0.2);
    CHECK(widget.state() == KG_BODY_REST);
    CHECK(!widget.drawing().leg[0].known);
    save(widget, "resting");

    person(75.0, 60.0, false, KG_RIGHT, image);
    clock.run(1.0, image);
    CHECK(widget.state() == KG_BODY_TRACKING);
    CHECK(widget.drawing().leg[0].known && !widget.drawing().leg[0].camera);
    CHECK_NEAR(widget.drawing().leg[0].angle_deg, 75.0, 0.01);
    widget.setKnees(85.0, 50.0, true);
    widget.setCameraKnees(kNaN, 60.0);
    clock.run(1.0, image);
    CHECK(widget.drawing().leg[0].angle_deg == 85.0);
    CHECK(widget.drawing().leg[1].camera);
    checkTags(widget);
    save(widget, "camera_and_encoders");

    /* lost: frozen first, then the synthetic person on the same side */
    const kg_vec2_t hip = widget.drawing().leg[0].hip;
    clock.nobody(0.55);
    CHECK(widget.state() == KG_BODY_HOLD);
    CHECK_NEAR(widget.drawing().leg[0].hip.y, hip.y, 1e-6);
    clock.nobody(0.4);
    CHECK(widget.state() == KG_BODY_RETURN);
    save(widget, "returning");
    clock.nobody(1.0);
    CHECK(widget.state() == KG_BODY_REST);
    CHECK(widget.drawing().leg[0].toe.x > widget.drawing().leg[0].ankle.x);
    CHECK(widget.drawing().leg[0].angle_deg == 85.0);
    save(widget, "lost");

    /* switched off: no waiting */
    clock.run(1.0, image);
    widget.clearCamera();
    clock.run(0.05);
    CHECK(widget.state() == KG_BODY_RETURN);
    /* a frame that was already used is not a new one */
    widget.setCamera(image, nullptr, 16.0 / 9.0, 5000.0);
    clock.run(0.04);
    for (int i = 0; i < 60; i++) {
        widget.setCamera(image, nullptr, 16.0 / 9.0, 5000.0);
        clock.run(0.04);
    }
    CHECK(widget.state() == KG_BODY_REST);

    /* a person who faces the camera */
    kg_landmark_t front[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    const kg_person_options_t options = kg_person_options();
    kg_synthetic_person(20.0, 20.0, &options, 1.0, nullptr, world);
    for (int i = 0; i < KG_LANDMARK_COUNT; i++) { /* seen along the depth */
        front[i] = {0.5 - world[i].z * 0.25, 0.55 + world[i].y * 0.42, 0.0, 0.95};
    }
    clock.run(1.5, front);
    CHECK(widget.state() == KG_BODY_TRACKING);
    checkTags(widget);
    /* no shank swings out to the side, the text shows the encoder */
    for (const kg_leg_drawing_t &leg : widget.drawing().leg) {
        CHECK(std::abs(leg.ankle.x - leg.knee.x) < 10.0);
    }
    CHECK(widget.drawing().leg[0].angle_deg == 85.0);
    save(widget, "facing_the_camera");
}

void testProportions()
{
    Figure2DWidget widget;
    Clock clock(widget);
    const auto ratio = [&widget] {
        const kg_leg_drawing_t &leg = widget.drawing().leg[0];
        return std::hypot(leg.knee.x - leg.hip.x, leg.knee.y - leg.hip.y)
               / std::hypot(leg.ankle.x - leg.knee.x, leg.ankle.y - leg.knee.y);
    };

    widget.resize(420, 380);
    widget.setKnees(40.0, 40.0, true);
    clock.run(0.2);
    CHECK_NEAR(ratio(), 45.0 / 43.0, 1e-6);
    widget.setProportions(50.0, 38.0);
    clock.run(0.2);
    CHECK_NEAR(ratio(), 50.0 / 38.0, 1e-6);
    widget.setProportions(0.0, kNaN);
    clock.run(0.2);
    CHECK_NEAR(ratio(), 45.0 / 43.0, 1e-6);
}

/** The simulator of the test: the knees follow the dragged angle in the next step. */
void testDragging()
{
    Figure2DWidget widget;
    Clock clock(widget);
    double dragged = kNaN;
    int automatic = 0;

    QObject::connect(&widget, &Figure2DWidget::kneeDragged, &widget, [&](double deg) {
        dragged = deg;
        widget.setKnees(deg, deg, true);
    });
    QObject::connect(&widget, &Figure2DWidget::automaticRequested, &widget,
                     [&automatic] { automatic++; });
    widget.resize(420, 380);
    widget.setKnees(20.0, 20.0, true);
    clock.run(0.2);

    const auto middle = [&widget] {
        const kg_leg_drawing_t &leg = widget.drawing().leg[0];
        return QPointF((leg.knee.x + leg.ankle.x) / 2, (leg.knee.y + leg.ankle.y) / 2);
    };
    sendMouse(widget, QEvent::MouseButtonPress, middle(), Qt::LeftButton);
    CHECK(std::isnan(dragged)); /* not enabled */
    sendMouse(widget, QEvent::MouseButtonRelease, middle(), Qt::LeftButton);

    widget.setDragEnabled(true);
    sendMouse(widget, QEvent::MouseButtonPress, {10.0, 60.0}, Qt::LeftButton);
    CHECK(std::isnan(dragged)); /* beside the leg */
    sendMouse(widget, QEvent::MouseButtonPress, middle(), Qt::LeftButton);
    CHECK_NEAR(dragged, 20.0, 1e-6); /* no jump when it is grabbed */

    /* turn the pointer about the knee: backwards bends (the figure looks to the left) */
    const kg_leg_drawing_t grabbed = widget.drawing().leg[0];
    for (const double deg : {35.0, 70.0, 139.0, 200.0, 0.0, 60.0}) {
        const kg_vec2_t to = kg_shank_at(grabbed.hip, grabbed.knee, deg, 80.0, grabbed.sign);
        sendMouse(widget, QEvent::MouseMove, {to.x, to.y}, Qt::NoButton);
        CHECK_NEAR(dragged, std::min(deg, 140.0), 1e-6);
        clock.run(0.2); /* a pointer that stands still does not move the leg */
        CHECK_NEAR(widget.drawing().leg[0].angle_deg, std::min(deg, 140.0), 1e-6);
    }
    save(widget, "dragged");
    sendMouse(widget, QEvent::MouseButtonRelease, middle(), Qt::LeftButton);

    /* the thigh of a seated person stays where it is: the shank is under the pointer */
    widget.setSitting(true);
    clock.run(1.5);
    sendMouse(widget, QEvent::MouseButtonPress, middle(), Qt::LeftButton);
    const kg_leg_drawing_t seated = widget.drawing().leg[0];
    const kg_vec2_t to = kg_shank_at(seated.hip, seated.knee, 25.0, 80.0, seated.sign);
    sendMouse(widget, QEvent::MouseMove, {to.x, to.y}, Qt::NoButton);
    clock.run(0.2);
    const kg_leg_drawing_t leg = widget.drawing().leg[0];
    CHECK_NEAR(kg_flexion_towards(leg.hip, leg.knee, to), 25.0, 1e-3);
    CHECK_NEAR(leg.angle_deg, 25.0, 1e-3);
    sendMouse(widget, QEvent::MouseButtonRelease, middle(), Qt::LeftButton);
    dragged = kNaN;
    sendMouse(widget, QEvent::MouseMove, {300.0, 200.0}, Qt::NoButton);
    clock.run(0.2);
    CHECK(std::isnan(dragged));

    CHECK(automatic == 0);
    sendMouse(widget, QEvent::MouseButtonDblClick, {200.0, 200.0}, Qt::LeftButton);
    CHECK(automatic == 1);
    widget.setDragEnabled(false);
    sendMouse(widget, QEvent::MouseButtonDblClick, {200.0, 200.0}, Qt::LeftButton);
    CHECK(automatic == 1);
}

void waitMs(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 5);
    }
}

/** The switch to the front: without a camera, seated, and with one at the side. */
void testFront()
{
    Figure2DWidget widget;
    kg_landmark_t image[KG_LANDMARK_COUNT];
    kg_landmark_t world[KG_LANDMARK_COUNT];
    kg_person_options_t options = kg_person_options();
    Clock clock(widget);
    int drags = 0;

    widget.resize(420, 380);
    widget.setDragEnabled(true);
    QObject::connect(&widget, &Figure2DWidget::kneeDragged, [&](double) { drags++; });
    widget.setKnees(70.0, 40.0, true);
    widget.setFromFront(true);
    clock.run(1.0);
    CHECK(widget.drawing().front == 1.0);
    CHECK(widget.drawing().leg[KG_LEFT].hip.x > widget.drawing().leg[KG_RIGHT].hip.x + 5.0);
    CHECK(widget.drawing().leg[KG_LEFT].tag.x > widget.drawing().leg[KG_LEFT].knee.x);
    CHECK(widget.drawing().leg[KG_RIGHT].tag.x < widget.drawing().leg[KG_RIGHT].knee.x);
    CHECK(widget.drawing().leg[KG_LEFT].angle_deg == 70.0);
    save(widget, "front_squat");

    // A shank cannot be dragged into the depth.
    const kg_vec2_t ankle = widget.drawing().leg[KG_LEFT].ankle;
    const QPointF at(ankle.x, ankle.y);
    QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, {});
    QApplication::sendEvent(&widget, &press);
    CHECK(drags == 0);
    widget.setFromFront(false);
    clock.run(1.0);
    widget.setFromFront(true);
    clock.run(1.0);

    widget.setSitting(true);
    clock.run(1.0);
    save(widget, "front_sitting");
    widget.setSitting(false);

    options.near_side = KG_RIGHT;
    kg_synthetic_person(30.0, 30.0, &options, 16.0 / 9.0, image, world);
    clock.run(1.5, image, 16.0 / 9.0, world);
    CHECK(widget.state() == KG_BODY_TRACKING);
    CHECK(widget.drawing().leg[KG_LEFT].hip.x > widget.drawing().leg[KG_RIGHT].hip.x + 5.0);
    save(widget, "front_camera");
}

void testWorksOnlyWhileVisible()
{
    Figure2DWidget widget;

    widget.resize(300, 260);
    widget.setKnees(10.0, 10.0, true);
    waitMs(80);
    CHECK(widget.paintCount() == 0);
    widget.show();
    waitMs(120);
    const int resting = widget.paintCount();
    CHECK(resting >= 1);
    waitMs(150);
    CHECK(widget.paintCount() <= resting + 1); /* nothing changes, nothing is painted */
    widget.setKnees(50.0, 50.0, true);
    waitMs(80);
    CHECK(widget.paintCount() > resting);
    CHECK_NEAR(widget.drawing().leg[0].angle_deg, 50.0, 1e-9);
    widget.hide();
    const int hidden = widget.paintCount();
    widget.setKnees(80.0, 80.0, true);
    waitMs(100);
    CHECK(widget.paintCount() == hidden);
    CHECK_NEAR(widget.drawing().leg[0].angle_deg, 50.0, 1e-9);
}

void testPaintTime()
{
    Figure2DWidget widget;
    Clock clock(widget);
    QImage image(1200, 900, QImage::Format_ARGB32_Premultiplied);
    QElapsedTimer timer;

    widget.resize(1200, 900);
    clock.run(0.1);
    timer.start();
    for (int i = 0; i < 100; i++) {
        widget.setKnees(i, i, true);
        clock.run(0.034);
        widget.render(&image);
    }
    std::printf("  step and paint at 1200x900: %.2f ms\n", timer.nsecsElapsed() / 1e8);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (argc > 1) {
        pictureFolder = QString::fromLocal8Bit(argv[1]);
        QDir().mkpath(pictureFolder);
    }
    testSizes();
    testCamera();
    testProportions();
    testDragging();
    testFront();
    testWorksOnlyWhileVisible();
    testPaintTime();
    return kg_test_result("test_figure_widget");
}
