/**
 * @file exporter.cpp
 * @brief Export of a session (see exporter.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/exporter.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>

#include "session/file_tools.hpp"
#include "kg_report/session_report.h"
#include "kg_report/xlsx_report.h"

namespace {

constexpr QSize kPictureSize(2000, 1200);
constexpr int kPictureDpi = 220; /* 23 x 14 cm on paper */
constexpr size_t kManyPoints = 10000; /* as single shapes they make a huge, slow PDF */
constexpr double kGapSeconds = 0.1; /* a longer time without a packet breaks the line */
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/* ------------------------------------------------------------------- report */

/** Text for one line of a report. */
QByteArray line(const QString &text)
{
    return text.isEmpty() ? QByteArray("-") : text.simplified().toUtf8();
}

/** Keeps the texts that the C structures of the report point to. */
class Report {
public:
    Report(const Session &session, const QString &personName)
    {
        const SessionInfo &info = session.info;
        const bool person = !info.profileCode.isEmpty();

        Fields fields{ { "Profile", person ? info.profileCode : QStringLiteral("Anonymous") } };

        if (!personName.trimmed().isEmpty()) {
            fields.emplace_back("Name", personName);
        }
        fields.insert(fields.end(),
                      { { "Task", info.task },
                        { "Date and time", info.start.toString("yyyy-MM-dd HH:mm:ss") },
                        { "Duration", duration(session.summary().duration_s) },
                        { "Recording", QFileInfo(info.csvPath).fileName() } });
        add("Session", fields);
        if (session.damagedRows > 0) {
            texts_.back().fields.push_back(
                { "Damaged rows (left out)", QByteArray::number(qulonglong(session.damagedRows)) });
        }
        if (info.device) {
            addDevice(*info.device);
        } else {
            add("Device settings", { { "Not recorded", {} } });
        }
        if (info.camera) {
            addCamera(*info.camera);
        } else {
            add("Camera settings", { { "Not recorded", {} } });
        }
        for (const Section &section : texts_) {
            for (const Field &field : section.fields) {
                fields_.push_back({ field.label, field.value.constData() });
            }
        }
        const kg_report_field_t *next = fields_.data();
        for (const Section &section : texts_) {
            sections_.push_back({ section.title, next, section.fields.size() });
            next += section.fields.size();
        }
        report_ = { sections_.data(),       sections_.size(),      session.table.columns(),
                    session.seconds.data(), session.encoder.data(), session.camera.data(),
                    &session.summary() };
    }
    Report(const Report &) = delete;
    Report &operator=(const Report &) = delete;

    const kg_session_report_t *get() const { return &report_; }

private:
    using Fields = std::vector<std::pair<const char *, QString>>;

    struct Field {
        const char *label;
        QByteArray value;
    };
    struct Section {
        const char *title;
        std::vector<Field> fields;
    };

    void add(const char *title, const Fields &fields)
    {
        Section section{ title, {} };

        for (const auto &[label, value] : fields) {
            section.fields.push_back({ label, line(value) });
        }
        texts_.push_back(std::move(section));
    }

    void addDevice(const DeviceSettings &device)
    {
        const auto direction = [](int sign) {
            return QString(sign < 0 ? "-1 (reversed)" : "+1 (normal)");
        };

        add("Device settings",
            { { "Port", device.port },
              { "Stream rate", QStringLiteral("%1 Hz").arg(device.rateHz) },
              { "Glitch filter", device.filterNs > 0
                                     ? QStringLiteral("%1 ns").arg(device.filterNs)
                                     : QStringLiteral("Off") },
              { "Brace ratio", QString::number(device.ratio, 'f', 2) },
              { "Left direction", direction(device.leftDirection) },
              { "Right direction", direction(device.rightDirection) },
              { "Clamp to 0-180 degrees", device.clamp ? "On" : "Off" } });
    }

    void addCamera(const CameraSettings &camera)
    {
        Fields fields{ { "Source", camera.source },
                       { "Leg", camera.leg },
                       { "Latency", QStringLiteral("%1 ms").arg(camera.latencyMs) },
                       { "Smoothing", camera.smoothing },
                       { "Exposure", camera.exposure },
                       { "Backend", camera.backend },
                       { "Rotation", QStringLiteral("%1 degrees").arg(camera.rotation) } };

        if (!camera.secondSource.isEmpty()) {
            fields.insert(fields.begin() + 1, { "Second source (other leg)", camera.secondSource });
        }
        add("Camera settings", fields);
    }

    static QString duration(double seconds)
    {
        const qint64 whole = std::llround(seconds);

        return QStringLiteral("%1:%2:%3")
            .arg(whole / 3600)
            .arg(whole / 60 % 60, 2, 10, QLatin1Char('0'))
            .arg(whole % 60, 2, 10, QLatin1Char('0'));
    }

    std::vector<Section> texts_;
    std::vector<kg_report_field_t> fields_;
    std::vector<kg_report_section_t> sections_;
    kg_session_report_t report_{};
};

/* -------------------------------------------------------------------- files */

/** Fills an open file; returns an error message or an empty text. */
using Writer = std::function<QString(QFile &)>;

