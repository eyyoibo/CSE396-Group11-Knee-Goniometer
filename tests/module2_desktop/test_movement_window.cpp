/**
 * @file test_movement_window.cpp
 * @brief Drives the movement window with a synthetic person through all its pages.
 *
 * With an argument the pictures are saved there: test_movement_window <folder>
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <functional>

#include "../core/test_movement_person.h"
#include "app/theme.cpp" // the look of the program, without linking all of it
#include "kg_test.h"
#include "movement/movement_figure.hpp"
#include "movement/movement_text.hpp"
#include "movement/movement_window.hpp"
#include "plot/plot_widget.hpp"

namespace {

QString pictureFolder;

void wait(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

QString textOf(const QWidget &window, const char *name)
{
    const auto *label = window.findChild<QLabel *>(name);
    return CHECK(label != nullptr) ? label->text() : QString();
}

bool shown(const QWidget &window, const char *name)
{
    const auto *widget = window.findChild<QWidget *>(name);
    return CHECK(widget != nullptr) && widget->isVisible();
}

void click(const QWidget &window, const char *name)
{
    auto *button = window.findChild<QAbstractButton *>(name);
    if (CHECK(button != nullptr) && CHECK(button->isVisible()) && CHECK(button->isEnabled())) {
        button->click();
    }
}

void picture(QWidget &window, const QString &name)
{
    if (!pictureFolder.isEmpty()) {
        wait(250);
        CHECK(window.grab().save(pictureFolder + '/' + name + ".png"));
    }
}

/** Presses a button of the next question as soon as it is open. */
void answer(const QString &buttonText)
{
    QTimer::singleShot(50, qApp, [buttonText] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!CHECK(box != nullptr)) {
            return;
        }
        for (QAbstractButton *button : box->buttons()) {
            if (button->text().remove('&') == buttonText) {
                button->click();
                return;
            }
        }
        CHECK(!"the question has no such button");
        box->reject();
    });
}

double clockOffset = 0.0;

/** Sends samples up to @p until seconds; the times go on from call to call. */
void perform(MovementWindow &window, const person_t &person, double from, double until)
{
    double t = from;
    for (; t < until; t += 1.0 / person.fps) {
        kg_movement_sample_t sample = sample_at(&person, t);
        sample.t += clockOffset;
        window.addSample(sample);
    }
    if (until >= person_length(&person)) {
        clockOffset += until + 5.0;
    }
}

void performAll(MovementWindow &window, const person_t &person)
{
    perform(window, person, 0.0, person_length(&person));
}

void testLibrary(MovementWindow &window)
{
    auto *list = window.findChild<QListWidget *>("list");
    auto *search = window.findChild<QLineEdit *>("search");
    if (!CHECK(list != nullptr && search != nullptr)) {
        return;
    }
    CHECK(list->count() == 1);
    CHECK(textOf(window, "name").startsWith("Example"));
    CHECK(textOf(window, "facts").contains("Calculated, not recorded"));
    CHECK(textOf(window, "facts").contains("Without camera check"));
    CHECK(!window.findChild<QPushButton *>("editText")->isEnabled());
    CHECK(!window.findChild<QPushButton *>("deleteMovement")->isEnabled());
    CHECK(window.findChild<QPushButton *>("deleteMovement")->toolTip().contains("example"));
    picture(window, "library_example");

    /* the figure moves, stops with Pause, and goes on */
    auto *figure = window.findChild<QListWidget *>("list")->parentWidget()
                       ->findChild<MovementFigure *>();
    if (CHECK(figure != nullptr)) {
        const double before = figure->fraction();
        wait(300);
        CHECK(figure->isPlaying() && figure->fraction() != before);
        auto *pause = figure->findChild<QAbstractButton *>("pause");
        pause->click();
        const double paused = figure->fraction();
        wait(120);
        CHECK(!figure->isPlaying() && figure->fraction() == paused);
        pause->click();
        CHECK(figure->isPlaying());
        printf("  the figure is %s\n", figure->is3D() ? "3D" : "drawn, without OpenGL");
    }
    search->setText("nothing has this");
    CHECK(list->count() == 0 && !window.findChild<QPushButton *>("tryIt")->isEnabled());
    search->setText("SQUAT");
    CHECK(list->count() == 1 && window.findChild<QPushButton *>("tryIt")->isEnabled());
    search->clear();
}

