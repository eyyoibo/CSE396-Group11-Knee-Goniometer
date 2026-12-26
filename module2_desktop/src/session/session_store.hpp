/**
 * @file session_store.hpp
 * @brief Recorded sessions on the disk: a CSV file and, next to it, a JSON file
 * of the same name with the person, the settings and the results.
 *
 * Recordings without the JSON file (old ones, those of the mobile app, or after
 * a crash) are read too; what is known then comes from the file name.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_SESSION_STORE_HPP
#define KG_DESKTOP_SESSION_SESSION_STORE_HPP

#include <QDateTime>
#include <QString>
#include <optional>
#include <vector>

#include "kg/session_summary.h"

/** What the encoder board was set to. The defaults are those of the firmware. */
struct DeviceSettings {
    QString port;
    int rateHz = 50;
    int filterNs = 1000;
    double ratio = 1.0; /**< Knee angle per encoder angle */
    int leftDirection = 1;
    int rightDirection = 1;
    bool clamp = false;
};

/** The camera settings as the window shows them; empty texts are left out. */
struct CameraSettings {
    QString source;    /**< "Camera 0 - 640x480 @ 30 FPS" */
    QString leg;       /**< "Auto", "Left" or "Right"     */
    int latencyMs = 0; /**< Delay compensation            */
    QString smoothing;
    QString exposure;
    QString backend;
    int rotation = 0;  /**< Degrees clockwise             */
    QString secondSource; /**< Empty with one camera; it measures the other leg */
};

/** One line of a session list. */
struct SessionInfo {
    QString csvPath;
    bool hasMetadata = false; /**< The JSON file was there                    */
    bool complete = false;    /**< The recording was stopped, it did not crash */
    QString profileId;        /**< Empty: no person                           */
    QString profileCode;      /**< Empty: anonymous                           */
    QString task;
    QDateTime start;
    std::optional<DeviceSettings> device;
    std::optional<CameraSettings> camera;
    std::optional<kg_session_summary_t> summary; /**< Empty until loadSession()
                                                      if there is no JSON file */
};

/** The columns of the CSV file; an empty cell is NaN. */
struct SessionTable {
    std::vector<double> timestampMs, seq, leftCount, rightCount, leftAngle, rightAngle, cameraSide,
        cameraAngle, cameraAnkle, visibility, valid;
    /** Empty without a second camera. */
    std::vector<double> secondSide, secondAngle, secondAnkle, secondVisibility, secondValid;

    size_t rows() const { return seq.size(); }
    /** @param second Empty if the file has no second camera. */
    void append(const kg_session_row_t &row, const kg_session_camera_t *second);
    kg_session_columns_t columns() const;
    bool twoCameras() const { return !secondSide.empty(); }
};

/** A loaded session. info.summary is always set, computed from the table. */
struct Session {
    SessionInfo info;
    SessionTable table;
    std::vector<double> seconds;       /**< Since the first row              */
    std::vector<double> encoder;       /**< kg_session_pairs(): knee angle   */
    std::vector<double> camera;        /**< of the leg the camera measured;
                                            the rows of a second camera follow */
    size_t damagedRows = 0;            /**< Left out                         */

    const kg_session_summary_t &summary() const { return *info.summary; }
};

/** The recordings of a folder, newest first. Other files are ignored. */
std::vector<SessionInfo> listSessions(const QString &folder);

/** Reads a recording completely; empty with @p error if that is not possible. */
std::optional<Session> loadSession(const QString &csvPath, QString *error);

/** Deletes the CSV file and its JSON file. */
bool deleteSession(const SessionInfo &session, QString *error);

/** Writes the JSON file. */
bool saveMetadata(const SessionInfo &session, QString *error);

/** Path of the JSON file of a recording. */
QString metadataPath(const QString &csvPath);

#endif // KG_DESKTOP_SESSION_SESSION_STORE_HPP
