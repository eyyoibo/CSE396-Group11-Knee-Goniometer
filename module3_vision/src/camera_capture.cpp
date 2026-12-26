/**
 * @file camera_capture.cpp
 * @brief Pictures from a live camera or a video file, see camera_capture.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "camera_capture.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <thread>

#include <opencv2/videoio.hpp>

namespace kg_vision {

namespace {

std::chrono::duration<double> seconds(double s)
{
    return std::chrono::duration<double>(s);
}

class OpenCvDevice : public CaptureDevice {
public:
    OpenCvDevice(const CameraSource &source, int api)
    {
        if (const int *index = std::get_if<int>(&source)) {
            capture_.open(*index, api);
        } else {
            capture_.open(std::get<std::string>(source), api);
        }
    }
    bool is_opened() const override { return capture_.isOpened(); }
    bool read(cv::Mat &frame) override { return capture_.read(frame) && frame.type() == CV_8UC3; }
    double get(int property) override { return capture_.get(property); }
    bool set(int property, double value) override { return capture_.set(property, value); }
    std::string backend_name() override
    {
        try {
            return capture_.getBackendName();
        } catch (const cv::Exception &) {
            return "";
        }
    }

private:
    cv::VideoCapture capture_;
};

/**
 * Opens a camera and gives up after the timeout. The driver call runs in a
 * detached thread, because a hanging driver cannot be interrupted. A camera
 * that opens too late is released at once, so it is not kept busy.
 */
std::unique_ptr<CaptureDevice> open_with_timeout(const CaptureSystem &system,
                                                 const CameraSource &source, int api)
{
    struct Shared {
        std::mutex mutex;
        std::condition_variable done;
        bool finished = false;
        std::unique_ptr<CaptureDevice> device;
    };
    const auto shared = std::make_shared<Shared>();

    std::thread([shared, open = system.open, source, api] {
        std::unique_ptr<CaptureDevice> device;
        try {
            device = open(source, api);
        } catch (const std::exception &) {
            /* counts as not opened */
        }
        const std::lock_guard<std::mutex> lock(shared->mutex);
        shared->finished = true;
        shared->device = std::move(device); /* freed with shared if nobody waits */
        shared->done.notify_all();
    }).detach();

    std::unique_lock<std::mutex> lock(shared->mutex);
    shared->done.wait_for(lock, seconds(system.open_timeout_s), [&] { return shared->finished; });
    return std::move(shared->device);
}

/** One picture; a driver error counts as no picture. */
bool read_picture(CaptureDevice &device, cv::Mat &frame)
{
    try {
        return device.read(frame) && !frame.empty();
    } catch (const cv::Exception &) {
        return false;
    }
}

/** Some drivers report "opened" but never return a picture. */
bool delivers_frames(CaptureDevice &device)
{
    cv::Mat frame;
    for (int i = 0; i < 20; i++) {
        if (read_picture(device, frame)) {
            return true;
        }
        std::this_thread::sleep_for(seconds(0.05));
    }
    return false;
}

int api_of(const std::string &backend)
{
    return backend == "msmf" ? cv::CAP_MSMF : cv::CAP_DSHOW;
}

/** Mean over the three channels, 0 .. 255. */
double mean_level(const cv::Mat &frame)
{
    const cv::Scalar mean = cv::mean(frame);
    return (mean[0] + mean[1] + mean[2]) / 3.0;
}

/* ---- The camera as kg/camera_policy.h sees it ---- */

double driver_get(void *ctx, int property)
{
    return static_cast<CaptureDevice *>(ctx)->get(property);
}

bool driver_set(void *ctx, int property, double value)
{
    return static_cast<CaptureDevice *>(ctx)->set(property, value);
}

bool driver_read(void *ctx, kg_frame_means_t *means)
{
    cv::Mat frame;
    if (!read_picture(*static_cast<CaptureDevice *>(ctx), frame)) {
        return false;
    }
    if (means != nullptr) { /* every 4th pixel in both directions is enough */
        double sum[3] = { 0.0, 0.0, 0.0 };
        long n = 0;
        for (int y = 0; y < frame.rows; y += 4) {
            const cv::Vec3b *row = frame.ptr<cv::Vec3b>(y);
            for (int x = 0; x < frame.cols; x += 4, n++) {
                for (int c = 0; c < 3; c++) {
                    sum[c] += row[x][c];
                }
            }
        }
        const double count = static_cast<double>(n);
        *means = { sum[0] / count, sum[1] / count, sum[2] / count };
    }
    return true;
}

double driver_clock(void *)
{
    return clock_seconds();
}

kg_camera_driver_t driver_of(CaptureDevice &device)
{
    return { &device, driver_get, driver_set, driver_read, driver_clock };
}

} // namespace

std::unique_ptr<CaptureDevice> open_opencv_device(const CameraSource &source, int api)
{
    return std::make_unique<OpenCvDevice>(source, api);
}

