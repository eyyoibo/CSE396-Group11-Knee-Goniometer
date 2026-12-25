/**
 * @file csv_report.h
 * @brief A report from the text of a recording: bytes in, bytes out.
 *
 * For the phone app, which calls C through JNI or WebAssembly and cannot build
 * a kg_session_report_t there. Nothing is read from or written to a file.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_REPORT_CSV_REPORT_H
#define KG_REPORT_CSV_REPORT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The values are used by the phone app. */
typedef enum {
    KG_REPORT_TEXT = 0,
    KG_REPORT_WORKBOOK = 1
} kg_report_kind_t;

/**
 * @param csv    Text of the recording (kg/session_csv.h), UTF-8.
 * @param header What stands above the results, UTF-8, one item per line:
 *               "# Title" starts a section, "Label<TAB>Value" is a line of it.
 * @param temporary_folder For KG_REPORT_WORKBOOK, UTF-8. Not used where
 *               libxlsxwriter was built to work in memory (phone and web).
 * @param[out] data The file; free it with free().
 * @return NULL, or a message in English.
 */
const char *kg_report_from_csv(kg_report_kind_t kind, const char *csv, size_t csv_length,
                               const char *header, size_t header_length,
                               const char *temporary_folder, char **data, size_t *size);

#ifdef __cplusplus
}
#endif

#endif /* KG_REPORT_CSV_REPORT_H */
