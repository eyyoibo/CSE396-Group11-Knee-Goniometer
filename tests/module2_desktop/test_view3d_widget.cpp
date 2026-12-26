/**
 * @file test_view3d_widget.cpp
 * @brief Tests of the 3D figure as a widget: pictures, labels, broken files.
 *
 * Without OpenGL 3.3 the pictures are left out with a message. With an argument the
 * pictures are saved in that folder: test_view3d_widget <folder> [character.kgm]
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QEventLoop>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>

#include "kg_test.h"
#include "test_view3d_person.h"
#include "view3d/figure3d_widget.hpp"

namespace {

const double kNone = std::numeric_limits<double>::quiet_NaN();
QString pictureFolder;

/** Lets the program run for some time, or until @p done. */
bool wait(int milliseconds, const std::function<bool()> &done = {})
{
    QElapsedTimer timer;
    timer.start();
    while (!(done && done()) && timer.elapsed() < milliseconds) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return done && done();
}

kg_side_angles_t standing()
{
    kg_side_angles_t angles{};
    angles.elbow[0] = angles.elbow[1] = 8.0;
    return angles;
}

kg_side_angles_t squat()
{
    kg_side_angles_t angles{};
    angles.trunk = 35.0;
    angles.head = -25.0;
    for (int side = 0; side < 2; side++) {
        angles.hip[side] = 95.0;
        angles.knee[side] = 115.0;
        angles.ankle[side] = 20.0;
        angles.shoulder[side] = 75.0;
        angles.elbow[side] = 12.0;
    }
    return angles;
}

/** The deepest squat, for a look at the bent joints. */
kg_side_angles_t deepSquat()
{
    kg_side_angles_t angles{};
    angles.trunk = 42.0;
    angles.head = -30.0;
    for (int side = 0; side < 2; side++) {
        angles.hip[side] = 115.0;
        angles.knee[side] = 142.0;
        angles.ankle[side] = 27.0;
        angles.shoulder[side] = 60.0;
        angles.elbow[side] = 100.0;
    }
    return angles;
}

/** On the stool with one knee straight and an arm up. */
kg_side_angles_t kick()
{
    kg_side_angles_t angles{};
    angles.trunk = -5.0;
    angles.hip[0] = angles.hip[1] = 88.0;
    angles.knee[KG_LEFT] = 90.0;
    angles.knee[KG_RIGHT] = 8.0;
    angles.shoulder[KG_LEFT] = 165.0;
    angles.shoulder[KG_RIGHT] = -15.0;
    angles.elbow[KG_RIGHT] = 25.0;
    return angles;
}

kg_side_angles_t seated()
{
    kg_side_angles_t angles{};
    for (int side = 0; side < 2; side++) {
        angles.hip[side] = 90.0;
        angles.knee[side] = 90.0;
        angles.shoulder[side] = 25.0;
        angles.elbow[side] = 50.0;
    }
    return angles;
}

/** A step: the legs are apart, so both can be seen. */
kg_side_angles_t lunge()
{
    kg_side_angles_t angles{};
    angles.trunk = 8.0;
    angles.hip[KG_LEFT] = 75.0;
    angles.knee[KG_LEFT] = 85.0;
    angles.ankle[KG_LEFT] = 10.0;
    angles.hip[KG_RIGHT] = -8.0;
    angles.knee[KG_RIGHT] = 62.0;
    angles.ankle[KG_RIGHT] = 15.0;
    angles.shoulder[KG_LEFT] = -20.0;
    angles.shoulder[KG_RIGHT] = 30.0;
    angles.elbow[0] = angles.elbow[1] = 45.0;
    return angles;
}

/** Counts its pictures and measures how long they take. */
class CountingWidget : public Figure3DWidget
{
public:
    using Figure3DWidget::Figure3DWidget;
    int painted = 0;
    double milliseconds = 0.0; ///< Until the graphics card is ready

protected:
    void paintGL() override
    {
        QOpenGLFunctions *gl = context()->functions();
        QElapsedTimer timer;
        gl->glFinish();
        timer.start();
        Figure3DWidget::paintGL();
        gl->glFinish();
        milliseconds += double(timer.nsecsElapsed()) / 1e6;
        painted++;
    }
};

