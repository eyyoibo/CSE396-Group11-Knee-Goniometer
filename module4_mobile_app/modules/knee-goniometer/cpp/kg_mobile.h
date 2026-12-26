/**
 * @file kg_mobile.h
 * @brief libkg as the phone app calls it: one call per packet and per frame.
 *
 * Between JavaScript and C every call has a cost, so these functions take a
 * whole packet or a whole camera frame and pass everything through arrays:
 *
 *   JavaScript -> Kotlin -> kg_mobile_jni.c -> kg_mobile.c -> libkg   (Android)
 *   JavaScript -> WebAssembly             -> kg_mobile.c -> libkg   (tests, web)
 *
 * Memory: nothing is allocated here. JavaScript owns the state of an object
 * as an array of kg_mobile_state_size() bytes, aligned to 8 bytes, that is
 * filled by the _init() function. A state holds no pointer that must survive
 * between two calls, because the array may be copied.
 *
 * Time: the app uses milliseconds since 1970 and libkg uses seconds. Seconds
 * since 1970 leave too few digits to compare times exactly, so each object
 * counts from a moment near its first time.
 *
 * Results are arrays of doubles; the order is in the enums.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_MOBILE_H
#define KG_MOBILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/board_log.h"
#include "kg/comparison.h"
#include "kg/figure2d.h"
#include "kg/filters.h"
#include "kg/link_stats.h"
#include "kg/movement.h"
#include "kg/protocol.h"
#include "kg/session_summary.h"
#include "kg/side_pose.h"
#include "kg/visibility.h"
#include "kg/zeroing.h"

/** Objects whose state JavaScript owns. */
typedef enum {
    KG_MOBILE_STREAM = 0,
    KG_MOBILE_LINK,
    KG_MOBILE_HISTORY,
    KG_MOBILE_PAIRER,
    KG_MOBILE_WINDOW,
    KG_MOBILE_CAMERA,
    KG_MOBILE_LOG,
    KG_MOBILE_BOARD,
    KG_MOBILE_BODY,
    KG_MOBILE_MOVEMENT,
    KG_MOBILE_SCORER,
    KG_MOBILE_ZEROING,
    KG_MOBILE_KINDS
} kg_mobile_kind_t;

/** Start of the seconds libkg gets, in ms since 1970. */
typedef struct {
    bool set;
    double origin_ms;
} kg_mobile_clock_t;

typedef struct {
    kg_stream_decoder_t decoder;
    uint64_t lost; /**< Missing sequence numbers, without those of a dropped link */
    bool has_last;
    uint32_t last_seq;
} kg_mobile_stream_t;

typedef struct {
    kg_mobile_clock_t clock;
    kg_link_stats_t stats;
} kg_mobile_link_t;

typedef struct {
    kg_mobile_clock_t clock;
    kg_encoder_history_t history;
} kg_mobile_history_t;

typedef struct {
    kg_mobile_clock_t clock;
    kg_camera_pairer_t pairer;
} kg_mobile_pairer_t;

typedef struct {
    kg_mobile_clock_t clock;
    kg_comparison_window_t window;
} kg_mobile_window_t;

#define KG_MOBILE_MEDIAN 5 /**< Frames of the median filter */

/** Median, then low-pass, for the angle on the screen. */
typedef struct {
    bool enabled;
    kg_median_t median;
    double median_values[2 * KG_MOBILE_MEDIAN];
    kg_butterworth_t lowpass;
} kg_mobile_smoother_t;

typedef struct {
    kg_side_selector_t selector;
    kg_side_t last_side;
    kg_mobile_smoother_t knee;
    kg_mobile_smoother_t ankle;
} kg_mobile_camera_t;

/** @brief Milliseconds since 1970 to seconds since the clock's origin. */
double kg_clock_seconds(kg_mobile_clock_t *clock, double ms);

/** @brief Bytes of the state of an object, 0 for an unknown kind. */
size_t kg_mobile_state_size(int kind);

/* ------------------------------------------------------------------ packets */

/** Values of one packet in an array. */
enum {
    KG_MOBILE_PACKET_SEQ,
    KG_MOBILE_PACKET_TIMESTAMP_MS,
    KG_MOBILE_PACKET_LEFT_COUNT,
    KG_MOBILE_PACKET_RIGHT_COUNT,
    KG_MOBILE_PACKET_LEFT_ANGLE,
    KG_MOBILE_PACKET_RIGHT_ANGLE,
    KG_MOBILE_PACKET_VALUES
};

#define KG_MOBILE_FEED_PACKETS 64
/** Doubles kg_mobile_feed() writes at most: bytes used, then the packets. */
#define KG_MOBILE_FEED_VALUES (1 + KG_MOBILE_FEED_PACKETS * KG_MOBILE_PACKET_VALUES)

