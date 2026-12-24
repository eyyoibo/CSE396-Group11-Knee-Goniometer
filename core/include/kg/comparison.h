/**
 * @file comparison.h
 * @brief Pairs camera samples with the encoder angle of the same moment.
 *
 * The way of one camera sample:
 *
 *   kg_encoder_history_add()       every encoder packet
 *   kg_camera_pairer_push()        every camera sample
 *   kg_camera_pairer_next()        pairs that are complete by now
 *   kg_comparison_window_add()     statistics of the last seconds
 *
 * The statistics of a whole session are kg_agreement() over the pairs, which
 * the caller keeps (also needed for the Bland-Altman plot).
 *
 * Timing: Bluetooth delays every packet by a varying amount. The history puts
 * the device timestamps on the host clock with the smallest delay it has seen,
 * which removes most of the jitter. Camera samples carry the host time at which
 * the frame was read. The encoder angle at that time is interpolated between
 * the two neighbouring packets.
 *
 * All times are seconds on one monotonic host clock. The structures hold their
 * samples themselves (no allocation); the history is about 100 KB, so do not
 * put it on the stack.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_COMPARISON_H
#define KG_COMPARISON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/agreement.h"
#include "kg/body.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --------------------------------------------------------- encoder history */

#define KG_HISTORY_CAPACITY 4096       /**< 15 s at 200 Hz are 3000 packets */
#define KG_HISTORY_OFFSET_CAPACITY 500 /**< 10 s at 50 Hz                   */

/** The angles of one packet at its estimated measurement time. */
typedef struct {
    double t;
    double angle[2]; /**< Indexed by kg_side_t */
} kg_encoder_sample_t;

/** Recent encoder angles on the host clock. */
typedef struct {
    double keep_s;        /**< Older samples are dropped (15 s)                  */
    double max_gap_s;     /**< No interpolation across a longer gap (0.06 s)     */
    size_t offset_window; /**< Packets the smallest delay is taken from (500)    */
    /* state */
    bool primed;             /**< False until the first packet                   */
    uint32_t last_device_ms;
    double device_base_s;    /**< Unwraps the 32-bit millisecond counter         */
    size_t offset_count;
    size_t offset_next;
    size_t start;
    size_t count;
    double offset[KG_HISTORY_OFFSET_CAPACITY];       /**< Host minus device time */
    kg_encoder_sample_t sample[KG_HISTORY_CAPACITY]; /**< Ring, times increase   */
} kg_encoder_history_t;

/** @brief Default settings, no samples. The settings may be changed afterwards. */
void kg_encoder_history_init(kg_encoder_history_t *history);

/** @brief Forgets all packets. */
void kg_encoder_history_reset(kg_encoder_history_t *history);

/**
 * @brief Stores one packet.
 *
 * A device time that jumps back means the ESP32 restarted: the history starts
 * again. The wrap of the 32-bit counter after 49.7 days is not a restart.
 *
 * @return Estimated measurement time on the host clock.
 */
double kg_encoder_history_add(kg_encoder_history_t *history, double host_time, uint32_t device_ms,
                              double left_deg, double right_deg);

/**
 * @brief Encoder angle at @p t; NaN outside the stored range or if the
 * packets around it are more than max_gap_s apart.
 */
double kg_encoder_history_value_at(const kg_encoder_history_t *history, double t, kg_side_t side);

/** @brief Time of the newest packet, NaN if there is none. */
double kg_encoder_history_latest(const kg_encoder_history_t *history);

/* ----------------------------------------------------------- camera pairer */

#define KG_PAIRER_CAPACITY 256 /**< Samples wait at most max_wait_s: 0.5 s at 500 fps */

/** A camera angle and the encoder angle of the same leg and moment. */
typedef struct {
    double t;
    kg_side_t side;
    double encoder; /**< NaN if there was no encoder angle at that time */
    double camera;
} kg_angle_pair_t;

/**
 * Camera samples waiting for the encoder. A frame usually arrives before the
 * packet measured at the same moment, so pairing it at once would fail.
 */
typedef struct {
    double max_wait_s;
    size_t start;
    size_t count;
    kg_angle_pair_t waiting[KG_PAIRER_CAPACITY];
} kg_camera_pairer_t;

/** @brief Clears the queue; samples wait up to @p max_wait_s (0.5) seconds. */
void kg_camera_pairer_init(kg_camera_pairer_t *pairer, double max_wait_s);

/** @brief Queues a sample; false if @p side is not a leg or the queue is full. */
bool kg_camera_pairer_push(kg_camera_pairer_t *pairer, double t, kg_side_t side,
                           double camera_deg);

/**
 * @brief Takes the oldest sample if it can be paired now, or has waited too
 * long (then without an encoder angle). Call it until it returns false.
 */
bool kg_camera_pairer_next(kg_camera_pairer_t *pairer, const kg_encoder_history_t *history,
                           double now, kg_angle_pair_t *out);

/* ----------------------------------------------------------- recent window */

#define KG_WINDOW_CAPACITY 2048 /**< 5 s at 400 fps */

/** The pairs of the last seconds, also the ones with a missing value. */
typedef struct {
    double window_s;
    size_t start;
    size_t count;
    double t[KG_WINDOW_CAPACITY];
    double encoder[KG_WINDOW_CAPACITY];
    double camera[KG_WINDOW_CAPACITY];
} kg_comparison_window_t;

/** @brief Clears the window and sets its length (5 s). */
void kg_comparison_window_init(kg_comparison_window_t *window, double window_s);

/** @brief Adds a pair and drops the ones that are too old. */
void kg_comparison_window_add(kg_comparison_window_t *window, double t, double encoder_deg,
                              double camera_deg);

/**
 * @brief Statistics over the window.
 * @return Share of the pairs in which both angles are valid, 0 to 1.
 */
double kg_comparison_window_stats(const kg_comparison_window_t *window, kg_agreement_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KG_COMPARISON_H */
