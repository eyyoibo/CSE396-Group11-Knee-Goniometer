/**
 * @file link_stats.c
 * @brief Telemetry stream health (see kg/link_stats.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/link_stats.h"

#include <math.h>

#define SPACING_LIMIT_MS 10000 /* a longer pause says nothing about the timer */

void kg_link_stats_init(kg_link_stats_t *stats)
{
    stats->rate_window_s = 2.0;
    stats->spacing_window = KG_LINK_SPACING_CAPACITY;
    kg_link_stats_reset(stats);
}

void kg_link_stats_reset(kg_link_stats_t *stats)
{
    stats->received = 0;
    stats->lost = 0;
    stats->restarts = 0;
    stats->primed = false;
    stats->last_seq = 0;
    stats->last_device_ms = 0;
    stats->last_host_time = 0.0;
    stats->arrival_start = 0;
    stats->arrival_count = 0;
    stats->spacing_next = 0;
    stats->spacing_count = 0;
}

static void drop_oldest_arrival(kg_link_stats_t *stats)
{
    stats->arrival_start = (stats->arrival_start + 1) % KG_LINK_ARRIVAL_CAPACITY;
    stats->arrival_count--;
}

static void drop_old_arrivals(kg_link_stats_t *stats, double now)
{
    while (stats->arrival_count > 0
           && now - stats->arrival[stats->arrival_start] > stats->rate_window_s) {
        drop_oldest_arrival(stats);
    }
}

static void add_spacing(kg_link_stats_t *stats, uint32_t milliseconds)
{
    stats->spacing_ms[stats->spacing_next] = milliseconds;
    stats->spacing_next = (stats->spacing_next + 1) % stats->spacing_window;
    if (stats->spacing_count < stats->spacing_window) {
        stats->spacing_count++;
    }
}

/** Compares a packet with the one before; unsigned arithmetic handles the wrap. */
static void check_sequence(kg_link_stats_t *stats, uint32_t seq, uint32_t device_ms)
{
    uint32_t gap = seq - stats->last_seq;
    uint32_t spacing = device_ms - stats->last_device_ms;

    if (gap == 0 || gap > UINT32_C(1) << 31) {
        stats->restarts++;
        stats->spacing_next = 0;
        stats->spacing_count = 0;
    } else if (gap > 1) {
        stats->lost += gap - 1;
    } else if (spacing < SPACING_LIMIT_MS) {
        add_spacing(stats, spacing);
    }
}

void kg_link_stats_update(kg_link_stats_t *stats, uint32_t seq, uint32_t device_ms,
                          double host_time)
{
    if (stats->primed) {
        check_sequence(stats, seq, device_ms);
    }
    stats->primed = true;
    stats->last_seq = seq;
    stats->last_device_ms = device_ms;
    stats->last_host_time = host_time;
    stats->received++;

    drop_old_arrivals(stats, host_time);
    if (stats->arrival_count == KG_LINK_ARRIVAL_CAPACITY) {
        drop_oldest_arrival(stats);
    }
    stats->arrival[(stats->arrival_start + stats->arrival_count) % KG_LINK_ARRIVAL_CAPACITY] =
        host_time;
    stats->arrival_count++;
}

double kg_link_stats_rate_hz(kg_link_stats_t *stats, double now)
{
    size_t last;
    double span;

    drop_old_arrivals(stats, now);
    if (stats->arrival_count < 2) {
        return 0.0;
    }
    last = (stats->arrival_start + stats->arrival_count - 1) % KG_LINK_ARRIVAL_CAPACITY;
    span = stats->arrival[last] - stats->arrival[stats->arrival_start];
    return span > 0.0 ? (double)(stats->arrival_count - 1) / span : 0.0;
}

void kg_link_stats_snapshot(kg_link_stats_t *stats, double now, kg_link_snapshot_t *out)
{
    double total = (double)(stats->received + stats->lost);
    uint64_t sum = 0;
    uint32_t largest = 0;

    for (size_t i = 0; i < stats->spacing_count; i++) {
        sum += stats->spacing_ms[i];
        largest = stats->spacing_ms[i] > largest ? stats->spacing_ms[i] : largest;
    }
    out->rate_hz = kg_link_stats_rate_hz(stats, now);
    out->received = stats->received;
    out->lost = stats->lost;
    out->loss_percent = total > 0.0 ? 100.0 * (double)stats->lost / total : 0.0;
    out->restarts = stats->restarts;
    out->spacing_mean_ms = stats->spacing_count > 0
                               ? (double)sum / (double)stats->spacing_count
                               : NAN;
    out->spacing_max_ms = stats->spacing_count > 0 ? (double)largest : NAN;
    out->age_s = stats->primed ? now - stats->last_host_time : NAN;
}