void kg_mobile_stream_init(kg_mobile_stream_t *stream);

/** @brief Forgets the incomplete packet and the last sequence number, not the counters. */
void kg_mobile_stream_resync(kg_mobile_stream_t *stream);

/**
 * @brief Everything that happens to received bytes: finds the packets, and
 * enters each into the link statistics and the encoder history.
 *
 * @param now_ms Arrival time of the bytes.
 * @param out    KG_MOBILE_FEED_VALUES values: number of bytes used, then the
 *               packets. Call again with the rest if not all bytes were used.
 * @return Number of packets.
 */
int kg_mobile_feed(kg_mobile_stream_t *stream, kg_mobile_link_t *link,
                   kg_mobile_history_t *history, const uint8_t *data, int length, double now_ms,
                   double *out);

/** @brief Writes valid packets, CRC errors, discarded bytes and lost packets. */
void kg_mobile_stream_counters(const kg_mobile_stream_t *stream, double out[4]);

/** @brief Writes the bytes of a packet given as KG_MOBILE_PACKET_VALUES values. */
void kg_mobile_encode_packet(const double *values, uint8_t out[PACKET_SIZE]);

/* --------------------------------------------------------------- link health */

enum {
    KG_MOBILE_LINK_RATE_HZ,
    KG_MOBILE_LINK_RECEIVED,
    KG_MOBILE_LINK_LOST,
    KG_MOBILE_LINK_LOSS_PERCENT,
    KG_MOBILE_LINK_RESTARTS,
    KG_MOBILE_LINK_SPACING_MEAN_MS,
    KG_MOBILE_LINK_SPACING_MAX_MS,
    KG_MOBILE_LINK_AGE_S,
    KG_MOBILE_LINK_VALUES
};

/** @param spacing_window Packets the spacing is measured over, 1 to KG_LINK_SPACING_CAPACITY. */
void kg_mobile_link_init(kg_mobile_link_t *link, double rate_window_ms, int spacing_window);
void kg_mobile_link_update(kg_mobile_link_t *link, double seq, double device_ms, double host_ms);
void kg_mobile_link_snapshot(kg_mobile_link_t *link, double now_ms, double *out);

/* --------------------------------------------------------------- comparison */

/** @param offset_window Packets the smallest delay is taken from, 1 to
 *  KG_HISTORY_OFFSET_CAPACITY. */
void kg_mobile_history_init(kg_mobile_history_t *history, double keep_ms, int offset_window,
                            double max_gap_ms);
/** @return Estimated time of the measurement (ms). */
double kg_mobile_history_add(kg_mobile_history_t *history, double host_ms, double device_ms,
                             double left_deg, double right_deg);
/** @return Angle of the leg (kg_side_t) at a time, NaN without data. */
double kg_mobile_history_value_at(kg_mobile_history_t *history, double t_ms, int side);
/** @return Time of the newest packet (ms), NaN without packets. */
double kg_mobile_history_latest(const kg_mobile_history_t *history);

enum {
    KG_MOBILE_PAIR_T,
    KG_MOBILE_PAIR_SIDE,
    KG_MOBILE_PAIR_ENCODER,
    KG_MOBILE_PAIR_CAMERA,
    KG_MOBILE_PAIR_VALUES
};

void kg_mobile_pairer_init(kg_mobile_pairer_t *pairer, double max_wait_ms);
void kg_mobile_pairer_push(kg_mobile_pairer_t *pairer, double t_ms, int side, double camera_deg);

/**
 * @brief Takes every waiting camera sample that is complete by @p now_ms and
 * adds it to the window.
 *
 * @param out Room for KG_PAIRER_CAPACITY pairs of KG_MOBILE_PAIR_VALUES values.
 * @return Number of pairs.
 */
int kg_mobile_pair(kg_mobile_pairer_t *pairer, kg_mobile_history_t *history,
                   kg_mobile_window_t *window, double now_ms, double *out);

enum {
    KG_MOBILE_AGREEMENT_N,
    KG_MOBILE_AGREEMENT_MAE,
    KG_MOBILE_AGREEMENT_RMSE,
    KG_MOBILE_AGREEMENT_BIAS,
    KG_MOBILE_AGREEMENT_SD,
    KG_MOBILE_AGREEMENT_UPPER_LOA,
    KG_MOBILE_AGREEMENT_LOWER_LOA,
    KG_MOBILE_AGREEMENT_PEAK_FLEXION,
    KG_MOBILE_AGREEMENT_PEAK_DISCREPANCY,
    KG_MOBILE_AGREEMENT_VALUES
};

void kg_mobile_window_init(kg_mobile_window_t *window, double window_ms);
void kg_mobile_window_add(kg_mobile_window_t *window, double t_ms, double encoder_deg,
                          double camera_deg);
