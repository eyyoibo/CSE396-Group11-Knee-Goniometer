/**
 * @file kg_mobile.c
 * @brief libkg as the phone app calls it (see kg_mobile.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_mobile.h"

#include <math.h>
#include <string.h>

#include "kg/agreement.h"
#include "kg/angles.h"
#include "kg/commands.h"
#include "kg/session_csv.h"

#define ORIGIN_STEP_MS 1e6 /* a multiple of whole seconds, so ms stay exact */

/* Times are whole ms. A limit half a microsecond away from one gives the same
 * answer for "exactly 60 ms" whatever the last digit of a sum in seconds is. */
#define LIMIT_MARGIN_S 5e-7

#define SMOOTHING_GAP 5 /* missing frames after which a filter starts again */

size_t kg_mobile_state_size(int kind)
{
    static const size_t size[KG_MOBILE_KINDS] = {
        [KG_MOBILE_STREAM] = sizeof(kg_mobile_stream_t),
        [KG_MOBILE_LINK] = sizeof(kg_mobile_link_t),
        [KG_MOBILE_HISTORY] = sizeof(kg_mobile_history_t),
        [KG_MOBILE_PAIRER] = sizeof(kg_mobile_pairer_t),
        [KG_MOBILE_WINDOW] = sizeof(kg_mobile_window_t),
        [KG_MOBILE_CAMERA] = sizeof(kg_mobile_camera_t),
        [KG_MOBILE_LOG] = sizeof(kg_mobile_log_t),
        [KG_MOBILE_BOARD] = sizeof(kg_mobile_board_t),
        [KG_MOBILE_BODY] = sizeof(kg_mobile_body_t),
        [KG_MOBILE_MOVEMENT] = sizeof(kg_mobile_movement_t),
        [KG_MOBILE_SCORER] = sizeof(kg_mobile_scorer_t),
        [KG_MOBILE_ZEROING] = sizeof(kg_mobile_zeroing_t),
    };

    return kind >= 0 && kind < KG_MOBILE_KINDS ? size[kind] : 0;
}

/* --------------------------------------------------------------------- time */

double kg_clock_seconds(kg_mobile_clock_t *clock, double ms)
{
    if (!clock->set) {
        clock->origin_ms = floor(ms / ORIGIN_STEP_MS) * ORIGIN_STEP_MS;
        clock->set = true;
    }
    return (ms - clock->origin_ms) / 1000.0;
}

/** Milliseconds, to a microsecond: whole ms come back exactly. */
static double to_ms(const kg_mobile_clock_t *clock, double seconds)
{
    return clock->origin_ms + round(seconds * 1e6) / 1000.0;
}

/* ------------------------------------------------------------------ packets */

void kg_mobile_stream_init(kg_mobile_stream_t *stream)
{
    kg_stream_decoder_reset(&stream->decoder);
    stream->lost = 0;
    stream->has_last = false;
    stream->last_seq = 0;
}

void kg_mobile_stream_resync(kg_mobile_stream_t *stream)
{
    stream->decoder.length = 0;
    stream->has_last = false;
}

/** A smaller number is a restart of the ESP32, not a loss. */
static void count_lost(kg_mobile_stream_t *stream, uint32_t seq)
{
    if (stream->has_last && seq > stream->last_seq) {
        stream->lost += seq - stream->last_seq - 1;
    }
    stream->has_last = true;
    stream->last_seq = seq;
}

int kg_mobile_feed(kg_mobile_stream_t *stream, kg_mobile_link_t *link,
                   kg_mobile_history_t *history, const uint8_t *data, int length, double now_ms,
                   double *out)
{
    kg_packet_t packet[KG_MOBILE_FEED_PACKETS];
    size_t used = 0;
    size_t count = kg_stream_decoder_feed(&stream->decoder, data, length > 0 ? (size_t)length : 0,
                                          packet, KG_MOBILE_FEED_PACKETS, &used);

    *out++ = (double)used;
    for (size_t i = 0; i < count; i++) {
        const kg_packet_t *p = &packet[i];

        count_lost(stream, p->seq);
        kg_mobile_link_update(link, p->seq, p->timestamp_ms, now_ms);
        kg_mobile_history_add(history, now_ms, p->timestamp_ms, p->left_angle, p->right_angle);
        out[KG_MOBILE_PACKET_SEQ] = p->seq;
        out[KG_MOBILE_PACKET_TIMESTAMP_MS] = p->timestamp_ms;
        out[KG_MOBILE_PACKET_LEFT_COUNT] = p->left_count;
        out[KG_MOBILE_PACKET_RIGHT_COUNT] = p->right_count;
        out[KG_MOBILE_PACKET_LEFT_ANGLE] = p->left_angle;
        out[KG_MOBILE_PACKET_RIGHT_ANGLE] = p->right_angle;
        out += KG_MOBILE_PACKET_VALUES;
    }
    return (int)count;
}

