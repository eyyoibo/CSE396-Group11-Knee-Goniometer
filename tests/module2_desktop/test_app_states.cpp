/**
 * @file test_app_states.cpp
 * @brief The main window when something is missing: a silent or paused board, a
 * low packet rate, a camera that dies or stands still, a zero that is interrupted.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <thread>

#include "app/panels.hpp"
#include "app/picture_view.hpp"
#include "app/settings_dialog.hpp"
#include "app/theme.hpp"
#include "kg_vision/fake_pose_stream.hpp"
#include "movement/movement_window.hpp"
#include "plot/plot_widget.hpp"
#include "window_check.hpp"

namespace {

/** What the fake camera does; the tests change it while it runs. */
std::atomic<bool> cameraStands{false};
std::atomic<bool> cameraDies{false};

/** The fake camera of the vision module, which can also stand still or die. */
class FakeCamera : public kg_vision::PoseStream {
public:
    std::string open() override { return stream_.open(); }
    std::optional<kg_vision::PoseFrame> read() override
    {
        if (cameraDies) {
            throw std::runtime_error("the camera was unplugged");
        }
        std::optional<kg_vision::PoseFrame> frame = stream_.read();
        return cameraStands ? std::nullopt : std::move(frame);
    }
    void set_side(kg_vision::SideMode side) override { stream_.set_side(side); }
    void set_smoothing(const kg_vision::SmoothingSettings &) override {}
    void close() noexcept override { stream_.close(); }

private:
    kg_vision::FakePoseStream stream_;
};

MainWindow::Environment withCamera(const QTemporaryDir &folder)
{
    MainWindow::Environment e = environment(folder);
    cameraStands = cameraDies = false;
    e.openCamera = [](const kg_vision::PoseStreamOptions &) {
        return std::make_unique<FakeCamera>();
    };
    return e;
}

/** The text beside a name in the lists of values. */
QString valueOf(const QWidget &window, const QString &name)
{
    for (const QLabel *label : window.findChildren<QLabel *>()) {
        if (label->text() != name || label->parentWidget() == nullptr) {
            continue;
        }
        const QLabel *nearest = nullptr;
        for (const QLabel *other : label->parentWidget()->findChildren<QLabel *>()) {
            if (other->x() > label->x() && std::abs(other->geometry().center().y()
                                                    - label->geometry().center().y()) < 6) {
                nearest = other;
            }
        }
        if (nearest != nullptr) {
            return nearest->text();
        }
    }
    CHECK(!"there is no such value");
    return {};
}

const QString kNone(QChar(0x2013));

/** Whether a knee reading shows a number. */
bool readingShown(const MainWindow &window)
{
    for (const QLabel *label : window.findChild<KneeReading *>()->findChildren<QLabel *>()) {
        if (label->text().endsWith(QChar(0x00B0)) && label->text().contains('.')) {
            return true;
        }
    }
    return false;
}

DeviceLink &linkOf(const MainWindow &window)
{
    return *window.findChild<DeviceLink *>();
}

/** Never a real port: this computer may have some, even with a board. */
void connectSimulator(MainWindow &window)
{
    for (QComboBox *box : window.findChildren<QComboBox *>()) {
        const int simulator = box->findData(DeviceLink::simulatorPort());
        if (simulator >= 0) {
            box->setCurrentIndex(simulator);
            window.connectDevice();
            return;
        }
    }
    CHECK(!"there is no list of ports");
}

bool zeroIsSet(const MainWindow &window)
{
    return waitFor([&] {
        return !window.isZeroing() && valueOf(window, "Zero").startsWith("set ");
    }, 9000);
}

QPushButton *press(const QWidget &window, const QString &text)
{
    QPushButton *button = buttonWith(window, text);
    if (CHECK(button != nullptr) && CHECK(button->isEnabled())) {
        button->click();
    }
    return button;
}

