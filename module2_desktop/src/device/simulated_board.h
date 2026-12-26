/**
 * @file simulated_board.h
 * @brief An ESP32 that is not there: the byte protocol of the firmware without
 * hardware.
 *
 * Idle after power-on, packets at the current rate after 'S', silent after 'P',
 * and 'Z' takes the present counts as zero. The knees squat between 0 and 120
 * degrees, or stay where kg_sim_board_set_manual_knee() puts them. The settings
 * lines R, G, D and C act as in the firmware; F is accepted but has no effect,
 * because there are no pulses to filter.
 *
 * The caller gives the time (seconds, any origin, never backwards), so a test
 * does not have to wait. Not synchronised.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SIMULATED_BOARD_H
#define KG_SIMULATED_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/commands.h"
#include "kg/synthetic.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Arrays are indexed by kg_side_t. */
typedef struct {
    kg_synthetic_t generator;
    double start;
    double motion_start; /**< When the squats began                          */
    double stand_from;   /**< From then on the person stands; INFINITY = squats */
    double next;   /**< Time of the next sample */
    double period; /**< Seconds between samples */
    bool streaming;
    uint32_t seq;
    int32_t count[2];     /**< At the last sample     */
    int32_t offset[2];    /**< Counts taken as zero   */
    int32_t direction[2]; /**< +1 or -1               */
    double ratio;
    bool clamp;
    int32_t filter_ns;
    bool manual;
    int32_t manual_count[2];
    char line[KG_COMMAND_MAX]; /**< The settings line received so far */
    size_t line_length;
    bool line_too_long;
} kg_sim_board_t;

/** @brief Power-on at @p now: 50 Hz, idle, and counts that are not zero. */
void kg_sim_board_init(kg_sim_board_t *board, double now);

/**
 * @brief Takes the next sample if it is due.
 * @return PACKET_SIZE if a packet was written to @p out, otherwise 0.
 */
size_t kg_sim_board_poll(kg_sim_board_t *board, double now, uint8_t out[PACKET_SIZE]);

/** @brief Receives bytes of the host; a line may come in pieces. */
void kg_sim_board_write(kg_sim_board_t *board, double now, const char *data, size_t length);

/**
 * @brief Holds the left knee at a displayed angle and the right one 2 degrees
 * further; NaN = automatic motion.
 *
 * The counts are held, so later Z, G and D commands act as on a real leg that
 * does not move.
 */
void kg_sim_board_set_manual_knee(kg_sim_board_t *board, double angle_deg);

/**
 * @brief The simulated person finishes the squat and then stands still, or goes
 * on with the squats. A knee held by hand stays where it is.
 */
void kg_sim_board_set_standing(kg_sim_board_t *board, double now, bool standing);

#ifdef __cplusplus
}
#endif

#endif /* KG_SIMULATED_BOARD_H */