/** @return Valid pairs / all samples of the window. */
double kg_mobile_window_stats(const kg_mobile_window_t *window, double *out);

/** @brief Statistics of @p count pairs, KG_MOBILE_AGREEMENT_VALUES values. */
void kg_mobile_agreement(const double *encoder, const double *camera, int count, double *out);

/* ---------------------------------------------------------- setting the zero */

typedef struct {
    kg_mobile_clock_t clock;
    kg_zeroing_t zeroing;
} kg_mobile_zeroing_t;

/** @brief Starts to wait until both knees keep still. */
void kg_mobile_zeroing_start(kg_mobile_zeroing_t *zeroing, double now_ms);

/**
 * @brief One received packet.
 * @return kg_zero_state_t; KG_ZERO_SEND exactly once: send 'Z' now.
 */
int kg_mobile_zeroing_packet(kg_mobile_zeroing_t *zeroing, double now_ms, int left_count,
                             int right_count, double left_deg, double right_deg);

/** @brief Ends the waiting when nothing arrives; call it a few times per second. */
int kg_mobile_zeroing_tick(kg_mobile_zeroing_t *zeroing, double now_ms);

/* ------------------------------------------------------------- camera frame */

/** Input of kg_mobile_camera_frame(); the 33 landmarks (x, y, z, visibility) follow. */
enum {
    KG_MOBILE_FRAME_WIDTH,
    KG_MOBILE_FRAME_HEIGHT,
    KG_MOBILE_FRAME_LEG,        /**< kg_side_t; KG_SIDE_NONE picks the leg */
    KG_MOBILE_FRAME_PAIR_T_MS,  /**< Time the sample is compared at        */
    KG_MOBILE_FRAME_PAIR_RAW,   /**< 1: compare the unfiltered angle       */
    KG_MOBILE_FRAME_LANDMARKS,
    KG_MOBILE_FRAME_VALUES = KG_MOBILE_FRAME_LANDMARKS + 4 * KG_LANDMARK_COUNT
};

/** Output of kg_mobile_camera_frame(). */
enum {
    KG_MOBILE_LEG_SIDE,
    KG_MOBILE_LEG_CHANGED,     /**< 1 if the last frame measured the other leg or none */
    KG_MOBILE_LEG_KNEE,        /**< Degrees, NaN if the leg is not visible             */
    KG_MOBILE_LEG_KNEE_SMOOTH,
    KG_MOBILE_LEG_ANKLE_SMOOTH,
    KG_MOBILE_LEG_VISIBILITY,  /**< Mean of hip, knee and ankle                        */
    KG_MOBILE_LEG_VALID,
    KG_MOBILE_LEG_VALUES
};

/** @brief No leg chosen yet, no smoothing. */
void kg_mobile_camera_init(kg_mobile_camera_t *camera);

/** @brief New filters. A cutoff of 0 Hz switches the smoothing of that angle off. */
void kg_mobile_camera_smoothing(kg_mobile_camera_t *camera, double knee_cutoff_hz,
                                double ankle_cutoff_hz, double sample_hz);

/** @brief Forgets the measured leg; the filters start again with the next frame. */
void kg_mobile_camera_reset(kg_mobile_camera_t *camera);

/**
 * @brief Everything that happens to a camera frame: picks the leg, measures
 * and filters its angles, and queues the knee angle for the comparison.
 */
void kg_mobile_camera_frame(kg_mobile_camera_t *camera, kg_mobile_pairer_t *pairer,
                            const double *input, double *out);

/* ---------------------------------------------------------- commands and CSV */

/**
 * @brief Writes a settings line (R F G D C) with its line end.
 * @param b Second value; only D has one.
 * @return Characters written, or a kg_status_t: KG_ERR_FORMAT for a number
 * that must be whole and is not, KG_ERR_RANGE outside the firmware's limits.
 */
int kg_mobile_command_build(int letter, double a, double b, uint8_t *out, int capacity);

enum {
    KG_MOBILE_COMMAND_LETTER,
    KG_MOBILE_COMMAND_VALUE, /**< R, F, C */
    KG_MOBILE_COMMAND_LEFT,
    KG_MOBILE_COMMAND_RIGHT,
    KG_MOBILE_COMMAND_RATIO,
    KG_MOBILE_COMMAND_VALUES
};

/** @return KG_OK, or why the line is not a command. */
int kg_mobile_command_parse(const uint8_t *text, int length, double *out);

