/**
 * @file commands.h
 * @brief Builds and parses the control commands a host sends to the ESP32.
 *
 * Two families share the byte stream: the single bytes Z / S / P (zero, start,
 * pause), which act at once, and settings lines that end with a newline:
 *
 *   R<hz>           stream rate                        "R50"
 *   F<ns>           PCNT glitch filter width, 0 = off  "F1000"
 *   G<ratio>        knee angle per encoder angle       "G2.5"
 *   D<left>,<right> counting directions, +1 or -1      "D1,-1"
 *   C<0|1>          clamp the angle to 0-180 degrees   "C1"
 *
 * The letters are command_t and config_command_t in kg/telemetry_packet.h; the
 * firmware's own parser is handle_config_line() in main.c.
 * The letters L B E Q X T belong to the recordings on the board (kg/board_log.h).
 *
 * Numbers always use '.' as the decimal point, whatever the C locale is.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_COMMANDS_H
#define KG_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The limits the firmware enforces too (config.h). */
#define KG_RATE_MIN_HZ 1
#define KG_RATE_MAX_HZ 200
/* The PCNT filter counts 80 MHz clock cycles in 10 bits: 12.7 us at most. */
#define KG_FILTER_MIN_NS 0
#define KG_FILTER_MAX_NS 10000
#define KG_RATIO_MIN 0.1
#define KG_RATIO_MAX 10.0

/** Enough for every command the builders write, with newline and NUL. */
#define KG_COMMAND_MAX 32

/** A parsed command; only the fields of its letter are meaningful. */
typedef struct {
    char letter;   /**< One of Z S P R F G D C                        */
    int32_t value; /**< R: hertz, F: nanoseconds, C: 0 or 1           */
    int32_t left;  /**< D: left direction                             */
    int32_t right; /**< D: right direction                            */
    double ratio;  /**< G: knee angle per encoder angle               */
} kg_command_t;

/*
 * Builders: write the line with its newline and a NUL. They return KG_OK,
 * KG_ERR_RANGE (value the firmware would refuse) or KG_ERR_SIZE.
 */
kg_status_t kg_command_build_rate(int32_t hz, char *out, size_t capacity);
kg_status_t kg_command_build_filter(int32_t nanoseconds, char *out, size_t capacity);
kg_status_t kg_command_build_ratio(double knee_per_encoder, char *out, size_t capacity);
kg_status_t kg_command_build_direction(int32_t left, int32_t right, char *out, size_t capacity);
kg_status_t kg_command_build_clamp(bool enabled, char *out, size_t capacity);

/**
 * @brief Parses one command line; surrounding whitespace is ignored.
 * @return KG_OK, KG_ERR_FORMAT (empty, unknown or malformed) or KG_ERR_RANGE.
 */
kg_status_t kg_command_parse(const char *line, kg_command_t *out);

/**
 * @brief Short text for status bars and logs, e.g. "stream rate 50 Hz".
 *
 * An unparsable line gives "unknown command '...'" and still returns KG_OK;
 * KG_ERR_SIZE means the text was cut to fit @p capacity.
 */
kg_status_t kg_command_describe(const char *line, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* KG_COMMANDS_H */
