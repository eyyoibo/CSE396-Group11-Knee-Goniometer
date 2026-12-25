/**
 * @file xlsx_report.h
 * @brief A session as an Excel workbook: sheet "Data" with the columns of the
 * CSV file and sheet "Summary" with the results and the charts.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_XLSX_REPORT_H
#define KG_DESKTOP_SESSION_XLSX_REPORT_H

#include "session/session_report.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Rows of an Excel sheet without the header. */
#define KG_XLSX_ROWS_MAX 1048575

/**
 * @brief Makes the workbook in memory.
 *
 * The rows wait in temporary files, so only the finished, packed file needs
 * memory. The caller writes it to the disk, because the library cannot open
 * every file name on Windows.
 *
 * @param temporary_folder UTF-8.
 * @param[out] data Free it with free().
 * @return NULL, or a message in English.
 */
const char *kg_xlsx_report(const kg_session_report_t *report, const char *temporary_folder,
                           char **data, size_t *size);

#ifdef __cplusplus
}
#endif

#endif /* KG_DESKTOP_SESSION_XLSX_REPORT_H */