std::vector<int> default_backends()
{
#ifdef _WIN32
    return { cv::CAP_MSMF, cv::CAP_DSHOW };
#else
    return { cv::CAP_ANY };
#endif
}

/* ------------------------------------------------------- background reader */

/** Thread that keeps the newest picture of a camera and the time it came. */
class CameraCapture::Reader {
public:
    explicit Reader(std::shared_ptr<CaptureDevice> device)
        : state_(std::make_shared<State>()), thread_(run, state_, std::move(device))
    {
    }

    /**
     * Ends the thread; a driver that does not return within 2 s keeps it, and
     * the camera is then released when the driver returns.
     * @return false in that case.
     */
    bool stop()
    {
        std::unique_lock<std::mutex> lock(state_->mutex);
        state_->stop = true;
        const bool ended =
            state_->changed.wait_for(lock, seconds(2.0), [&] { return state_->ended; });
        lock.unlock();
        if (ended) {
            thread_.join();
        } else {
            thread_.detach();
        }
        return ended;
    }

    /** Waits up to 2 s for a picture newer than the last one. */
    bool take(cv::Mat &frame, double &t, long &skipped)
    {
        std::unique_lock<std::mutex> lock(state_->mutex);
        state_->changed.wait_for(lock, seconds(2.0), [&] {
            return state_->delivered > taken_ || state_->failed;
        });
        if (state_->delivered <= taken_) {
            return false;
        }
        skipped += state_->delivered - taken_ - 1;
        taken_ = state_->delivered;
        frame = state_->latest; /* the reader never writes into it again */
        t = state_->latest_t;
        return true;
    }

    bool failed() const
    {
        const std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->failed;
    }

private:
    struct State {
        std::mutex mutex;
        std::condition_variable changed;
        cv::Mat latest;
        double latest_t = 0.0;
        long delivered = 0;
        bool stop = false;
        bool failed = false;
        bool ended = false;
    };

    static void run(std::shared_ptr<State> state, std::shared_ptr<CaptureDevice> device)
    {
        constexpr int kMaxFailures = 50; /* then the camera is gone */
        int failures = 0;

        for (bool going = true; going;) {
            cv::Mat frame; /* a new one each time: the last one may be in use */
            const bool ok = read_picture(*device, frame);
            const double t = clock_seconds();
            const std::lock_guard<std::mutex> lock(state->mutex);
            if (ok) {
                failures = 0;
                state->latest = frame;
                state->latest_t = t;
                state->delivered++;
            } else if (++failures >= kMaxFailures) {
                state->failed = true;
            }
            going = !state->stop && !state->failed;
            state->changed.notify_all();
        }
        device.reset();
        const std::lock_guard<std::mutex> lock(state->mutex);
        state->ended = true;
        state->changed.notify_all();
    }

    std::shared_ptr<State> state_;
    long taken_ = 0;
    std::thread thread_;
};

/* ----------------------------------------------------------------- capture */

CameraCapture::CameraCapture(const CaptureOptions &options, const CaptureSystem &system)
    : options_(options), system_(system),
      is_file_(std::holds_alternative<std::string>(options.source))
{
    if (options.backend != "auto" && options.backend != "msmf" && options.backend != "dshow") {
        throw std::runtime_error("backend must be one of auto, msmf, dshow");
    }
    if (options.rotate != 0 && options.rotate != 90 && options.rotate != 180
        && options.rotate != 270) {
        throw std::runtime_error("rotate must be 0, 90, 180 or 270");
    }
}

CameraCapture::~CameraCapture()
{
    stop();
}

void CameraCapture::configure(CaptureDevice &device) const
{
    device.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
    device.set(cv::CAP_PROP_FRAME_WIDTH, options_.width);
    device.set(cv::CAP_PROP_FRAME_HEIGHT, options_.height);
    device.set(cv::CAP_PROP_FPS, options_.fps);
    device.set(cv::CAP_PROP_BUFFERSIZE, 1);
}