void kg_mobile_stream_counters(const kg_mobile_stream_t *stream, double out[4])
{
    out[0] = (double)stream->decoder.packets;
    out[1] = (double)stream->decoder.crc_errors;
    out[2] = (double)stream->decoder.bytes_discarded;
    out[3] = (double)stream->lost;
}

void kg_mobile_encode_packet(const double *values, uint8_t out[PACKET_SIZE])
{
    const kg_packet_t packet = {
        .seq = (uint32_t)values[KG_MOBILE_PACKET_SEQ],
        .timestamp_ms = (uint32_t)values[KG_MOBILE_PACKET_TIMESTAMP_MS],
        .left_count = (int32_t)values[KG_MOBILE_PACKET_LEFT_COUNT],
        .right_count = (int32_t)values[KG_MOBILE_PACKET_RIGHT_COUNT],
        .left_angle = (float)values[KG_MOBILE_PACKET_LEFT_ANGLE],
        .right_angle = (float)values[KG_MOBILE_PACKET_RIGHT_ANGLE],
    };

    kg_packet_encode(&packet, out);
}

/* --------------------------------------------------------------- link health */

void kg_mobile_link_init(kg_mobile_link_t *link, double rate_window_ms, int spacing_window)
{
    memset(link, 0, sizeof(*link));
    kg_link_stats_init(&link->stats);
    link->stats.rate_window_s = rate_window_ms / 1000.0 + LIMIT_MARGIN_S;
    link->stats.spacing_window = (size_t)spacing_window;
}

void kg_mobile_link_update(kg_mobile_link_t *link, double seq, double device_ms, double host_ms)
{
    kg_link_stats_update(&link->stats, (uint32_t)seq, (uint32_t)device_ms,
                         kg_clock_seconds(&link->clock, host_ms));
}

void kg_mobile_link_snapshot(kg_mobile_link_t *link, double now_ms, double *out)
{
    kg_link_snapshot_t snapshot;

    kg_link_stats_snapshot(&link->stats, kg_clock_seconds(&link->clock, now_ms), &snapshot);
    out[KG_MOBILE_LINK_RATE_HZ] = snapshot.rate_hz;
    out[KG_MOBILE_LINK_RECEIVED] = (double)snapshot.received;
    out[KG_MOBILE_LINK_LOST] = (double)snapshot.lost;
    out[KG_MOBILE_LINK_LOSS_PERCENT] = snapshot.loss_percent;
    out[KG_MOBILE_LINK_RESTARTS] = (double)snapshot.restarts;
    out[KG_MOBILE_LINK_SPACING_MEAN_MS] = snapshot.spacing_mean_ms;
    out[KG_MOBILE_LINK_SPACING_MAX_MS] = snapshot.spacing_max_ms;
    out[KG_MOBILE_LINK_AGE_S] = snapshot.age_s;
}

/* ---------------------------------------------------------- setting the zero */

void kg_mobile_zeroing_start(kg_mobile_zeroing_t *zeroing, double now_ms)
{
    memset(zeroing, 0, sizeof(*zeroing));
    kg_zeroing_start(&zeroing->zeroing, kg_clock_seconds(&zeroing->clock, now_ms));
}

int kg_mobile_zeroing_packet(kg_mobile_zeroing_t *zeroing, double now_ms, int left_count,
                             int right_count, double left_deg, double right_deg)
{
    const int32_t count[2] = { left_count, right_count };
    const double angle[2] = { left_deg, right_deg };

    return (int)kg_zeroing_packet(&zeroing->zeroing, kg_clock_seconds(&zeroing->clock, now_ms),
                                  count, angle);
}