/** Values of one CSV row; an empty cell is NaN. */
enum {
    KG_MOBILE_ROW_TIMESTAMP_MS,
    KG_MOBILE_ROW_SEQ,
    KG_MOBILE_ROW_LEFT_COUNT,
    KG_MOBILE_ROW_RIGHT_COUNT,
    KG_MOBILE_ROW_LEFT_ANGLE,
    KG_MOBILE_ROW_RIGHT_ANGLE,
    KG_MOBILE_ROW_CAMERA_SIDE,
    KG_MOBILE_ROW_CAMERA_ANGLE,
    KG_MOBILE_ROW_CAMERA_ANKLE,
    KG_MOBILE_ROW_VISIBILITY,
    KG_MOBILE_ROW_VALID,
    KG_MOBILE_ROW_VALUES
};

#define KG_MOBILE_ROW_BYTES 320 /**< Room for one line of the file */

/**
 * @brief Writes the lines of @p count rows, each with its line end.
 * @param capacity At least @p count * KG_MOBILE_ROW_BYTES.
 * @return Characters written, or a kg_status_t.
 */
int kg_mobile_csv_rows(const double *rows, int count, uint8_t *out, int capacity);

/* ------------------------------------------------- recordings on the board */

/** Order of the values in an event of kg_mobile_log_poll() and _feed(). */
enum {
    KG_MOBILE_EVENT_KIND,   /**< kg_log_event_kind_t                               */
    KG_MOBILE_EVENT_LETTER, /**< Command it belongs to                             */
    KG_MOBILE_EVENT_RESULT, /**< kg_log_result_t                                   */
    KG_MOBILE_EVENT_SILENT, /**< 1: the board never answered, its firmware is old  */
    KG_MOBILE_EVENT_ID,
    KG_MOBILE_EVENT_DATA,   /**< Here begin the values of one of the next enums    */
    KG_MOBILE_EVENT_VALUES = KG_MOBILE_EVENT_DATA + 10
};

/** KG_LOG_EVENT_STATUS */
enum {
    KG_MOBILE_STATUS_VERSION,
    KG_MOBILE_STATUS_FLAGS,
    KG_MOBILE_STATUS_BOOT,
    KG_MOBILE_STATUS_UPTIME_MS,
    KG_MOBILE_STATUS_UNIX_MS,
    KG_MOBILE_STATUS_ACTIVE_ID,
    KG_MOBILE_STATUS_SECTORS,
    KG_MOBILE_STATUS_FREE,
    KG_MOBILE_STATUS_DAMAGED
};

/** KG_LOG_EVENT_RECORDING */
enum {
    KG_MOBILE_RECORDING_ID,
    KG_MOBILE_RECORDING_NONCE,
    KG_MOBILE_RECORDING_SECTORS,
    KG_MOBILE_RECORDING_MISSING,
    KG_MOBILE_RECORDING_SAMPLES,
    KG_MOBILE_RECORDING_DURATION_MS,
    KG_MOBILE_RECORDING_START_UNIX_MS, /**< 0: unknown */
    KG_MOBILE_RECORDING_PERIOD_MS,
    KG_MOBILE_RECORDING_END,           /**< kg_log_end_t */
    KG_MOBILE_RECORDING_ACTIVE
};

/** KG_LOG_EVENT_SECTOR */
enum { KG_MOBILE_SECTOR_INDEX, KG_MOBILE_SECTOR_LENGTH };

typedef struct {
    kg_log_client_t client;
} kg_mobile_log_t;

/** @brief Also after every new connection. */
void kg_mobile_log_init(kg_mobile_log_t *log);

/**
 * @brief Begins a request: L, B, E, T (a = ms since 1970), Q (a = id, b = nonce,
 * sectors first to total), X (a = id, b = checksum), or 0 to cancel a fetch.
 * @return 0 if another request is running.
 */
int kg_mobile_log_request(kg_mobile_log_t *log, int letter, double a, double b, int first,
                          int total);

/**
 * @brief Call about ten times a second.
 * @return Length of the line to send, with its line end; 0 if there is none.
 */
int kg_mobile_log_poll(kg_mobile_log_t *log, double now_ms, uint8_t *line, int capacity,
                       double *event);

/**
 * @brief Takes received bytes from @p from up to the first event.
 * @param image KG_LOG_IMAGE_MAX bytes for the content of a sector.
 * @return Number of bytes used; call again with the rest.
 */
int kg_mobile_log_feed(kg_mobile_log_t *log, const uint8_t *data, int from, int length,
                       double now_ms, double *event, uint8_t *image);

/** @brief CRC-32 of a sector image. */
double kg_mobile_log_crc(const uint8_t *data, int length);

/** @brief Checksum of a recording after one more sector (length and crc 0: unreadable). */
double kg_mobile_log_checksum(double checksum, int index, int length, double crc);

/**
 * @brief Samples of a sector image as KG_MOBILE_PACKET_VALUES values each. The
 * time counts from the start of the recording.
 * @param out Room for KG_LOG_SECTOR_SAMPLES samples.
 * @return Number of samples.
 */
int kg_mobile_log_decode(const uint8_t *image, int length, double *out);

