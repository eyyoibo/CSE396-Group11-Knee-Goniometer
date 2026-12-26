/**
 * @file byte_link.cpp
 * @brief The serial port and the simulated board as a ByteLink.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/byte_link.hpp"

#include <algorithm>
#include <limits>
#include <mutex>

#include "device/simulated_board.h"
#include "kg_vision/pose_stream.hpp"

extern "C" {
#include "clock.h"
#include "serial_port.h"
}

namespace {

constexpr int kReadTimeoutMs = 100;
constexpr int kWriteTimeoutMs = 900;
constexpr double kLongestSleepS = 0.05;

class SerialLink final : public ByteLink {
public:
    explicit SerialLink(serial_port_t *port) : port_(port) {}
    ~SerialLink() override { serial_port_close(port_); }
    SerialLink(const SerialLink &) = delete;
    SerialLink &operator=(const SerialLink &) = delete;

    int read(std::uint8_t *out, std::size_t capacity) override
    {
        return serial_port_read(port_, out, capacity);
    }

    bool write(const char *data, std::size_t length) override
    {
        char error[256];
        return serial_port_write(port_, data, length, error, sizeof(error));
    }

private:
    serial_port_t *port_;
};

class SimulatorLink final : public ByteLink {
public:
    SimulatorLink() { kg_sim_board_init(&board_, kg_vision::clock_seconds()); }

    int read(std::uint8_t *out, std::size_t capacity) override
    {
        if (capacity < PACKET_SIZE) {
            return -1;
        }
        clock_sleep(std::min(untilNextSample(), kLongestSleepS));
        const std::lock_guard<std::mutex> lock(mutex_);
        return static_cast<int>(kg_sim_board_poll(&board_, kg_vision::clock_seconds(), out));
    }

    bool write(const char *data, std::size_t length) override
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        kg_sim_board_write(&board_, kg_vision::clock_seconds(), data, length);
        return true;
    }

    bool setManualKnee(std::optional<double> degrees) override
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        kg_sim_board_set_manual_knee(
            &board_, degrees.value_or(std::numeric_limits<double>::quiet_NaN()));
        return true;
    }

    bool setStanding(bool standing) override
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        kg_sim_board_set_standing(&board_, kg_vision::clock_seconds(), standing);
        return true;
    }

private:
    double untilNextSample()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return std::max(0.0, board_.next - kg_vision::clock_seconds());
    }

    std::mutex mutex_;
    kg_sim_board_t board_;
};

} // namespace

ByteLinkOpener serialOpener(const std::string &port, int baud)
{
    return [port, baud](std::string &error) -> std::unique_ptr<ByteLink> {
        char text[512] = "";
        serial_port_t *handle = serial_port_open(port.c_str(), baud, kReadTimeoutMs,
                                                 kWriteTimeoutMs, text, sizeof(text));
        if (handle == nullptr) {
            error = text;
            return nullptr;
        }
        return std::make_unique<SerialLink>(handle);
    };
}

ByteLinkOpener simulatorOpener()
{
    return [](std::string &) { return std::make_unique<SimulatorLink>(); };
}