int kg_mobile_zeroing_tick(kg_mobile_zeroing_t *zeroing, double now_ms)
{
    return (int)kg_zeroing_tick(&zeroing->zeroing, kg_clock_seconds(&zeroing->clock, now_ms));
}

/* --------------------------------------------------------------- comparison */

void kg_mobile_history_init(kg_mobile_history_t *history, double keep_ms, int offset_window,
                            double max_gap_ms)
{
    memset(history, 0, sizeof(*history));
    kg_encoder_history_init(&history->history);
    history->history.keep_s = keep_ms / 1000.0 + LIMIT_MARGIN_S;
    history->history.offset_window = (size_t)offset_window;
    history->history.max_gap_s = max_gap_ms / 1000.0 + LIMIT_MARGIN_S;
}

double kg_mobile_history_add(kg_mobile_history_t *history, double host_ms, double device_ms,
                             double left_deg, double right_deg)
{
    double t = kg_clock_seconds(&history->clock, host_ms);

    t = kg_encoder_history_add(&history->history, t, (uint32_t)device_ms, left_deg, right_deg);
    return to_ms(&history->clock, t);
}

double kg_mobile_history_value_at(kg_mobile_history_t *history, double t_ms, int side)
{
    return kg_encoder_history_value_at(&history->history, kg_clock_seconds(&history->clock, t_ms),
                                       (kg_side_t)side);
}

double kg_mobile_history_latest(const kg_mobile_history_t *history)
{
    return to_ms(&history->clock, kg_encoder_history_latest(&history->history));
}

void kg_mobile_pairer_init(kg_mobile_pairer_t *pairer, double max_wait_ms)
{
    memset(pairer, 0, sizeof(*pairer));
    kg_camera_pairer_init(&pairer->pairer, max_wait_ms / 1000.0 - LIMIT_MARGIN_S);
}

void kg_mobile_pairer_push(kg_mobile_pairer_t *pairer, double t_ms, int side, double camera_deg)
{
    kg_camera_pairer_push(&pairer->pairer, kg_clock_seconds(&pairer->clock, t_ms), (kg_side_t)side,
                          camera_deg);
}

/** Makes the pairer count its seconds from the same moment as the history. */
static void share_clock(kg_mobile_pairer_t *pairer, kg_mobile_history_t *history)
{
    double shift;

    if (!pairer->clock.set || !history->clock.set) {
        if (pairer->clock.set) {
            history->clock = pairer->clock;
        } else {
            pairer->clock = history->clock;
        }
        return;
    }
    shift = (pairer->clock.origin_ms - history->clock.origin_ms) / 1000.0;
    if (shift != 0.0) {
        for (size_t i = 0; i < KG_PAIRER_CAPACITY; i++) {
            pairer->pairer.waiting[i].t += shift;
        }
        pairer->clock = history->clock;
    }
}

/**
 * A frame of the same ms as the newest packet is covered by it, although the
 * last digit of the packet's time may say otherwise. libkg, too, takes times
 * closer than 1e-9 s as equal.
 */
static void align_oldest(kg_camera_pairer_t *pairer, double newest)
{
    kg_angle_pair_t *oldest = &pairer->waiting[pairer->start];

    if (oldest->t > newest && oldest->t - newest < 1e-9) {
        oldest->t = newest;
    }
}

int kg_mobile_pair(kg_mobile_pairer_t *pairer, kg_mobile_history_t *history,
                   kg_mobile_window_t *window, double now_ms, double *out)
{
    const double newest = kg_encoder_history_latest(&history->history);
    kg_angle_pair_t pair;
    double now;
    int count = 0;

    share_clock(pairer, history);
    now = kg_clock_seconds(&pairer->clock, now_ms);
    align_oldest(&pairer->pairer, newest);
    while (count < KG_PAIRER_CAPACITY
           && kg_camera_pairer_next(&pairer->pairer, &history->history, now, &pair)) {
        double t_ms = to_ms(&pairer->clock, pair.t);

        kg_mobile_window_add(window, t_ms, pair.encoder, pair.camera);
        out[KG_MOBILE_PAIR_T] = t_ms;
        out[KG_MOBILE_PAIR_SIDE] = pair.side;
        out[KG_MOBILE_PAIR_ENCODER] = pair.encoder;
        out[KG_MOBILE_PAIR_CAMERA] = pair.camera;
        out += KG_MOBILE_PAIR_VALUES;
        count++;
        align_oldest(&pairer->pairer, newest);
    }
    return count;
}