#define KG_MOBILE_BOARD_SECTORS 24 /**< About 6 minutes */

/** A board without hardware: the firmware's storage on memory. */
typedef struct {
    kg_board_log_t log;
    kg_board_service_t service;
    kg_log_settings_t settings;
    kg_log_sector_t table[KG_MOBILE_BOARD_SECTORS];
    uint8_t flash[KG_MOBILE_BOARD_SECTORS * KG_LOG_SECTOR_SIZE];
} kg_mobile_board_t;

/** @brief Switches the board on. @param keep 0: a new one with empty memory. */
void kg_mobile_board_init(kg_mobile_board_t *board, int keep);

/** @brief Zero, directions, ratio and clamp from now on. */
void kg_mobile_board_settings(kg_mobile_board_t *board, int left_offset, int right_offset,
                              int left_direction, int right_direction, double ratio, int clamp);

/** @brief A received line without its end. @return 0 if it is not one of the log's. */
int kg_mobile_board_command(kg_mobile_board_t *board, const uint8_t *line, int length,
                            double uptime_ms, double random);

/** @brief One sample for the running recording. @return 1 while one is running. */
int kg_mobile_board_sample(kg_mobile_board_t *board, double uptime_ms, int left_count,
                           int right_count);

/** @brief Next frame to send (KG_LOG_FRAME_MAX bytes). @return Its length, 0 if none. */
int kg_mobile_board_poll(kg_mobile_board_t *board, double uptime_ms, uint8_t *frame);

/** @brief The phone is gone. A running recording goes on. */
void kg_mobile_board_disconnect(kg_mobile_board_t *board);

/* ----------------------------------------------------------- the figures */

/** Input of the figures: one displayed frame. */
enum {
    KG_MOBILE_BODY_CAMERA,        /**< kg_camera_event_t                           */
    KG_MOBILE_BODY_ASPECT,        /**< Width / height of the camera picture        */
    KG_MOBILE_BODY_LEFT_KNEE,     /**< Encoder angles, NaN = none                  */
    KG_MOBILE_BODY_RIGHT_KNEE,
    KG_MOBILE_BODY_FROM_ENCODERS, /**< 1: the encoders move the knees              */
    KG_MOBILE_BODY_HAS_WORLD,     /**< 1: the landmarks in metres are there        */
    KG_MOBILE_BODY_FROM_FRONT,    /**< 1: the 2D figure is seen from the front     */
    KG_MOBILE_BODY_IMAGE,         /**< Here begin 33 landmarks: x, y, z, visibility */
    KG_MOBILE_BODY_WORLD = KG_MOBILE_BODY_IMAGE + 4 * KG_LANDMARK_COUNT, /**< x, y, z */
    KG_MOBILE_BODY_VALUES = KG_MOBILE_BODY_WORLD + 3 * KG_LANDMARK_COUNT
};

#define KG_MOBILE_ANGLES 14 /**< Values of kg_side_angles_t, in its order */

/** Output of kg_mobile_body_update(). */
enum {
    KG_MOBILE_POSE_ANGLES,
    KG_MOBILE_POSE_STATE = KG_MOBILE_POSE_ANGLES + KG_MOBILE_ANGLES, /**< kg_body_state_t */
    KG_MOBILE_POSE_LEFT_SEEN,
    KG_MOBILE_POSE_RIGHT_SEEN,
    KG_MOBILE_POSE_LEFT_CAMERA_KNEE, /**< NaN = not seen */
    KG_MOBILE_POSE_RIGHT_CAMERA_KNEE,
    KG_MOBILE_POSE_NEAR_SIDE,
    KG_MOBILE_POSE_VALUES
};

/** Both figures of one person: the 3D figure and the 2D figure. */
typedef struct {
    kg_mobile_clock_t clock;
    kg_side_pose_t side;
    kg_figure2d_t figure;
} kg_mobile_body_t;

/** @brief Nobody is seen, standing. */
void kg_mobile_body_init(kg_mobile_body_t *body);

/** @brief Forgets the person: both figures show the resting pose at once. */
void kg_mobile_body_reset(kg_mobile_body_t *body);

/** @brief The resting pose and the figure without a camera: standing or seated. */
void kg_mobile_body_sitting(kg_mobile_body_t *body, int sitting);

/** @brief One displayed frame of the side view, KG_MOBILE_POSE_VALUES values. */
void kg_mobile_body_update(kg_mobile_body_t *body, double now_ms, const double *input,
                           double *out);

/** @brief One displayed frame of the 2D figure; kg_mobile_figure_layout() reads it. */
void kg_mobile_figure_update(kg_mobile_body_t *body, double now_ms, const double *input);

