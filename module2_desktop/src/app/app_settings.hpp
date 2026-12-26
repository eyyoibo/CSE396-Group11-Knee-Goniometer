/**
 * @file app_settings.hpp
 * @brief Everything the program remembers between two starts.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_APP_APP_SETTINGS_HPP
#define KG_DESKTOP_APP_APP_SETTINGS_HPP

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "kg_vision/pose_stream.hpp"
#include "session/session_store.hpp"

/** Choices of the smoothing list, weakest first. */
enum class Smoothing { Off, Light, Medium, Strong };

QString smoothingName(Smoothing smoothing);

/**
 * The filters behind a choice. Swing of the shown angle within a second while
 * standing still, and delay in squats, measured on the baseline recordings:
 * Light 1.8 degrees / 70 ms, Medium 0.8 / 120 ms, Strong 0.7 / 160 ms.
 */
kg_vision::SmoothingSettings smoothingFilters(Smoothing smoothing);

struct AppSettings {
    /* device */
    QString port;
    bool startAfterConnecting = true;
    DeviceSettings device; ///< The port in it is not used

    /* camera */
    static constexpr int kSimulated = -1;
    static constexpr int kNoCamera = -2;
    int secondCamera = kNoCamera; ///< Index of the camera for the other leg
    kg_vision::SideMode leg = kg_vision::SideMode::Auto;
    Smoothing smoothing = Smoothing::Medium;
    int latencyMs = 0;
    bool lockControls = true;
    QString backend = QStringLiteral("auto"); ///< "auto", "msmf" or "dshow"
    int rotation = 0;
    bool compareSmoothed = false;

    /* view */
    bool show3D = false;
    bool fromFront = false; ///< The figure from the front instead of the side
    bool sitting = false;
    bool kneesFromEncoders = true;
    bool showPicture = true;

    /* recording */
    QString personId; ///< Empty = anonymous
    QString task = QStringLiteral("BENCH");
    QString exportFolder;
    QString oldRecordings; ///< Folder with recordings of earlier versions

    QByteArray geometry;
    QByteArray chartSplit; ///< Height of the charts, from QSplitter

    static AppSettings load(const QString &iniFile);
    void save(const QString &iniFile) const;
};

#endif // KG_DESKTOP_APP_APP_SETTINGS_HPP