static void write_agreement(const kg_agreement_t *agreement, double *out)
{
    out[KG_MOBILE_AGREEMENT_N] = (double)agreement->n;
    out[KG_MOBILE_AGREEMENT_MAE] = agreement->mae;
    out[KG_MOBILE_AGREEMENT_RMSE] = agreement->rmse;
    out[KG_MOBILE_AGREEMENT_BIAS] = agreement->bias;
    out[KG_MOBILE_AGREEMENT_SD] = agreement->sd;
    out[KG_MOBILE_AGREEMENT_UPPER_LOA] = agreement->upper_loa;
    out[KG_MOBILE_AGREEMENT_LOWER_LOA] = agreement->lower_loa;
    out[KG_MOBILE_AGREEMENT_PEAK_FLEXION] = agreement->peak_flexion;
    out[KG_MOBILE_AGREEMENT_PEAK_DISCREPANCY] = agreement->peak_discrepancy;
}

void kg_mobile_window_init(kg_mobile_window_t *window, double window_ms)
{
    memset(window, 0, sizeof(*window));
    kg_comparison_window_init(&window->window, window_ms / 1000.0 + LIMIT_MARGIN_S);
}

void kg_mobile_window_add(kg_mobile_window_t *window, double t_ms, double encoder_deg,
                          double camera_deg)
{
    kg_comparison_window_add(&window->window, kg_clock_seconds(&window->clock, t_ms), encoder_deg,
                             camera_deg);
}

double kg_mobile_window_stats(const kg_mobile_window_t *window, double *out)
{
    kg_agreement_t agreement;
    double valid = kg_comparison_window_stats(&window->window, &agreement);

    write_agreement(&agreement, out);
    return valid;
}

void kg_mobile_agreement(const double *encoder, const double *camera, int count, double *out)
{
    kg_agreement_t agreement;

    kg_agreement(encoder, camera, count > 0 ? (size_t)count : 0, &agreement);
    write_agreement(&agreement, out);
}

/* ------------------------------------------------------------- camera frame */

static void smoother_init(kg_mobile_smoother_t *smoother, double cutoff_hz, double sample_hz)
{
    memset(smoother, 0, sizeof(*smoother));
    kg_median_init(&smoother->median, smoother->median_values, KG_MOBILE_MEDIAN, SMOOTHING_GAP);
    /* A slow camera cannot carry the cutoff; stay below half its rate. */
    smoother->enabled = cutoff_hz > 0.0
                        && kg_butterworth_init(&smoother->lowpass, fmin(cutoff_hz, 0.45 * sample_hz),
                                               sample_hz, SMOOTHING_GAP) == KG_OK;
}

static void smoother_reset(kg_mobile_smoother_t *smoother)
{
    kg_median_reset(&smoother->median);
    kg_butterworth_reset(&smoother->lowpass);
}

static double smoother_update(kg_mobile_smoother_t *smoother, double value)
{
    if (!smoother->enabled) {
        return value;
    }
    /* The state may have been copied since the last call. */
    smoother->median.history = smoother->median_values;
    smoother->median.sorted = smoother->median_values + KG_MOBILE_MEDIAN;
    return kg_butterworth_update(&smoother->lowpass, kg_median_update(&smoother->median, value));
}

void kg_mobile_camera_init(kg_mobile_camera_t *camera)
{
    memset(camera, 0, sizeof(*camera));
    kg_mobile_camera_smoothing(camera, 0.0, 0.0, 0.0);
    kg_mobile_camera_reset(camera);
}

void kg_mobile_camera_smoothing(kg_mobile_camera_t *camera, double knee_cutoff_hz,
                                double ankle_cutoff_hz, double sample_hz)
{
    smoother_init(&camera->knee, knee_cutoff_hz, sample_hz);
    smoother_init(&camera->ankle, ankle_cutoff_hz, sample_hz);
}

