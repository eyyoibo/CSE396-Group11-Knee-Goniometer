/**
 * @file camera_worker.cpp
 * @brief The camera thread (see camera_worker.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/camera_worker.hpp"

#include <QMutexLocker>
#include <cmath>
#include <exception>
#include <utility>

#include "device/simulated_person.h"

using kg_vision::PoseFrame;
using kg_vision::PoseStream;

CameraWorker::CameraWorker(const kg_vision::PoseStreamOptions &options, Factory factory,
                           QObject *parent)
    : QThread(parent), options_(options), factory_(std::move(factory))
{
}

CameraWorker::~CameraWorker()
{
    requestStop();
    wait();
}

void CameraWorker::setSide(kg_vision::SideMode side)
{
    const QMutexLocker lock(&mutex_);
    newSide_ = side;
}

void CameraWorker::setSmoothing(const kg_vision::SmoothingSettings &smoothing)
{
    const QMutexLocker lock(&mutex_);
    newSmoothing_ = smoothing;
}

void CameraWorker::requestStop()
{
    stop_ = true;
}

void CameraWorker::stopAndDelete()
{
    requestStop();
    connect(this, &QThread::finished, this, &QObject::deleteLater);
    if (!isRunning()) {
        deleteLater();
    }
}

void CameraWorker::run()
{
    if (stop_) {
        return;
    }
    bool open = false;
    try {
        const std::unique_ptr<PoseStream> stream = factory_(options_);
        const QString info = QString::fromStdString(stream->open());
        open = true;
        QMetaObject::invokeMethod(this, [this, info] {
            if (!stop_) {
                emit opened(info);
            }
        }, Qt::QueuedConnection);
        capture(*stream);
        stream->close();
    } catch (const std::exception &e) {
        const QString message = QString::fromUtf8(e.what());
        reportFailure(open ? tr("Camera stopped: %1").arg(message) : message);
    }
}

void CameraWorker::capture(PoseStream &stream)
{
    while (!stop_) {
        applySettings(stream);
        std::optional<PoseFrame> frame = stream.read();
        if (frame) {
            offer(std::make_shared<const PoseFrame>(std::move(*frame)));
        } else {
            msleep(1); // read() normally waits itself
        }
    }
}

/** Only this thread touches the stream, so the window never waits for a frame. */
void CameraWorker::applySettings(PoseStream &stream)
{
    std::optional<kg_vision::SideMode> side;
    std::optional<kg_vision::SmoothingSettings> smoothing;
    {
        const QMutexLocker lock(&mutex_);
        side.swap(newSide_);
        smoothing.swap(newSmoothing_);
    }
    if (side) {
        stream.set_side(*side);
    }
    if (smoothing) {
        stream.set_smoothing(*smoothing);
    }
}

/** Keeps the newest frame only: a slow window skips frames and does not lag. */
void CameraWorker::offer(PoseFramePtr frame)
{
    bool scheduled = false;
    {
        const QMutexLocker lock(&mutex_);
        scheduled = waiting_ != nullptr;
        waiting_.swap(frame);
    }
    if (scheduled) {
        dropped_++;
    } else {
        QMetaObject::invokeMethod(this, [this] { deliver(); }, Qt::QueuedConnection);
    }
}

void CameraWorker::deliver()
{
    PoseFramePtr frame;
    {
        const QMutexLocker lock(&mutex_);
        frame.swap(waiting_);
    }
    if (!stop_ && frame != nullptr) {
        emit frameReady(frame);
    }
}

void CameraWorker::reportFailure(const QString &message)
{
    QMetaObject::invokeMethod(this, [this, message] {
        if (!stop_) {
            emit failed(message);
        }
    }, Qt::QueuedConnection);
}

/* ------------------------------------------------------------------- scan */

CameraScanner::CameraScanner(Lister lister, int maxIndex, QObject *parent)
    : QThread(parent), lister_(std::move(lister)), maxIndex_(maxIndex)
{
}

CameraScanner::~CameraScanner()
{
    wait();
}

void CameraScanner::run()
{
    try {
        const std::vector<kg_vision::CameraInfo> cameras = lister_(maxIndex_);
        QMetaObject::invokeMethod(this, [this, cameras] { emit found(cameras); },
                                  Qt::QueuedConnection);
    } catch (const std::exception &e) { // a broken driver can throw from OpenCV
        const QString message = tr("Camera scan failed: %1").arg(QString::fromUtf8(e.what()));
        QMetaObject::invokeMethod(this, [this, message] { emit failed(message); },
                                  Qt::QueuedConnection);
    }
}

/* -------------------------------------------------------------- simulated */

namespace {

constexpr int kFrameMs = 33;
constexpr double kFps = 30.0;
constexpr double kAspect = 640.0 / 480.0;
constexpr double kDelayS = 0.04;
constexpr double kKneeBiasDeg = 2.0;
constexpr double kKneeNoiseDeg = 1.5;
constexpr double kAnkleNoiseDeg = 1.0;

kg_vision::Landmarks toContract(const kg_landmark_t (&in)[KG_LANDMARK_COUNT])
{
    static_assert(kg_vision::kLandmarkCount == KG_LANDMARK_COUNT);
    kg_vision::Landmarks out;
    for (std::size_t i = 0; i < out.size(); i++) {
        out[i] = {in[i].x, in[i].y, in[i].z, in[i].visibility};
    }
    return out;
}

} // namespace

SimulatedCamera::SimulatedCamera(const kg_encoder_history_t *history, QObject *parent)
    : QObject(parent), history_(history), random_(1)
{
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(kFrameMs);
    connect(&timer_, &QTimer::timeout, this, [this] {
        emit frameReady(std::make_shared<const PoseFrame>(frameAt(kg_vision::clock_seconds())));
    });
}

void SimulatedCamera::start()
{
    if (!timer_.isActive()) {
        timer_.start();
        emit opened(tr("Simulated camera: left encoder + 2° bias + noise"));
    }
}

void SimulatedCamera::stop()
{
    timer_.stop();
}

PoseFrame SimulatedCamera::frameAt(double now)
{
    const double left = kg_encoder_history_value_at(history_, now - kDelayS, KG_LEFT);
    const double right = kg_encoder_history_value_at(history_, now - kDelayS, KG_RIGHT);
    PoseFrame frame;
    kg_vision::PoseSample &sample = frame.sample;

    sample.t = now;
    sample.fps = kFps;
    sample.frame_aspect = kAspect;
    if (!std::isfinite(left)) {
        return frame;
    }
    std::normal_distribution<double> noise;
    kg_landmark_t world[KG_LANDMARK_COUNT], image[KG_LANDMARK_COUNT];
    const double knee = left + kKneeBiasDeg + kKneeNoiseDeg * noise(random_);
    kg_sim_person_world(knee, std::isfinite(right) ? right : knee, world);
    kg_sim_person_image(world, kAspect, image);

    sample.side = kg_vision::Side::Left;
    sample.knee = sample.knee_filtered = knee;
    sample.ankle = sample.ankle_filtered =
        KG_SIM_ANKLE_PER_KNEE * knee + kAnkleNoiseDeg * noise(random_);
    sample.valid = sample.ankle_valid = true;
    sample.visibility = image[KG_L_KNEE].visibility;
    sample.landmarks = toContract(image);
    sample.world_landmarks = toContract(world);
    return frame;
}
