/**
 * @file recorder.cpp
 * @brief Session recording (see recorder.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/recorder.hpp"

#include <QFile>
#include <QFileInfo>

#include "session/file_tools.hpp"

namespace {

constexpr int kFlushMs = 1000;
constexpr int kMaxTask = 60; /* keeps the file name short enough for every disk */

/** session_YYYYMMDD_HHMMSS_<subject>_<task>, without ".csv" */
QString baseName(const QDateTime &start, const QString &subject, const QString &task)
{
    const QDate date = start.date();
    const QTime time = start.time();
    const kg_session_time_t when = { date.year(), date.month(),  date.day(),
                                     time.hour(), time.minute(), time.second() };
    const QByteArray subjectText = subject.toUtf8();
    const QByteArray taskText = task.toUtf8();
    QByteArray name(subjectText.size() + taskText.size() + 128, '\0');

    kg_session_file_name(&when, subjectText.constData(), taskText.constData(), name.data(),
                         static_cast<size_t>(name.size()));
    return QString::fromUtf8(name.constData()).chopped(4);
}

} // namespace

Recorder::Recorder(QObject *parent) : QObject(parent)
{
    flushTimer_.setInterval(kFlushMs);
    connect(&flushTimer_, &QTimer::timeout, this, &Recorder::flush);
}

Recorder::~Recorder()
{
    stop();
}

std::unique_ptr<QFileDevice> Recorder::createFile(const QString &path, QString *error)
{
    auto file = std::make_unique<QFile>(path);

    if (!file->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *error = file->errorString();
        return nullptr;
    }
    return file;
}

bool Recorder::start(const RecordingOptions &options)
{
    const QByteArray header =
        options.twoCameras ? QByteArray(KG_SESSION_CSV_HEADER KG_SESSION_CSV_SECOND_HEADER "\r\n")
                           : QByteArray(KG_SESSION_CSV_HEADER "\r\n");
    const QString task = options.task.simplified().left(kMaxTask).trimmed();
    const QString subject = options.profileCode.simplified();

    if (isRecording()) {
        error_ = "A recording is already running.";
        return false;
    }
    error_.clear();
    rows_ = 0;
    twoCameras_ = options.twoCameras;
    info_ = SessionInfo();
    info_.hasMetadata = true;
    info_.profileId = options.profileId;
    info_.profileCode = options.profileCode;
    info_.task = task.isEmpty() ? QStringLiteral("TASK") : task;
    info_.start = QDateTime::currentDateTime();
    info_.device = options.device;
    info_.camera = options.camera;

    const QString base = baseName(
        info_.start, subject.isEmpty() ? QStringLiteral("ANONYMOUS") : subject, info_.task);
    const QString name = file_tools::freeName(options.folder, base, { ".csv", ".json" });
    info_.csvPath = options.folder + '/' + name + ".csv";
    file_ = createFile(info_.csvPath, &error_);
    if (file_ == nullptr) {
        error_ = QStringLiteral("The recording cannot be created: %1").arg(error_);
        return false;
    }
    if (file_->write(header) != header.size() || !file_->flush()) {
        error_ = QStringLiteral("The recording cannot be written: %1").arg(file_->errorString());
        file_.reset();
        return false;
    }
    sinceFlush_.start();
    flushTimer_.start();
    saveMetadata(info_, &error_); // the rows are still worth recording without it
    return true;
}

bool Recorder::append(const kg_session_row_t &row, const kg_session_camera_t &second)
{
    char line[2 * KG_SESSION_CSV_ROW_MAX + 2];

    if (!isRecording()) {
        return false;
    }
    if (kg_session_csv_row(&row, KG_SESSION_CSV_DESKTOP_DECIMALS, line, KG_SESSION_CSV_ROW_MAX)
        != KG_OK) {
        return false; // an absurd angle that does not fit into a row
    }
    char *end = line + qstrlen(line);
    if (twoCameras_ && kg_session_csv_second(&second, end, KG_SESSION_CSV_ROW_MAX) != KG_OK) {
        return false;
    }
    const qint64 length = static_cast<qint64>(qstrlen(line)) + 2;
    line[length - 2] = '\r';
    line[length - 1] = '\n';
    if (file_->write(line, length) != length) {
        abort();
        return false;
    }
    rows_++;
    if (sinceFlush_.elapsed() >= kFlushMs) {
        flush();
    }
    return isRecording();
}

void Recorder::flush()
{
    sinceFlush_.restart();
    if (isRecording() && !file_->flush()) {
        abort();
    }
}

/** The disk is full or gone: keeps what is there and tells the user. */
void Recorder::abort()
{
    const QString message =
        QStringLiteral("The recording was stopped, the disk reports: %1").arg(file_->errorString());

    stop();
    error_ = message;
    emit failed(message);
}

std::optional<SessionInfo> Recorder::stop()
{
    if (!isRecording()) {
        return std::nullopt;
    }
    flushTimer_.stop();
    error_.clear();
    if (!file_->flush()) {
        error_ = QStringLiteral("The last rows could not be written: %1").arg(file_->errorString());
    }
    file_->close();
    file_.reset();

    // The results come from the file, so they describe what was really saved.
    QString message;
    const std::optional<Session> session = loadSession(info_.csvPath, &message);
    if (session) {
        info_.summary = session->info.summary;
        info_.complete = error_.isEmpty();
        saveMetadata(info_, &message);
    }
    error_ = error_.isEmpty() ? message : error_;
    return session ? std::optional(info_) : std::nullopt;
}