/** Sizes in pixels and angles for kg_mobile_figure_layout(), see kg_figure2d_view_t. */
enum {
    KG_MOBILE_VIEW_WIDTH,
    KG_MOBILE_VIEW_HEIGHT,
    KG_MOBILE_VIEW_CAPTION,
    KG_MOBILE_VIEW_TAG_WIDTH,
    KG_MOBILE_VIEW_TAG_HEIGHT,
    KG_MOBILE_VIEW_ARC_RADIUS,
    KG_MOBILE_VIEW_TAG_DISTANCE,
    KG_MOBILE_VIEW_LEFT_KNEE,
    KG_MOBILE_VIEW_RIGHT_KNEE,
    KG_MOBILE_VIEW_LEFT_CAMERA_KNEE,
    KG_MOBILE_VIEW_RIGHT_CAMERA_KNEE,
    KG_MOBILE_VIEW_VALUES
};

/** One leg of the drawing; points are x, y. */
enum {
    KG_MOBILE_DRAW_HIP = 0,
    KG_MOBILE_DRAW_KNEE = 2,
    KG_MOBILE_DRAW_ANKLE = 4,
    KG_MOBILE_DRAW_HEEL = 6,
    KG_MOBILE_DRAW_TOE = 8,
    KG_MOBILE_DRAW_CAMERA_ANKLE = 10,
    KG_MOBILE_DRAW_TAG = 12,
    KG_MOBILE_DRAW_ARC_START = 14,
    KG_MOBILE_DRAW_ARC_END = 16,
    KG_MOBILE_DRAW_ARC_RADIUS = 18,
    KG_MOBILE_DRAW_ARC_SWEEP,  /**< Degrees, + clockwise                  */
    KG_MOBILE_DRAW_ANGLE,      /**< Degrees to write                      */
    KG_MOBILE_DRAW_KNOWN,      /**< 0: resting pose, nothing is measured  */
    KG_MOBILE_DRAW_CAMERA,     /**< 1: draw the camera's shank too        */
    KG_MOBILE_DRAW_SIGN,
    KG_MOBILE_DRAW_TICKS,      /**< How many of the next ones             */
    KG_MOBILE_DRAW_TICK,       /**< Here begin the ticks: x, y, x, y each */
    KG_MOBILE_DRAW_VALUES = KG_MOBILE_DRAW_TICK + 4 * KG_PROTRACTOR_TICKS
};

/** Output of kg_mobile_figure_layout(). */
enum {
    KG_MOBILE_LAYOUT_HEAD_X,
    KG_MOBILE_LAYOUT_HEAD_Y,
    KG_MOBILE_LAYOUT_HEAD_RADIUS,
    KG_MOBILE_LAYOUT_FRONT,     /**< 0 = from the side .. 1 = facing the camera */
    KG_MOBILE_LAYOUT_SEAT,      /**< 0 = no stool .. 1                          */
    KG_MOBILE_LAYOUT_NEAR_SIDE,
    KG_MOBILE_LAYOUT_GROUND_Y,
    KG_MOBILE_LAYOUT_SCALE,
    KG_MOBILE_LAYOUT_POINTS,    /**< Here begin 33 points: x, y, opacity        */
    KG_MOBILE_LAYOUT_LEGS = KG_MOBILE_LAYOUT_POINTS + 3 * KG_LANDMARK_COUNT,
    KG_MOBILE_LAYOUT_VALUES = KG_MOBILE_LAYOUT_LEGS + 2 * KG_MOBILE_DRAW_VALUES
};

void kg_mobile_figure_layout(const kg_mobile_body_t *body, const double *view, double *out);

/** @brief Knee angle for a finger at x, y that drags the shank. */
double kg_mobile_flexion_dragged(double hip_x, double hip_y, double knee_x, double knee_y,
                                 double x, double y, int sign);

/** Values of a synthetic person: 33 image landmarks x, y, z, visibility, then the
 *  world landmarks x, y, z. */
#define KG_MOBILE_PERSON_VALUES (7 * KG_LANDMARK_COUNT)

/** @brief What a camera at the side would see of a person with these knee angles. */
void kg_mobile_person(double left_deg, double right_deg, int near_side, int sitting,
                      double aspect, double *out);

/* ------------------------------------------------------------- movements */

/** One moment of a person, see kg_movement_sample_t. */
enum {
    KG_MOBILE_SAMPLE_T_MS,
    KG_MOBILE_SAMPLE_LEFT_KNEE,     /**< NaN = unknown                        */
    KG_MOBILE_SAMPLE_RIGHT_KNEE,
    KG_MOBILE_SAMPLE_LEFT_SOURCE,   /**< kg_knee_source_t                     */
    KG_MOBILE_SAMPLE_RIGHT_SOURCE,
    KG_MOBILE_SAMPLE_FROM_CAMERA,   /**< 1: the camera follows the body       */
    KG_MOBILE_SAMPLE_LEFT_SEEN,
    KG_MOBILE_SAMPLE_RIGHT_SEEN,
    KG_MOBILE_SAMPLE_ANGLES,
    KG_MOBILE_SAMPLE_VALUES = KG_MOBILE_SAMPLE_ANGLES + KG_MOBILE_ANGLES
};