void setPoseAndLabels(Figure3DWidget &widget, const kg_side_angles_t &angles)
{
    widget.setPose(angles);
    widget.setKneeLabels(angles.knee[0], angles.knee[1]);
}

bool writeFile(const QString &path, const person_t &person)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly)
           && file.write(reinterpret_cast<const char *>(person.data), qint64(person.size))
                  == qint64(person.size);
}

/** The biggest difference of one colour to the background. */
int difference(QRgb a, const QColor &b)
{
    return std::max({std::abs(qRed(a) - b.red()), std::abs(qGreen(a) - b.green()),
                     std::abs(qBlue(a) - b.blue())});
}

/** Number of pixels that are clearly not background. */
int drawnPixels(const QImage &image)
{
    int count = 0;
    for (int y = 0; y < image.height(); y++) {
        for (int x = 0; x < image.width(); x++) {
            count += difference(image.pixel(x, y), SceneRenderer::kBackground) > 60;
        }
    }
    return count;
}

int similarPixels(const QImage &image, const QColor &color, int tolerance)
{
    int count = 0;
    for (int y = 0; y < image.height(); y++) {
        for (int x = 0; x < image.width(); x++) {
            count += difference(image.pixel(x, y), color) <= tolerance;
        }
    }
    return count;
}

/** Pixels in the colour of the camera's leg, also where it is transparent. */
int pinkPixels(const QImage &image)
{
    int count = 0;
    for (int y = 0; y < image.height(); y++) {
        for (int x = 0; x < image.width(); x++) {
            const QRgb c = image.pixel(x, y);
            count += qRed(c) - qGreen(c) > 40 && qBlue(c) - qGreen(c) > 12;
        }
    }
    return count;
}

/** The picture ends in the colour of the window. */
bool hasPlainEdge(const QImage &image)
{
    int worst = 0;
    for (int x = 0; x < image.width(); x++) {
        worst = std::max({worst, difference(image.pixel(x, 0), SceneRenderer::kBackground),
                          difference(image.pixel(x, image.height() - 1),
                                     SceneRenderer::kBackground)});
    }
    for (int y = 0; y < image.height(); y++) {
        worst = std::max({worst, difference(image.pixel(0, y), SceneRenderer::kBackground),
                          difference(image.pixel(image.width() - 1, y),
                                     SceneRenderer::kBackground)});
    }
    return worst <= 2;
}

QImage take(Figure3DWidget &widget, const QString &name)
{
    const QImage image = widget.grabFramebuffer().convertToFormat(QImage::Format_RGB32);
    CHECK(!image.isNull());
    if (!pictureFolder.isEmpty()) {
        CHECK(image.save(pictureFolder + QLatin1Char('/') + name + QStringLiteral(".png")));
    }
    return image;
}

