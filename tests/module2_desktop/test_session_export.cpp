/**
 * @file test_session_export.cpp
 * @brief session/exporter.hpp: CSV copy, text report, workbook and pictures.
 *
 * With a folder as argument the exported files are also kept there and the long
 * session has its full length.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/exporter.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "session/recorder.hpp"
#include "kg_report/xlsx_report.h"
#include "kg_test.h"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
const QString kName = QString::fromUtf8("Doğan İpek Şahin-Işık ş");

QByteArray read(const QString &path)
{
    QFile file(path);

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/** Squats at 50 Hz with a pause of 4 s after 8 s; the camera sees the left leg. */
Session record(const QString &folder, uint32_t rows, bool camera, bool two = false)
{
    Recorder recorder;
    RecordingOptions options;
    QString error;

    options.folder = folder;
    options.profileId = "11111111-1111-1111-1111-111111111111";
    options.profileCode = QString::fromUtf8("Işıl_01");
    options.task = "SQUAT";
    if (camera) {
        options.device = DeviceSettings{ "COM5", 50, 1000, 1.0, 1, -1, false };
        options.camera =
            CameraSettings{ "Camera 0", "Left", 80, "Medium", "Locked", "Default", 0, {} };
    }
    if (two) {
        options.camera->secondSource = "Camera 2";
        options.twoCameras = true;
    }
    CHECK(recorder.start(options));
    for (uint32_t i = 0; i < rows; i++) {
        const double t = i * 0.02;
        const double left = 50.0 - 50.0 * std::cos(t * 1.6);
        const double right = 48.0 - 48.0 * std::cos(t * 1.6 + 0.15);
        const bool seen = camera && i % 97 > 6;
        const double error_deg = 1.5 + 2.0 * std::sin(i * 0.37) - left * 0.02;

        CHECK(recorder.append({ 5000 + 20 * i + (i >= 400 ? 4000U : 0U), i,
                                static_cast<int32_t>(left / 0.018),
                                static_cast<int32_t>(right / 0.018), left, right,
                                camera ? KG_LEFT : KG_SIDE_NONE, seen ? left + error_deg : kNaN,
                                seen ? 8.0 : kNaN, camera ? 0.93 : kNaN, seen },
                              two ? kg_session_camera_t{ KG_RIGHT, right - 1.0, kNaN, 0.8, true }
                                  : kNoCamera));
    }
    CHECK(recorder.stop().has_value());
    auto session = loadSession(recorder.path(), &error);
    if (!CHECK(session.has_value())) {
        exit(1);
    }
    return *session;
}

ExportOptions options(ExportFormat format, bool graphs, const QString &folder)
{
    return { format, graphs, folder, kName };
}

ExportResult run(const Session &session, const ExportOptions &o)
{
    const ExportResult result = exportSession(session, o);

    if (!CHECK(result.error.isEmpty())) {
        printf("        %s\n", qPrintable(result.error));
    }
    for (const QString &file : result.files) {
        CHECK(QFileInfo(file).size() > 0 && QFileInfo(file).path() == o.folder);
        CHECK(!file.contains(kName)); // never in a file name
    }
    return result;
}

void testCsv(const Session &session, const QString &folder)
{
    const QByteArray source = read(session.info.csvPath);
    const QString own = QFileInfo(session.info.csvPath).path();

    const ExportResult first = run(session, options(ExportFormat::Csv, false, folder));
    const ExportResult second = run(session, options(ExportFormat::Csv, false, folder));
    CHECK(first.files.size() == 1 && read(first.files.value(0)) == source);
    CHECK(QFileInfo(first.files.value(0)).fileName() == QFileInfo(session.info.csvPath).fileName());
    CHECK(second.files.value(0).endsWith("_SQUAT (2).csv"));
    CHECK(read(second.files.value(0)) == source);
    // Into the folder of the recording itself.
    const ExportResult same = run(session, options(ExportFormat::Csv, false, own));
    CHECK(same.files.value(0) != session.info.csvPath && read(session.info.csvPath) == source);
    CHECK(QFile::remove(same.files.value(0)));
    CHECK(!read(metadataPath(session.info.csvPath)).contains(kName.toUtf8()));
}

