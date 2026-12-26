/**
 * @file session_store.cpp
 * @brief Recordings and their metadata (see session_store.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/session_store.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr int kSchema = 1;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr const char *kLegNames[] = { "left", "right" };

/* --------------------------------------------------------------------- JSON */

/** JSON has no NaN; null means "no value". */
QJsonValue fromNumber(double value)
{
    return std::isfinite(value) ? QJsonValue(value) : QJsonValue(QJsonValue::Null);
}

double toNumber(const QJsonValue &value)
{
    return value.toDouble(kNaN);
}

/** A count from a file: never negative or too large for the conversion. */
template <typename T> T toCount(const QJsonValue &value)
{
    return static_cast<T>(std::clamp(value.toDouble(0), 0.0, 9e15));
}

struct AgreementField {
    const char *key;
    double kg_agreement_t::*value;
};

constexpr AgreementField kAgreement[] = {
    { "mae", &kg_agreement_t::mae },
    { "rmse", &kg_agreement_t::rmse },
    { "bias", &kg_agreement_t::bias },
    { "sd", &kg_agreement_t::sd },
    { "upperLoa", &kg_agreement_t::upper_loa },
    { "lowerLoa", &kg_agreement_t::lower_loa },
    { "peakFlexion", &kg_agreement_t::peak_flexion },
    { "peakDiscrepancy", &kg_agreement_t::peak_discrepancy },
    { "peakAbsDiscrepancy", &kg_agreement_t::peak_abs_discrepancy },
};

QJsonObject summaryToJson(const kg_session_summary_t &summary)
{
    QJsonObject json{
        { "rows", static_cast<double>(summary.rows) },
        { "durationS", summary.duration_s },
        { "rateHz", fromNumber(summary.rate_hz) },
        { "lostPackets", static_cast<double>(summary.lost) },
        { "lossPercent", summary.loss_percent },
        { "restarts", static_cast<double>(summary.restarts) },
    };
    QJsonObject agreement{ { "pairs", static_cast<double>(summary.agreement.n) } };

    for (int leg = 0; leg < 2; leg++) {
        const kg_angle_range_t &range = summary.leg[leg];

        json[QLatin1String(kLegNames[leg])] = QJsonObject{
            { "values", static_cast<double>(range.count) },
            { "min", fromNumber(range.min) },
            { "max", fromNumber(range.max) },
            { "mean", fromNumber(range.mean) },
            { "rom", fromNumber(range.rom) },
            { "cameraPairs", static_cast<double>(summary.camera_pairs[leg]) },
        };
    }
    for (const AgreementField &field : kAgreement) {
        agreement[QLatin1String(field.key)] = fromNumber(summary.agreement.*field.value);
    }
    agreement["leg"] = summary.camera_side == KG_SIDE_NONE ? "" : kLegNames[summary.camera_side];
    json["agreement"] = agreement;
    return json;
}

kg_session_summary_t summaryFromJson(const QJsonObject &json)
{
    const QJsonObject agreement = json["agreement"].toObject();
    kg_session_summary_t summary{};

    summary.rows = toCount<size_t>(json["rows"]);
    summary.duration_s = json["durationS"].toDouble();
    summary.rate_hz = toNumber(json["rateHz"]);
    summary.lost = toCount<uint64_t>(json["lostPackets"]);
    summary.loss_percent = json["lossPercent"].toDouble();
    summary.restarts = toCount<uint64_t>(json["restarts"]);
    summary.camera_side = KG_SIDE_NONE;
    for (int leg = 0; leg < 2; leg++) {
        const QJsonObject range = json[QLatin1String(kLegNames[leg])].toObject();

        summary.leg[leg] = { toCount<size_t>(range["values"]), toNumber(range["min"]),
                             toNumber(range["max"]), toNumber(range["mean"]),
                             toNumber(range["rom"]) };
        summary.camera_pairs[leg] = toCount<size_t>(range["cameraPairs"]);
        if (agreement["leg"].toString() == QLatin1String(kLegNames[leg])) {
            summary.camera_side = static_cast<kg_side_t>(leg);
        }
    }
    summary.agreement.n = toCount<size_t>(agreement["pairs"]);
    for (const AgreementField &field : kAgreement) {
        summary.agreement.*field.value = toNumber(agreement[QLatin1String(field.key)]);
    }
    return summary;
}

QJsonObject deviceToJson(const DeviceSettings &device)
{
    return { { "port", device.port },
             { "rateHz", device.rateHz },
             { "filterNs", device.filterNs },
             { "ratio", device.ratio },
             { "leftDirection", device.leftDirection },
             { "rightDirection", device.rightDirection },
             { "clamp", device.clamp } };
}