/** Works in the next dialog as soon as it is open. */
template <typename Dialog, typename Work> void inDialog(Work work)
{
    QTimer::singleShot(100, qApp, [work] {
        auto *dialog = qobject_cast<Dialog *>(QApplication::activeModalWidget());
        if (CHECK(dialog != nullptr)) {
            work(*dialog);
        }
    });
}

/** At a low rate the packets are far apart, but nothing is missing. */
void test_low_rate(int rateHz)
{
    QTemporaryDir folder;
    AppSettings settings;
    settings.device.rateHz = rateHz;
    settings.save(folder.path() + "/settings.ini");
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(zeroIsSet(window));
    CHECK(waitFor([&] { return readingShown(window) && !shows(window, "Nobody"); }));
    int frames = 0;
    int shown = 0;
    waitFor([&] {
        frames++;
        shown += readingShown(window) && !shows(window, "Nobody");
        return false;
    }, 4000);
    CHECK(shown == frames);

    kg_agreement_t agreement;
    const double share = window.measurement().windowStats(0, &agreement);
    if (!CHECK(share > 0.8)) {
        printf("  %d Hz: %.0f %% valid pairs\n", rateHz, 100.0 * share);
    }
    CHECK(std::fabs(agreement.bias) < 8.0);
    const auto &curve = window.measurement().encoderCurves().y[Measurement::LeftDelta];
    CHECK(curve.size() > 4);
    CHECK(std::none_of(curve.begin() + 1, curve.end(), [](double y) { return std::isnan(y); }));
}

/** The board says nothing for a while, although the port is open. */
void test_silent_board()
{
    QTemporaryDir folder;
    MainWindow window(withCamera(folder));
    window.show();
    connectSimulator(window);
    window.toggleCamera();
    CHECK(zeroIsSet(window));
    CHECK(waitFor([&] { return valueOf(window, "MAE, 5 s") != kNone; }));
    press(window, "Movements");
    auto *movements = window.findChild<MovementWindow *>();
    movements->showRecord();
    CHECK(readingShown(window));

    linkOf(window).sendCommand("P"); // the window does not know about it
    CHECK(waitFor([&] { return !readingShown(window); }, 1500));
    CHECK(waitFor([&] { return valueOf(window, "Encoder") == kNone; }, 1000));
    CHECK(valueOf(window, "Difference") == kNone);
    CHECK(valueOf(window, "Camera") != kNone);
    linkOf(window).sendCommand("S");
    CHECK(waitFor([&] { return readingShown(window); }));

    /* Pause keeps the numbers */
    window.sendCommand("P");
    QTest::qWait(1200);
    CHECK(readingShown(window));
    CHECK(valueOf(window, "Encoder") != kNone);
}

/** Nothing of the old connection is shown beside the camera, which goes on. */
void test_after_disconnecting()
{
    QTemporaryDir folder;
    MainWindow window(withCamera(folder));
    window.show();
    connectSimulator(window);
    window.toggleCamera();
    CHECK(zeroIsSet(window));
    CHECK(waitFor([&] { return valueOf(window, "RMSE, 5 s") != kNone; }));
    window.disconnectDevice();
    QTest::qWait(400);
    CHECK(!readingShown(window));
    for (const char *name : {"Encoder", "Difference", "MAE, 5 s", "RMSE, 5 s"}) {
        CHECK(valueOf(window, name) == kNone);
    }
    CHECK(valueOf(window, "Camera") != kNone);

    connectSimulator(window); // the zero is set again; this time it is interrupted
    CHECK(waitFor([&] { return window.isZeroing(); }));
    CHECK(shows(window, "stand still"));
    window.disconnectDevice();
    CHECK(!shows(window, "stand still"));

    connectSimulator(window);
    CHECK(waitFor([&] { return window.isZeroing(); }));
    press(window, "Pause"); // nobody can stand still for a board that does not send
    CHECK(!window.isZeroing());
    CHECK(!shows(window, "stand still"));
}