void testRecord(MovementWindow &window, MovementStore &store)
{
    person_t person = good_person();
    int camera = 0;
    QObject counter; // the connection ends with this test
    QObject::connect(&window, &MovementWindow::cameraRequested, &counter, [&] { camera++; });

    window.setLiveState(false, false);
    click(window, "recordNew");
    CHECK(textOf(window, "recordStatus").startsWith("Connect the device"));
    CHECK(!window.findChild<QPushButton *>("startRecording")->isEnabled());
    picture(window, "record_no_device");
    click(window, "recordCamera");
    CHECK(camera == 1);
    window.setLiveState(true, true);
    CHECK(!shown(window, "recordCamera"));

    click(window, "startRecording"); // without a name
    CHECK(textOf(window, "recordStatus").startsWith("Give the movement a name"));
    window.findChild<QLineEdit *>("recordName")->setText("Deep squat");
    window.findChild<QPlainTextEdit *>("recordDescription")
        ->setPlainText("Feet as wide as the shoulders. Go down slowly until the thighs are level.");

    /* a real countdown can be cancelled */
    window.setCountdown(3);
    click(window, "startRecording");
    CHECK(textOf(window, "recordStatus").endsWith("3"));
    wait(1150);
    CHECK(textOf(window, "recordStatus").endsWith("2"));
    picture(window, "record_countdown");
    click(window, "stopRecording");
    window.setCountdown(0);

    /* nobody moves: no template, and the reason */
    click(window, "startRecording");
    person.repetitions = 0;
    person.still_s = 2.0;
    performAll(window, person);
    click(window, "stopRecording");
    CHECK(textOf(window, "recordDetails").contains("hardly moved"));
    CHECK(!window.findChild<QPushButton *>("saveMovement")->isEnabled());
    picture(window, "record_nothing_moved");
    click(window, "recordAgain");

    click(window, "startRecording");
    person = good_person();
    person.period_change = 0.1;
    person.body_noise = 1.0;
    perform(window, person, 0.0, 9.0);
    wait(150);
    CHECK(textOf(window, "recordStatus") == "Recording");
    picture(window, "record_recording");
    perform(window, person, 9.0, person_length(&person));
    click(window, "stopRecording");
    CHECK(textOf(window, "recordDetails").contains("Average of 5 recorded repetitions"));
    CHECK(textOf(window, "recordDetails").contains("The camera checks"));
    picture(window, "record_preview");

    /* Esc must not throw it away without a question */
    answer("Cancel");
    window.reject();
    CHECK(shown(window, "saveMovement"));
    /* another choice for the same recording */
    window.findChild<QComboBox *>("recordKind")->setCurrentIndex(2);
    CHECK(textOf(window, "recordDetails").contains("No pose was held"));
    window.findChild<QComboBox *>("recordKind")->setCurrentIndex(0);
    window.findChild<QLineEdit *>("recordName")->setText("example: SQUAT");
    click(window, "saveMovement");
    CHECK(textOf(window, "recordStatus").contains("already a movement"));
    window.findChild<QLineEdit *>("recordName")->setText("Deep squat");
    click(window, "saveMovement");
    CHECK(store.movements().size() == 2);
    CHECK(textOf(window, "name") == "Deep squat");
    picture(window, "library_recorded");
}

QString tryWith(MovementWindow &window, const person_t &person)
{
    click(window, "startTry");
    performAll(window, person);
    if (shown(window, "stopTry")) {
        click(window, "stopTry");
    }
    return textOf(window, "tryScore");
}

