/**
 * @file device_link.cpp
 * @brief The connection to the board (see device_link.hpp).
 *
 * Opening a Bluetooth port blocks for up to ten seconds, and closing one that
 * is gone can block too. Neither can be cancelled, so both run in a thread that
 * nobody waits for longer than necessary: it owns the port and closes it when
 * the result is no longer wanted.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/device_link.hpp"

#include <QMutexLocker>
#include <array>
#include <chrono>
#include <exception>
#include <future>
#include <thread>
#include <utility>

#include "kg/commands.h"
#include "kg_vision/pose_stream.hpp"

extern "C" {
#include "serial_port.h"
}

namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(20);
constexpr auto kCloseWait = std::chrono::milliseconds(1000);
constexpr double kStallRetryS = 2.0;
constexpr std::size_t kReadSize = 4096;

struct OpenResult {
    std::unique_ptr<ByteLink> link;
    std::string error;
};

ByteLinkOpener openerFor(const QString &port)
{
    return port == DeviceLink::simulatorPort() ? simulatorOpener()
                                               : serialOpener(port.toStdString());
}

} // namespace

DeviceLink::DeviceLink(const QString &port, QObject *parent)
    : DeviceLink(port, openerFor(port), parent)
{
}

DeviceLink::DeviceLink(const QString &port, ByteLinkOpener opener, QObject *parent)
    : QThread(parent), port_(port), opener_(std::move(opener))
{
}

DeviceLink::~DeviceLink()
{
    stop();
}

QString DeviceLink::simulatorPort()
{
    return QStringLiteral("SIMULATOR");
}

std::vector<DeviceLink::PortInfo> DeviceLink::ports()
{
    std::vector<serial_port_info_t> list(SERIAL_PORTS_MAX);
    list.resize(serial_port_list(list.data(), list.size()));
    const char *likely = serial_port_pick(list.data(), list.size());

    std::vector<PortInfo> result;
    for (const serial_port_info_t &port : list) {
        result.push_back({QString::fromUtf8(port.device), QString::fromUtf8(port.description),
                          likely != nullptr && std::string(likely) == port.device});
    }
    return result;
}

/* ------------------------------------------------------------------ thread */

/** Queued in the order of the calls; skipped once the link is stopped. */
template <typename Function> void DeviceLink::inOwnerThread(Function function)
{
    QMetaObject::invokeMethod(
        this,
        [this, function = std::move(function)] {
            if (!stop_) {
                function();
            }
        },
        Qt::QueuedConnection);
}

void DeviceLink::run()
{
    const std::shared_ptr<ByteLink> link = openLink();
    if (link == nullptr) {
        return;
    }
    {
        const QMutexLocker lock(&linkMutex_);
        link_ = link;
    }
    inOwnerThread([this] { emit connected(); });
    readLoop(*link);
    {
        const QMutexLocker lock(&linkMutex_);
        link_.reset();
    }
    closeLink(link);
}

std::shared_ptr<ByteLink> DeviceLink::openLink()
{
    std::promise<OpenResult> promise;
    std::future<OpenResult> future = promise.get_future();

    if (stop_) {
        return nullptr;
    }
    try {
        /* If this thread leaves first, the result dies with the promise. */
        std::thread([opener = opener_, promise = std::move(promise)]() mutable {
            OpenResult result;
            try {
                result.link = opener(result.error);
            } catch (const std::exception &e) {
                result.error = e.what();
            }
            promise.set_value(std::move(result));
        }).detach();
        while (!stop_) {
            if (future.wait_for(kPollInterval) == std::future_status::ready) {
                OpenResult result = future.get();
                if (result.link == nullptr) {
                    const QString message = QString::fromStdString(result.error);
                    inOwnerThread([this, message] { emit connectionFailed(message); });
                }
                return std::move(result.link);
            }
        }
    } catch (const std::exception &e) { // the thread could not be created
        const QString message = QString::fromUtf8(e.what());
        inOwnerThread([this, message] { emit connectionFailed(message); });
    }
    return nullptr;
}

