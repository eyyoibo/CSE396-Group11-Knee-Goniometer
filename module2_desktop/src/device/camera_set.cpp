/**
 * @file camera_set.cpp
 * @brief Implementation of camera_set.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/camera_set.hpp"

#include <algorithm>
#include <utility>

using kg_vision::Side;
using kg_vision::SideMode;

CameraSet::CameraSet(CameraWorker::Factory factory, const kg_encoder_history_t *history,
                     QObject *parent)
    : QObject(parent), factory_(std::move(factory)), history_(history)
{
}

bool CameraSet::isRunning(int slot) const
{
    return slot >= 0 && slot < kMax
           && (slots_[slot].worker != nullptr || slots_[slot].simulated != nullptr);
}

int CameraSet::count() const
{
    int running = 0;
    for (int slot = 0; slot < kMax; slot++) {
        running += isRunning(slot);
    }
    return running;
}

int CameraSet::mainSlot() const
{
    for (int slot = 0; slot < kMax; slot++) {
        if (isRunning(slot)) {
            return slot;
        }
    }
    return -1;
}

void CameraSet::start(const std::vector<Source> &sources,
                      const kg_vision::PoseStreamOptions &options)
{
    if (isRunning()) {
        return;
    }
    side_ = options.side;
    measured_ = Side::None;
    const int number = std::min(int(sources.size()), kMax);
    for (int slot = 0; slot < number; slot++) {
        Slot &camera = slots_[slot];

        camera.asked = slot == 0 ? side_ : side_ == SideMode::Left ? SideMode::Right
                                       : side_ == SideMode::Right ? SideMode::Left
                                                                  : SideMode::Auto;
        if (!sources[slot]) {
            camera.simulated =
                new SimulatedCamera(history_, this, slot == 0 ? Side::Left : Side::Right);
            connect(camera.simulated, &SimulatedCamera::opened, this,
                    [this, slot](const QString &info) { emit opened(slot, info); });
            connect(camera.simulated, &SimulatedCamera::frameReady, this,
                    [this, slot](const PoseFramePtr &frame) { take(slot, frame); });
            continue;
        }
        kg_vision::PoseStreamOptions own = options;
        own.source = *sources[slot];
        own.side = camera.asked;
        camera.worker = new CameraWorker(own, factory_, this);
        connect(camera.worker, &CameraWorker::opened, this,
                [this, slot](const QString &info) { emit opened(slot, info); });
        connect(camera.worker, &CameraWorker::frameReady, this,
                [this, slot](const PoseFramePtr &frame) { take(slot, frame); });
        connect(camera.worker, &CameraWorker::failed, this, [this, slot](const QString &message) {
            close(slot);
            measured_ = Side::None;
            shareLegs();
            emit failed(slot, message);
        });
    }
    // Only now: a slot that answers at once must find the other one in its place.
    for (int slot = 0; slot < number; slot++) {
        if (slots_[slot].worker != nullptr) {
            slots_[slot].worker->start();
        } else if (slots_[slot].simulated != nullptr) {
            slots_[slot].simulated->start();
        }
    }
}

void CameraSet::stop()
{
    for (int slot = 0; slot < kMax; slot++) {
        close(slot);
    }
}

void CameraSet::close(int slot)
{
    Slot &camera = slots_[slot];

    if (camera.worker != nullptr) {
        disconnect(camera.worker, nullptr, this, nullptr);
        closing_++;
        connect(camera.worker, &QObject::destroyed, this, [this] {
            closing_--;
            emit closed();
        });
        camera.worker->stopAndDelete();
        camera.worker = nullptr;
    }
    if (camera.simulated != nullptr) {
        disconnect(camera.simulated, nullptr, this, nullptr);
        camera.simulated->stop();
        camera.simulated->deleteLater();
        camera.simulated = nullptr;
    }
}

void CameraSet::ask(int slot, SideMode side)
{
    Slot &camera = slots_[slot];

    if (camera.worker != nullptr && camera.asked != side) {
        camera.worker->setSide(side);
    }
    camera.asked = side;
}

/** The main camera measures what was asked for, the other camera the other leg. */
void CameraSet::shareLegs()
{
    const int main = mainSlot();

    if (main < 0) {
        return;
    }
    ask(main, side_);
    const Side taken = side_ == SideMode::Left    ? Side::Left
                       : side_ == SideMode::Right ? Side::Right
                                                  : measured_;
    for (int slot = main + 1; slot < kMax; slot++) {
        ask(slot, taken == Side::Left    ? SideMode::Right
                  : taken == Side::Right ? SideMode::Left
                                         : SideMode::Auto);
    }
}

void CameraSet::take(int slot, const PoseFramePtr &frame)
{
    if (slot == mainSlot() && frame->sample.side != Side::None
        && frame->sample.side != measured_) {
        measured_ = frame->sample.side;
        shareLegs();
    }
    emit frameReady(slot, frame);
}

void CameraSet::setSide(SideMode side)
{
    side_ = side;
    shareLegs();
}

void CameraSet::setSmoothing(const kg_vision::SmoothingSettings &smoothing)
{
    for (Slot &camera : slots_) {
        if (camera.worker != nullptr) {
            camera.worker->setSmoothing(smoothing);
        }
    }
}