void testTry(MovementWindow &window, MovementStore &store)
{
    int camera = 0;
    QObject counter; // the connection ends with this test
    QObject::connect(&window, &MovementWindow::cameraRequested, &counter, [&] { camera++; });
    person_t person = good_person();
    QString id;

    for (const kg_movement_t &movement : store.movements()) {
        id = MovementStore::isExample(movement.id) ? id : QString(movement.id);
    }
    window.setLiveState(false, false);
    window.showTry(id);
    CHECK(!window.findChild<QPushButton *>("startTry")->isEnabled());
    CHECK(textOf(window, "tryStatus").startsWith("Connect the device"));
    window.setLiveState(true, false);
    CHECK(textOf(window, "tryMatch").contains("6.0 of 10"));
    picture(window, "try_no_camera");
    click(window, "tryCamera");
    CHECK(camera == 1);

    /* without the camera: capped, and it says so */
    person.camera = false;
    CHECK(tryWith(window, person) == "6.0");
    CHECK(textOf(window, "tryMatch").contains("not checked"));
    picture(window, "try_not_checked");

    window.setLiveState(true, true);
    CHECK(!shown(window, "tryCamera"));
    person = good_person();
    click(window, "startTry");
    perform(window, person, 0.0, 2.6);
    CHECK(!shown(window, "tryScore")); // no score before the first one is finished
    CHECK(textOf(window, "tryStatus") == "Repetition 1 of 5");
    perform(window, person, 2.6, 6.3);
    CHECK(textOf(window, "tryScore").toDouble() > 9.5);
    CHECK(textOf(window, "tryStatus") == "Repetition 2 of 5");
    wait(150);
    picture(window, "try_running");
    perform(window, person, 6.3, person_length(&person));
    CHECK(textOf(window, "tryStatus") == "Your result");
    CHECK(textOf(window, "tryScore").toDouble() > 9.6);
    CHECK(shown(window, "tryParts"));
    picture(window, "try_result_good");

    person.depth[0] = person.depth[1] = 60.0;
    CHECK(tryWith(window, person).toDouble() < 7.6);
    CHECK(textOf(window, "tryAdvice").contains("30\u00B0 more"));
    picture(window, "try_result_shallow");

    person = good_person();
    person.body = LEG_EXTENSION;
    CHECK(tryWith(window, person).toDouble() <= 4.0);
    CHECK(textOf(window, "tryAdvice").contains("another movement"));
    picture(window, "try_other_movement");

    person = good_person();
    person.repetitions = 0;
    tryWith(window, person);
    CHECK(textOf(window, "tryStatus") == "No repetition was finished");
    CHECK(!shown(window, "tryScore") && !shown(window, "tryParts"));

    /* nothing for longer than the window remembers, in the middle of a repetition */
    person = good_person();
    click(window, "startTry");
    perform(window, person, 0.0, 2.2);
    clockOffset += 8.0;
    perform(window, person, 2.2, person_length(&person));
    CHECK(textOf(window, "tryStatus") != "Nothing is measured");
    if (shown(window, "stopTry")) {
        click(window, "stopTry");
    }
    CHECK(textOf(window, "tryScore").isEmpty() || textOf(window, "tryScore").toDouble() <= 10.0);

    /* a time that goes back, that stands still or that is no number */
    person = good_person();
    click(window, "startTry");
    perform(window, person, 0.0, 2.2);
    for (const double time : {clockOffset + 0.5, clockOffset + 0.5, double(NAN)}) {
        kg_movement_sample_t sample = sample_at(&person, 2.2);
        sample.t = time;
        window.addSample(sample);
    }
    perform(window, person, 2.2, 2.4);
    wait(150);
    for (const ChartSeries &series : window.findChild<PlotWidget *>("tryCurve")->spec().series) {
        CHECK(std::is_sorted(series.x.begin(), series.x.end()));
        CHECK(std::none_of(series.x.begin(), series.x.end(), [](double x) { return x != x; }));
    }
    click(window, "stopTry");
    clockOffset += 20.0;

    /* the data stop */
    click(window, "startTry");
    perform(window, good_person(), 0.0, 0.5);
    wait(1300);
    CHECK(textOf(window, "tryStatus") == "Nothing is measured");
    picture(window, "try_no_data");
    window.reject(); // Esc: back to the list
    CHECK(shown(window, "tryIt") && window.isVisible());
}

/** A wall sit: recorded in the pose, tried, and stopped while it is still held. */
void testHold(MovementWindow &window, MovementStore &store)
{
    const auto hold = [&window](double seconds) {
        const double knee[2] = {85.0, 85.0};
        for (double t = 0.0; t < seconds; t += 0.03) {
            kg_movement_sample_t sample{};
            sample.t = clockOffset + t;
            sample.knee_deg[0] = sample.knee_deg[1] = knee[0];
            sample.pose = kg_side_pose_from_knees(knee, false);
            sample.pose_from_camera = sample.leg_seen[0] = sample.leg_seen[1] = true;
            window.addSample(sample);
        }
        clockOffset += seconds + 5.0;
    };

    window.setLiveState(true, true);
    window.showRecord();
    window.findChild<QLineEdit *>("recordName")->setText("Wall sit");
    click(window, "startRecording");
    hold(8.0);
    click(window, "stopRecording");
    CHECK(textOf(window, "recordDetails").contains("Hold a pose"));
    click(window, "saveMovement");
    const auto &all = store.movements();
    const auto saved = std::find_if(all.begin(), all.end(), [](const kg_movement_t &m) {
        return m.kind == KG_MOVEMENT_HOLD;
    });
    if (!CHECK(saved != all.end())) {
        return;
    }
    const QString id = saved->id;
    window.showTry(id);
    click(window, "startTry");
    hold(4.0);
    CHECK(textOf(window, "tryStatus").startsWith("Hold: 3 of"));
    click(window, "stopTry");
    CHECK(textOf(window, "tryStatus") == "Your result");
    CHECK(textOf(window, "tryAdvice").contains("longer"));
    CHECK(textOf(window, "tryCaption") == "of 10");
    window.reject();
    CHECK(store.remove(id));
}