void testText(const Session &session, const QString &folder)
{
    const QByteArray text =
        read(run(session, options(ExportFormat::Txt, false, folder)).files.value(0));
    const QList<QByteArray> lines = text.split('\n');
    const auto value = [&](const QByteArray &label) {
        for (const QByteArray &line : lines) {
            if (line.startsWith(label + "  ")) {
                return line.mid(label.size()).trimmed();
            }
        }
        return QByteArray();
    };

    CHECK(text.startsWith("\xEF\xBB\xBFKNEE GONIOMETER"));
    CHECK(value("Profile") == "Işıl_01" && value("Name") == kName.toUtf8());
    CHECK(text.indexOf("\r\nName ") > text.indexOf("\r\nProfile ")
          && text.indexOf("\r\nName ") < text.indexOf("\r\nTask "));
    CHECK(value("Date and time") == session.info.start.toString("yyyy-MM-dd HH:mm:ss").toUtf8());
    CHECK(value("Duration") == "0:00:24" && value("Port") == "COM5");
    CHECK(value("Right direction") == "-1 (reversed)" && value("Source") == "Camera 0");
    CHECK(value("Lost packets") == "0" && value("Packets") == "1000");
    CHECK(value("Range of motion (deg)").simplified() == "100.00 96.00");
    CHECK(!value("Root mean square error, RMSE (deg)").isEmpty());
    CHECK(!value("Lower 95 % limit of agreement (deg)").isEmpty());

    int data = -1;
    for (int i = 0; i < lines.size(); i++) {
        CHECK(i == lines.size() - 1 || lines[i].endsWith('\r'));
        data = lines[i].startsWith("timestamp_ms\tseq\t") ? i : data;
    }
    CHECK(data > 0 && lines.size() - data - 2 == 1000);
    CHECK(lines.value(data + 1) == "5000\t0\t0\t29\t0.0000\t0.5390\tleft\t\t\t0.930\t0\r");
    CHECK(lines.value(data + 8).count('\t') == 10 && lines.value(data + 8).endsWith("\t1\r"));

    // Without a name there is no such line, without a camera no agreement.
    ExportOptions anonymous = options(ExportFormat::Txt, false, folder);
    anonymous.personName.clear();
    CHECK(!read(run(session, anonymous).files.value(0)).contains("\r\nName "));
}

/** Unpacks a workbook with the program of the system; empty if there is none. */
QString unpack(const QString &file, const QString &folder)
{
    QProcess process;

    QDir().mkpath(folder);
    CHECK(QFile::copy(file, folder + "/book.zip"));
    process.setWorkingDirectory(folder);
#ifdef Q_OS_WIN
    process.start(qEnvironmentVariable("SystemRoot") + "/System32/tar.exe", { "-xf", "book.zip" });
#else
    process.start("unzip", { "-q", "book.zip" });
#endif
    return process.waitForFinished() && process.exitCode() == 0 ? folder : QString();
}

void testWorkbook(const Session &session, const QString &folder)
{
    const ExportResult result = run(session, options(ExportFormat::Xlsx, false, folder));
    const QString book = unpack(result.files.value(0), folder + "/unpacked");

    CHECK(read(result.files.value(0)).startsWith("PK"));
    if (book.isEmpty()) {
        printf("  note: no program to unpack the workbook, its content is not tested\n");
        return;
    }
    const QByteArray data = read(book + "/xl/worksheets/sheet1.xml");
    const QByteArray summary = read(book + "/xl/worksheets/sheet2.xml");
    const QByteArray sheets = read(book + "/xl/workbook.xml");
    const QByteArray angles = read(book + "/xl/charts/chart1.xml");
    const QByteArray agreement = read(book + "/xl/charts/chart2.xml");

    CHECK(sheets.contains("name=\"Data\"") && sheets.contains("name=\"Summary\""));
    CHECK(data.count("<row ") == 1001);
    for (const char *title : { "timestamp_ms", "left_angle (deg)", "right_angle (deg)",
                               "camera_side", "camera_angle (deg)", "valid_flag", "time (s)" }) {
        CHECK(data.contains(QByteArray(">") + title + "<"));
    }
    CHECK(data.contains("<v>0.539</v>")); // "." in spite of the Turkish locale
    CHECK(!data.contains("<v>0,539</v>"));
    for (const QByteArray &text : { QByteArray("Işıl_01"), kName.toUtf8(), QByteArray("0:00:24"),
                                    session.info.start.toString("yyyy-MM-dd HH:mm:ss").toUtf8(),
                                    QByteArray("Range of motion (deg)"),
                                    QByteArray("Root mean square error, RMSE (deg)") }) {
        if (!CHECK(summary.contains(">" + text + "<"))) {
            printf("        %s\n", text.constData());
        }
    }
    CHECK(angles.count("<c:ser>") == 3 && angles.contains("Data!$L$2:$L$1001"));
    CHECK(angles.contains("Data!$E$2:$E$1001") && angles.contains("Data!$F$2:$F$1001"));
    CHECK(angles.contains("Data!$M$2:$M$1001"));
    CHECK(agreement.count("<c:ser>") == 4 && agreement.contains("Data!$O$2:$O$1001"));
}