typedef struct {
    kg_movement_t movement;
} kg_mobile_movement_t;

typedef struct {
    kg_mobile_clock_t clock;
    kg_scorer_t scorer;
} kg_mobile_scorer_t;

/** @brief The squat that was calculated, not recorded. */
void kg_mobile_movement_example(kg_mobile_movement_t *movement);

/** @brief Reads the text of a .kgmove file. @return KG_OK, or why it is refused. */
int kg_mobile_movement_read(kg_mobile_movement_t *movement, const uint8_t *text, int length);

/** @brief Text of a .kgmove file, up to KG_MOVEMENT_FILE_CAPACITY + 1 bytes.
 *  @return Its length, or a kg_status_t. */
int kg_mobile_movement_write(const kg_mobile_movement_t *movement, uint8_t *out, int capacity);

enum {
    KG_MOBILE_INFO_KIND,             /**< kg_movement_kind_t                       */
    KG_MOBILE_INFO_LEGS,             /**< kg_movement_legs_t                       */
    KG_MOBILE_INFO_KNEE_SOURCE,
    KG_MOBILE_INFO_FROM_CAMERA,      /**< 1: the pose of the body was recorded     */
    KG_MOBILE_INFO_LEFT_SEEN,
    KG_MOBILE_INFO_RIGHT_SEEN,
    KG_MOBILE_INFO_VERSION,
    KG_MOBILE_INFO_CREATED_S,
    KG_MOBILE_INFO_TARGET,           /**< Repetitions to do                        */
    KG_MOBILE_INFO_RECORDED,         /**< Repetitions it was made from; 0 = none   */
    KG_MOBILE_INFO_DURATION_S,
    KG_MOBILE_INFO_HOLD_S,
    KG_MOBILE_INFO_LEFT_MEASURED,    /**< 1: this knee counts for the score        */
    KG_MOBILE_INFO_RIGHT_MEASURED,
    KG_MOBILE_INFO_LEFT_LOW,
    KG_MOBILE_INFO_LEFT_HIGH,
    KG_MOBILE_INFO_RIGHT_LOW,
    KG_MOBILE_INFO_RIGHT_HIGH,
    KG_MOBILE_INFO_VALUES
};

void kg_mobile_movement_info(const kg_mobile_movement_t *movement, double *out);

/** Texts of a movement. */
enum { KG_MOBILE_TEXT_ID, KG_MOBILE_TEXT_NAME, KG_MOBILE_TEXT_DESCRIPTION };

/** @brief Copies a text as UTF-8. @return Its length, KG_ERR_SIZE if @p capacity is too small. */
int kg_mobile_movement_text(const kg_mobile_movement_t *movement, int which, uint8_t *out,
                            int capacity);

/** @brief Sets name and description; @p text holds both, each with a NUL behind it. */
int kg_mobile_movement_set_text(kg_mobile_movement_t *movement, const uint8_t *text, int length);

/** @brief Counts the changes of a saved movement. */
void kg_mobile_movement_set_version(kg_mobile_movement_t *movement, int version);

/** @brief The KG_MOBILE_ANGLES angles of the figure at 0 .. 1 of a repetition. */
void kg_mobile_movement_pose(const kg_mobile_movement_t *movement, double fraction, double *out);

/** @brief Left and right knee, left and right tolerance of all KG_MOVEMENT_POINTS points. */
void kg_mobile_movement_curve(const kg_mobile_movement_t *movement, double *out);

/** Options of kg_mobile_movement_build(). */
enum {
    KG_MOBILE_BUILD_CREATED_S,
    KG_MOBILE_BUILD_KIND,   /**< KG_MOVEMENT_AUTO: see what it is */
    KG_MOBILE_BUILD_LEGS,   /**< KG_LEGS_AUTO: those that moved   */
    KG_MOBILE_BUILD_TARGET, /**< 0 = as recorded                  */
    KG_MOBILE_BUILD_HOLD_S, /**< 0 = as recorded                  */
    KG_MOBILE_BUILD_OPTIONS
};

/** What kg_mobile_movement_build() found, also without success. */
enum {
    KG_MOBILE_BUILT_FOUND,
    KG_MOBILE_BUILT_LEFT_OUT,
    KG_MOBILE_BUILT_ZERO_DOUBTFUL,
    KG_MOBILE_BUILT_MISSING, /**< kg_side_t */
    KG_MOBILE_BUILT_VALUES
};

/** @brief Bytes of the work space for a recording of @p count samples. */
double kg_mobile_movement_work_size(int count);

