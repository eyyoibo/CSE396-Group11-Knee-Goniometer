/**
 * @file test_app_window.cpp
 * @brief The main window with the simulated board and camera: a complete
 * measurement, a lost person, and the layout at the sizes of usual screens.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QComboBox>
#include <QLineEdit>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest/QTest>
#include <algorithm>
#include <cmath>

#include "app/theme.hpp"
#include "movement/movement_store.hpp"
#include "movement/movement_window.hpp"
#include "window_check.hpp"

namespace {

/** The simulated person stands still after connecting, and the window sets the zero. */
bool waitForZero(const MainWindow &window)
{
    return waitFor([&] { return !window.isZeroing() && shows(window, "set "); }, 8000)
           && !shows(window, "not set");
}

/** The whole way with keys: connect, zero, record, stop; the file is complete. */
void test_measurement()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    CHECK(!buttonWith(window, "Record (R)")->isEnabled());

    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().lastPacket().has_value(); }));
    CHECK(waitFor([&] { return window.measurement().lastCamera(0).has_value(); }));

    CHECK(waitForZero(window));
    QTest::keyClick(&window, Qt::Key_R);
    CHECK(window.recorder().isRecording());
    CHECK(!buttonWith(window, "Zero")->isEnabled());
    CHECK(!buttonWith(window, "Pause")->isEnabled());
    CHECK(waitFor([&] { return window.recorder().rowCount() >= 100; }));
    const QString path = window.recorder().path();
    QTest::keyClick(&window, Qt::Key_R);
    CHECK(!window.recorder().isRecording());
    CHECK(shows(window, "Saved"));

    QString error;
    const auto session = loadSession(path, &error);
    CHECK(session.has_value());
    CHECK(session && session->table.rows() >= 100);
    CHECK(session && session->damagedRows == 0);
    CHECK(session && session->info.camera.has_value());
    CHECK(session && session->info.profileId.isEmpty());

    CHECK(waitFor([&] { return window.measurement().pairedEncoder(0).size() > 30; }));
    kg_agreement_t agreement;
    window.measurement().sessionStats(&agreement);
    CHECK(std::fabs(agreement.bias) < 6.0);

    QTest::keyClick(&window, Qt::Key_P);
    CHECK(waitFor([&] { return shows(window, "Paused"); }));
    QTest::keyClick(&window, Qt::Key_S);
    CHECK(waitFor([&] { return shows(window, " Hz"); }));
    QTest::keyClick(&window, Qt::Key_Escape);
    CHECK(waitFor([&] { return shows(window, "Camera off"); }));

    window.disconnectDevice();
    CHECK(waitFor([&] { return shows(window, "Not connected"); }));
}

/**
 * Zero while the person squats: the board gets it only when both knees keep still, so
 * straight knees read 0 degrees afterwards. This went wrong when 'Z' was sent at once.
 */
void test_zero_waits_for_still_knees()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(waitForZero(window));
    CHECK(waitFor([&] { return window.measurement().lastPacket()->left_angle > 60.0f; }));

    QTest::keyClick(&window, Qt::Key_Z);
    CHECK(window.isZeroing());
    CHECK(shows(window, "stand still"));
    CHECK(!buttonWith(window, "Record (R)")->isEnabled());
    CHECK(waitForZero(window));
    float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f};
    waitFor([&] {
        const auto &packet = window.measurement().lastPacket();
        const float angle[2] = {packet->left_angle, packet->right_angle};
        for (int side = 0; side < 2; side++) {
            low[side] = std::min(low[side], angle[side]);
            high[side] = std::max(high[side], angle[side]);
        }
        return false;
    }, 2500);
    for (int side = 0; side < 2; side++) {
        CHECK(std::fabs(low[side]) < 4.0f);
        CHECK(std::fabs(high[side] - 120.0f) < 5.0f);
    }

    /* A second press gives up; the zero stays. */
    QTest::keyClick(&window, Qt::Key_Z);
    QTest::keyClick(&window, Qt::Key_Z);
    CHECK(!window.isZeroing());
    CHECK(shows(window, "set "));
}

/** The charts can take the place of the figure and the picture. */
void test_large_charts()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    QTest::qWait(100);
    auto *charts = window.findChild<QTabWidget *>();
    const int before = charts->height();
    CHECK(before > window.height() * 2 / 5);
    QTest::keyClick(&window, Qt::Key_G);
    QTest::qWait(100);
    CHECK(charts->height() > before * 3 / 2);
    QTest::keyClick(&window, Qt::Key_G);
    QTest::qWait(100);
    CHECK(charts->height() == before);
}

/** Letters typed into the task are text, not commands. */
void test_typing_is_not_a_command()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    window.activateWindow();
    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().lastPacket().has_value(); }));
    QLineEdit *task = window.findChild<QLineEdit *>();
    task->setFocus();
    task->clear();
    QTest::keyClicks(task, "crzps");
    CHECK(task->text() == "crzps");
    CHECK(!window.recorder().isRecording());
    CHECK(!shows(window, "Camera off"));
}

/** Closing the link during a recording completes the recording. */
void test_disconnect_while_recording()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(waitForZero(window));
    window.setRecording(true);
    CHECK(waitFor([&] { return window.recorder().rowCount() >= 20; }));
    const QString path = window.recorder().path();
    window.disconnectDevice();
    CHECK(!window.recorder().isRecording());
    QString error;
    const auto session = loadSession(path, &error);
    CHECK(session && session->info.complete);
}

