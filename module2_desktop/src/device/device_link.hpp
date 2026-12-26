/**
 * @file device_link.hpp
 * @brief The connection to the board: a thread that opens the port, reads and
 * decodes the packets, and sends commands.
 *
 *     auto *link = new DeviceLink(port, this);
 *     connect(link, &DeviceLink::packetsReceived, this, &Window::onPackets);
 *     link->start();
 *     ...
 *     link->stop();        // returns quickly, also while the port is opening
 *     link->deleteLater();
 *
 * A link is used for one connection. All signals are emitted in the thread the
 * object lives in, in order, and none after stop().
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_DEVICE_DEVICE_LINK_HPP
#define KG_DESKTOP_DEVICE_DEVICE_LINK_HPP

#include <QMutex>
#include <QString>
#include <QThread>
#include <QVector>
#include <atomic>
#include <memory>
#include <optional>
#include <vector>

#include "device/byte_link.hpp"
#include "kg/protocol.h"

struct TelemetryPacket {
    kg_packet_t packet;
    double hostTime; /**< Arrival, on the clock of kg_vision::clock_seconds() */
};

class DeviceLink : public QThread {
    Q_OBJECT

public:
    struct PortInfo {
        QString device;      /**< "COM5", for the constructor                 */
        QString description; /**< "Silicon Labs CP210x (COM5)"                */
        bool likely = false; /**< Probably the ESP32; true for at most one    */
    };

    explicit DeviceLink(const QString &port, QObject *parent = nullptr);
    /** With another way to open the link, for the tests. */
    DeviceLink(const QString &port, ByteLinkOpener opener, QObject *parent = nullptr);
    ~DeviceLink() override;

    /** Port name of the simulated board. */
    static QString simulatorPort();
    /** The serial ports of this computer, without the simulator. */
    static std::vector<PortInfo> ports();

    QString portName() const { return port_; }

    /**
     * Sends "Z", "S", "P" or a settings line such as "R50"; the newline is added.
     *
     * @return False if there is no connection, libkg refuses the command, or it
     *         could not be written. A dead port costs about a second; further
     *         commands then fail at once until it answers or two seconds passed.
     */
    bool sendCommand(const QString &command);

    /** Simulator only: holds both knees at an angle, empty = automatic motion. */
    bool setManualKnee(std::optional<double> degrees);
    /** Simulator only: the person stands still, or goes on with the squats. */
    bool setStanding(bool standing);

    quint64 crcErrors() const;
    quint64 bytesDiscarded() const;
    /** Sets both counters to zero; no packet is lost. */
    void resetCounters();

    /** Ends the thread and closes the port. No signal follows. */
    void stop();

signals:
    void connected();
    void packetsReceived(const QVector<TelemetryPacket> &packets);
    void connectionFailed(const QString &message);
    void connectionLost();

protected:
    void run() override;

private:
    std::shared_ptr<ByteLink> openLink();
    void readLoop(ByteLink &link);
    void closeLink(std::shared_ptr<ByteLink> link);
    void queuePackets(const kg_packet_t *packets, std::size_t count, double hostTime);
    void deliverPackets();
    template <typename Function> void inOwnerThread(Function function);

    const QString port_;
    const ByteLinkOpener opener_;
    std::atomic<bool> stop_{false};

    mutable QMutex linkMutex_; /**< Guards link_; not held while writing */
    std::shared_ptr<ByteLink> link_;
    QMutex writeMutex_;
    std::atomic<bool> stalled_{false}; /**< The last write failed, nothing came since */
    double stalledAt_ = 0.0;

    QMutex pendingMutex_;
    QVector<TelemetryPacket> pending_; /**< Not yet delivered to the owner's thread */

    std::atomic<quint64> crcErrors_{0}, crcBase_{0};
    std::atomic<quint64> discarded_{0}, discardedBase_{0};
};

#endif /* KG_DESKTOP_DEVICE_DEVICE_LINK_HPP */
