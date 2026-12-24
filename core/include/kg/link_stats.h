/**
 * @file link_stats.h
 * @brief Health of the telemetry stream: packet rate, lost packets, restarts
 * of the ESP32 and the spacing of its timestamps.
 *
 * Corrupt packets never get here (kg_stream_decoder_t counts them); each one
 * leaves a gap in the sequence numbers and so counts as lost.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_LINK_STATS_H
#define KG_LINK_STATS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KG_LINK_ARRIVAL_CAPACITY 1024 /**< 2 s at 200 Hz are 400 packets */
#define KG_LINK_SPACING_CAPACITY 100

typedef struct {
    double rate_window_s;  /**< The rate is measured over this time (2 s)     */
    size_t spacing_window; /**< Packets the spacing is measured over (100)    */
    /* state */
    uint64_t received;
    uint64_t lost;     /**< Missing sequence numbers                          */
    uint64_t restarts; /**< Times the sequence number jumped back             */
    bool primed;       /**< False until the first packet; then the last_ values count */
    uint32_t last_seq;
    uint32_t last_device_ms;
    double last_host_time;
    size_t arrival_start;
    size_t arrival_count;
    size_t spacing_next;
    size_t spacing_count;
    double arrival[KG_LINK_ARRIVAL_CAPACITY];     /**< Ring of host times      */
    uint32_t spacing_ms[KG_LINK_SPACING_CAPACITY];
} kg_link_stats_t;

/** The values the link panel shows. */
typedef struct {
    double rate_hz;
    uint64_t received;
    uint64_t lost;
    double loss_percent;
    uint64_t restarts;
    double spacing_mean_ms; /**< Between consecutive device timestamps; NaN before data */
    double spacing_max_ms;
    double age_s;           /**< Since the last packet; NaN before the first one */
} kg_link_snapshot_t;

/** @brief Default settings, no packets. The settings may be changed afterwards. */
void kg_link_stats_init(kg_link_stats_t *stats);

/** @brief Clears all counters. */
void kg_link_stats_reset(kg_link_stats_t *stats);

/**
 * @brief Registers one valid packet.
 * @param host_time Arrival on the host, seconds on a monotonic clock.
 */
void kg_link_stats_update(kg_link_stats_t *stats, uint32_t seq, uint32_t device_ms,
                          double host_time);

/** @brief Packets per second over the rate window that ends at @p now. */
double kg_link_stats_rate_hz(kg_link_stats_t *stats, double now);

void kg_link_stats_snapshot(kg_link_stats_t *stats, double now, kg_link_snapshot_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_LINK_STATS_H */