/** The same window connects a second time. */
void test_connect_again()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().lastPacket().has_value(); }));
    window.disconnectDevice();
    CHECK(waitFor([&] { return shows(window, "Not connected"); }));
    window.connectDevice();
    CHECK(waitFor([&] { return shows(window, "Hz"); }));
}

QComboBox *secondSource(const MainWindow &window)
{
    return window.findChild<QComboBox *>("secondSource");
}

/** Two simulated cameras: both knees are compared, shown and recorded. */
void test_two_cameras()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.resize(1092, 590);
    window.show();
    CHECK(waitFor([&] { return window.isActiveWindow(); })); // before that no key works
    window.measureWithSimulator(); // connects, and chooses the simulated camera
    QTest::keyClick(&window, Qt::Key_Escape);
    QComboBox *second = secondSource(window);
    CHECK(second != nullptr && second->currentText() == "None" && second->isEnabled());
    second->setCurrentIndex(second->findText("Simulated camera"));
    QTest::keyClick(&window, Qt::Key_C);
    CHECK(!second->isEnabled());

    const Measurement &data = window.measurement();
    CHECK(waitForZero(window));
    // The first picture after the zero may be older than the first angle: it shows no leg.
    CHECK(waitFor([&] {
        return data.lastCamera(0) && data.lastCamera(0)->side == kg_vision::Side::Left &&
               data.lastCamera(1) && data.lastCamera(1)->side == kg_vision::Side::Right;
    }));
    QTest::keyClick(&window, Qt::Key_R);
    CHECK(waitFor([&] {
        return window.recorder().rowCount() >= 150 && data.pairedEncoder(1).size() > 30;
    }));
    CHECK(waitFor([&] { return shows(window, "Left | Right"); }));
    checkLayout(window, {1092, 590});
    savePicture(window, "two_cameras.png");
    QTest::keyClick(&window, Qt::Key_V);
    QTest::qWait(900);
    savePicture(window, "two_cameras_front.png");

    // Without the camera the choice stays locked: the file has its columns already.
    QTest::keyClick(&window, Qt::Key_Escape);
    CHECK(!second->isEnabled());
    const QString path = window.recorder().path();
    QTest::keyClick(&window, Qt::Key_R);
    CHECK(second->isEnabled());

    QString error;
    const auto session = loadSession(path, &error);
    CHECK(session && session->table.twoCameras());
    if (session) {
        const kg_session_summary_t &s = session->summary();
        CHECK(s.camera_pairs[KG_LEFT] > 50 && s.camera_pairs[KG_RIGHT] > 50);
        CHECK(std::fabs(s.agreement.bias) < 6.0);
    }

    // The choice is there again after a new start, and the view from the front too.
    window.close();
    MainWindow again(environment(folder));
    again.show();
    CHECK(waitFor([&] { return again.isActiveWindow(); }));
    CHECK(secondSource(again)->currentText() == "Simulated camera");
    CHECK(buttonWith(again, "Front")->isChecked() && !buttonWith(again, "Side")->isChecked());
    QTest::keyClick(&again, Qt::Key_V);
    CHECK(buttonWith(again, "Side")->isChecked());
}

/** The movements get the live angles and the camera's pose from the main window. */
void test_movements()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().lastCamera(0).has_value(); }));
    buttonWith(window, "Movements")->click();
    auto *movements = window.findChild<MovementWindow *>();
    CHECK(movements != nullptr && movements->isVisible());
    if (movements == nullptr) {
        return;
    }
    QTest::qWait(500);
    checkLayout(*movements, {1092, 590});
    savePicture(*movements, "movements_list.png");
    movements->showRecord();
    QTest::qWait(1500);
    checkLayout(*movements, {1092, 590});
    savePicture(*movements, "movements_record.png");
    movements->showTry(MovementStore(folder.path()).movements().front().id);
    QTest::qWait(6000); // the countdown and a repetition
    checkLayout(*movements, {1092, 590});
    savePicture(*movements, "movements_try.png");
}

/** The main window in the size of a usual screen. */
void test_layout(QSize size, int drawer)
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.resize(size);
    window.show();
    if (drawer >= 0) {
        const QString names[] = {"Camera", "Device", "Analysis"};
        for (QToolButton *b : window.findChildren<QToolButton *>()) {
            if (b->text() == names[drawer]) {
                b->click();
            }
        }
    }
    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().lastPacket().has_value(); }));
    QTest::qWait(1500); // the picture shows curves and a figure that moves

    checkLayout(window, size);
    savePicture(window, QStringLiteral("app_%1x%2_%3.png")
                            .arg(size.width()).arg(size.height()).arg(drawer));
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    theme::apply(app);
    test_measurement();
    test_zero_waits_for_still_knees();
    test_large_charts();
    test_typing_is_not_a_command();
    test_disconnect_while_recording();
    test_connect_again();
    test_two_cameras();
    test_movements();
    test_layout({1092, 590}, -1); // 1366 x 768 at 125 %, without the task bar
    test_layout({1092, 590}, 0);
    test_layout({1366, 720}, 1);
    test_layout({1920, 1040}, 2);
    return kg_test_result("test_app_window");
}
