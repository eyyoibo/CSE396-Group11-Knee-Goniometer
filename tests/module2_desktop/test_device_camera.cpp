/**
 * @file test_device_camera.cpp
 * @brief The camera thread with fake cameras, the scanner and the simulated
 * camera.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QPointer>
#include <QTimer>
#include <atomic>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>

#include "device/camera_worker.hpp"
#include "device/simulated_person.h"
#include "kg_test.h"
#include "kg_vision/fake_pose_stream.hpp"

using namespace kg_vision;

namespace {

template <typename Condition> bool waitFor(Condition condition, int timeoutMs = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.elapsed() > timeoutMs) {
            return false;
        }
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return true;
}

void processFor(int ms)
{
    waitFor([] { return false; }, ms);
}

struct Log {
    QString info, message;
    int opened = 0, failed = 0;
    std::vector<PoseFramePtr> frames;

    explicit Log(CameraWorker &worker)
    {
        QObject::connect(&worker, &CameraWorker::opened, &worker, [this](const QString &text) {
            opened++;
            info = text;
        });
        QObject::connect(&worker, &CameraWorker::failed, &worker, [this](const QString &text) {
            failed++;
            message = text;
        });
        QObject::connect(&worker, &CameraWorker::frameReady, &worker,
                         [this](const PoseFramePtr &frame) { frames.push_back(frame); });
    }
};

CameraWorker::Factory fake(const FakePoseOptions &options = {})
{
    return [options](const PoseStreamOptions &stream) {
        return std::make_unique<FakePoseStream>(stream, options);
    };
}

/** A camera with faults that can be chosen. */
struct Behaviour {
    std::atomic<int> openMs{0}, readMs{1}, failAfter{-1};
    std::atomic<int> alive{0}, reads{0}, closed{0};
    std::atomic<int> inside{0}; /**< Calls running now: must never be two */
    std::atomic<bool> overlapped{false};
    std::atomic<bool> empty{false};
};

class FaultyStream final : public PoseStream {
public:
    explicit FaultyStream(Behaviour &behaviour) : b_(behaviour) { b_.alive++; }
    ~FaultyStream() override { b_.alive--; }

    std::string open() override
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(b_.openMs));
        return "faulty";
    }

    std::optional<PoseFrame> read() override
    {
        const Guard guard(b_);
        std::this_thread::sleep_for(std::chrono::milliseconds(b_.readMs));
        const int number = b_.reads++;
        if (b_.failAfter >= 0 && number >= b_.failAfter) {
            throw std::runtime_error("cable pulled");
        }
        if (b_.empty) {
            return std::nullopt;
        }
        PoseFrame frame;
        frame.sample.t = number;
        return frame;
    }

    void set_side(SideMode) override { const Guard guard(b_); }
    void set_smoothing(const SmoothingSettings &) override { const Guard guard(b_); }
    void close() noexcept override { b_.closed++; }

private:
    struct Guard {
        explicit Guard(Behaviour &behaviour) : b(behaviour)
        {
            if (b.inside++ > 0) {
                b.overlapped = true;
            }
        }
        ~Guard() { b.inside--; }
        Behaviour &b;
    };
    Behaviour &b_;
};

CameraWorker::Factory faulty(Behaviour &behaviour)
{
    return [&behaviour](const PoseStreamOptions &) {
        return std::make_unique<FaultyStream>(behaviour);
    };
}

void testFakeCamera()
{
    CameraWorker worker({}, fake());
    Log log(worker);
    worker.start();
    CHECK(waitFor([&] { return log.frames.size() >= 10; }));
    CHECK(log.opened == 1 && log.info.contains("fake camera"));
    CHECK(log.frames.back()->sample.valid && log.frames.back()->sample.side == Side::Left);
    CHECK(log.frames.back()->preview.width == 480);
    worker.setSide(SideMode::Right);
    worker.setSmoothing({});
    CHECK(waitFor([&] { return log.frames.back()->sample.side == Side::Right; }));

    worker.requestStop();
    const std::size_t count = log.frames.size();
    CHECK(worker.wait(500));
    processFor(100);
    CHECK(log.frames.size() == count); // nothing after requestStop()
    CHECK(log.failed == 0);
}