/** A zero that never reached the board must not be reported as set. */
void test_zero_not_sent()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    connectSimulator(window);
    CHECK(zeroIsSet(window));
    window.toggleZeroing();
    CHECK(window.isZeroing());

    DeviceLink &link = linkOf(window);
    link.stop(); // from now on commands fail; the packets come from this test
    TelemetryPacket still{};
    for (int i = 0; i < 90 && window.isZeroing(); i++) {
        still.hostTime = kg_vision::clock_seconds();
        still.packet.seq = static_cast<uint32_t>(i);
        still.packet.timestamp_ms = static_cast<uint32_t>(20 * i);
        emit link.packetsReceived({still});
        QTest::qWait(20);
    }
    CHECK(!window.isZeroing());
    CHECK(shows(window, "did not take the command"));
    CHECK(!shows(window, "stand still"));
}

/** Another ratio makes other angles of the same position, another rate does not. */
void test_settings_and_zero()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    connectSimulator(window);
    CHECK(zeroIsSet(window));

    const auto change = [&](const char *button, const std::function<void(SettingsDialog &)> &work) {
        inDialog<SettingsDialog>([&](SettingsDialog &dialog) {
            work(dialog);
            press(dialog, button);
            if (dialog.isVisible()) {
                dialog.reject();
            }
        });
        press(window, "Settings");
    };
    for (const char *button : {"Save settings", "Apply to device"}) {
        const int rate = button[0] == 'S' ? 40 : 60;
        change(button, [&](SettingsDialog &d) { d.findChildren<QSpinBox *>()[0]->setValue(rate); });
        CHECK(valueOf(window, "Zero") != "not set");
        change(button, [&](SettingsDialog &d) {
            d.findChild<QDoubleSpinBox *>()->setValue(rate / 20.0);
        });
        CHECK(valueOf(window, "Zero") == "not set");
        window.toggleZeroing();
        CHECK(zeroIsSet(window));
    }

    /* a file has one scale: nothing is sent while it is written */
    window.setRecording(true);
    CHECK(window.recorder().isRecording());
    inDialog<SettingsDialog>([](SettingsDialog &dialog) {
        CHECK(!buttonWith(dialog, "Apply to device")->isEnabled());
        CHECK(!dialog.findChild<QDoubleSpinBox *>()->isEnabled());
        CHECK(shows(dialog, "recording"));
        dialog.accept();
    });
    press(window, "Settings");
    CHECK(valueOf(window, "Zero") != "not set");
    window.setRecording(false);
}

/** A larger delay must not send the comparison back in time. */
void test_delay_changed()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    window.measureWithSimulator();
    CHECK(waitFor([&] { return window.measurement().differenceCurve(0).t.size() > 30; }));
    inDialog<SettingsDialog>([](SettingsDialog &dialog) {
        for (QSpinBox *box : dialog.findChildren<QSpinBox *>()) {
            if (box->maximum() == 300) {
                box->setValue(200);
            }
        }
        dialog.accept();
    });
    press(window, "Settings");
    CHECK(waitFor([&] { return window.measurement().differenceCurve(0).t.size() > 30; }));
    const std::vector<double> &t = window.measurement().differenceCurve(0).t;
    CHECK(std::is_sorted(t.begin(), t.end()));
}

/** A camera that dies says why, until it is started again. */
void test_camera_dies()
{
    QTemporaryDir folder;
    MainWindow window(withCamera(folder));
    window.show();
    window.toggleCamera();
    CHECK(waitFor([&] { return shows(window, "FPS"); }));
    cameraDies = true;
    CHECK(waitFor([&] { return shows(window, "Camera off"); }));
    CHECK(waitFor([&] { return buttonWith(window, "Start camera")->isEnabled(); }));
    QTest::qWait(100);
    CHECK(window.findChild<PictureView *>()->text().contains("unplugged"));
    bool status = false;
    for (const QLabel *label : window.findChild<CameraPanel *>()->findChildren<QLabel *>()) {
        status = status || label->text().contains("unplugged");
    }
    CHECK(status);
    CHECK(shows(window, "Camera: "));

    cameraDies = false;
    press(window, "Start camera");
    CHECK(waitFor([&] { return shows(window, "FPS"); }));
    CHECK(!shows(window, "unplugged"));
}