/** The second camera has its own columns, curve and pairs. */
void testTwoCameras(const Session &session, const QString &folder)
{
    const kg_session_summary_t &s = session.summary();
    CHECK(session.table.twoCameras() && session.info.camera->secondSource == "Camera 2");
    CHECK(s.camera_pairs[KG_LEFT] > 900 && s.camera_pairs[KG_RIGHT] == 1000);
    CHECK(s.agreement.n == s.camera_pairs[KG_LEFT] + s.camera_pairs[KG_RIGHT]);

    const ChartSpec angles = angleChart(session);
    CHECK(angles.series.size() == 4 && angles.series[3].name == "Camera 2");
    CHECK_NEAR(angles.series[3].y[10], session.table.rightAngle[10] - 1.0, 0.001);
    const auto pairs = blandAltmanChart(session);
    CHECK(pairs && pairs->series.size() == 2 && pairs->series[1].x.size() == 1000);

    const QByteArray text = read(run(session, options(ExportFormat::Txt, true, folder)).files[0]);
    CHECK(text.contains("camera2_angle (deg)") && text.contains("Second source (other leg)"));

    const ExportResult result = run(session, options(ExportFormat::Xlsx, false, folder));
    const QString book = unpack(result.files.value(0), folder + "/unpacked");
    if (book.isEmpty()) {
        return;
    }
    const QByteArray data = read(book + "/xl/worksheets/sheet1.xml");
    const QByteArray chart = read(book + "/xl/charts/chart1.xml");
    const QByteArray agreement = read(book + "/xl/charts/chart2.xml");
    CHECK(data.contains(">camera2_side<") && data.contains(">camera 2 - encoder (deg)<"));
    CHECK(data.contains("<c r=\"W2\"") && data.contains("<c r=\"P2\""));
    CHECK(chart.count("<c:ser>") == 4 && chart.contains("Data!$U$2:$U$1001"));
    CHECK(agreement.count("<c:ser>") == 5 && agreement.contains("Data!$W$2:$W$1001"));
}

void testGraphs(const Session &session, const QString &folder)
{
    const ExportResult result = run(session, options(ExportFormat::Csv, true, folder));
    const QStringList &files = result.files;

    if (!CHECK(files.size() == 4)) {
        return;
    }
    CHECK(files[1].endsWith("_angles.png") && files[2].endsWith("_bland_altman.png"));
    for (int i = 1; i <= 2; i++) {
        const QImage image(files[i]);
        bool drawn = false;

        CHECK(image.size() == QSize(2000, 1200) && image.pixelColor(2, 2) == QColor(Qt::white));
        for (int x = 0; x < image.width() && !drawn; x++) {
            drawn = image.pixelColor(x, 600) != QColor(Qt::white);
        }
        CHECK(drawn);
    }
    CHECK(files[3].endsWith("_graphs.pdf") && read(files[3]).startsWith("%PDF-"));

    // The pause of 4 s is a gap in the line; all files of one export have the same number.
    const ChartSpec chart = angleChart(session);
    CHECK(chart.series.size() == 3 && chart.series[2].dashed);
    CHECK(chart.series[0].x.size() == 1001 && std::isnan(chart.series[0].y[400]));
    CHECK(QFile::remove(files[0]));
    const ExportResult again = run(session, options(ExportFormat::Csv, true, folder));
    for (const QString &file : again.files) {
        CHECK(file.contains("_SQUAT (2)"));
    }
}

void testWithoutCamera(const Session &session, const QString &folder)
{
    const ExportResult result = run(session, options(ExportFormat::Txt, true, folder));
    const QByteArray text = read(result.files.value(0));

    CHECK(result.files.size() == 3); // no Bland-Altman picture
    CHECK(!text.contains("RMSE") && text.contains("Not recorded"));
    CHECK(!blandAltmanChart(session) && angleChart(session).series.size() == 2);
    run(session, options(ExportFormat::Xlsx, false, folder));
}