/** Creates a file that must not exist yet; a file that failed is removed again. */
bool writeFile(const QString &path, const Writer &write, ExportResult &result)
{
    QFile file(path);
    QString error;

    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        error = file.errorString();
    } else {
        error = write(file);
        if (!file.flush() && error.isEmpty()) {
            error = file.errorString();
        }
        file.close();
        if (!error.isEmpty()) {
            file.remove();
        }
    }
    if (!error.isEmpty()) {
        result.error = QStringLiteral("%1 cannot be written: %2")
                           .arg(QFileInfo(path).fileName(), error);
        return false;
    }
    result.files += path;
    return true;
}

QString writeBytes(QFile &file, const char *data, qint64 size)
{
    return file.write(data, size) == size ? QString() : file.errorString();
}

/** Block by block, so the copy is exact and an open recording can be copied too. */
QString writeCopy(QFile &file, const QString &source)
{
    QFile original(source);

    if (!original.open(QIODevice::ReadOnly)) {
        return original.errorString();
    }
    while (!original.atEnd()) {
        const QByteArray block = original.read(1 << 20);
        if (block.isEmpty()) {
            return original.errorString();
        }
        if (const QString error = writeBytes(file, block.constData(), block.size());
            !error.isEmpty()) {
            return error;
        }
    }
    return {};
}

QString writeText(QFile &file, const Report &report)
{
    const kg_text_sink_t sink = [](void *user, const char *text, size_t length) {
        return static_cast<QFile *>(user)->write(text, static_cast<qint64>(length))
               == static_cast<qint64>(length);
    };

    return kg_text_report(report.get(), sink, &file) ? QString() : file.errorString();
}

QString writeWorkbook(QFile &file, const Report &report)
{
    const QByteArray temporary = QDir::toNativeSeparators(QDir::tempPath()).toUtf8();
    char *data = nullptr;
    size_t size = 0;

    if (const char *error = kg_xlsx_report(report.get(), temporary.constData(), &data, &size)) {
        return QString::fromUtf8(error);
    }
    const QString error = writeBytes(file, data, static_cast<qint64>(size));
    std::free(data);
    return error;
}

/* ------------------------------------------------------------------- graphs */

struct Graph {
    ChartSpec chart;
    QImage picture;
};

QImage drawPicture(const ChartSpec &chart)
{
    QImage image(kPictureSize, QImage::Format_RGB32);

    image.setDotsPerMeterX(qRound(kPictureDpi / 0.0254));
    image.setDotsPerMeterY(qRound(kPictureDpi / 0.0254));
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    paintChart(painter, QRectF(image.rect()), chart, ChartTheme::print().scaled(2.4));
    return image;
}

/** One page for each graph, A4 landscape. */
QString writePdf(QFile &file, const std::vector<Graph> &graphs, const QString &title)
{
    QPdfWriter pdf(&file);
    constexpr double kUnitsPerInch = 96; /* the theme is made for a screen */

    pdf.setTitle(title);
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Landscape,
                                  QMarginsF(15, 15, 15, 15), QPageLayout::Millimeter));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        return QStringLiteral("the document cannot be created");
    }
    const double scale = pdf.logicalDpiX() / kUnitsPerInch;
    const QRectF page(0, 0, pdf.width() / scale, pdf.height() / scale);
    for (size_t i = 0; i < graphs.size(); i++) {
        const ChartSpec &chart = graphs[i].chart;

        if (i > 0 && !pdf.newPage()) {
            return QStringLiteral("a page cannot be added");
        }
        painter.save();
        painter.scale(scale, scale);
        if (chart.series[0].points && chart.series[0].x.size() > kManyPoints) {
            const QSizeF size = QSizeF(kPictureSize).scaled(page.size(), Qt::KeepAspectRatio);
            painter.drawImage(QRectF(QPointF(0, 0), size), graphs[i].picture);
        } else {
            paintChart(painter, page, chart, ChartTheme::print());
        }
        painter.restore();
    }
    return painter.end() ? QString() : QStringLiteral("the document cannot be finished");
}

QString chartTitle(const QString &text, const SessionInfo &info)
{
    const QStringList parts{ text, info.profileCode, info.task };
    QStringList used;

    std::copy_if(parts.begin(), parts.end(), std::back_inserter(used),
                 [](const QString &part) { return !part.isEmpty(); });
    return used.join(QStringLiteral(" \u2013 "));
}

} // namespace