/**
 * @brief Makes a movement from a recording.
 * @param work    kg_mobile_movement_work_size() bytes, aligned to 8 bytes.
 * @param samples KG_MOBILE_SAMPLE_VALUES values for each of @p count samples.
 * @param text    Id, name and description, each with a NUL behind it.
 * @return kg_build_result_t; the movement is only changed on KG_BUILD_OK.
 */
int kg_mobile_movement_build(kg_mobile_movement_t *movement, uint8_t *work, const double *samples,
                             int count, const double *options, const uint8_t *text,
                             int text_length, double *out);

/** What a screen shows between the scores, see kg_scorer_live_t. */
enum {
    KG_MOBILE_LIVE_PHASE,       /**< kg_scorer_phase_t */
    KG_MOBILE_LIVE_PROGRESS,
    KG_MOBILE_LIVE_ELAPSED_S,
    KG_MOBILE_LIVE_HOLD_S,
    KG_MOBILE_LIVE_LEFT_KNEE,
    KG_MOBILE_LIVE_RIGHT_KNEE,
    KG_MOBILE_LIVE_LEFT_ZERO,   /**< What was taken off the measured angles */
    KG_MOBILE_LIVE_RIGHT_ZERO,
    KG_MOBILE_LIVE_ZERO_DOUBTFUL,
    KG_MOBILE_LIVE_ADVICE,      /**< kg_advice_kind_t  */
    KG_MOBILE_LIVE_ADVICE_VALUE,
    KG_MOBILE_LIVE_REPETITIONS,
    KG_MOBILE_LIVE_VALUES
};

/** A score: of one repetition, or of all of them. Points add up to the score (0 .. 100). */
enum {
    KG_MOBILE_SCORE_SCORE,
    KG_MOBILE_SCORE_POINTS,                                     /**< KG_PART_COUNT values */
    KG_MOBILE_SCORE_POSSIBLE = KG_MOBILE_SCORE_POINTS + KG_PART_COUNT, /**< 0 = left out  */
    KG_MOBILE_SCORE_MATCH = KG_MOBILE_SCORE_POSSIBLE + KG_PART_COUNT, /**< kg_match_t     */
    KG_MOBILE_SCORE_ADVICE,
    KG_MOBILE_SCORE_ADVICE_VALUE,
    KG_MOBILE_SCORE_REPETITIONS, /**< Finished so far */
    KG_MOBILE_SCORE_TARGET,
    KG_MOBILE_SCORE_VALUES
};

/** @brief Starts a new try. @return KG_OK, or why the movement cannot be used. */
int kg_mobile_scorer_init(kg_mobile_scorer_t *scorer, const kg_mobile_movement_t *movement);

/** @brief One sample. @return KG_EVENT_* bits. */
int kg_mobile_scorer_push(kg_mobile_scorer_t *scorer, const double *sample, double *live);

/** @brief The person stops. @return KG_EVENT_* bits. */
int kg_mobile_scorer_finish(kg_mobile_scorer_t *scorer, double *live);

/** @brief The score of the last repetition (@p total 0) or of all of them. */
void kg_mobile_scorer_result(const kg_mobile_scorer_t *scorer, int total, double *out);

/* ------------------------------------------------------- a whole session */

/**
 * @brief Reads the rows of a session file.
 * @param rows Room for @p capacity rows of KG_MOBILE_ROW_VALUES values.
 * @return Rows read, or KG_ERR_FORMAT if this is not a session recording.
 */
int kg_mobile_csv_read(const uint8_t *text, int length, double *rows, int capacity);

/** Summary of a session, see kg_session_summary_t. */
enum {
    KG_MOBILE_SUMMARY_ROWS,
    KG_MOBILE_SUMMARY_DURATION_S,
    KG_MOBILE_SUMMARY_RATE_HZ,
    KG_MOBILE_SUMMARY_LOST,
    KG_MOBILE_SUMMARY_LOSS_PERCENT,
    KG_MOBILE_SUMMARY_RESTARTS,
    KG_MOBILE_SUMMARY_CAMERA_SIDE,
    KG_MOBILE_SUMMARY_LEGS, /**< For each leg: values, min, max, mean, rom, camera pairs */
    KG_MOBILE_SUMMARY_AGREEMENT = KG_MOBILE_SUMMARY_LEGS + 2 * 6, /**< Its values, and at the
                                                              end peak_abs_discrepancy */
    KG_MOBILE_SUMMARY_VALUES = KG_MOBILE_SUMMARY_AGREEMENT + KG_MOBILE_AGREEMENT_VALUES + 1
};

/** @brief Summary of @p count rows. @param work Room for 13 values for each row. */
void kg_mobile_session_summary(const double *rows, int count, double *work, double *out);

#endif /* KG_MOBILE_H */
