/**
 * @file comparison.c
 * @brief Pairing of camera and encoder angles (see kg/comparison.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/comparison.h"

#include <math.h>
#include <string.h>

#define COUNTER_PERIOD_S 4294967.296 /* 2^32 ms */

/* --------------------------------------------------------- encoder history */

/** The @p i-th oldest sample. */
static const kg_encoder_sample_t *sample_at(const kg_encoder_history_t *history, size_t i)
{
    return &history->sample[(history->start + i) % KG_HISTORY_CAPACITY];
}

static void drop_oldest(kg_encoder_history_t *history)
{
    history->start = (history->start + 1) % KG_HISTORY_CAPACITY;
    history->count--;
}

void kg_encoder_history_init(kg_encoder_history_t *history)
{
    history->keep_s = 15.0;
    history->max_gap_s = 0.06;
    history->offset_window = KG_HISTORY_OFFSET_CAPACITY;
    kg_encoder_history_reset(history);
}

void kg_encoder_history_reset(kg_encoder_history_t *history)
{
    history->primed = false;
    history->last_device_ms = 0;
    history->device_base_s = 0.0;
    history->offset_count = 0;
    history->offset_next = 0;
    history->start = 0;
    history->count = 0;
}

/** Stores the delay of a packet and returns the smallest recent one. */
static double smallest_offset(kg_encoder_history_t *history, double offset)
{
    double smallest = offset;

    history->offset[history->offset_next] = offset;
    history->offset_next = (history->offset_next + 1) % history->offset_window;
    if (history->offset_count < history->offset_window) {
        history->offset_count++;
    }
    for (size_t i = 0; i < history->offset_count; i++) {
        if (history->offset[i] < smallest) {
            smallest = history->offset[i];
        }
    }
    return smallest;
}

double kg_encoder_history_add(kg_encoder_history_t *history, double host_time, uint32_t device_ms,
                              double left_deg, double right_deg)
{
    double device_s;
    double t;

    if (history->primed) {
        if (device_ms - history->last_device_ms > UINT32_C(1) << 31) {
            kg_encoder_history_reset(history); /* backwards: the ESP32 restarted */
        } else if (device_ms < history->last_device_ms) {
            history->device_base_s += COUNTER_PERIOD_S;
        }
    }
    history->primed = true;
    history->last_device_ms = device_ms;
    device_s = history->device_base_s + device_ms / 1000.0;
    t = device_s + smallest_offset(history, host_time - device_s);

    if (history->count > 0) {
        double newest = kg_encoder_history_latest(history);

        if (t <= newest) {
            t = newest + 1e-6;
        }
    }
    if (history->count == KG_HISTORY_CAPACITY) {
        drop_oldest(history);
    }
    history->sample[(history->start + history->count) % KG_HISTORY_CAPACITY] =
        (kg_encoder_sample_t){ t, { left_deg, right_deg } };
    history->count++;
    while (t - sample_at(history, 0)->t > history->keep_s) {
        drop_oldest(history);
    }
    return t;
}

double kg_encoder_history_value_at(const kg_encoder_history_t *history, double t, kg_side_t side)
{
    size_t low = 0;
    size_t high = history->count;
    const kg_encoder_sample_t *before;
    const kg_encoder_sample_t *after;

    if (side != KG_LEFT && side != KG_RIGHT) {
        return NAN;
    }
    while (low < high) { /* first sample that is not older than t */
        size_t middle = low + (high - low) / 2;

        if (sample_at(history, middle)->t < t) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low == history->count) {
        return NAN;
    }
    after = sample_at(history, low);
    if (fabs(after->t - t) < 1e-9) {
        return after->angle[side];
    }
    if (low == 0) {
        return NAN;
    }
    before = sample_at(history, low - 1);
    if (after->t - before->t > history->max_gap_s) {
        return NAN;
    }
    return before->angle[side]
           + (t - before->t) / (after->t - before->t) * (after->angle[side] - before->angle[side]);
}

double kg_encoder_history_latest(const kg_encoder_history_t *history)
{
    return history->count > 0 ? sample_at(history, history->count - 1)->t : NAN;
}

/* ----------------------------------------------------------- camera pairer */

void kg_camera_pairer_init(kg_camera_pairer_t *pairer, double max_wait_s)
{
    pairer->max_wait_s = max_wait_s;
    pairer->start = 0;
    pairer->count = 0;
}

bool kg_camera_pairer_push(kg_camera_pairer_t *pairer, double t, kg_side_t side,
                           double camera_deg)
{
    if ((side != KG_LEFT && side != KG_RIGHT) || pairer->count == KG_PAIRER_CAPACITY) {
        return false;
    }
    pairer->waiting[(pairer->start + pairer->count) % KG_PAIRER_CAPACITY] =
        (kg_angle_pair_t){ t, side, NAN, camera_deg };
    pairer->count++;
    return true;
}

bool kg_camera_pairer_next(kg_camera_pairer_t *pairer, const kg_encoder_history_t *history,
                           double now, kg_angle_pair_t *out)
{
    const kg_angle_pair_t *oldest = &pairer->waiting[pairer->start];
    bool covered;

    if (pairer->count == 0) {
        return false;
    }
    covered = oldest->t <= kg_encoder_history_latest(history); /* false without packets */
    if (!covered && now - oldest->t < pairer->max_wait_s) {
        return false;
    }
    *out = *oldest;
    if (covered) {
        out->encoder = kg_encoder_history_value_at(history, out->t, out->side);
    }
    pairer->start = (pairer->start + 1) % KG_PAIRER_CAPACITY;
    pairer->count--;
    return true;
}

/* ----------------------------------------------------------- recent window */

void kg_comparison_window_init(kg_comparison_window_t *window, double window_s)
{
    window->window_s = window_s;
    window->start = 0;
    window->count = 0;
}

/** Moves the pairs to the front of the arrays, without the oldest one if they are full. */
static void make_room(kg_comparison_window_t *window)
{
    size_t bytes;

    if (window->count == KG_WINDOW_CAPACITY) {
        window->start++;
        window->count--;
    }
    bytes = window->count * sizeof(double);
    memmove(window->t, window->t + window->start, bytes);
    memmove(window->encoder, window->encoder + window->start, bytes);
    memmove(window->camera, window->camera + window->start, bytes);
    window->start = 0;
}

void kg_comparison_window_add(kg_comparison_window_t *window, double t, double encoder_deg,
                              double camera_deg)
{
    size_t end;

    while (window->count > 0 && t - window->t[window->start] > window->window_s) {
        window->start++;
        window->count--;
    }
    if (window->start + window->count == KG_WINDOW_CAPACITY) {
        make_room(window);
    }
    end = window->start + window->count;
    window->t[end] = t;
    window->encoder[end] = encoder_deg;
    window->camera[end] = camera_deg;
    window->count++;
}

double kg_comparison_window_stats(const kg_comparison_window_t *window, kg_agreement_t *out)
{
    kg_agreement(window->encoder + window->start, window->camera + window->start, window->count,
                 out);
    return window->count > 0 ? (double)out->n / (double)window->count : 0.0;
}
