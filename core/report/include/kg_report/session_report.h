/**
 * @file session_report.h
 * @brief What an exported report contains, and the text version of it.
 *
 * The text file and the workbook (xlsx_report.h) show the same sections and the
 * same results, so both are made from a kg_session_report_t.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_REPORT_SESSION_REPORT_H
#define KG_REPORT_SESSION_REPORT_H

#include <stdbool.h>
#include <stddef.h>

#include "kg/session_summary.h"

#ifdef __cplusplus
extern "C" {
#endif

/** One line of the header; both texts are UTF-8 on one line. */
typedef struct {
    const char *label;
    const char *value;
} kg_report_field_t;

/** For example the camera settings. */
typedef struct {
    const char *title;
    const kg_report_field_t *fields;
    size_t count;
} kg_report_section_t;

typedef struct {
    const kg_report_section_t *sections;
    size_t section_count;
    kg_session_columns_t columns;
    const double *seconds; /**< kg_session_time()  */
    const double *encoder; /**< kg_session_pairs(), of both cameras if there were two */
    const double *camera;
    const kg_session_summary_t *summary;
} kg_session_report_t;

/** One result. A result of the whole session has only @c value[0]. */
typedef struct {
    const char *label; /**< With the unit */
    int decimals;
    bool per_leg;      /**< value[KG_LEFT] and value[KG_RIGHT] */
    double value[2];
} kg_report_result_t;

#define KG_REPORT_RESULTS_MAX 24

/** @brief The results in their order; returns how many. */
size_t kg_report_results(const kg_session_summary_t *summary,
                         kg_report_result_t results[KG_REPORT_RESULTS_MAX]);

/** Receives the text piece by piece; false stops the report. */
typedef bool (*kg_text_sink_t)(void *user, const char *text, size_t length);

/**
 * @brief Writes the report as UTF-8 text with a byte order mark and CR LF.
 * @return False if the sink refused a piece.
 */
bool kg_text_report(const kg_session_report_t *report, kg_text_sink_t sink, void *user);

#ifdef __cplusplus
}
#endif

#endif /* KG_REPORT_SESSION_REPORT_H */
