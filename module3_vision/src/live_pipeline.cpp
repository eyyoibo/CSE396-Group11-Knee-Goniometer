/**
 * @file live_pipeline.cpp
 * @brief Live knee angle from a camera or a video, with window, CSV and recording.
 *
 *     live_pipeline --camera 0 --csv out.csv
 *     live_pipeline --video trial.mp4 --csv out.csv
 *     live_pipeline --camera 0 --csv run.csv --record run.mp4 --note "lab, 3 m"
 *
 * Press q or Escape in the window (or Ctrl+C in the terminal) to stop, c to
 * clear Min / Max.
 *
 * The CSV keeps the raw angle of every frame next to the smoothed one. The
 * comparison with the encoder has to use the raw column. <name>.meta.json next
 * to it records the camera and the settings; analyze_camera_run reads both.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <atomic>
#include <csignal>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>

#include "live_loop.hpp"
#include "tool_util.h"

#ifdef _WIN32
#include "win32_window.h"
#else
#include <opencv2/highgui.hpp>
#endif

namespace {

std::atomic<bool> stop_requested{ false };

extern "C" void on_interrupt(int)
{
    stop_requested = true;
}

constexpr const char *kWindowName = "Knee Goniometer - MediaPipe";

#ifdef _WIN32

class LiveWindow : public kg_vision::Window {
public:
    explicit LiveWindow(bool show_panel)
        : view_(show_panel), window_(kg_window_create(kWindowName), kg_window_destroy)
    {
    }

    bool show(cv::Mat &frame, const kg_vision::ViewInput &in) override
    {
        const cv::Mat &picture = view_.draw(frame, in);
        if (window_ == nullptr
            || !kg_window_show(window_.get(), picture.data, picture.cols, picture.rows,
                               picture.step)) {
            throw std::runtime_error("The window could not be opened; use --no-display.");
        }
        return view_.key(kg_window_poll_key(window_.get()));
    }

private:
    kg_vision::FrameView view_;
    std::unique_ptr<kg_window_t, decltype(&kg_window_destroy)> window_;
};

#else

class LiveWindow : public kg_vision::Window {
public:
    explicit LiveWindow(bool show_panel) : view_(show_panel)
    {
        /* Resizable: video and panel can be wider than a small screen. */
        cv::namedWindow(kWindowName, cv::WINDOW_NORMAL);
    }
    ~LiveWindow() override
    {
        try {
            cv::destroyAllWindows();
        } catch (const cv::Exception &) {
            /* the program ends anyway */
        }
    }

    bool show(cv::Mat &frame, const kg_vision::ViewInput &in) override
    {
        cv::imshow(kWindowName, view_.draw(frame, in));
        return view_.key(cv::pollKey());
    }

private:
    kg_vision::FrameView view_;
};

#endif

} // namespace

int main(int argc, char **argv)
{
    kg_pipeline_options_t options;

    tool_utf8_arguments(&argc, &argv);
    const int exit_code = kg_pipeline_options_parse(&options, argc, argv, stdout, stderr);
    if (exit_code >= 0) {
        return exit_code;
    }
    std::signal(SIGINT, on_interrupt);

    kg_vision::LiveSetup setup;
    setup.make_detector = [&options] {
        return kg_vision::make_mediapipe_detector(options.model != nullptr ? options.model : "",
                                                  options.min_detection, options.min_tracking);
    };
    setup.make_window = [&options] { return std::make_unique<LiveWindow>(!options.no_panel); };
    try {
        return kg_vision::run_pipeline(options, setup, stop_requested, stdout, stderr);
    } catch (const kg_vision::MissingFile &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