void kg_mobile_camera_reset(kg_mobile_camera_t *camera)
{
    kg_side_selector_init(&camera->selector, KG_SIDE_SWITCH_MARGIN, KG_SIDE_SWITCH_FRAMES);
    camera->last_side = KG_SIDE_NONE;
}

/** Writes knee, ankle (not filtered), visibility and validity of one leg. */
static void measure_leg(const kg_landmark_t *landmark, kg_side_t side, int width, int height,
                        double *out)
{
    kg_leg_indices_t leg;
    double visibility[4];
    kg_point2_t point[4];
    double knee = NAN;
    double ankle = NAN;

    kg_leg_landmark_indices(side, &leg);
    const int index[4] = { leg.hip, leg.knee, leg.ankle, leg.foot_index };

    for (int i = 0; i < 4; i++) {
        visibility[i] = landmark[index[i]].visibility;
        point[i] = kg_to_pixels(landmark[index[i]].x, landmark[index[i]].y, width, height);
    }
    if (kg_all_visible(visibility, 3, KG_VISIBILITY_ENTER)) {
        knee = kg_knee_angle(point[0], point[1], point[2]);
        if (visibility[3] >= KG_VISIBILITY_ENTER) {
            ankle = kg_ankle_angle(point[1], point[2], point[3]);
        }
    }
    out[KG_MOBILE_LEG_KNEE] = knee;
    out[KG_MOBILE_LEG_ANKLE_SMOOTH] = ankle;
    out[KG_MOBILE_LEG_VISIBILITY] = (visibility[0] + visibility[1] + visibility[2]) / 3.0;
    out[KG_MOBILE_LEG_VALID] = isfinite(knee) ? 1.0 : 0.0;
}

void kg_mobile_camera_frame(kg_mobile_camera_t *camera, kg_mobile_pairer_t *pairer,
                            const double *input, double *out)
{
    kg_landmark_t landmark[KG_LANDMARK_COUNT];
    kg_side_t side = (kg_side_t)(int)input[KG_MOBILE_FRAME_LEG];

    memcpy(landmark, input + KG_MOBILE_FRAME_LANDMARKS, sizeof(landmark));
    if (side != KG_LEFT && side != KG_RIGHT) {
        side = kg_side_selector_update(&camera->selector, landmark);
    }
    out[KG_MOBILE_LEG_SIDE] = side;
    out[KG_MOBILE_LEG_CHANGED] = side != camera->last_side ? 1.0 : 0.0;
    if (side != camera->last_side) { /* never mix the two knees in one filter */
        smoother_reset(&camera->knee);
        smoother_reset(&camera->ankle);
        camera->last_side = side;
    }
    measure_leg(landmark, side, (int)input[KG_MOBILE_FRAME_WIDTH],
                (int)input[KG_MOBILE_FRAME_HEIGHT], out);
    out[KG_MOBILE_LEG_KNEE_SMOOTH] = smoother_update(&camera->knee, out[KG_MOBILE_LEG_KNEE]);
    out[KG_MOBILE_LEG_ANKLE_SMOOTH] =
        smoother_update(&camera->ankle, out[KG_MOBILE_LEG_ANKLE_SMOOTH]);
    kg_mobile_pairer_push(pairer, input[KG_MOBILE_FRAME_PAIR_T_MS], side,
                          input[KG_MOBILE_FRAME_PAIR_RAW] != 0.0 ? out[KG_MOBILE_LEG_KNEE]
                                                                 : out[KG_MOBILE_LEG_KNEE_SMOOTH]);
}

/* ---------------------------------------------------------- commands and CSV */

/** The number as an integer; KG_ERR_FORMAT if it is not whole. */
static kg_status_t to_integer(double value, int32_t *out)
{
    if (!isfinite(value) || value != floor(value)) {
        return KG_ERR_FORMAT;
    }
    if (value < INT32_MIN || value > INT32_MAX) {
        return KG_ERR_RANGE;
    }
    *out = (int32_t)value;
    return KG_OK;
}