ChartSpec angleChart(const Session &session)
{
    const kg_session_summary_t &summary = session.summary();
    const double period = std::isfinite(summary.rate_hz) ? 1.0 / summary.rate_hz : 0.0;
    const double gap = std::max(kGapSeconds, 2.5 * period);
    const double *angles[] = { session.table.leftAngle.data(), session.table.rightAngle.data(),
                               session.camera.data(), session.camera.data() + session.table.rows() };
    ChartSpec chart;

    chart.title = chartTitle("Knee angle over time", session.info);
    chart.xLabel = "Time (s)";
    chart.yLabel = QStringLiteral("Knee flexion (\u00B0)");
    chart.series = { { "Left encoder", chart_colors::left, false, 2, false, {}, {} },
                     { "Right encoder", chart_colors::right, false, 2, false, {}, {} } };
    if (summary.agreement.n > 0) {
        chart.series.push_back({ "Camera", chart_colors::camera, true, 2, false, {}, {} });
        if (session.table.twoCameras()) {
            chart.series.push_back({ "Camera 2", chart_colors::camera2, true, 2, false, {}, {} });
        }
    }
    for (size_t s = 0; s < chart.series.size(); s++) {
        ChartSeries &series = chart.series[s];

        for (size_t i = 0; i < session.seconds.size(); i++) {
            if (i > 0 && session.seconds[i] - session.seconds[i - 1] > gap) {
                series.x.push_back(session.seconds[i - 1]);
                series.y.push_back(kNaN);
            }
            series.x.push_back(session.seconds[i]);
            series.y.push_back(angles[s][i]);
        }
    }
    return chart;
}

std::optional<ChartSpec> blandAltmanChart(const Session &session)
{
    const kg_agreement_t &agreement = session.summary().agreement;
    const QColor text(0x37, 0x47, 0x4F);
    QColor points = chart_colors::camera;
    ChartSpec chart;

    if (agreement.n == 0) {
        return std::nullopt;
    }
    const auto label = [](const char *name, double value) {
        return QStringLiteral("%1: %2%3\u00B0")
            .arg(QLatin1String(name), QLatin1String(value < 0 ? "" : "+"),
                 QString::number(value, 'f', 2));
    };
    QColor points2 = chart_colors::camera2;
    points.setAlphaF(0.35F);
    points2.setAlphaF(0.35F);
    chart.title = chartTitle(QStringLiteral("Bland\u2013Altman, n = %1").arg(agreement.n),
                             session.info);
    chart.xLabel = QStringLiteral("Mean of encoder and camera angle (\u00B0)");
    chart.yLabel = QStringLiteral("Camera \u2212 encoder (\u00B0)");
    chart.series = { { "Measurement pairs", points, false, 2, true, {}, {} } };
    if (session.table.twoCameras()) {
        chart.series[0].name = "Camera";
        chart.series.push_back({ "Camera 2", points2, false, 2, true, {}, {} });
    }
    for (size_t i = 0; i < session.camera.size(); i++) {
        if (std::isfinite(session.camera[i])) {
            ChartSeries &series = chart.series[i < session.table.rows() ? 0 : 1];
            series.x.push_back((session.encoder[i] + session.camera[i]) / 2.0);
            series.y.push_back(session.camera[i] - session.encoder[i]);
        }
    }
    chart.lines = { { agreement.bias, label("Bias", agreement.bias), text, false },
                    { agreement.upper_loa, label("+1.96 SD", agreement.upper_loa), text, true },
                    { agreement.lower_loa, label("-1.96 SD", agreement.lower_loa), text, true } };
    return chart;
}

ExportResult exportSession(const Session &session, const ExportOptions &options)
{
    static const char *const endings[] = { ".csv", ".txt", ".xlsx" };
    const QString ending = endings[static_cast<int>(options.format)];
    const QString source = session.info.csvPath;
    std::vector<Graph> graphs;
    QStringList graphEndings;
    ExportResult result;

    if (options.folder.isEmpty() || !QDir().mkpath(options.folder)) {
        result.error = QStringLiteral("The folder %1 cannot be created.")
                           .arg(QDir::toNativeSeparators(options.folder));
        return result;
    }
    if (options.includeGraphs && session.table.rows() > 0) {
        graphs.push_back({ angleChart(session), QImage() });
        graphEndings += "_angles.png";
        if (const auto chart = blandAltmanChart(session)) {
            graphs.push_back({ *chart, QImage() });
            graphEndings += "_bland_altman.png";
        }
        graphEndings += "_graphs.pdf";
    }

    const QString base = options.folder + '/'
                         + file_tools::freeName(options.folder,
                                                QFileInfo(source).fileName().chopped(4),
                                                QStringList(ending) + graphEndings);
    const Report report(session, options.personName);
    const Writer writers[] = {
        [&](QFile &file) { return writeCopy(file, source); },
        [&](QFile &file) { return writeText(file, report); },
        [&](QFile &file) { return writeWorkbook(file, report); },
    };
    if (!writeFile(base + ending, writers[static_cast<int>(options.format)], result)) {
        return result;
    }
    for (size_t i = 0; i < graphs.size(); i++) {
        const Writer write = [&](QFile &file) {
            graphs[i].picture = drawPicture(graphs[i].chart);
            return graphs[i].picture.save(&file, "PNG")
                       ? QString()
                       : QStringLiteral("the picture cannot be saved");
        };
        if (!writeFile(base + graphEndings[static_cast<int>(i)], write, result)) {
            return result;
        }
    }
    if (!graphs.empty()) {
        writeFile(base + graphEndings.last(),
                  [&](QFile &file) { return writePdf(file, graphs, QFileInfo(base).fileName()); },
                  result);
    }
    return result;
}