void testEmptyAndErrors(const QString &source, const QString &folder)
{
    const Session session = record(source, 0, false);
    Session lost = session;

    CHECK(run(session, options(ExportFormat::Txt, true, folder)).files.size() == 1);
    CHECK(run(session, options(ExportFormat::Xlsx, true, folder)).files.size() == 1);

    const QStringList before = QDir(folder).entryList(QDir::Files);
    lost.info.csvPath = source + "/gone.csv";
    const ExportResult result = exportSession(lost, options(ExportFormat::Csv, true, folder));
    CHECK(!result.error.isEmpty() && result.files.isEmpty());
    CHECK(QDir(folder).entryList(QDir::Files) == before); // no empty file stays behind
    CHECK(!exportSession(session, options(ExportFormat::Csv, false, QString())).error.isEmpty());
    CHECK(!exportSession(session, options(ExportFormat::Csv, false, session.info.csvPath + "/x"))
               .error.isEmpty());
}

/** The library gets a temporary folder that the Windows code page cannot name. */
void testTemporaryFolder(const Session &session, const QString &folder)
{
    const QString temporary = folder + QString::fromUtf8("/ğ 日本 temp");
    const kg_session_report_t report = {
        nullptr, 0, session.table.columns(), session.seconds.data(), session.encoder.data(),
        session.camera.data(), &session.summary(),
    };
    char *data = nullptr;
    size_t size = 0;

    CHECK(QDir().mkpath(temporary));
    CHECK(kg_xlsx_report(&report, temporary.toUtf8().constData(), &data, &size) == nullptr);
    CHECK(size > 10000 && data != nullptr && memcmp(data, "PK", 2) == 0);
    std::free(data);
    CHECK(QDir(temporary).entryList(QDir::Files).isEmpty());
}

/** So many pairs that the PDF gets the picture instead of single markers. */
void testManyPairs(const Session &session, const QString &folder)
{
    const ExportResult result = run(session, options(ExportFormat::Csv, true, folder));

    CHECK(session.summary().agreement.n > 10000 && result.files.size() == 4);
    CHECK(read(result.files.value(3)).startsWith("%PDF-"));
    CHECK(QFileInfo(result.files.value(3)).size() < 5000000);
}

/**
 * Half an hour with a camera (90,000 rows) must become a workbook in less than
 * 20 s. The normal run takes a third of both; the time grows with the rows.
 */
void testLongSession(const QString &source, const QString &folder, bool full)
{
    const uint32_t rows = full ? 90000 : 30000;
    const Session session = record(source, rows, true);

    const auto measure = [&](const char *name, ExportFormat format, bool pictures) {
        QElapsedTimer timer;

        timer.start();
        const ExportResult result = run(session, options(format, pictures, folder));
        const qint64 ms = timer.elapsed();
        printf("  %u rows, %s: %lld ms, %lld kB\n", rows, name, static_cast<long long>(ms),
               static_cast<long long>(QFileInfo(result.files.last()).size() / 1000));
        return ms;
    };
    CHECK(measure("Excel", ExportFormat::Xlsx, false) < rows * 20 / 90);
    measure("text", ExportFormat::Txt, false);
    if (full) {
        measure("CSV with graphs", ExportFormat::Csv, true);
    }
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QTemporaryDir root;
    const auto newFolder = [&](const char *name) {
        const QString path = root.filePath(QString::fromUtf8("Doğan ") + name);
        QDir().mkpath(path);
        return path;
    };

    if (std::setlocale(LC_NUMERIC, "tr-TR") == nullptr
        && std::setlocale(LC_NUMERIC, "tr_TR.UTF-8") == nullptr) {
        printf("  note: no Turkish locale here, the decimal point is not tested\n");
    }
    const Session session = record(newFolder("recording"), 1000, true);
    testCsv(session, newFolder("csv"));
    testText(session, newFolder("txt"));
    testWorkbook(session, newFolder("xlsx"));
    testGraphs(session, newFolder("graphs"));
    testTwoCameras(record(newFolder("two"), 1000, true, true), newFolder("two export"));
    testWithoutCamera(record(newFolder("no camera"), 200, false), newFolder("plain"));
    testEmptyAndErrors(newFolder("empty"), newFolder("errors"));
    testTemporaryFolder(session, newFolder("temporary"));
    testManyPairs(record(newFolder("many"), 11000, true), newFolder("many export"));
    testLongSession(newFolder("long"), newFolder("long export"), argc > 1);
    if (argc > 1) {
        const QString keep = QString::fromLocal8Bit(argv[1]);
        run(session, options(ExportFormat::Xlsx, true, keep));
        run(session, options(ExportFormat::Txt, false, keep));
    }
    return kg_test_result("session_export");
}