int kg_mobile_command_build(int letter, double a, double b, uint8_t *out, int capacity)
{
    char *text = (char *)out;
    size_t size = capacity > 0 ? (size_t)capacity : 0;
    int32_t first = 0;
    int32_t second = 0;
    kg_status_t status = letter == CFG_RATIO ? KG_OK : to_integer(a, &first);

    if (status == KG_OK && letter == CFG_DIRECTION) {
        status = to_integer(b, &second);
    }
    if (status != KG_OK) {
        return status;
    }
    switch (letter) {
        case CFG_RATE:
            status = kg_command_build_rate(first, text, size);
            break;
        case CFG_FILTER:
            status = kg_command_build_filter(first, text, size);
            break;
        case CFG_RATIO:
            status = kg_command_build_ratio(a, text, size);
            break;
        case CFG_DIRECTION:
            status = kg_command_build_direction(first, second, text, size);
            break;
        case CFG_CLAMP:
            status = kg_command_build_clamp(first != 0, text, size);
            break;
        default:
            status = KG_ERR_ARGUMENT;
            break;
    }
    return status == KG_OK ? (int)strlen(text) : (int)status;
}

int kg_mobile_command_parse(const uint8_t *text, int length, double *out)
{
    char line[64];
    kg_command_t command;
    kg_status_t status;

    if (length < 0 || (size_t)length >= sizeof(line)) {
        return KG_ERR_SIZE;
    }
    memcpy(line, text, (size_t)length);
    line[length] = '\0';
    status = kg_command_parse(line, &command);
    out[KG_MOBILE_COMMAND_LETTER] = command.letter;
    out[KG_MOBILE_COMMAND_VALUE] = command.value;
    out[KG_MOBILE_COMMAND_LEFT] = command.left;
    out[KG_MOBILE_COMMAND_RIGHT] = command.right;
    out[KG_MOBILE_COMMAND_RATIO] = command.ratio;
    return status;
}

int kg_mobile_csv_rows(const double *rows, int count, uint8_t *out, int capacity)
{
    int length = 0;

    for (int i = 0; i < count; i++, rows += KG_MOBILE_ROW_VALUES) {
        /* + 0.0 turns a negative zero into "0.000". */
        const kg_session_row_t row = {
            .timestamp_ms = (uint32_t)rows[KG_MOBILE_ROW_TIMESTAMP_MS],
            .seq = (uint32_t)rows[KG_MOBILE_ROW_SEQ],
            .left_count = (int32_t)rows[KG_MOBILE_ROW_LEFT_COUNT],
            .right_count = (int32_t)rows[KG_MOBILE_ROW_RIGHT_COUNT],
            .left_angle = rows[KG_MOBILE_ROW_LEFT_ANGLE] + 0.0,
            .right_angle = rows[KG_MOBILE_ROW_RIGHT_ANGLE] + 0.0,
            .camera_side = (kg_side_t)(int)rows[KG_MOBILE_ROW_CAMERA_SIDE],
            .camera_angle = rows[KG_MOBILE_ROW_CAMERA_ANGLE] + 0.0,
            .camera_ankle = rows[KG_MOBILE_ROW_CAMERA_ANKLE] + 0.0,
            .visibility = rows[KG_MOBILE_ROW_VISIBILITY] + 0.0,
            .valid = rows[KG_MOBILE_ROW_VALID] != 0.0,
        };
        char *line = (char *)out + length;
        kg_status_t status;

        if (capacity - length < KG_MOBILE_ROW_BYTES) {
            return KG_ERR_SIZE;
        }
        status = kg_session_csv_row(&row, 3, line, KG_MOBILE_ROW_BYTES - 1);
        if (status != KG_OK) {
            return status;
        }
        length += (int)strlen(line);
        out[length++] = '\n';
    }
    return length;
}

/* ------------------------------------------------------------ whole session */