DeviceSettings deviceFromJson(const QJsonObject &json)
{
    return { json["port"].toString(),         json["rateHz"].toInt(),
             json["filterNs"].toInt(),        json["ratio"].toDouble(1.0),
             json["leftDirection"].toInt(1),  json["rightDirection"].toInt(1),
             json["clamp"].toBool() };
}

QJsonObject cameraToJson(const CameraSettings &camera)
{
    QJsonObject json{ { "source", camera.source },       { "leg", camera.leg },
                      { "latencyMs", camera.latencyMs }, { "smoothing", camera.smoothing },
                      { "exposure", camera.exposure },   { "backend", camera.backend },
                      { "rotation", camera.rotation } };

    if (!camera.secondSource.isEmpty()) {
        json["secondSource"] = camera.secondSource;
    }
    return json;
}

CameraSettings cameraFromJson(const QJsonObject &json)
{
    return { json["source"].toString(),   json["leg"].toString(),
             json["latencyMs"].toInt(),   json["smoothing"].toString(),
             json["exposure"].toString(), json["backend"].toString(),
             json["rotation"].toInt(),  json["secondSource"].toString() };
}

/** Fills @p info from the JSON file; false if there is no usable one. */
bool readMetadata(SessionInfo &info)
{
    QFile file(metadataPath(info.csvPath));

    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject profile = json["profile"].toObject();
    const QDateTime start = QDateTime::fromString(json["start"].toString(), Qt::ISODate);

    if (!json.contains("schema") || !start.isValid()) {
        return false;
    }
    info.hasMetadata = true;
    info.complete = json["complete"].toBool();
    info.profileId = profile["id"].toString();
    info.profileCode = profile["code"].toString();
    info.task = json["task"].toString();
    info.start = start.toLocalTime();
    if (json["device"].isObject()) {
        info.device = deviceFromJson(json["device"].toObject());
    }
    if (json["camera"].isObject()) {
        info.camera = cameraFromJson(json["camera"].toObject());
    }
    if (json["summary"].isObject()) {
        info.summary = summaryFromJson(json["summary"].toObject());
    }
    return true;
}

/* ---------------------------------------------------------------- file name */

/**
 * session_YYYYMMDD_HHMMSS[_SUBJECT[_TASK]].csv. The subject may contain "_"
 * (SUBJ_01), so the last part is the task. " (2)" or, from the mobile app, "_2"
 * at the end only keeps two recordings apart.
 */
void readFileName(SessionInfo &info)
{
    static const QRegularExpression pattern(
        "^session_(\\d{8}_\\d{6})(?:_(.*?))?(?: \\(\\d+\\))?\\.csv$",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression digits("^\\d+$");
    const QFileInfo file(info.csvPath);
    const QRegularExpressionMatch match = pattern.match(file.fileName());

    info.start = QDateTime::fromString(match.captured(1), "yyyyMMdd_HHmmss");
    if (!info.start.isValid()) {
        info.start = file.lastModified();
        return;
    }
    QStringList parts = match.captured(2).split('_', Qt::SkipEmptyParts);
    if (parts.size() > 1 && digits.match(parts.last()).hasMatch()) {
        parts.removeLast();
    }
    if (parts.size() > 1) {
        info.task = parts.takeLast();
    }
    info.profileCode = parts.join('_');
}

SessionInfo readInfo(const QString &csvPath)
{
    SessionInfo info;

    info.csvPath = csvPath;
    if (!readMetadata(info)) {
        readFileName(info);
    }
    return info;
}

bool isRecording(const QString &path)
{
    QFile file(path);
    kg_session_reader_t reader;

    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray header = file.read(256);
    return kg_session_reader_init(&reader, header.constData(), static_cast<size_t>(header.size()))
           == KG_OK;
}

} // namespace

/* -------------------------------------------------------------------- table */

void SessionTable::append(const kg_session_row_t &row, const kg_session_camera_t *second)
{
    timestampMs.push_back(row.timestamp_ms);
    seq.push_back(row.seq);
    leftCount.push_back(row.left_count);
    rightCount.push_back(row.right_count);
    leftAngle.push_back(row.left_angle);
    rightAngle.push_back(row.right_angle);
    cameraSide.push_back(row.camera_side);
    cameraAngle.push_back(row.camera_angle);
    cameraAnkle.push_back(row.camera_ankle);
    visibility.push_back(row.visibility);
    valid.push_back(row.valid ? 1.0 : 0.0);
    if (second != nullptr) {
        secondSide.push_back(second->side);
        secondAngle.push_back(second->angle);
        secondAnkle.push_back(second->ankle);
        secondVisibility.push_back(second->visibility);
        secondValid.push_back(second->valid ? 1.0 : 0.0);
    }
}

