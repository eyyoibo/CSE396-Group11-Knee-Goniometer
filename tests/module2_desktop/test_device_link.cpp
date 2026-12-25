/**
 * @file test_device_link.cpp
 * @brief The device link with the simulator and with links that are slow,
 * broken or stalled.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

#include "device/device_link.hpp"
#include "kg_test.h"
#include "kg_vision/pose_stream.hpp"

namespace {

/** Runs the event loop until the condition is true. */
template <typename Condition> bool waitFor(Condition condition, int timeoutMs = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.elapsed() > timeoutMs) {
            return false;
        }
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return true;
}

void processFor(int ms)
{
    waitFor([] { return false; }, ms);
}

/** Collects everything a link reports. */
struct Log {
    int connected = 0, failed = 0, lost = 0;
    QString message;
    QVector<TelemetryPacket> packets;
    int batches = 0;

    explicit Log(DeviceLink &link)
    {
        QObject::connect(&link, &DeviceLink::connected, &link, [this] { connected++; });
        QObject::connect(&link, &DeviceLink::connectionLost, &link, [this] { lost++; });
        QObject::connect(&link, &DeviceLink::connectionFailed, &link, [this](const QString &m) {
            failed++;
            message = m;
        });
        QObject::connect(&link, &DeviceLink::packetsReceived, &link,
                         [this](const QVector<TelemetryPacket> &p) {
                             batches++;
                             packets += p;
                         });
    }
};

/** A link that hands out prepared bytes. */
struct Script {
    std::mutex mutex;
    std::vector<std::vector<std::uint8_t>> chunks;
    std::string written;
    bool endAfterChunks = false;
    std::atomic<int> writeMs{0};
    std::atomic<bool> writeFails{false};
    std::atomic<int> writes{0};
    std::atomic<int> openLinks{0};
};

class ScriptedLink final : public ByteLink {
public:
    explicit ScriptedLink(Script &script) : script_(script) { script_.openLinks++; }
    ~ScriptedLink() override { script_.openLinks--; }

