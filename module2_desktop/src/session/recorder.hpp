/**
 * @file recorder.hpp
 * @brief Writes a running session to the disk, one row per encoder packet.
 *
 * The rows reach the operating system at least once a second, so a crash loses
 * no more than that. A JSON file with the settings is written at the start and
 * again with the results at the end.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_RECORDER_HPP
#define KG_DESKTOP_SESSION_RECORDER_HPP

#include <QElapsedTimer>
#include <QFileDevice>
#include <QObject>
#include <QTimer>
#include <limits>
#include <memory>

#include "session/session_store.hpp"

/** The cells of a second camera that has measured nothing. */
inline constexpr kg_session_camera_t kNoCamera{ KG_SIDE_NONE, std::numeric_limits<double>::quiet_NaN(),
                                                std::numeric_limits<double>::quiet_NaN(),
                                                std::numeric_limits<double>::quiet_NaN(),
                                                false };

/** What is known when a recording starts. */
struct RecordingOptions {
    QString folder;      /**< ProfileStore::sessionsFolder() */
    QString profileId;   /**< Empty: anonymous               */
    QString profileCode;
    QString task;
    std::optional<DeviceSettings> device;
    std::optional<CameraSettings> camera;
    bool twoCameras = false; /**< With the columns of a second camera */
};

class Recorder : public QObject {
    Q_OBJECT

public:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override; /**< Ends a running recording. */

    /** Opens a new file; never overwrites one. False: see error(). If only the
     *  JSON file cannot be written, it records anyway and error() says so. */
    bool start(const RecordingOptions &options);

    /** Adds a row. False if there is no recording, or if the disk failed: the
     *  recording has then ended and failed() was sent. False also for a row that
     *  does not fit the format (an absurd angle): it is left out, nothing ends. */
    bool append(const kg_session_row_t &row, const kg_session_camera_t &second = kNoCamera);

    /** The camera can be started or changed during a recording. */
    void setCamera(const std::optional<CameraSettings> &camera) { info_.camera = camera; }

    /** Closes the file and writes the results. Empty if nothing was recording
     *  or the file cannot be read back; error() can be set in both cases. */
    std::optional<SessionInfo> stop();

    bool isRecording() const { return file_ != nullptr; }
    size_t rowCount() const { return rows_; }
    /** The running recording has the columns of a second camera. */
    bool hasTwoCameras() const { return twoCameras_; }
    QString path() const { return info_.csvPath; }
    QString error() const { return error_; }

signals:
    /** The disk refused the data. What was written before is kept. */
    void failed(const QString &message);

protected:
    /** Creates the file; replaced in the tests to have a disk that fails. */
    virtual std::unique_ptr<QFileDevice> createFile(const QString &path, QString *error);

private:
    void flush();
    void abort();

    std::unique_ptr<QFileDevice> file_;
    SessionInfo info_;
    size_t rows_ = 0;
    bool twoCameras_ = false;
    QString error_;
    QElapsedTimer sinceFlush_;
    QTimer flushTimer_; /**< For the last rows when no more packets come */
};

#endif // KG_DESKTOP_SESSION_RECORDER_HPP
