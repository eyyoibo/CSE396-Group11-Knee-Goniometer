/**
 * @file bench_reader.h
 * @brief Bench test: reads the board in a background thread, over the USB
 * console (text lines) or Bluetooth (telemetry packets).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_BENCH_READER_H
#define KG_TOOLS_BENCH_READER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bench_grade.h"

typedef struct bench_reader bench_reader_t;

typedef struct {
    uint64_t received;
    uint64_t lost;       /**< Bluetooth: gaps in the sequence numbers */
    uint64_t crc_errors; /**< Bluetooth                               */
    int reboots;
} bench_link_t;

/**
 * @brief Opens the port and starts reading. Over Bluetooth it also sends 'S'
 * (start) and 'Z' (zero).
 * @param log_path CSV file of every reading, or NULL.
 * @return NULL with the reason in @p error.
 */
bench_reader_t *bench_reader_open(const char *port, bool bluetooth, int baud,
                                  const char *log_path, char *error, size_t error_size);

/** Newest reading; false if there is none yet. */
bool bench_reader_latest(bench_reader_t *reader, bench_sample_t *out);

/** Seconds on the clock of bench_sample_t.t. */
double bench_reader_now(const bench_reader_t *reader);

/** Counts of one encoder in the readings from @p t on. */
bench_range_t bench_reader_since(bench_reader_t *reader, double t, bool left);

bench_link_t bench_reader_link(bench_reader_t *reader);

/** Stops reading (Bluetooth: sends 'P'), closes the port and the file. */
void bench_reader_close(bench_reader_t *reader);

#endif /* KG_TOOLS_BENCH_READER_H */