kg_session_columns_t SessionTable::columns() const
{
    const bool two = twoCameras();

    return { rows(),           timestampMs.data(), seq.data(),        leftCount.data(),
             rightCount.data(), leftAngle.data(),  rightAngle.data(), cameraSide.data(),
             cameraAngle.data(), cameraAnkle.data(), visibility.data(), valid.data(),
             two ? secondSide.data() : nullptr, two ? secondAngle.data() : nullptr,
             two ? secondAnkle.data() : nullptr, two ? secondVisibility.data() : nullptr,
             two ? secondValid.data() : nullptr };
}

/* ----------------------------------------------------------------- sessions */

QString metadataPath(const QString &csvPath)
{
    const bool csv = csvPath.endsWith(".csv", Qt::CaseInsensitive);

    return (csv ? csvPath.chopped(4) : csvPath) + ".json";
}

std::vector<SessionInfo> listSessions(const QString &folder)
{
    std::vector<SessionInfo> sessions;

    for (const QFileInfo &file : QDir(folder).entryInfoList({ "*.csv" }, QDir::Files)) {
        if (isRecording(file.absoluteFilePath())) {
            sessions.push_back(readInfo(file.absoluteFilePath()));
        }
    }
    std::sort(sessions.begin(), sessions.end(), [](const SessionInfo &a, const SessionInfo &b) {
        return a.start != b.start ? a.start > b.start : a.csvPath > b.csvPath;
    });
    return sessions;
}

std::optional<Session> loadSession(const QString &csvPath, QString *error)
{
    QFile file(csvPath);
    const QString name = QFileInfo(csvPath).fileName();
    kg_session_reader_t reader;
    kg_session_row_t row;
    Session session;

    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("%1 cannot be opened: %2").arg(name, file.errorString());
        return std::nullopt;
    }
    const QByteArray text = file.readAll();
    if (file.error() != QFile::NoError) {
        *error = QStringLiteral("%1 cannot be read: %2").arg(name, file.errorString());
        return std::nullopt;
    }
    if (kg_session_reader_init(&reader, text.constData(), static_cast<size_t>(text.size()))
        != KG_OK) {
        *error = QStringLiteral("%1 is not a session recording.").arg(name);
        return std::nullopt;
    }
    while (kg_session_reader_next(&reader, &row)) {
        session.table.append(row, reader.columns == KG_SESSION_CSV_TWO_CAMERAS ? &reader.second
                                                                               : nullptr);
    }
    session.damagedRows = reader.damaged;
    session.info = readInfo(QFileInfo(csvPath).absoluteFilePath());

    const kg_session_columns_t columns = session.table.columns();
    kg_session_summary_t summary;
    session.seconds.resize(columns.count);
    session.encoder.resize(kg_session_pair_count(&columns));
    session.camera.resize(kg_session_pair_count(&columns));
    kg_session_time(&columns, session.seconds.data());
    kg_session_pairs(&columns, session.encoder.data(), session.camera.data());
    kg_session_summary(&columns, session.encoder.data(), session.camera.data(), &summary);
    session.info.summary = summary;
    return session;
}

bool deleteSession(const SessionInfo &session, QString *error)
{
    QFile csv(session.csvPath);
    QFile json(metadataPath(session.csvPath));

    // The recording first: without it the JSON file is not listed any more.
    if (!csv.remove() || (json.exists() && !json.remove())) {
        *error = QStringLiteral("%1 cannot be deleted: %2")
                     .arg(QFileInfo(session.csvPath).fileName(),
                          csv.error() != QFile::NoError ? csv.errorString() : json.errorString());
        return false;
    }
    return true;
}

bool saveMetadata(const SessionInfo &session, QString *error)
{
    QJsonObject json{
        { "schema", kSchema },
        { "file", QFileInfo(session.csvPath).fileName() },
        { "complete", session.complete },
        { "profile", session.profileId.isEmpty()
                         ? QJsonValue(QJsonValue::Null)
                         : QJsonValue(QJsonObject{ { "id", session.profileId },
                                                   { "code", session.profileCode } }) },
        { "task", session.task },
        { "start", session.start.toOffsetFromUtc(session.start.offsetFromUtc())
                       .toString(Qt::ISODate) },
    };

    if (session.device) {
        json["device"] = deviceToJson(*session.device);
    }
    if (session.camera) {
        json["camera"] = cameraToJson(*session.camera);
    }
    if (session.summary) {
        json["summary"] = summaryToJson(*session.summary);
    }

    QSaveFile file(metadataPath(session.csvPath));
    const QByteArray text = QJsonDocument(json).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.commit()) {
        *error = QStringLiteral("The session details cannot be saved: %1").arg(file.errorString());
        return false;
    }
    return true;
}
