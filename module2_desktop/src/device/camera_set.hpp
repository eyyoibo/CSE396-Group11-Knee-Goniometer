/**
 * @file camera_set.hpp
 * @brief The one or two cameras that are running.
 *
 * With two cameras each measures one leg, so both knees are seen at the same time:
 * the first one takes the leg that was asked for, the second one always the other.
 * Each camera has a thread of its own. If one of them fails, the other goes on alone
 * and measures as if it had been the only one.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_DEVICE_CAMERA_SET_HPP
#define KG_DESKTOP_DEVICE_CAMERA_SET_HPP

#include <QObject>
#include <QString>
#include <array>
#include <optional>
#include <vector>

#include "device/camera_worker.hpp"

class CameraSet : public QObject {
    Q_OBJECT

public:
    static constexpr int kMax = 2;

    /** Where one camera's frames come from; empty = the simulated camera. */
    using Source = std::optional<int>;

    /** @param history Encoder angles for simulated cameras; must outlive this object. */
    CameraSet(CameraWorker::Factory factory, const kg_encoder_history_t *history,
              QObject *parent = nullptr);

    /**
     * Opens the cameras; does nothing while some are running.
     * @param sources One or two, not the same camera twice.
     * @param options For all of them; source and side are filled in here.
     */
    void start(const std::vector<Source> &sources, const kg_vision::PoseStreamOptions &options);
    /** Returns at once; a camera can be opened again when isClosing() is false. */
    void stop();

    bool isRunning() const { return count() > 0; }
    bool isRunning(int slot) const;
    bool isSimulated(int slot) const { return slots_[slot].simulated != nullptr; }
    int count() const;
    /** The camera that shows the body: the first one that is running, -1 = none. */
    int mainSlot() const;
    bool isClosing() const { return closing_ > 0; }

    /** The leg of the first camera. */
    void setSide(kg_vision::SideMode side);
    void setSmoothing(const kg_vision::SmoothingSettings &smoothing);

signals:
    void opened(int slot, const QString &info);
    /** This camera is already closed; the other one, if there is one, goes on. */
    void failed(int slot, const QString &message);
    void frameReady(int slot, const PoseFramePtr &frame);
    /** A camera that was stopped has let its device go. */
    void closed();

private:
    struct Slot {
        CameraWorker *worker = nullptr;
        SimulatedCamera *simulated = nullptr;
        kg_vision::SideMode asked = kg_vision::SideMode::Auto;
    };

    void close(int slot);
    void ask(int slot, kg_vision::SideMode side);
    void shareLegs();
    void take(int slot, const PoseFramePtr &frame);

    const CameraWorker::Factory factory_;
    const kg_encoder_history_t *history_;
    std::array<Slot, kMax> slots_;
    kg_vision::SideMode side_ = kg_vision::SideMode::Auto;
    kg_vision::Side measured_ = kg_vision::Side::None; /**< By the main camera */
    int closing_ = 0;
};

#endif /* KG_DESKTOP_DEVICE_CAMERA_SET_HPP */