void testFailingCamera()
{
    FakePoseOptions options;
    options.open_error = "Camera 7 not found: \xC4\x9F";
    CameraWorker missing({}, fake(options));
    Log missingLog(missing);
    missing.start();
    CHECK(waitFor([&] { return missingLog.failed == 1; }));
    CHECK(missingLog.message == QString::fromUtf8("Camera 7 not found: \xC4\x9F"));
    CHECK(missingLog.opened == 0 && missingLog.frames.empty());
    CHECK(missing.wait(500));

    Behaviour behaviour;
    behaviour.failAfter = 5;
    CameraWorker pulled({}, faulty(behaviour));
    Log pulledLog(pulled);
    pulled.start();
    CHECK(waitFor([&] { return pulledLog.failed == 1; }));
    CHECK(pulledLog.message == "Camera stopped: cable pulled");
    CHECK(pulledLog.opened == 1);
    CHECK(pulled.wait(500));
    CHECK(behaviour.alive == 0);
}

/** The window is busy for a while: it gets the newest frame next, not old ones. */
void testSlowWindow()
{
    Behaviour behaviour;
    CameraWorker worker({}, faulty(behaviour));
    int frames = 0;
    double last = -1.0;
    bool fresh = true;
    QObject::connect(&worker, &CameraWorker::frameReady, &worker, [&](const PoseFramePtr &frame) {
        fresh = fresh && frame->sample.t > last && behaviour.reads - frame->sample.t < 30;
        last = frame->sample.t;
        frames++;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    });
    worker.start();
    CHECK(waitFor([&] { return frames >= 12; }));
    worker.requestStop();
    CHECK(worker.wait(500));
    printf("slow window: %d frames read, %d shown, %llu dropped\n", behaviour.reads.load(), frames,
           static_cast<unsigned long long>(worker.droppedFrames()));
    CHECK(worker.droppedFrames() > 20);
    CHECK(static_cast<int>(worker.droppedFrames()) + frames >= behaviour.reads - 2);
    CHECK(fresh);
}

void testSettingsDoNotBlock()
{
    Behaviour behaviour;
    behaviour.readMs = 300;
    CameraWorker worker({}, faulty(behaviour));
    Log log(worker);
    worker.start();
    CHECK(waitFor([&] { return log.opened == 1; }));
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 100; i++) {
        worker.setSide(i % 2 != 0 ? SideMode::Left : SideMode::Right);
        worker.setSmoothing({});
    }
    CHECK(timer.elapsed() < 50);
    CHECK(waitFor([&] { return log.frames.size() >= 2; }));
    CHECK(!behaviour.overlapped);
}

void testStopWhileOpening()
{
    Behaviour behaviour;
    behaviour.openMs = 700;
    QPointer<CameraWorker> worker = new CameraWorker({}, faulty(behaviour));
    Log log(*worker);
    worker->start();
    processFor(50);
    QElapsedTimer timer;
    timer.start();
    worker->stopAndDelete();
    CHECK(timer.elapsed() < 50);
    CHECK(!worker.isNull());
    CHECK(waitFor([&] { return worker.isNull(); }));
    CHECK(log.opened == 0 && log.failed == 0 && log.frames.empty());
    CHECK(behaviour.alive == 0 && behaviour.closed == 1 && behaviour.reads == 0);

    QPointer<CameraWorker> idle = new CameraWorker({}, faulty(behaviour));
    idle->stopAndDelete(); // was never started
    CHECK(waitFor([&] { return idle.isNull(); }));
}

void testManyCycles()
{
    Behaviour behaviour;
    for (int i = 0; i < 50; i++) {
        CameraWorker worker({}, faulty(behaviour));
        Log log(worker);
        behaviour.empty = i % 5 == 0;
        worker.start();
        if (i % 5 != 0) {
            CHECK(waitFor([&] { return log.frames.size() >= 2; }));
        } else {
            processFor(i % 10);
        }
    }
    CHECK(behaviour.alive == 0);
}