void DeviceLink::readLoop(ByteLink &link)
{
    std::array<std::uint8_t, kReadSize> bytes;
    std::array<kg_packet_t, kReadSize / PACKET_SIZE + 1> packets;
    kg_stream_decoder_t decoder;

    kg_stream_decoder_reset(&decoder);
    while (!stop_) {
        const int count = link.read(bytes.data(), bytes.size());
        if (count < 0) {
            inOwnerThread([this] { emit connectionLost(); });
            return;
        }
        if (count == 0) {
            continue;
        }
        const double now = kg_vision::clock_seconds();
        std::size_t used = 0;
        const std::size_t found =
            kg_stream_decoder_feed(&decoder, bytes.data(), static_cast<std::size_t>(count),
                                   packets.data(), packets.size(), &used);
        stalled_ = false;
        crcErrors_ = decoder.crc_errors;
        discarded_ = decoder.bytes_discarded;
        if (found > 0) {
            queuePackets(packets.data(), found, now);
        }
    }
}

void DeviceLink::closeLink(std::shared_ptr<ByteLink> link)
{
    std::promise<void> promise;
    const std::future<void> closed = promise.get_future();

    try {
        std::thread([link = std::move(link), promise = std::move(promise)]() mutable {
            link.reset();
            promise.set_value();
        }).detach();
        closed.wait_for(kCloseWait);
    } catch (const std::exception &) {
        // No thread: the link was closed while the exception was thrown.
    }
}

void DeviceLink::queuePackets(const kg_packet_t *packets, std::size_t count, double hostTime)
{
    bool first = false;
    {
        const QMutexLocker lock(&pendingMutex_);
        first = pending_.isEmpty();
        for (std::size_t i = 0; i < count; i++) {
            pending_.append({packets[i], hostTime});
        }
    }
    /* While the window is busy the packets wait in one list, not in many events. */
    if (first) {
        inOwnerThread([this] { deliverPackets(); });
    }
}

void DeviceLink::deliverPackets()
{
    QVector<TelemetryPacket> packets;
    {
        const QMutexLocker lock(&pendingMutex_);
        packets.swap(pending_);
    }
    emit packetsReceived(packets);
}

/* ------------------------------------------------------------ other threads */

bool DeviceLink::sendCommand(const QString &command)
{
    const QByteArray text = command.trimmed().toUpper().toUtf8();
    kg_command_t parsed;

    if (kg_command_parse(text.constData(), &parsed) != KG_OK) {
        return false;
    }
    std::shared_ptr<ByteLink> link;
    {
        const QMutexLocker lock(&linkMutex_);
        link = link_;
    }
    if (link == nullptr) {
        return false;
    }
    const QMutexLocker lock(&writeMutex_);
    if (stalled_ && kg_vision::clock_seconds() - stalledAt_ < kStallRetryS) {
        return false;
    }
    const QByteArray line = text.size() == 1 ? text : text + '\n';
    const bool written = link->write(line.constData(), static_cast<std::size_t>(line.size()));
    stalledAt_ = kg_vision::clock_seconds();
    stalled_ = !written;
    return written;
}

bool DeviceLink::setManualKnee(std::optional<double> degrees)
{
    const QMutexLocker lock(&linkMutex_);
    return link_ != nullptr && link_->setManualKnee(degrees);
}

bool DeviceLink::setStanding(bool standing)
{
    const QMutexLocker lock(&linkMutex_);
    return link_ != nullptr && link_->setStanding(standing);
}

quint64 DeviceLink::crcErrors() const
{
    return crcErrors_ - crcBase_;
}

quint64 DeviceLink::bytesDiscarded() const
{
    return discarded_ - discardedBase_;
}

void DeviceLink::resetCounters()
{
    crcBase_ = crcErrors_.load();
    discardedBase_ = discarded_.load();
}

void DeviceLink::stop()
{
    stop_ = true;
    wait();
}
