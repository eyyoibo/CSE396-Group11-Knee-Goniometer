/**
 * @file camera_worker.hpp
 * @brief The camera of Module 3 in a thread, the search for cameras, and a
 * simulated camera.
 *
 * This library knows only the contract kg_vision/pose_stream.hpp. The program
 * passes the real functions:
 *
 *     auto *camera = new CameraWorker(options, kg_vision::make_pose_stream, this);
 *     connect(camera, &CameraWorker::frameReady, this, &Window::onFrame);
 *     camera->start();
 *     ...
 *     camera->stopAndDelete();   // returns at once, also while it is opening
 *
 * All signals are emitted in the thread the object lives in; the worker emits
 * none after requestStop().
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_DEVICE_CAMERA_WORKER_HPP
#define KG_DESKTOP_DEVICE_CAMERA_WORKER_HPP

#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <vector>

#include "kg/comparison.h"
#include "kg_vision/pose_stream.hpp"

using PoseFramePtr = std::shared_ptr<const kg_vision::PoseFrame>;

class CameraWorker : public QThread {
    Q_OBJECT

public:
    using Factory = std::function<std::unique_ptr<kg_vision::PoseStream>(
        const kg_vision::PoseStreamOptions &)>;

    CameraWorker(const kg_vision::PoseStreamOptions &options, Factory factory,
                 QObject *parent = nullptr);
    /** Waits for the thread, which can take seconds while the camera is opening. */
    ~CameraWorker() override;

    /** Both take effect from the next frame and never block. */
    void setSide(kg_vision::SideMode side);
    void setSmoothing(const kg_vision::SmoothingSettings &smoothing);

    /** Asks the thread to end; returns at once. */
    void requestStop();
    /** requestStop(), and the object deletes itself when the thread has ended. */
    void stopAndDelete();

    /** Frames that a newer one replaced because the window was busy. */
    quint64 droppedFrames() const { return dropped_; }

signals:
    void opened(const QString &info);
    /** The camera could not be opened or was lost; the thread ends. */
    void failed(const QString &message);
    /** The newest frame. The next one waits until all slots have returned. */
    void frameReady(const PoseFramePtr &frame);

protected:
    void run() override;

private:
    void capture(kg_vision::PoseStream &stream);
    void applySettings(kg_vision::PoseStream &stream);
    void offer(PoseFramePtr frame);
    void deliver();
    void reportFailure(const QString &message);

    const kg_vision::PoseStreamOptions options_;
    const Factory factory_;
    std::atomic<bool> stop_{false};
    std::atomic<quint64> dropped_{0};
    QMutex mutex_; /**< Guards the members below */
    std::optional<kg_vision::SideMode> newSide_;
    std::optional<kg_vision::SmoothingSettings> newSmoothing_;
    PoseFramePtr waiting_;
};

/** Looks for usable cameras; takes a second or two per camera. */
class CameraScanner : public QThread {
    Q_OBJECT

public:
    /** The program passes kg_vision::list_cameras. */
    using Lister = std::function<std::vector<kg_vision::CameraInfo>(int maxIndex)>;

    explicit CameraScanner(Lister lister, int maxIndex = kg_vision::kMaxCameraIndex,
                           QObject *parent = nullptr);
    ~CameraScanner() override; /**< Waits for the scan. */

signals:
    void found(const std::vector<kg_vision::CameraInfo> &cameras); /**< May be empty */
    void failed(const QString &message);

protected:
    void run() override;

private:
    const Lister lister_;
    const int maxIndex_;
};

/**
 * A camera that is not there: a person in side view whose knees follow the
 * encoders 40 ms late, with 2 degrees of bias and 1.5 degrees of noise. Frames
 * have no picture. Without encoder angles nobody is in the picture. It stands on
 * the left of the person, or on the right if it is the second camera.
 */
class SimulatedCamera : public QObject {
    Q_OBJECT

public:
    /** @param history Encoder angles; must outlive this object, same thread. */
    explicit SimulatedCamera(const kg_encoder_history_t *history, QObject *parent = nullptr,
                             kg_vision::Side side = kg_vision::Side::Left);

    void start(); /**< 30 frames per second */
    void stop();
    bool isRunning() const { return timer_.isActive(); }

    /** The frame at @p now (kg_vision::clock_seconds()). */
    kg_vision::PoseFrame frameAt(double now);

signals:
    void opened(const QString &info);
    void frameReady(const PoseFramePtr &frame);

private:
    const kg_encoder_history_t *history_;
    const kg_vision::Side side_;
    QTimer timer_;
    std::mt19937 random_;
};

#endif /* KG_DESKTOP_DEVICE_CAMERA_WORKER_HPP */