void testPictures(const QString &character, bool everySize)
{
    Figure3DWidget widget(character);
    CHECK(widget.available() && widget.errorText().isEmpty());
    widget.resize(460, 560);

    const struct {
        const char *name;
        kg_side_angles_t angles;
        bool sitting;
    } poses[] = {{"standing", standing(), false},
                 {"squat", squat(), false},
                 {"sitting", seated(), true},
                 {"lunge", lunge(), false},
                 {"deep", deepSquat(), false},
                 {"kick", kick(), true}};
    QImage last;
    for (const auto &pose : poses) {
        for (const kg_side_t side : {KG_RIGHT, KG_LEFT}) {
            widget.setNearSide(side);
            widget.setSitting(pose.sitting);
            setPoseAndLabels(widget, pose.angles);
            const QImage image = take(widget, QStringLiteral("%1_%2_near")
                                                  .arg(QLatin1String(pose.name),
                                                       side == KG_LEFT ? QStringLiteral("left")
                                                                       : QStringLiteral("right")));
            const int drawn = drawnPixels(image);
            CHECK(drawn > image.width() * image.height() / 50);
            CHECK(drawn < image.width() * image.height() / 2);
            CHECK(hasPlainEdge(image));
            CHECK(image != last);
            // Both labels are there, in their colours.
            CHECK(similarPixels(image, QColor(0x1A, 0xA3, 0xD9), 24) > 40);
            CHECK(similarPixels(image, QColor(0xD9, 0x82, 0x2B), 24) > 40);
            last = image;
        }
    }

    // From the front: the same from both sides, with the labels, and back again.
    for (const auto &pose : poses) {
        widget.setSitting(pose.sitting);
        setPoseAndLabels(widget, pose.angles);
        const QImage side = take(widget, QStringLiteral("before_front"));
        widget.setFromFront(true);
        CHECK(widget.fromFront());
        const QImage front =
            take(widget, QStringLiteral("%1_front").arg(QLatin1String(pose.name)));
        CHECK(front != side);
        CHECK(drawnPixels(front) > front.width() * front.height() / 60);
        CHECK(hasPlainEdge(front));
        CHECK(similarPixels(front, QColor(0x1A, 0xA3, 0xD9), 24) > 40);
        CHECK(similarPixels(front, QColor(0xD9, 0x82, 0x2B), 24) > 40);
        widget.setFromFront(false);
        CHECK(take(widget, QStringLiteral("before_front")) == side);
    }

    // An arm on its way up: the shoulder is looked at in these pictures.
    for (const int arm : {60, 90, 120, 150, 180}) {
        kg_side_angles_t angles = standing();
        angles.shoulder[KG_LEFT] = arm;
        widget.setSitting(false);
        widget.setNearSide(KG_LEFT);
        setPoseAndLabels(widget, angles);
        const QImage side = take(widget, QStringLiteral("arm_%1_side").arg(arm));
        widget.setFromFront(true);
        CHECK(take(widget, QStringLiteral("arm_%1_front").arg(arm)) != side);
        widget.setFromFront(false);
    }

    // Each of the angles can be seen, also the smallest joint.
    widget.setSitting(false);
    kg_side_angles_t changed = lunge();
    setPoseAndLabels(widget, changed);
    const QImage before = widget.grabFramebuffer();
    double *angle = reinterpret_cast<double *>(&changed);
    for (size_t i = 0; i < sizeof(changed) / sizeof(double); i++) {
        angle[i] += 20.0;
        widget.setPose(changed);
        CHECK(widget.grabFramebuffer() != before);
        angle[i] -= 20.0;
    }
    widget.setPose(changed);
    CHECK(widget.grabFramebuffer() == before);

    // The camera's leg.
    widget.setNearSide(KG_RIGHT);
    widget.setSitting(false);
    setPoseAndLabels(widget, squat());
    const int without = pinkPixels(take(widget, QStringLiteral("squat_again")));
    widget.setCameraKnees(kNone, 92.0);
    CHECK(pinkPixels(take(widget, QStringLiteral("squat_camera"))) > without + 1000);
    widget.setCameraKnees(kNone, kNone);
    CHECK(pinkPixels(take(widget, QStringLiteral("squat_again"))) == without);

    // No labels without angles; a message at the bottom.
    setPoseAndLabels(widget, standing());
    widget.setKneeLabels(kNone, kNone);
    const QImage plain = take(widget, QStringLiteral("standing_plain"));
    CHECK(similarPixels(plain, QColor(0x1A, 0xA3, 0xD9), 16) == 0);
    widget.setMessage(QStringLiteral("Nobody in the picture"));
    CHECK(take(widget, QStringLiteral("standing_message")) != plain);
    widget.setMessage(QString());
    CHECK(take(widget, QStringLiteral("standing_plain")) == plain);

    // Zoom in and back.
    setPoseAndLabels(widget, lunge());
    const QImage whole = take(widget, QStringLiteral("lunge_right_near"));
    const auto turnWheel = [&](int notches) {
        QWheelEvent event(QPointF(100, 100), QPointF(100, 100), QPoint(),
                          QPoint(0, 120 * notches), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&widget, &event);
        return event.isAccepted();
    };
    CHECK(turnWheel(5) && widget.zoom() > 1.9);
    CHECK(take(widget, QStringLiteral("lunge_zoom")) != whole);
    CHECK(turnWheel(50));
    CHECK_NEAR(widget.zoom(), KG_CAMERA_MAX_ZOOM, 1e-9);
    CHECK(!turnWheel(1));
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(50, 50), QPointF(50, 50),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&widget, &doubleClick);
    CHECK_NEAR(widget.zoom(), 1.0, 1e-9);
    CHECK(take(widget, QStringLiteral("lunge_right_near")) == whole);

    if (!everySize) {
        return;
    }
    // Every shape of the widget.
    for (const QSize size :
         {QSize(260, 220), QSize(1200, 900), QSize(270, 800), QSize(1300, 260)}) {
        Figure3DWidget other(character); // one that was never shown keeps its first size
        other.resize(size);
        setPoseAndLabels(other, squat());
        const QImage image = take(other, QStringLiteral("squat_%1x%2").arg(size.width())
                                              .arg(size.height()));
        CHECK(drawnPixels(image) > 400);
        CHECK(hasPlainEdge(image));
    }

    if (pictureFolder.isEmpty()) {
        return;
    }
    // Close to the knees, only to look at.
    for (const auto &pose : poses) {
        Figure3DWidget close(character);
        close.resize(900, 700);
        close.setSitting(pose.sitting);
        setPoseAndLabels(close, pose.angles);
        QWheelEvent event(QPointF(100, 100), QPointF(100, 100), QPoint(), QPoint(0, 120 * 6),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&close, &event);
        CHECK(drawnPixels(take(close, QStringLiteral("close_") + QLatin1String(pose.name))) > 9000);
    }

}

