/**
 * @file test_session_recorder.cpp
 * @brief session/recorder.hpp and session/session_store.hpp: recording, crash,
 * full disk, metadata, old recordings, list and deletion.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/recorder.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <clocale>
#include <cmath>
#include <limits>

#include "kg_test.h"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/** Encoder rows at 50 Hz; every second one has a camera angle of the right leg. */
kg_session_row_t row(uint32_t i)
{
    const double angle = 45.0 - 45.0 * std::cos(i * 0.05);
    const bool camera = i % 2 == 0;

    return { 1000 + 20 * i, i,    static_cast<int32_t>(angle / 0.018),
             0,             angle, angle + 1.0,
             camera ? KG_RIGHT : KG_SIDE_NONE,
             camera ? angle + 3.0 : kNaN,
             camera ? -4.5 : kNaN,
             camera ? 0.9 : kNaN,
             camera };
}

QByteArray read(const QString &path)
{
    QFile file(path);

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void write(const QString &path, const QByteArray &text)
{
    QFile file(path);

    CHECK(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
}

RecordingOptions options(const QString &folder)
{
    RecordingOptions o;

    o.folder = folder;
    o.profileId = "11111111-1111-1111-1111-111111111111";
    o.profileCode = QString::fromUtf8("Işıl_01");
    o.task = "Squat / slow";
    o.device = DeviceSettings{ "COM5", 100, 500, 2.5, -1, 1, true };
    o.camera = CameraSettings{ "Camera 0", "Right", 80, "Medium", "Locked", "Default", 180, {} };
    return o;
}

void testRecording(const QString &folder)
{
    Recorder recorder;
    QByteArray expected = KG_SESSION_CSV_HEADER "\r\n";
    QString error;

    CHECK(!recorder.isRecording() && !recorder.append(row(0)) && !recorder.stop());
    if (!CHECK(recorder.start(options(folder)))) {
        printf("        %s\n", qPrintable(recorder.error()));
        return;
    }
    CHECK(recorder.error().isEmpty() && !recorder.start(options(folder)));
    const QString path = recorder.path();
    static const QRegularExpression name(
        QString::fromUtf8("^session_\\d{8}_\\d{6}_Işıl_01_Squat - slow\\.csv$"));
    CHECK(name.match(QFileInfo(path).fileName()).hasMatch());

    for (uint32_t i = 0; i < 500; i++) {
        char text[KG_SESSION_CSV_ROW_MAX];
        const kg_session_row_t r = row(i);

        CHECK(kg_session_csv_row(&r, 4, text, sizeof(text)) == KG_OK);
        expected += QByteArray(text) + "\r\n";
        CHECK(recorder.append(r));
    }
    kg_session_row_t absurd = row(500);
    absurd.left_angle = 1e300; // does not fit into a row: left out, the recording goes on
    CHECK(!recorder.append(absurd) && recorder.isRecording());
    CHECK(recorder.rowCount() == 500);

    // While it runs, the session is listed as not complete, with its settings.
    CHECK(listSessions(folder).size() == 1 && !listSessions(folder)[0].complete);
    CHECK(listSessions(folder)[0].device && listSessions(folder)[0].device->ratio == 2.5);

    const auto info = recorder.stop();
    CHECK(info && info->complete && recorder.error().isEmpty() && !recorder.isRecording());
    CHECK(read(path) == expected);

    const auto list = listSessions(folder);
    if (!CHECK(list.size() == 1) || !CHECK(list[0].summary.has_value())) {
        return;
    }
    const SessionInfo &s = list[0];
    CHECK(s.hasMetadata && s.complete && s.csvPath == path);
    CHECK(s.profileCode == options(folder).profileCode && s.profileId == options(folder).profileId);
    CHECK(s.task == "Squat / slow" && qAbs(s.start.secsTo(QDateTime::currentDateTime())) < 60);
    CHECK(s.device->port == "COM5" && s.device->rateHz == 100 && s.device->filterNs == 500);
    CHECK(s.device->leftDirection == -1 && s.device->rightDirection == 1 && s.device->clamp);
    CHECK(s.camera->source == "Camera 0" && s.camera->leg == "Right" && s.camera->latencyMs == 80);
    CHECK(s.camera->rotation == 180 && s.camera->smoothing == "Medium");

    const auto session = loadSession(path, &error);
    if (!CHECK(session.has_value())) {
        return;
    }
    const kg_session_summary_t &a = *s.summary; // from the JSON file
    const kg_session_summary_t &b = session->summary();
    CHECK(session->table.rows() == 500 && session->damagedRows == 0);
    CHECK(a.rows == 500 && a.lost == 0 && a.restarts == 0 && a.camera_side == KG_RIGHT);
    CHECK(a.camera_pairs[KG_RIGHT] == 250 && a.agreement.n == 250);
    CHECK_NEAR(a.duration_s, 9.98, 1e-9);
    CHECK_NEAR(a.rate_hz, 50.0, 1e-9);
    CHECK_NEAR(a.agreement.bias, 2.0, 1e-3);
    CHECK_NEAR(a.leg[KG_LEFT].rom, b.leg[KG_LEFT].rom, 1e-12);
    CHECK_NEAR(a.leg[KG_RIGHT].max, b.leg[KG_RIGHT].max, 1e-12);
    CHECK_NEAR(a.agreement.upper_loa, b.agreement.upper_loa, 1e-12);
    CHECK_NEAR(a.agreement.peak_abs_discrepancy, b.agreement.peak_abs_discrepancy, 1e-12);
}

/** Two recordings within the same second, a second one without a person. */
void testNamesNeverCollide(const QString &folder)
{
    RecordingOptions o;
    QStringList paths;

    o.folder = folder;
    for (int i = 0; i < 3; i++) {
        Recorder recorder;
        CHECK(recorder.start(o) && recorder.append(row(static_cast<uint32_t>(i))));
        paths += recorder.path();
    } // the destructor ends the recording
    paths.removeDuplicates();
    CHECK(paths.size() == 3 && paths[0].contains("_ANONYMOUS_TASK"));
    const auto list = listSessions(folder);
    CHECK(list.size() == 3);
    for (const SessionInfo &info : list) {
        CHECK(info.complete && info.profileId.isEmpty() && info.profileCode.isEmpty());
        CHECK(info.summary && info.summary->rows == 1);
    }
}

/** The rows are on the disk within a second, also when no more packets come. */
void testFlushAndCrash(const QString &folder)
{
    auto *recorder = new Recorder;
    QString error;
    QElapsedTimer timer;

    CHECK(recorder->start(options(folder)));
    for (uint32_t i = 0; i < 10; i++) {
        CHECK(recorder->append(row(i)));
    }
    const QString path = recorder->path();
    timer.start();
    while (timer.elapsed() < 1500) {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
    }
    QFile::copy(path, folder + "/session_20260101_101010_SUBJ_01_SQUAT.csv"); // as after a crash
    delete recorder;

    const QString crashed = folder + "/session_20260101_101010_SUBJ_01_SQUAT.csv";
    write(crashed, read(crashed) + "1200,10,5");
    const auto session = loadSession(crashed, &error);
    if (!CHECK(session.has_value())) {
        return;
    }
    CHECK(session->table.rows() == 10 && session->damagedRows == 1);
    CHECK(!session->info.hasMetadata && !session->info.complete);
    CHECK(session->info.profileCode == "SUBJ_01" && session->info.task == "SQUAT");
    CHECK(session->info.start == QDateTime(QDate(2026, 1, 1), QTime(10, 10, 10)));
}

/** Accepts @p capacity bytes and then behaves like a full disk. */
class FullDisk : public QFile {
public:
    FullDisk(const QString &path, qint64 capacity) : QFile(path), left_(capacity) {}

protected:
    qint64 writeData(const char *data, qint64 length) override
    {
        if (length > left_) {
            setErrorString("There is not enough space on the disk.");
            return -1;
        }
        left_ -= length;
        return QFile::writeData(data, length);
    }

private:
    qint64 left_;
};

class FailingRecorder : public Recorder {
protected:
    std::unique_ptr<QFileDevice> createFile(const QString &path, QString *) override
    {
        auto file = std::make_unique<FullDisk>(path, 2000);
        file->open(QIODevice::WriteOnly | QIODevice::Unbuffered);
        return file;
    }
};

void testDiskErrors(const QString &folder)
{
    FailingRecorder recorder;
    QStringList messages;
    uint32_t written = 0;
    QString error;

    QObject::connect(&recorder, &Recorder::failed,
                     [&](const QString &message) { messages += message; });
    CHECK(recorder.start(options(folder)));
    while (written < 1000 && recorder.append(row(written))) {
        written++;
    }
    CHECK(written > 5 && written < 100 && messages.size() == 1);
    CHECK(messages.value(0).contains("not enough space") && recorder.error() == messages.value(0));
    CHECK(!recorder.isRecording() && !recorder.append(row(0)));
    const auto session = loadSession(recorder.path(), &error);
    CHECK(session && session->table.rows() == written);

    Recorder other;
    RecordingOptions missing = options(folder + "/no such folder");
    CHECK(!other.start(missing) && !other.error().isEmpty() && !other.isRecording());
}

void testOldRecordings(const QString &folder)
{
    const QByteArray rows = "1000,1,10,20,0.180,0.360,left,1.250,-3.000,0.950,1\n"
                            "1020,2,10,20,0.180,0.360,,,,,0\n";
    const QByteArray mobile = QByteArray(KG_SESSION_CSV_HEADER) + "\n" + rows;
    QString error;

    write(folder + "/session_20250102_030405_SUBJ_01_FRONT.csv", mobile);
    write(folder + "/session_20250102_030406.csv", mobile);
    write(folder + "/session_20250102_030407_ANNA_SIT-TO-STAND_2.csv", mobile);
    write(folder + "/session_20250102_030408_BEN_SQUAT (2).csv", mobile);
    write(folder + "/session_20250102_030408_BEN_SQUAT (2).json", "{ damaged");
    write(folder + "/my squats.csv",
          "timestamp_ms,seq,left_count,right_count,left_angle,right_angle\n1000,1,10,20,1.0,2.0\n");
    write(folder + "/other.csv", "a,b\n1,2\n");
    write(folder + "/notes.txt", "x");

    const auto list = listSessions(folder);
    if (!CHECK(list.size() == 5)) {
        return;
    }
    CHECK(QFileInfo(list[0].csvPath).fileName() == "my squats.csv"); // by its file time: today
    CHECK(list[1].profileCode == "BEN" && list[1].task == "SQUAT" && !list[1].hasMetadata);
    CHECK(list[2].profileCode == "ANNA" && list[2].task == "SIT-TO-STAND");
    CHECK(list[3].profileCode.isEmpty() && list[3].task.isEmpty());
    CHECK(list[4].profileCode == "SUBJ_01" && list[4].task == "FRONT");
    CHECK(list[4].start == QDateTime(QDate(2025, 1, 2), QTime(3, 4, 5)) && !list[4].summary);
    const auto session = loadSession(list[4].csvPath, &error);
    CHECK(session && session->table.rows() == 2 && session->table.cameraAngle[0] == 1.25);
    CHECK(session && std::isnan(session->table.cameraAngle[1]) && session->summary().rows == 2);
    CHECK(session && session->camera[0] == 1.25 && std::isnan(session->camera[1]));

    CHECK(!loadSession(folder + "/other.csv", &error) && error.contains("not a session"));
    CHECK(!loadSession(folder + "/missing.csv", &error) && error.contains("missing.csv"));
    CHECK(listSessions(folder + "/no such folder").empty());

    CHECK(deleteSession(list[1], &error));
    CHECK(!QFileInfo::exists(list[1].csvPath) && !QFileInfo::exists(metadataPath(list[1].csvPath)));
    CHECK(listSessions(folder).size() == 4 && QFileInfo::exists(folder + "/other.csv"));
    CHECK(!deleteSession(list[1], &error) && !error.isEmpty());
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QTemporaryDir root;
    int number = 0;
    const auto newFolder = [&] {
        const QString path = root.filePath(QString::fromUtf8("Doğan kayıt %1").arg(++number));
        QDir().mkpath(path);
        return path;
    };

    if (std::setlocale(LC_NUMERIC, "tr-TR") == nullptr
        && std::setlocale(LC_NUMERIC, "tr_TR.UTF-8") == nullptr) {
        printf("  note: no Turkish locale here, the decimal point is not tested\n");
    }
    testRecording(newFolder());
    testNamesNeverCollide(newFolder());
    testFlushAndCrash(newFolder());
    testDiskErrors(newFolder());
    testOldRecordings(newFolder());
    return kg_test_result("session_recorder");
}