void testScanner()
{
    std::vector<CameraInfo> cameras;
    QString message;
    int maxIndex = 0;
    CameraScanner scanner([&](int index) {
        maxIndex = index;
        return list_fake_cameras(index);
    });
    QObject::connect(&scanner, &CameraScanner::found, &scanner,
                     [&](const std::vector<CameraInfo> &found) { cameras = found; });
    scanner.start();
    CHECK(waitFor([&] { return cameras.size() == 1; }));
    CHECK(maxIndex == kMaxCameraIndex);

    CameraScanner broken([](int) -> std::vector<CameraInfo> {
        throw std::runtime_error("driver");
    });
    QObject::connect(&broken, &CameraScanner::failed, &broken,
                     [&](const QString &text) { message = text; });
    broken.start();
    CHECK(waitFor([&] { return !message.isEmpty(); }));
    CHECK(message == "Camera scan failed: driver");
}

double flexion(const Landmarks &p, std::size_t side, double aspect)
{
    const auto &hip = p[KG_L_HIP + side], &knee = p[KG_L_KNEE + side],
               &ankle = p[KG_L_ANKLE + side];
    const double ax = (hip.x - knee.x) * aspect, ay = hip.y - knee.y;
    const double bx = (ankle.x - knee.x) * aspect, by = ankle.y - knee.y;
    const double cosine = (ax * bx + ay * by) / (std::hypot(ax, ay) * std::hypot(bx, by));
    return 180.0 - std::acos(cosine) * 180.0 / 3.14159265358979323846;
}

void testSimulatedCamera()
{
    auto history = std::make_unique<kg_encoder_history_t>();
    kg_encoder_history_init(history.get());
    SimulatedCamera camera(history.get());

    PoseFrame nobody = camera.frameAt(10.0); // no encoder, no person
    CHECK(!nobody.sample.valid && std::isnan(nobody.sample.knee) && !nobody.sample.landmarks);

    for (int i = 0; i <= 500; i++) { // 10 s of a slow ramp from 0 to 100 degrees
        kg_encoder_history_add(history.get(), 100.0 + i * 0.02, static_cast<uint32_t>(i * 20),
                               i * 0.2, i * 0.2 + 2.0);
    }
    double sum = 0.0, squares = 0.0;
    int frames = 0;
    for (double t = 100.1; t < 110.0; t += 0.033) {
        const PoseSample sample = camera.frameAt(t).sample;
        const double error = sample.knee - (t - 100.0) * 10.0; // 40 ms late: 0.4 degrees less

        sum += error;
        squares += error * error;
        frames++;
        CHECK(sample.valid && sample.side == Side::Left && sample.t == t);
        CHECK(sample.landmarks.has_value() && sample.world_landmarks.has_value());
        CHECK_NEAR(flexion(*sample.world_landmarks, 0, 1.0), std::fabs(sample.knee), 1e-6);
        CHECK_NEAR(flexion(*sample.landmarks, 0, sample.frame_aspect), std::fabs(sample.knee),
                   1e-6);
        for (const Landmark &point : *sample.landmarks) {
            CHECK(point.x > 0.03 && point.x < 0.97 && point.y > 0.03 && point.y < 0.97);
        }
        // Looks to the left of the picture, so the left side is the closer one.
        CHECK((*sample.world_landmarks)[KG_L_FOOT_INDEX].x
              < (*sample.world_landmarks)[KG_L_HEEL].x);
        CHECK((*sample.world_landmarks)[KG_L_HIP].z < (*sample.world_landmarks)[KG_R_HIP].z);
    }
    const double mean = sum / frames;
    const double deviation = std::sqrt(squares / frames - mean * mean);
    printf("simulated camera: bias %.2f, noise %.2f over %d frames\n", mean, deviation, frames);
    CHECK_NEAR(mean, 1.6, 0.35);
    CHECK_NEAR(deviation, 1.5, 0.3);

    int shown = 0;
    QObject::connect(&camera, &SimulatedCamera::frameReady, &camera,
                     [&](const PoseFramePtr &) { shown++; });
    camera.start();
    processFor(1000);
    camera.stop();
    CHECK(shown >= 24 && shown <= 32);
    const int stopped = shown;
    processFor(100);
    CHECK(shown == stopped && !camera.isRunning());
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testFakeCamera();
    testFailingCamera();
    testSlowWindow();
    testSettingsDoNotBlock();
    testStopWhileOpening();
    testManyCycles();
    testScanner();
    testSimulatedCamera();
    return kg_test_result("test_device_camera");
}
