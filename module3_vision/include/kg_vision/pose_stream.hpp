/**
 * @file pose_stream.hpp
 * @brief The contract between the camera pipeline (Module 3) and its users.
 *
 * The desktop application reaches the camera only through this header, which
 * therefore contains no Qt and no OpenCV type. The fields are those of the
 * Python PoseStream.read(). A change needs the agreement of both sides
 * (docs/porting/desktop.md, docs/porting/vision_mobile.md).
 *
 *     auto stream = kg_vision::make_pose_stream(options);
 *     std::string info = stream->open();            // throws on failure
 *     while (running) {
 *         if (auto frame = stream->read()) { ... }  // empty = no frame yet
 *     }
 *     stream->close();
 *
 * Threads: a PoseStream is not synchronised. One thread at a time may call it;
 * the desktop's camera thread holds a lock around every call. open() and
 * read() block, so neither belongs on a GUI thread.
 *
 * Text: every std::string here is UTF-8, in both directions: model_path, the
 * video file in source, backend, the text returned by open(), exception
 * messages and camera labels. Paths may contain non-ASCII letters, and on
 * Windows the narrow file functions expect the ANSI code page instead, so the
 * implementation has to convert a path before it opens the file. Qt code uses
 * QString::toUtf8() / fromUtf8(), not toLocal8Bit().
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_VISION_POSE_STREAM_HPP
#define KG_VISION_POSE_STREAM_HPP

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace kg_vision {

/**
 * Seconds on the clock of PoseSample::t (monotonic, arbitrary origin). Encoder
 * packets must be stamped with the same clock to be paired with the frames.
 */