int kg_mobile_csv_read(const uint8_t *text, int length, double *rows, int capacity)
{
    kg_session_reader_t reader;
    kg_session_row_t row;
    int count = 0;

    if (length <= 0
        || kg_session_reader_init(&reader, (const char *)text, (size_t)length) != KG_OK) {
        return KG_ERR_FORMAT;
    }
    while (count < capacity && kg_session_reader_next(&reader, &row)) {
        rows[KG_MOBILE_ROW_TIMESTAMP_MS] = row.timestamp_ms;
        rows[KG_MOBILE_ROW_SEQ] = row.seq;
        rows[KG_MOBILE_ROW_LEFT_COUNT] = row.left_count;
        rows[KG_MOBILE_ROW_RIGHT_COUNT] = row.right_count;
        rows[KG_MOBILE_ROW_LEFT_ANGLE] = row.left_angle;
        rows[KG_MOBILE_ROW_RIGHT_ANGLE] = row.right_angle;
        rows[KG_MOBILE_ROW_CAMERA_SIDE] = row.camera_side;
        rows[KG_MOBILE_ROW_CAMERA_ANGLE] = row.camera_angle;
        rows[KG_MOBILE_ROW_CAMERA_ANKLE] = row.camera_ankle;
        rows[KG_MOBILE_ROW_VISIBILITY] = row.visibility;
        rows[KG_MOBILE_ROW_VALID] = row.valid ? 1.0 : 0.0;
        rows += KG_MOBILE_ROW_VALUES;
        count++;
    }
    return count;
}

void kg_mobile_session_summary(const double *rows, int count, double *work, double *out)
{
    const size_t n = count > 0 ? (size_t)count : 0;
    double *encoder = work + n * KG_MOBILE_ROW_VALUES;
    double *camera = encoder + n;
    kg_session_summary_t summary;
    double *leg = out + KG_MOBILE_SUMMARY_LEGS;

    for (size_t i = 0; i < n; i++) {
        for (size_t column = 0; column < KG_MOBILE_ROW_VALUES; column++) {
            work[column * n + i] = rows[i * KG_MOBILE_ROW_VALUES + column];
        }
    }
    const kg_session_columns_t columns = {
        .count = n,
        .timestamp_ms = work + n * KG_MOBILE_ROW_TIMESTAMP_MS,
        .seq = work + n * KG_MOBILE_ROW_SEQ,
        .left_count = work + n * KG_MOBILE_ROW_LEFT_COUNT,
        .right_count = work + n * KG_MOBILE_ROW_RIGHT_COUNT,
        .left_angle = work + n * KG_MOBILE_ROW_LEFT_ANGLE,
        .right_angle = work + n * KG_MOBILE_ROW_RIGHT_ANGLE,
        .camera_side = work + n * KG_MOBILE_ROW_CAMERA_SIDE,
        .camera_angle = work + n * KG_MOBILE_ROW_CAMERA_ANGLE,
        .camera_ankle = work + n * KG_MOBILE_ROW_CAMERA_ANKLE,
        .visibility = work + n * KG_MOBILE_ROW_VISIBILITY,
        .valid = work + n * KG_MOBILE_ROW_VALID,
    };

    kg_session_pairs(&columns, encoder, camera);
    kg_session_summary(&columns, encoder, camera, &summary);
    out[KG_MOBILE_SUMMARY_ROWS] = (double)summary.rows;
    out[KG_MOBILE_SUMMARY_DURATION_S] = summary.duration_s;
    out[KG_MOBILE_SUMMARY_RATE_HZ] = summary.rate_hz;
    out[KG_MOBILE_SUMMARY_LOST] = (double)summary.lost;
    out[KG_MOBILE_SUMMARY_LOSS_PERCENT] = summary.loss_percent;
    out[KG_MOBILE_SUMMARY_RESTARTS] = (double)summary.restarts;
    out[KG_MOBILE_SUMMARY_CAMERA_SIDE] = summary.camera_side;
    for (int side = 0; side < 2; side++, leg += 6) {
        leg[0] = (double)summary.leg[side].count;
        leg[1] = summary.leg[side].min;
        leg[2] = summary.leg[side].max;
        leg[3] = summary.leg[side].mean;
        leg[4] = summary.leg[side].rom;
        leg[5] = (double)summary.camera_pairs[side];
    }
    write_agreement(&summary.agreement, out + KG_MOBILE_SUMMARY_AGREEMENT);
    out[KG_MOBILE_SUMMARY_VALUES - 1] = summary.agreement.peak_abs_discrepancy;
}
