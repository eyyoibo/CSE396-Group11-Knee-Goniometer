/**
 * @file app_settings.cpp
 * @brief See app_settings.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "app/app_settings.hpp"

#include <QCoreApplication>
#include <QSettings>
#include <algorithm>

#include "kg/commands.h"

namespace {

/** A number from the file, or the default if somebody wrote nonsense into it. */
template <typename T>
T bounded(const QSettings &file, const char *key, T fallback, T low, T high)
{
    bool ok = false;
    const double value = file.value(QLatin1String(key), double(fallback)).toDouble(&ok);

    return ok && value >= double(low) && value <= double(high) ? T(value) : fallback;
}

int direction(const QSettings &file, const char *key)
{
    return file.value(QLatin1String(key), 1).toInt() == -1 ? -1 : 1;
}

} // namespace

QString smoothingName(Smoothing smoothing)
{
    switch (smoothing) {
    case Smoothing::Off:
        return QCoreApplication::translate("Smoothing", "Off (raw)");
    case Smoothing::Light:
        return QCoreApplication::translate("Smoothing", "Light");
    case Smoothing::Medium:
        return QCoreApplication::translate("Smoothing", "Medium (steady when still)");
    case Smoothing::Strong:
        return QCoreApplication::translate("Smoothing", "Strong (steadier, more delay)");
    }
    return {};
}

kg_vision::SmoothingSettings smoothingFilters(Smoothing smoothing)
{
    kg_vision::SmoothingSettings filters;

    filters.cutoff_hz = 0.0;
    filters.median_window = 1;
    filters.landmark_smoothing = smoothing != Smoothing::Off;
    filters.angle_min_cutoff_hz = 0.0;
    filters.angle_beta = 0.05;
    if (smoothing == Smoothing::Medium) {
        filters.angle_min_cutoff_hz = 0.2;
    } else if (smoothing == Smoothing::Strong) {
        filters.angle_min_cutoff_hz = 0.1;
        filters.angle_beta = 0.03;
    }
    return filters;
}

AppSettings AppSettings::load(const QString &iniFile)
{
    const QSettings file(iniFile, QSettings::IniFormat);
    AppSettings s;

    s.port = file.value("device/port").toString();
    s.startAfterConnecting = file.value("device/start", true).toBool();
    s.device.rateHz = bounded(file, "device/rate_hz", 50, KG_RATE_MIN_HZ, KG_RATE_MAX_HZ);
    s.device.filterNs = bounded(file, "device/filter_ns", 1000, KG_FILTER_MIN_NS, KG_FILTER_MAX_NS);
    s.device.ratio = bounded(file, "device/ratio", 1.0, double(KG_RATIO_MIN), double(KG_RATIO_MAX));
    s.device.leftDirection = direction(file, "device/left_direction");
    s.device.rightDirection = direction(file, "device/right_direction");
    s.device.clamp = file.value("device/clamp", false).toBool();

    s.secondCamera = bounded(file, "camera/second", int(kNoCamera), int(kNoCamera),
                             kg_vision::kMaxCameraIndex);
    s.leg = kg_vision::SideMode(bounded(file, "camera/leg", 0, 0, 2));
    s.smoothing = Smoothing(bounded(file, "camera/smoothing", int(Smoothing::Medium), 0, 3));
    s.latencyMs = bounded(file, "camera/latency_ms", 0, 0, 300);
    s.lockControls = file.value("camera/lock_controls", true).toBool();
    const QString backend = file.value("camera/backend").toString();
    if (backend == "msmf" || backend == "dshow") {
        s.backend = backend;
    }
    s.rotation = bounded(file, "camera/rotation", 0, 0, 270) / 90 * 90;
    s.compareSmoothed = file.value("camera/compare_smoothed", false).toBool();

    s.show3D = file.value("view/figure_3d", false).toBool();
    s.fromFront = file.value("view/from_front", false).toBool();
    s.sitting = file.value("view/sitting", false).toBool();
    s.kneesFromEncoders = file.value("view/knees_from_encoders", true).toBool();
    s.showPicture = file.value("view/picture", true).toBool();

    s.personId = file.value("recording/person").toString();
    s.task = file.value("recording/task", s.task).toString();
    s.exportFolder = file.value("recording/export_folder").toString();
    s.oldRecordings = file.value("recording/old_folder").toString();
    s.geometry = file.value("window/geometry").toByteArray();
    s.chartSplit = file.value("window/chart_split").toByteArray();
    return s;
}

void AppSettings::save(const QString &iniFile) const
{
    QSettings file(iniFile, QSettings::IniFormat);

    file.setValue("device/port", port);
    file.setValue("device/start", startAfterConnecting);
    file.setValue("device/rate_hz", device.rateHz);
    file.setValue("device/filter_ns", device.filterNs);
    file.setValue("device/ratio", device.ratio);
    file.setValue("device/left_direction", device.leftDirection);
    file.setValue("device/right_direction", device.rightDirection);
    file.setValue("device/clamp", device.clamp);
    file.setValue("camera/second", secondCamera);
    file.setValue("camera/leg", int(leg));
    file.setValue("camera/smoothing", int(smoothing));
    file.setValue("camera/latency_ms", latencyMs);
    file.setValue("camera/lock_controls", lockControls);
    file.setValue("camera/backend", backend);
    file.setValue("camera/rotation", rotation);
    file.setValue("camera/compare_smoothed", compareSmoothed);
    file.setValue("view/figure_3d", show3D);
    file.setValue("view/from_front", fromFront);
    file.setValue("view/sitting", sitting);
    file.setValue("view/knees_from_encoders", kneesFromEncoders);
    file.setValue("view/picture", showPicture);
    file.setValue("recording/person", personId);
    file.setValue("recording/task", task);
    file.setValue("recording/export_folder", exportFolder);
    file.setValue("recording/old_folder", oldRecordings);
    file.setValue("window/geometry", geometry);
    file.setValue("window/chart_split", chartSplit);
}
