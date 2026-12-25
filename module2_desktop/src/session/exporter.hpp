/**
 * @file exporter.hpp
 * @brief Writes a session as CSV, text or Excel file, with pictures of the
 * graphs next to it. Has no state, so it can run in a worker thread.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_EXPORTER_HPP
#define KG_DESKTOP_SESSION_EXPORTER_HPP

#include <QStringList>

#include "plot/chart_painter.hpp"
#include "session/session_store.hpp"

enum class ExportFormat { Csv, Txt, Xlsx };

struct ExportOptions {
    ExportFormat format = ExportFormat::Csv;
    bool includeGraphs = false; /**< PNG pictures and one PDF of the graphs */
    QString folder;
    QString personName; /**< Shown in the text and Excel file only, never in a
                             file name. Empty: the line is left out. */
};

struct ExportResult {
    QStringList files; /**< Written files, the exported session first */
    QString error;     /**< Empty if everything was written          */
};

/**
 * Exports a session. Existing files are never overwritten: the new ones get
 * " (2)" at the end of their name. A graph without data is left out.
 */
ExportResult exportSession(const Session &session, const ExportOptions &options);

/** Knee angles over time; the camera is dashed. */
ChartSpec angleChart(const Session &session);

/** Camera - encoder over the mean of both; empty without camera data. */
std::optional<ChartSpec> blandAltmanChart(const Session &session);

#endif // KG_DESKTOP_SESSION_EXPORTER_HPP
