/**
 * @file camera_capture.hpp
 * @brief Pictures from a live camera or a video file, with monotonic times.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_CAMERA_CAPTURE_HPP
#define KG_CAMERA_CAPTURE_HPP

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <opencv2/core.hpp>

#include "frame_source.hpp"
#include "kg/camera_policy.h"
#include "kg_vision/pose_stream.hpp"

namespace kg_vision {

/** Camera index or UTF-8 path of a video file. */
using CameraSource = std::variant<int, std::string>;

/** The part of cv::VideoCapture that is used; tests supply their own. */
class CaptureDevice {
public:
    /** Releases the camera. */
    virtual ~CaptureDevice() = default;
    virtual bool is_opened() const = 0;
    virtual bool read(cv::Mat &frame) = 0;
    virtual double get(int property) = 0;
    virtual bool set(int property, double value) = 0;
    virtual std::string backend_name() = 0;
};

using DeviceOpener =
    std::function<std::unique_ptr<CaptureDevice>(const CameraSource &source, int api)>;

/** cv::VideoCapture. */
std::unique_ptr<CaptureDevice> open_opencv_device(const CameraSource &source, int api);

/**
 * Capture backends to try, in order.
 *
 * On Windows Media Foundation first, which runs the A4Tech side camera at 25 to
 * 30 FPS where DirectShow reaches 15, then DirectShow. Media Foundation hangs
 * while opening some cameras (the laptop camera and the Logitech C270 on the
 * team laptop), which open_timeout_s ends. Elsewhere the platform's default.
 */
std::vector<int> default_backends();

/** How cameras are opened; the defaults are the real thing. */
struct CaptureSystem {
    DeviceOpener open = open_opencv_device;
    std::vector<int> backends = default_backends();
    double open_timeout_s = 5.0; ///< Then the next backend is tried
    double dark_probe_s = 1.0;   ///< Time a black camera gets to start its exposure
};

/** Below this mean grey level a probed camera is reported as dark. */
inline constexpr double kDarkImageLevel = 15.0;

struct CaptureOptions {
    CameraSource source = 0;
    int width = 640; ///< Requested; the driver may refuse
    int height = 480;
    int fps = 30;
    std::string backend = "auto"; ///< "auto", "msmf" or "dshow"
    /** Exposure, white balance and focus; empty leaves the driver alone. */
    std::optional<kg_camera_settings_t> controls;
    /**
     * Reads a live camera in a background thread that keeps only the newest
     * picture, so the pipeline always gets the latest one and never waits for
     * the driver while one is ready. Ignored for a video file, where no picture
     * may be skipped.
     */
    bool threaded = true;
    /** Clockwise, for a camera that delivers its picture upside down or sideways. */
    int rotate = 0;
};

/**
 * A live camera (time: clock_seconds() right after the picture was read) or a
 * video file (time: position in the video).
 */
class CameraCapture : public FrameSource {
public:
    /** @throws std::runtime_error for an unknown backend or rotation. */
    explicit CameraCapture(const CaptureOptions &options, const CaptureSystem &system = {});
    ~CameraCapture() override;
    CameraCapture(const CameraCapture &) = delete;
    CameraCapture &operator=(const CameraCapture &) = delete;

    /**
     * Opens the source. A camera is asked for the resolution, the rate, MJPG
     * (many USB cameras reach their full rate only with it) and a buffer of one
     * picture, and must deliver a picture to count as open.
     */
    bool start();
    /** Gives changed controls back to the driver and releases the camera. */
    void stop() noexcept;

    /** Size of the rotated picture, as accepted by the driver. */
    SourceInfo info() const override { return info_; }
    bool read(cv::Mat &frame, double &t) override;

    /** True once the background reader gave up (unplugged or claimed). */
    bool failed() const;
    /** Camera pictures that were replaced before read() took them. */
    long frames_skipped() const;
    /** Outcome of the controls; NULL if none were applied. */
    const kg_camera_report_t *control_report() const;

private:
    class Reader;

    bool read_raw(cv::Mat &frame, double &t);
    void configure(CaptureDevice &device) const;

    CaptureOptions options_;
    CaptureSystem system_;
    SourceInfo info_;
    bool is_file_ = false;
    std::shared_ptr<CaptureDevice> device_;
    std::unique_ptr<Reader> reader_;
    std::optional<kg_camera_report_t> report_;
    long skipped_ = 0;
};

/** What a camera delivered when it was tried. */
struct CameraProbe {
    int width = 0;
    int height = 0;
    double fps = 0.0;
    std::string backend;
    double brightness = 0.0; ///< Mean grey level
};

/**
 * Opens a camera for a moment. It only counts as usable if it delivers a
 * picture: Windows also "opens" virtual devices that never do.
 */
std::optional<CameraProbe> probe_camera(int index, const CaptureSystem &system = {});

/** E.g. "Camera 0 - 640x480 @ 30 FPS (MSMF)". */
std::string camera_label(int index, const CameraProbe &probe);

} // namespace kg_vision

#endif // KG_CAMERA_CAPTURE_HPP