/** The smallest size must hold every page, also with the longest description. */
void testSmall(MovementWindow &window, MovementStore &store)
{
    const QString id = store.movements().at(1).id;
    const QString before = QString::fromUtf8(store.find(id)->description);
    const QSize smallest = window.minimumSize();

    CHECK(smallest.width() <= 1000 && smallest.height() <= 550);
    CHECK(store.setText(id, "Deep squat", QStringLiteral("Slowly down and up. ").repeated(95)));
    window.resize(100, 100);
    wait(30);
    CHECK(window.size() == smallest);
    picture(window, "small_library");
    window.showTry(id);
    wait(30);
    CHECK(window.size() == smallest);
    CHECK(window.findChild<QWidget *>("tryStatus")->width() >= 220);
    const auto *button = window.findChild<QWidget *>("startTry");
    CHECK(window.rect().contains(QRect(button->mapTo(&window, QPoint()), button->size())));
    picture(window, "small_try_long_text");
    CHECK(store.setText(id, "Deep squat", before));
    person_t shallow = good_person();
    shallow.depth[0] = shallow.depth[1] = 60.0;
    tryWith(window, shallow);
    picture(window, "small_try_result");
    window.showRecord();
    wait(30);
    CHECK(window.size() == smallest);
    picture(window, "small_record");
    window.reject();
}

void testEditAndDelete(MovementWindow &window, MovementStore &store)
{
    QTimer::singleShot(50, qApp, [&window] {
        auto *dialog = window.findChild<QDialog *>("editDialog");
        if (CHECK(dialog != nullptr)) {
            dialog->findChild<QLineEdit *>("editName")->setText("<b>Very deep</b> squat");
            dialog->accept(); // closed without Save: nothing changes
        }
    });
    CHECK(textOf(window, "name") == "Deep squat");
    click(window, "editText");
    CHECK(textOf(window, "name") == "Deep squat");
    CHECK(store.setText(store.movements().at(1).id, "<b>Very deep</b> squat", "x"));

    MovementWindow second(&store, QString());
    second.setAttribute(Qt::WA_DontShowOnScreen);
    second.show();
    second.findChild<QListWidget *>("list")->setCurrentRow(1);
    CHECK(textOf(second, "name") == "<b>Very deep</b> squat");
    CHECK(second.findChild<QLabel *>("name")->textFormat() == Qt::PlainText);
    answer("Cancel");
    click(second, "deleteMovement");
    CHECK(store.movements().size() == 2);
    answer("Delete");
    click(second, "deleteMovement");
    CHECK(store.movements().size() == 1);
    CHECK(second.findChild<QListWidget *>("list")->count() == 1);
    second.close();
    CHECK(!second.isVisible());
}

void testTexts()
{
    for (int kind = 0; kind < KG_ADVICE_COUNT; kind++) {
        CHECK(!movement_text::advice({kg_advice_kind_t(kind), 12.4}).isEmpty());
        CHECK(!movement_text::advice({kg_advice_kind_t(kind), 12.4}).contains('%'));
    }
    for (int result = KG_BUILD_ARGUMENT; result <= KG_BUILD_GAPS; result++) {
        CHECK(!movement_text::problem(kg_build_result_t(result), {}).isEmpty());
    }
    CHECK(movement_text::score(84.4) == "8.4" && movement_text::score(-1.0) == "0.0");
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    theme::apply(app);
    QTemporaryDir folder;

    if (argc > 1) {
        pictureFolder = QString::fromLocal8Bit(argv[1]);
        CHECK(QDir().mkpath(pictureFolder));
    }
    MovementStore store(folder.path() + QStringLiteral("/a \u011F folder"));
    MovementWindow window(&store, QStringLiteral(KG_DESKTOP_ASSETS "/character.kgm"));
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1080, 590);
    window.show();
    wait(50);
    testTexts();
    testLibrary(window);
    testRecord(window, store);
    testTry(window, store);
    testSmall(window, store);
    testEditAndDelete(window, store);
    testHold(window, store);
    window.reject(); // from the list Esc closes the window
    CHECK(!window.isVisible());
    return kg_test_result("test_movement_window");
}