    int read(std::uint8_t *out, std::size_t) override
    {
        {
            const std::lock_guard<std::mutex> lock(script_.mutex);
            if (!script_.chunks.empty()) {
                const std::vector<std::uint8_t> chunk = script_.chunks.front();
                script_.chunks.erase(script_.chunks.begin());
                std::memcpy(out, chunk.data(), chunk.size());
                return static_cast<int>(chunk.size());
            }
            if (script_.endAfterChunks) {
                return -1;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return 0;
    }

    bool write(const char *data, std::size_t length) override
    {
        script_.writes++;
        std::this_thread::sleep_for(std::chrono::milliseconds(script_.writeMs));
        const std::lock_guard<std::mutex> lock(script_.mutex);
        script_.written.append(data, length);
        return !script_.writeFails;
    }

private:
    Script &script_;
};

ByteLinkOpener openerOf(Script &script, int delayMs = 0)
{
    return [&script, delayMs](std::string &) {
        std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
        return std::make_unique<ScriptedLink>(script);
    };
}

std::vector<std::uint8_t> packetBytes(std::uint32_t seq)
{
    const kg_packet_t packet = {seq, seq * 20, 100, 200, 1.8f, 3.6f};
    std::vector<std::uint8_t> bytes(PACKET_SIZE);
    CHECK(kg_packet_encode(&packet, bytes.data()) == KG_OK);
    return bytes;
}

void testSimulator()
{
    DeviceLink link(DeviceLink::simulatorPort());
    Log log(link);
    CHECK(!link.sendCommand("S")); // not connected yet
    CHECK(!link.setManualKnee(30.0));
    const double before = kg_vision::clock_seconds();
    link.start();
    CHECK(waitFor([&] { return log.connected == 1; }));
    processFor(100);
    CHECK(log.packets.isEmpty()); // idle until 'S'

    CHECK(link.sendCommand("S"));
    CHECK(waitFor([&] { return log.packets.size() >= 25; }));
    bool ordered = true;
    for (qsizetype i = 1; i < log.packets.size(); i++) {
        ordered = ordered && log.packets[i].packet.seq == log.packets[i - 1].packet.seq + 1
                  && log.packets[i].hostTime >= log.packets[i - 1].hostTime;
    }
    CHECK(ordered);
    CHECK(log.packets.first().hostTime > before);
    CHECK(log.packets.last().hostTime <= kg_vision::clock_seconds());

    CHECK(link.setManualKnee(60.0));
    processFor(100);
    CHECK_NEAR(log.packets.last().packet.left_angle, 60.0, 0.05);
    CHECK(link.setManualKnee(std::nullopt));

    CHECK(link.sendCommand("R200"));
    processFor(100);
    log.packets.clear();
    const double start = kg_vision::clock_seconds();
    processFor(1000);
    const double rate = static_cast<double>(log.packets.size())
                        / (kg_vision::clock_seconds() - start);
    printf("simulator at R200: %.0f packets/s in %d batches\n", rate, log.batches);
    CHECK(rate > 170.0 && rate < 215.0);

    for (const char *bad : {"", "X", "R0", "R999", "G99", "D2,1", "S1", "R50\nS"}) {
        CHECK(!link.sendCommand(bad));
    }
    CHECK(link.sendCommand(" p "));
    processFor(50);
    log.packets.clear();
    processFor(150);
    CHECK(log.packets.isEmpty());
    CHECK(link.crcErrors() == 0 && link.bytesDiscarded() == 0);

    CHECK(link.sendCommand("S"));
    processFor(100);
    log.packets.clear();
    std::this_thread::sleep_for(std::chrono::milliseconds(100)); // packets wait ...
    link.stop();
    processFor(100);
    CHECK(log.packets.isEmpty()); // ... and are not delivered after stop()
    CHECK(link.isFinished());
    CHECK(!link.sendCommand("S"));
    CHECK(!link.setManualKnee(1.0));
    CHECK(log.connected == 1 && log.failed == 0 && log.lost == 0);
}

/** Packets split across reads, noise and a corrupt packet; then the port is gone. */
void testStream()
{
    Script script;
    std::vector<std::uint8_t> all = {0x01, 0x02, 0x03};
    for (std::uint32_t seq = 0; seq < 300; seq++) {
        std::vector<std::uint8_t> packet = packetBytes(seq);
        if (seq == 7) {
            packet[10] ^= 0xFF;
        }
        all.insert(all.end(), packet.begin(), packet.end());
    }
    for (std::size_t at = 0; at < all.size(); at += 997) {
        script.chunks.emplace_back(all.begin() + static_cast<std::ptrdiff_t>(at),
                                   all.begin()
                                       + static_cast<std::ptrdiff_t>(
                                           std::min(all.size(), at + 997)));
    }
    script.endAfterChunks = true;

    DeviceLink link("TEST", openerOf(script));
    Log log(link);
    qsizetype packetsAtLoss = -1;
    QObject::connect(&link, &DeviceLink::connectionLost, &link,
                     [&] { packetsAtLoss = log.packets.size(); });
    link.start();
    CHECK(waitFor([&] { return log.lost == 1; }));
    CHECK(log.connected == 1);
    CHECK(log.packets.size() == 299);
    CHECK(packetsAtLoss == 299); // the loss is reported after the last packet
    CHECK(log.batches <= static_cast<int>(all.size() / 997 + 1));
    CHECK(link.crcErrors() == 1);
    CHECK(link.bytesDiscarded() == 3 + PACKET_SIZE);
    link.resetCounters();
    CHECK(link.crcErrors() == 0 && link.bytesDiscarded() == 0);
    link.wait();
    CHECK(script.openLinks == 0);
}

void testFailures()
{
    DeviceLink refused("TEST", [](std::string &error) -> std::unique_ptr<ByteLink> {
        error = "port in use: \xC4\x9F";
        return nullptr;
    });
    Log refusedLog(refused);
    refused.start();
    CHECK(waitFor([&] { return refusedLog.failed == 1; }));
    CHECK(refusedLog.message == QString::fromUtf8("port in use: \xC4\x9F"));
    CHECK(refusedLog.connected == 0 && refusedLog.lost == 0);

    DeviceLink thrown("TEST", [](std::string &) -> std::unique_ptr<ByteLink> {
        throw std::runtime_error("driver broken");
    });
    Log thrownLog(thrown);
    thrown.start();
    CHECK(waitFor([&] { return thrownLog.failed == 1; }));
    CHECK(thrownLog.message == "driver broken");

    DeviceLink missing("KG_NO_SUCH_PORT");
    Log missingLog(missing);
    missing.start();
    CHECK(waitFor([&] { return missingLog.failed == 1; }));
    CHECK(missingLog.message.contains("KG_NO_SUCH_PORT"));
}

/** stop() while a Bluetooth port is opening: quick, silent, and nothing leaks. */
void testStopWhileOpening()
{
    Script script;
    QElapsedTimer timer;
    {
        DeviceLink link("TEST", openerOf(script, 1200));
        Log log(link);
        link.start();
        processFor(100);
        CHECK(!link.sendCommand("S"));
        timer.start();
        link.stop();
        CHECK(timer.elapsed() < 200);
        CHECK(log.connected == 0 && log.failed == 0);
    }
    {
        DeviceLink link("TEST", openerOf(script, 1200));
        link.start();
        processFor(30);
        timer.start();
    } // deleted while opening
    CHECK(timer.elapsed() < 200);
    CHECK(script.openLinks == 0);
    processFor(1400); // the ports open now, and are closed by their openers
    CHECK(script.openLinks == 0);

    DeviceLink never("TEST", openerOf(script));
    never.stop(); // without start()
    never.start();
    never.wait();
    CHECK(script.openLinks == 0);
}

/** A Bluetooth port whose board is gone: writing blocks until its timeout. */
void testStalledWrite()
{
    Script script;
    DeviceLink link("TEST", openerOf(script));
    Log log(link);
    QElapsedTimer timer;

    link.start();
    CHECK(waitFor([&] { return log.connected == 1; }));
    CHECK(link.sendCommand("r50"));
    CHECK(link.sendCommand("Z\n"));
    CHECK(script.written == "R50\nZ"); // the firmware knows only capital letters
    script.writeMs = 900;
    script.writeFails = true;
    timer.start();
    for (int i = 0; i < 5; i++) { // "apply settings" sends five lines
        CHECK(!link.sendCommand("R50"));
    }
    CHECK(timer.elapsed() < 1100);
    CHECK(script.writes == 3);

    script.writeMs = 0;
    script.writeFails = false;
    {
        const std::lock_guard<std::mutex> lock(script.mutex);
        script.chunks.push_back(packetBytes(1)); // the board is back
    }
    CHECK(waitFor([&] { return !log.packets.isEmpty(); }));
    CHECK(link.sendCommand("R50"));
}

int openHandles()
{
#ifdef _WIN32
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return static_cast<int>(count);
#else
    return 0;
#endif
}

void testManyCycles()
{
    const auto cycle = [](int i) {
        auto *link = new DeviceLink(DeviceLink::simulatorPort());
        Log log(*link);
        link->start();
        if (i % 3 != 0) { // every third one is stopped at once
            CHECK(waitFor([&] { return log.connected == 1; }));
            CHECK(link->sendCommand("S"));
            CHECK(waitFor([&] { return log.packets.size() >= 2; }));
        }
        if (i % 2 == 0) {
            link->stop();
        }
        delete link;
    };
    for (int i = 0; i < 10; i++) {
        cycle(i);
    }
    processFor(50);
    const int before = openHandles();
    for (int i = 0; i < 50; i++) {
        cycle(i);
    }
    processFor(50);
    printf("handles before 50 cycles %d, after %d\n", before, openHandles());
    CHECK(openHandles() <= before + 5);
}

void testPorts()
{
    int likely = 0;
    for (const DeviceLink::PortInfo &port : DeviceLink::ports()) {
        CHECK(!port.device.isEmpty());
        likely += port.likely ? 1 : 0;
    }
    CHECK(likely <= 1);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testSimulator();
    testStream();
    testFailures();
    testStopWhileOpening();
    testStalledWrite();
    testManyCycles();
    testPorts();
    return kg_test_result("test_device_link");
}