/** A very fine character in two widgets at once: a large and a small one. */
void testSpeed(const QString &folder)
{
    const QString file = folder + QStringLiteral("/fine.kgm");
    person_t person = make_fine_person(70, 50);
    CHECK(writeFile(file, person));
    printf("  a character with %d triangles\n", person.index_count / 3);
    free(person.data);

    QElapsedTimer timer;
    timer.start();
    CountingWidget large(file);
    CountingWidget small(file);
    large.resize(900, 900);
    small.resize(260, 220);
    CHECK(drawnPixels(large.grabFramebuffer()) > 5000);
    printf("  the first one: %d ms\n", int(timer.elapsed()));
    CHECK(drawnPixels(small.grabFramebuffer()) > 400);
    printf("  loading it twice, first pictures: %d ms\n", int(timer.elapsed()));

    const int count = 40;
    large.milliseconds = 0.0;
    small.milliseconds = 0.0;
    for (int i = 0; i < count; i++) {
        kg_side_angles_t angles = squat();
        angles.knee[0] -= i;
        for (CountingWidget *widget : {&large, &small}) {
            setPoseAndLabels(*widget, angles);
            widget->grabFramebuffer();
        }
    }
    printf("  a picture of 900x900 takes %.1f ms, one of 260x220 %.1f ms\n",
           large.milliseconds / count, small.milliseconds / count);
    // Far from the limit of 33 ms on a normal computer; this only finds gross mistakes.
    CHECK((large.milliseconds + small.milliseconds) / count < 200.0);
}