/** No new pictures: the last angle is not shown as if it were measured now. */
void test_camera_stands()
{
    QTemporaryDir folder;
    MainWindow window(withCamera(folder));
    window.show();
    window.toggleCamera();
    CHECK(waitFor([&] { return valueOf(window, "Camera") != kNone; }));
    cameraStands = true;
    CHECK(waitFor([&] { return valueOf(window, "Camera") == kNone; }, 2000));
}

/** The search for cameras ends while one of them runs already. */
void test_late_search()
{
    static std::atomic<bool> goOn;
    QTemporaryDir folder;
    MainWindow::Environment e = withCamera(folder);
    goOn = false;
    e.listCameras = [](int) {
        while (!goOn) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return std::vector<kg_vision::CameraInfo>();
    };
    MainWindow window(e);
    window.show();
    auto *panel = window.findChild<CameraPanel *>();
    CHECK(!panel->sourceName().contains("not found")); // nobody knows yet
    window.toggleCamera();
    CHECK(waitFor([&] { return shows(window, "FPS"); }));
    const QString name = panel->sourceName();
    goOn = true;
    CHECK(waitFor([&] { return buttonWith(*panel, "Search again") != nullptr; }));
    CHECK(panel->sourceName() == name);
    for (const QLabel *label : panel->findChildren<QLabel *>()) {
        CHECK(!label->text().contains("No camera found"));
    }
}

/** Closing with a running camera; the thread ends after the window has gone. */
void test_close_with_camera()
{
    QTemporaryDir folder;
    MainWindow window(withCamera(folder));
    window.show();
    window.toggleCamera();
    CHECK(waitFor([&] { return shows(window, "FPS"); }));
    CHECK(window.close());
}

/** The board disappears during a recording: the person must learn that the file is safe. */
void test_lost_while_recording()
{
    QTemporaryDir folder;
    MainWindow window(environment(folder));
    window.show();
    CHECK(shows(window, "Not connected") || !zeroIsSet(window));
    window.measureWithSimulator();
    CHECK(waitFor([&] { return zeroIsSet(window); }, 8000));
    window.setRecording(true);
    CHECK(waitFor([&] { return window.recorder().rowCount() > 20; }));
    const QString path = window.recorder().path();
    auto *link = window.findChild<DeviceLink *>();
    CHECK(link != nullptr);
    emit link->connectionLost();
    CHECK(!window.recorder().isRecording());
    CHECK(shows(window, "connection to the board was lost"));
    CHECK(shows(window, "recording until then is saved"));
    CHECK(QFileInfo(path).size() > 0);
}

/** An empty chart says what is missing. */
void test_empty_chart()
{
    PlotWidget plot;
    ChartSpec spec;
    spec.series.push_back({});
    plot.setSpec(spec);
    plot.resize(400, 200);
    const QImage without = plot.grab().toImage();
    plot.setEmptyText("Start the camera");
    CHECK(plot.grab().toImage() != without);
    plot.setSeriesData(0, {0.0, 1.0}, {0.0, 1.0});
    const QImage values = plot.grab().toImage();
    plot.setEmptyText({});
    CHECK(plot.grab().toImage() == values);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    theme::apply(app);
    for (const int rate : {5, 12, 200}) {
        test_low_rate(rate);
    }
    test_silent_board();
    test_after_disconnecting();
    test_zero_not_sent();
    test_settings_and_zero();
    test_delay_changed();
    test_camera_dies();
    test_camera_stands();
    test_late_search();
    test_close_with_camera();
    test_lost_while_recording();
    test_empty_chart();
    return kg_test_result("test_app_states");
}