bool CameraCapture::start()
{
    stop();
    report_.reset();
    skipped_ = 0;
    if (is_file_) {
        std::shared_ptr<CaptureDevice> device = system_.open(options_.source, cv::CAP_ANY);
        if (device == nullptr || !device->is_opened()) {
            return false;
        }
        device_ = std::move(device);
    } else {
        std::vector<int> backends = system_.backends;
        if (options_.backend != "auto") {
            backends.assign(1, api_of(options_.backend));
        }
        for (const int api : backends) {
            std::shared_ptr<CaptureDevice> device =
                open_with_timeout(system_, options_.source, api);
            if (device == nullptr || !device->is_opened()) {
                continue;
            }
            configure(*device);
            if (delivers_frames(*device)) {
                device_ = std::move(device);
                break;
            }
        }
        if (device_ == nullptr) {
            return false;
        }
    }

    info_ = { options_.width, options_.height, static_cast<double>(options_.fps), "" };
    const int width = static_cast<int>(device_->get(cv::CAP_PROP_FRAME_WIDTH));
    const int height = static_cast<int>(device_->get(cv::CAP_PROP_FRAME_HEIGHT));
    const double fps = device_->get(cv::CAP_PROP_FPS);
    if (width > 0 && height > 0) {
        const bool sideways = options_.rotate % 180 != 0;
        info_.width = sideways ? height : width;
        info_.height = sideways ? width : height;
    }
    if (fps > 0.0) {
        info_.fps = fps;
    }
    info_.backend = device_->backend_name();
    if (is_file_) {
        return true;
    }
    if (options_.controls.has_value()) {
        const kg_camera_driver_t driver = driver_of(*device_);
        report_.emplace();
        kg_camera_apply_controls(&driver, &*options_.controls, &*report_);
    }
    if (options_.threaded) {
        reader_ = std::make_unique<Reader>(device_);
    }
    return true;
}

void CameraCapture::stop() noexcept
{
    bool driver_is_free = true;
    if (reader_ != nullptr) {
        driver_is_free = reader_->stop();
        reader_.reset();
    }
    if (device_ != nullptr) {
        if (report_.has_value() && driver_is_free) {
            /* drivers keep a manual exposure for the next program */
            const kg_camera_driver_t driver = driver_of(*device_);
            kg_camera_restore_auto(&driver, &*report_);
        }
        device_.reset();
    }
}

bool CameraCapture::read_raw(cv::Mat &frame, double &t)
{
    if (device_ == nullptr) {
        return false;
    }
    if (reader_ != nullptr) {
        return reader_->take(frame, t, skipped_);
    }
    const bool ok = read_picture(*device_, frame);
    t = is_file_ ? device_->get(cv::CAP_PROP_POS_MSEC) / 1000.0 : clock_seconds();
    return ok;
}

bool CameraCapture::read(cv::Mat &frame, double &t)
{
    cv::Mat raw;
    t = 0.0;
    if (!read_raw(raw, t)) {
        return false;
    }
    switch (options_.rotate) {
    case 90: cv::rotate(raw, frame, cv::ROTATE_90_CLOCKWISE); break;
    case 180: cv::rotate(raw, frame, cv::ROTATE_180); break;
    case 270: cv::rotate(raw, frame, cv::ROTATE_90_COUNTERCLOCKWISE); break;
    default: frame = raw;
    }
    return true;
}

bool CameraCapture::failed() const
{
    return reader_ != nullptr && reader_->failed();
}

long CameraCapture::frames_skipped() const
{
    return skipped_;
}

const kg_camera_report_t *CameraCapture::control_report() const
{
    return report_.has_value() ? &*report_ : nullptr;
}

/* ------------------------------------------------------- list of cameras */

std::optional<CameraProbe> probe_camera(int index, const CaptureSystem &system)
{
    for (const int api : system.backends) {
        const std::unique_ptr<CaptureDevice> device = open_with_timeout(system, index, api);
        cv::Mat frame;
        bool delivered = false;
        if (device == nullptr || !device->is_opened()) {
            continue;
        }
        for (int i = 0; i < 6 && !delivered; i++) {
            delivered = read_picture(*device, frame);
            if (!delivered) {
                std::this_thread::sleep_for(seconds(0.03));
            }
        }
        if (!delivered) {
            continue;
        }
        CameraProbe probe{ frame.cols, frame.rows, 0.0, "", mean_level(frame) };
        /* The first pictures of a webcam are black until its exposure has started. */
        const double deadline = clock_seconds() + system.dark_probe_s;
        while (probe.brightness < kDarkImageLevel && clock_seconds() < deadline) {
            if (read_picture(*device, frame)) {
                probe.brightness = std::max(probe.brightness, mean_level(frame));
            }
        }
        probe.fps = device->get(cv::CAP_PROP_FPS);
        probe.backend = device->backend_name();
        return probe;
    }
    return std::nullopt;
}

std::string camera_label(int index, const CameraProbe &probe)
{
    char text[96];
    std::snprintf(text, sizeof text, "Camera %d - %dx%d", index, probe.width, probe.height);
    std::string label = text;
    if (probe.fps > 0.0) {
        std::snprintf(text, sizeof text, " @ %.0f FPS", probe.fps);
        label += text;
    }
    if (!probe.backend.empty()) {
        label += " (" + probe.backend + ")";
    }
    if (probe.brightness < kDarkImageLevel) {
        label += " - dark image: lens covered?";
    }
    return label;
}

std::vector<CameraInfo> list_cameras(int max_index)
{
    std::vector<CameraInfo> found;
    for (int index = 0; index <= max_index; index++) {
        if (const auto probe = probe_camera(index)) {
            found.push_back({ index, camera_label(index, *probe) });
        }
    }
    return found;
}

} // namespace kg_vision