/** The widget inside a window that never appears on the screen. */
void testWindow(const QString &character)
{
    auto first = std::make_unique<QWidget>();
    auto *widget = new CountingWidget(character);
    int &painted = widget->painted;

    first->setAttribute(Qt::WA_DontShowOnScreen);
    (new QVBoxLayout(first.get()))->addWidget(widget);
    first->resize(500, 500);
    first->show();
    CHECK(wait(3000, [&] { return painted > 0; }));

    // The change of the side is a short cross-fade: other pictures between two still ones.
    setPoseAndLabels(*widget, lunge());
    widget->setCameraKnees(60.0, kNone);
    const QImage right = take(*widget, QStringLiteral("window_right"));
    widget->setNearSide(KG_LEFT);
    wait(110);
    const QImage between = take(*widget, QStringLiteral("window_between"));
    wait(400);
    const QImage left = take(*widget, QStringLiteral("window_left"));
    CHECK(between != right && between != left && left != right);
    CHECK(take(*widget, QStringLiteral("window_left")) == left);

    // Sitting down and changing one's mind.
    widget->setSitting(true);
    wait(100);
    widget->setSitting(false);
    wait(600);
    CHECK(take(*widget, QStringLiteral("window_left")) == left);

    // The same pose again is no work, and neither is anything while it is hidden.
    wait(50);
    painted = 0;
    setPoseAndLabels(*widget, lunge());
    wait(60);
    CHECK(painted == 0);
    widget->hide();
    setPoseAndLabels(*widget, squat());
    wait(60);
    CHECK(painted == 0);
    widget->show();
    CHECK(wait(3000, [&] { return painted > 0; }));

    // Another window means another OpenGL context: everything has to be built again.
    setPoseAndLabels(*widget, lunge());
    auto second = std::make_unique<QWidget>();
    second->setAttribute(Qt::WA_DontShowOnScreen);
    auto *layout = new QVBoxLayout(second.get());
    layout->addWidget(widget);
    second->resize(500, 500);
    second->show();
    painted = 0;
    widget->update();
    CHECK(wait(3000, [&] { return painted > 0; }));
    CHECK(widget->available());
    CHECK(drawnPixels(take(*widget, QStringLiteral("window_second"))) > 2000);
    first.reset();
    second.reset(); // the widget goes with its window
}

void testBrokenFiles(const QString &character, const QString &folder)
{
    Figure3DWidget missing(folder + QStringLiteral("/nothing here.kgm"));
    CHECK(!missing.available());
    CHECK(missing.errorText().contains(QStringLiteral("missing")));

    QFile file(character);
    CHECK(file.open(QIODevice::ReadOnly));
    const QByteArray data = file.readAll();
    const QString damagedFile = folder + QStringLiteral("/damaged.kgm");
    QFile damaged(damagedFile);
    CHECK(damaged.open(QIODevice::WriteOnly) && damaged.write(data.left(data.size() / 2)) > 0);
    damaged.close();
    Figure3DWidget widget(damagedFile);
    CHECK(!widget.available());
    CHECK(widget.errorText().contains(QStringLiteral("incomplete")));

    // It can still be used like any other; it shows the reason.
    widget.setPose(squat());
    widget.setNearSide(KG_LEFT);
    widget.setSitting(true);
    widget.setFromFront(true);
    widget.setCameraKnees(20.0, kNone);
    widget.setKneeLabels(1.0, 2.0);
    widget.resize(300, 300);
    const auto *notice = widget.findChild<QLabel *>();
    CHECK(notice != nullptr && !notice->isHidden() && notice->text() == widget.errorText());
}

} // namespace

int main(int argc, char **argv)
{
#ifdef Q_OS_WIN
    // Qt's "offscreen" has no OpenGL on Windows; no window of this test is ever shown.
    if (qgetenv("QT_QPA_PLATFORM") == "offscreen") {
        qunsetenv("QT_QPA_PLATFORM");
    }
#endif
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts); // as in the program
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    const QString folder = temporary.path() + QStringLiteral("/Do\u011Fan \u00F6l\u00E7\u00FCm");
    QString character = folder + QStringLiteral("/person.kgm");
    person_t person = make_person();

    CHECK(QDir().mkpath(folder));
    CHECK(writeFile(character, person));
    free(person.data);
    if (argc > 1) {
        pictureFolder = QString::fromLocal8Bit(argv[1]);
        CHECK(QDir().mkpath(pictureFolder));
    }
    if (argc > 2) {
        character = QString::fromLocal8Bit(argv[2]);
    }

    testBrokenFiles(character, folder);
    QString why;
    if (Figure3DWidget::supported(&why)) {
        testPictures(character, true);
        testWindow(character);
        if (argc <= 2) {
            testSpeed(folder);
        }
        const QString real = QStringLiteral(KG_DESKTOP_ASSETS "/character.kgm");
        if (argc <= 2 && QFile::exists(real)) {
            pictureFolder.clear();
            testPictures(real, false);
        }
    } else {
        printf("SKIPPED the pictures: %s\n", qPrintable(why));
        Figure3DWidget widget(character);
        CHECK(!widget.available() && widget.errorText() == why);
    }
    return kg_test_result("view3d_widget");
}