inline double clock_seconds()
{
    using seconds = std::chrono::duration<double>;
    return seconds(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** The leg that is measured. None: nobody was found. */
enum class Side { None, Left, Right };

/** Which leg to measure; Auto takes the one facing the camera. */
enum class SideMode { Auto, Left, Right };

/** "left", "right" or "", as written to the CSV files. */
inline const char *side_name(Side side)
{
    return side == Side::Left ? "left" : side == Side::Right ? "right" : "";
}

inline constexpr std::size_t kLandmarkCount = 33; ///< MediaPipe Pose landmarks

struct Landmark {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double visibility = 0.0; ///< 0 .. 1
};

using Landmarks = std::array<Landmark, kLandmarkCount>;

/** Angles of one frame, degrees; an angle that was not measured is NaN. */
struct PoseSample {
    static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

    double t = 0.0;               ///< Time the frame was taken, see clock_seconds();
                                  ///< for a video file the position in it
    Side side = Side::None;
    double knee = kNaN;           ///< Knee flexion from the raw landmarks
    double knee_filtered = kNaN;  ///< The same after the display smoothing
    double ankle = kNaN;
    double ankle_filtered = kNaN;
    bool valid = false;           ///< Hip, knee and ankle are visible enough
    bool ankle_valid = false;     ///< Knee, ankle and foot are visible enough
    double visibility = 0.0;      ///< Lowest visibility of the knee's landmarks
    double fps = 0.0;             ///< Measured frame rate
    double frame_aspect = 1.0;    ///< Frame width / height

    /**
     * The raw pose in the picture: x and y as a fraction of width and height
     * (y down), z on about the scale of x, smaller = closer to the camera.
     * Empty if nobody was found.
     */
    std::optional<Landmarks> landmarks;

    /**
     * The same pose in metres with the origin between the hips: x to the
     * right of the picture, y down, z away from the camera. May be empty even
     * if landmarks is not.
     */
    std::optional<Landmarks> world_landmarks;
};

/** The annotated picture: 8-bit RGB, rows from top to bottom without padding. */
struct PreviewImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb; ///< width * height * 3 bytes
};

struct PoseFrame {
    PoseSample sample;
    PreviewImage preview;
};

/** What to do with one automatic camera control when the camera opens. */
struct ControlSetting {
    enum class Mode {
        Lock,  ///< Let it settle, then hold that value
        Auto,  ///< Leave the driver alone
        Manual ///< Set value
    };

    Mode mode = Mode::Lock;
    double value = 0.0; ///< Driver units: exposure e.g. -6, white balance in kelvin

    static ControlSetting lock() { return {}; }
    static ControlSetting automatic() { return { Mode::Auto, 0.0 }; }
    static ControlSetting manual(double v) { return { Mode::Manual, v }; }
};

struct ControlSettings {
    ControlSetting exposure;
    ControlSetting white_balance;
    ControlSetting focus;
    double settle_s = 1.5;              ///< Time the automatic controls get before the lock
    double step_s = 0.35;               ///< Time a new value gets before it is measured
    int measure_frames = 6;             ///< Frames averaged per brightness measurement
    double verify_s = 1.0;              ///< The chosen exposure is held this long, then checked
    double min_fps_ratio = 0.8;         ///< Locked FPS must stay above this x automatic FPS
    double brightness_tolerance = 0.15; ///< Relative, at least 15 grey levels
};

/** Smoothing of the displayed angles; knee and ankle themselves stay raw. */
struct SmoothingSettings {
    double cutoff_hz = 0.0;           ///< Low-pass filter, 0 = off
    int median_window = 1;            ///< Running median, 1 = off
    bool landmark_smoothing = true;   ///< One Euro filter on the landmarks
    double angle_min_cutoff_hz = 0.2; ///< One Euro filter on the angle, 0 = off
    double angle_beta = 0.05;
};

struct PoseStreamOptions {
    std::variant<int, std::string> source = 1; ///< Camera index or video file
    SideMode side = SideMode::Auto;
    std::string model_path;                    ///< Empty = the default model file
    int width = 640;
    int height = 480;
    int fps = 30;
    double visibility = 0.6;                   ///< Threshold of PoseSample::valid
    SmoothingSettings smoothing;
    int preview_width = 480;
    std::string backend = "auto";              ///< "auto", "msmf" or "dshow"
    ControlSettings controls;
    int rotate = 0;                            ///< Clockwise: 0, 90, 180 or 270
};

/** Camera to knee and ankle angles, one frame per read(). */
class PoseStream {
public:
    virtual ~PoseStream() = default;
    PoseStream(const PoseStream &) = delete;
    PoseStream &operator=(const PoseStream &) = delete;

    /**
     * Loads the model and opens the camera; can take several seconds.
     *
     * @return Text for the user, e.g. "640x480 @ 30 FPS; exposure locked -6".
     * @throws std::runtime_error with a message for the user if the model is
     *         missing or the camera cannot be opened.
     */
    virtual std::string open() = 0;

    /**
     * Waits for the next frame and processes it.
     *
     * @return Empty if the stream is not open or delivered no frame this time;
     *         the caller may simply try again.
     * @throws std::runtime_error if the capture failed for good.
     */
    virtual std::optional<PoseFrame> read() = 0;

    /** Takes effect from the next read(). */
    virtual void set_side(SideMode side) = 0;

    /** Takes effect from the next read(). */
    virtual void set_smoothing(const SmoothingSettings &smoothing) = 0;

    /** Releases the camera; safe to call twice or without open(). */
    virtual void close() noexcept = 0;

protected:
    PoseStream() = default;
};

/** A camera that returned a frame, e.g. {0, "Camera 0 - 640x480 @ 30 FPS (MSMF)"}. */
struct CameraInfo {
    int index = 0;
    std::string label;
};

inline constexpr int kMaxCameraIndex = 5;

/* Implemented by the kg_vision library (OpenCV + MediaPipe). */

/** The camera pipeline; nothing is opened before PoseStream::open(). */
std::unique_ptr<PoseStream> make_pose_stream(const PoseStreamOptions &options);

/** Probes the indices 0 .. max_index; takes a second or two per camera. */
std::vector<CameraInfo> list_cameras(int max_index = kMaxCameraIndex);

} // namespace kg_vision

#endif // KG_VISION_POSE_STREAM_HPP
