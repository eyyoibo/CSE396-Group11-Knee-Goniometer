/**
 * @file kg_mobile_jni.c
 * @brief Connects LibKg.kt to kg_mobile.c.
 *
 * Every array arrives as a direct buffer over the memory of the JavaScript
 * array, so nothing is copied. Its size is checked here; a wrong one becomes
 * an IllegalArgumentException instead of a crash.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <jni.h>

#include "kg_mobile.h"

#define JNI(type, name) \
    JNIEXPORT type JNICALL Java_expo_modules_kneegoniometer_LibKg_##name

/** Memory of a buffer of at least @p bytes bytes; NULL with a Java exception otherwise. */
static void *memory(JNIEnv *env, jobject buffer, size_t bytes)
{
    void *address;
    jclass exception;

    if ((*env)->ExceptionCheck(env)) {
        return NULL; /* an earlier argument was wrong */
    }
    address = (*env)->GetDirectBufferAddress(env, buffer);
    if (address != NULL && (*env)->GetDirectBufferCapacity(env, buffer) >= (jlong)bytes) {
        return address;
    }
    exception = (*env)->FindClass(env, "java/lang/IllegalArgumentException");
    if (exception != NULL) {
        (*env)->ThrowNew(env, exception, "libkg: an array is too small");
    }
    return NULL;
}

static double *doubles(JNIEnv *env, jobject buffer, size_t count)
{
    return memory(env, buffer, count * sizeof(double));
}

static size_t positive(jint value)
{
    return value > 0 ? (size_t)value : 0;
}

JNI(jint, stateSize)(JNIEnv *env, jclass type, jint kind)
{
    (void)env;
    (void)type;
    return (jint)kg_mobile_state_size(kind);
}

/* ------------------------------------------------------------------ packets */

JNI(void, streamInit)(JNIEnv *env, jclass type, jobject stream)
{
    kg_mobile_stream_t *s = memory(env, stream, sizeof(*s));

    (void)type;
    if (s != NULL) {
        kg_mobile_stream_init(s);
    }
}

JNI(void, streamResync)(JNIEnv *env, jclass type, jobject stream)
{
    kg_mobile_stream_t *s = memory(env, stream, sizeof(*s));

    (void)type;
    if (s != NULL) {
        kg_mobile_stream_resync(s);
    }
}

JNI(jint, feed)(JNIEnv *env, jclass type, jobject stream, jobject link, jobject history,
                jobject data, jint length, jdouble now_ms, jobject out)
{
    kg_mobile_stream_t *s = memory(env, stream, sizeof(*s));
    kg_mobile_link_t *l = memory(env, link, sizeof(*l));
    kg_mobile_history_t *h = memory(env, history, sizeof(*h));
    const uint8_t *bytes = memory(env, data, positive(length));
    double *values = doubles(env, out, KG_MOBILE_FEED_VALUES);

    (void)type;
    return values != NULL ? kg_mobile_feed(s, l, h, bytes, length, now_ms, values) : 0;
}

JNI(void, streamCounters)(JNIEnv *env, jclass type, jobject stream, jobject out)
{
    kg_mobile_stream_t *s = memory(env, stream, sizeof(*s));
    double *values = doubles(env, out, 4);

    (void)type;
    if (values != NULL) {
        kg_mobile_stream_counters(s, values);
    }
}

JNI(void, encodePacket)(JNIEnv *env, jclass type, jobject values, jobject out)
{
    const double *fields = doubles(env, values, KG_MOBILE_PACKET_VALUES);
    uint8_t *bytes = memory(env, out, PACKET_SIZE);

    (void)type;
    if (bytes != NULL) {
        kg_mobile_encode_packet(fields, bytes);
    }
}

/* --------------------------------------------------------------- link health */

JNI(void, linkInit)(JNIEnv *env, jclass type, jobject link, jdouble rate_window_ms,
                    jint spacing_window)
{
    kg_mobile_link_t *l = memory(env, link, sizeof(*l));

    (void)type;
    if (l != NULL) {
        kg_mobile_link_init(l, rate_window_ms, spacing_window);
    }
}

JNI(void, linkUpdate)(JNIEnv *env, jclass type, jobject link, jdouble seq, jdouble device_ms,
                      jdouble host_ms)
{
    kg_mobile_link_t *l = memory(env, link, sizeof(*l));

    (void)type;
    if (l != NULL) {
        kg_mobile_link_update(l, seq, device_ms, host_ms);
    }
}

JNI(void, linkSnapshot)(JNIEnv *env, jclass type, jobject link, jdouble now_ms, jobject out)
{
    kg_mobile_link_t *l = memory(env, link, sizeof(*l));
    double *values = doubles(env, out, KG_MOBILE_LINK_VALUES);

    (void)type;
    if (values != NULL) {
        kg_mobile_link_snapshot(l, now_ms, values);
    }
}

/* --------------------------------------------------------------- comparison */

JNI(void, zeroingStart)(JNIEnv *env, jclass type, jobject zeroing, jdouble now_ms)
{
    kg_mobile_zeroing_t *z = memory(env, zeroing, sizeof(*z));

    (void)type;
    if (z != NULL) {
        kg_mobile_zeroing_start(z, now_ms);
    }
}

JNI(jint, zeroingPacket)(JNIEnv *env, jclass type, jobject zeroing, jdouble now_ms, jint left_count,
                         jint right_count, jdouble left_deg, jdouble right_deg)
{
    kg_mobile_zeroing_t *z = memory(env, zeroing, sizeof(*z));

    (void)type;
    return z != NULL
               ? kg_mobile_zeroing_packet(z, now_ms, left_count, right_count, left_deg, right_deg)
               : 0;
}

JNI(jint, zeroingTick)(JNIEnv *env, jclass type, jobject zeroing, jdouble now_ms)
{
    kg_mobile_zeroing_t *z = memory(env, zeroing, sizeof(*z));

    (void)type;
    return z != NULL ? kg_mobile_zeroing_tick(z, now_ms) : 0;
}

JNI(void, historyInit)(JNIEnv *env, jclass type, jobject history, jdouble keep_ms,
                       jint offset_window, jdouble max_gap_ms)
{
    kg_mobile_history_t *h = memory(env, history, sizeof(*h));

    (void)type;
    if (h != NULL) {
        kg_mobile_history_init(h, keep_ms, offset_window, max_gap_ms);
    }
}

JNI(jdouble, historyAdd)(JNIEnv *env, jclass type, jobject history, jdouble host_ms,
                         jdouble device_ms, jdouble left_deg, jdouble right_deg)
{
    kg_mobile_history_t *h = memory(env, history, sizeof(*h));

    (void)type;
    return h != NULL ? kg_mobile_history_add(h, host_ms, device_ms, left_deg, right_deg) : 0.0;
}

JNI(jdouble, historyValueAt)(JNIEnv *env, jclass type, jobject history, jdouble t_ms, jint side)
{
    kg_mobile_history_t *h = memory(env, history, sizeof(*h));

    (void)type;
    return h != NULL ? kg_mobile_history_value_at(h, t_ms, side) : 0.0;
}

JNI(jdouble, historyLatest)(JNIEnv *env, jclass type, jobject history)
{
    kg_mobile_history_t *h = memory(env, history, sizeof(*h));

    (void)type;
    return h != NULL ? kg_mobile_history_latest(h) : 0.0;
}

JNI(void, pairerInit)(JNIEnv *env, jclass type, jobject pairer, jdouble max_wait_ms)
{
    kg_mobile_pairer_t *p = memory(env, pairer, sizeof(*p));

    (void)type;
    if (p != NULL) {
        kg_mobile_pairer_init(p, max_wait_ms);
    }
}

JNI(void, pairerPush)(JNIEnv *env, jclass type, jobject pairer, jdouble t_ms, jint side,
                      jdouble camera_deg)
{
    kg_mobile_pairer_t *p = memory(env, pairer, sizeof(*p));

    (void)type;
    if (p != NULL) {
        kg_mobile_pairer_push(p, t_ms, side, camera_deg);
    }
}

JNI(jint, pair)(JNIEnv *env, jclass type, jobject pairer, jobject history, jobject window,
                jdouble now_ms, jobject out)
{
    kg_mobile_pairer_t *p = memory(env, pairer, sizeof(*p));
    kg_mobile_history_t *h = memory(env, history, sizeof(*h));
    kg_mobile_window_t *w = memory(env, window, sizeof(*w));
    double *values = doubles(env, out, KG_PAIRER_CAPACITY * KG_MOBILE_PAIR_VALUES);

    (void)type;
    return values != NULL ? kg_mobile_pair(p, h, w, now_ms, values) : 0;
}

JNI(void, windowInit)(JNIEnv *env, jclass type, jobject window, jdouble window_ms)
{
    kg_mobile_window_t *w = memory(env, window, sizeof(*w));

    (void)type;
    if (w != NULL) {
        kg_mobile_window_init(w, window_ms);
    }
}

JNI(void, windowAdd)(JNIEnv *env, jclass type, jobject window, jdouble t_ms, jdouble encoder_deg,
                     jdouble camera_deg)
{
    kg_mobile_window_t *w = memory(env, window, sizeof(*w));

    (void)type;
    if (w != NULL) {
        kg_mobile_window_add(w, t_ms, encoder_deg, camera_deg);
    }
}

JNI(jdouble, windowStats)(JNIEnv *env, jclass type, jobject window, jobject out)
{
    kg_mobile_window_t *w = memory(env, window, sizeof(*w));
    double *values = doubles(env, out, KG_MOBILE_AGREEMENT_VALUES);

    (void)type;
    return values != NULL ? kg_mobile_window_stats(w, values) : 0.0;
}

JNI(void, agreement)(JNIEnv *env, jclass type, jobject encoder, jobject camera, jint count,
                     jobject out)
{
    const double *e = doubles(env, encoder, positive(count));
    const double *c = doubles(env, camera, positive(count));
    double *values = doubles(env, out, KG_MOBILE_AGREEMENT_VALUES);

    (void)type;
    if (values != NULL) {
        kg_mobile_agreement(e, c, count, values);
    }
}

/* ------------------------------------------------------------- camera frame */

JNI(void, cameraInit)(JNIEnv *env, jclass type, jobject camera)
{
    kg_mobile_camera_t *c = memory(env, camera, sizeof(*c));

    (void)type;
    if (c != NULL) {
        kg_mobile_camera_init(c);
    }
}

JNI(void, cameraSmoothing)(JNIEnv *env, jclass type, jobject camera, jdouble knee_cutoff_hz,
                           jdouble ankle_cutoff_hz, jdouble sample_hz)
{
    kg_mobile_camera_t *c = memory(env, camera, sizeof(*c));

    (void)type;
    if (c != NULL) {
        kg_mobile_camera_smoothing(c, knee_cutoff_hz, ankle_cutoff_hz, sample_hz);
    }
}

JNI(void, cameraReset)(JNIEnv *env, jclass type, jobject camera)
{
    kg_mobile_camera_t *c = memory(env, camera, sizeof(*c));

    (void)type;
    if (c != NULL) {
        kg_mobile_camera_reset(c);
    }
}

JNI(void, cameraFrame)(JNIEnv *env, jclass type, jobject camera, jobject pairer, jobject input,
                       jobject out)
{
    kg_mobile_camera_t *c = memory(env, camera, sizeof(*c));
    kg_mobile_pairer_t *p = memory(env, pairer, sizeof(*p));
    const double *frame = doubles(env, input, KG_MOBILE_FRAME_VALUES);
    double *values = doubles(env, out, KG_MOBILE_LEG_VALUES);

    (void)type;
    if (values != NULL) {
        kg_mobile_camera_frame(c, p, frame, values);
    }
}

/* ---------------------------------------------------------- commands and CSV */

JNI(jint, commandBuild)(JNIEnv *env, jclass type, jint letter, jdouble a, jdouble b, jobject out,
                        jint capacity)
{
    uint8_t *text = memory(env, out, positive(capacity));

    (void)type;
    return text != NULL ? kg_mobile_command_build(letter, a, b, text, capacity) : 0;
}

JNI(jint, commandParse)(JNIEnv *env, jclass type, jobject text, jint length, jobject out)
{
    const uint8_t *bytes = memory(env, text, positive(length));
    double *values = doubles(env, out, KG_MOBILE_COMMAND_VALUES);

    (void)type;
    return values != NULL ? kg_mobile_command_parse(bytes, length, values) : 0;
}

JNI(jint, csvRows)(JNIEnv *env, jclass type, jobject rows, jint count, jobject out, jint capacity)
{
    const double *values = doubles(env, rows, positive(count) * KG_MOBILE_ROW_VALUES);
    uint8_t *text = memory(env, out, positive(capacity));

    (void)type;
    return text != NULL ? kg_mobile_csv_rows(values, count, text, capacity) : 0;
}

/* ------------------------------------------------- recordings on the board */

JNI(void, logInit)(JNIEnv *env, jclass type, jobject log)
{
    kg_mobile_log_t *state = memory(env, log, sizeof(*state));

    (void)type;
    if (state != NULL) {
        kg_mobile_log_init(state);
    }
}

JNI(jint, logRequest)(JNIEnv *env, jclass type, jobject log, jint letter, jdouble a, jdouble b,
                      jint first, jint total)
{
    kg_mobile_log_t *state = memory(env, log, sizeof(*state));

    (void)type;
    return state != NULL ? kg_mobile_log_request(state, letter, a, b, first, total) : 0;
}

JNI(jint, logPoll)(JNIEnv *env, jclass type, jobject log, jdouble now_ms, jobject line,
                   jint capacity, jobject event)
{
    kg_mobile_log_t *state = memory(env, log, sizeof(*state));
    uint8_t *line_bytes = memory(env, line, positive(capacity));
    double *event_values = doubles(env, event, KG_MOBILE_EVENT_VALUES);

    (void)type;
    return event_values != NULL ? kg_mobile_log_poll(state, now_ms, line_bytes, capacity,
                                                     event_values) : 0;
}

JNI(jint, logFeed)(JNIEnv *env, jclass type, jobject log, jobject data, jint from, jint length,
                   jdouble now_ms, jobject event, jobject image)
{
    kg_mobile_log_t *state = memory(env, log, sizeof(*state));
    const uint8_t *data_bytes = memory(env, data, positive(length));
    double *event_values = doubles(env, event, KG_MOBILE_EVENT_VALUES);
    uint8_t *image_bytes = memory(env, image, KG_LOG_IMAGE_MAX);

    (void)type;
    return image_bytes != NULL ? kg_mobile_log_feed(state, data_bytes, from, length, now_ms,
                                                    event_values, image_bytes) : 0;
}

JNI(jdouble, logCrc)(JNIEnv *env, jclass type, jobject data, jint length)
{
    const uint8_t *data_bytes = memory(env, data, positive(length));

    (void)type;
    return data_bytes != NULL ? kg_mobile_log_crc(data_bytes, length) : 0.0;
}

JNI(jdouble, logChecksum)(JNIEnv *env, jclass type, jdouble checksum, jint index, jint length,
                          jdouble crc)
{
    (void)type;
    (void)env;
    return kg_mobile_log_checksum(checksum, index, length, crc);
}

JNI(jint, logDecode)(JNIEnv *env, jclass type, jobject image, jint length, jobject out)
{
    const uint8_t *image_bytes = memory(env, image, positive(length));
    double *out_values = doubles(env, out, (size_t)KG_LOG_SECTOR_SAMPLES * KG_MOBILE_PACKET_VALUES);

    (void)type;
    return out_values != NULL ? kg_mobile_log_decode(image_bytes, length, out_values) : 0;
}

JNI(void, boardInit)(JNIEnv *env, jclass type, jobject board, jint keep)
{
    kg_mobile_board_t *state = memory(env, board, sizeof(*state));

    (void)type;
    if (state != NULL) {
        kg_mobile_board_init(state, keep);
    }
}

JNI(void, boardSettings)(JNIEnv *env, jclass type, jobject board, jint left_offset,
                         jint right_offset, jint left_direction, jint right_direction,
                         jdouble ratio, jint clamp)
{
    kg_mobile_board_t *state = memory(env, board, sizeof(*state));

    (void)type;
    if (state != NULL) {
        kg_mobile_board_settings(state, left_offset, right_offset, left_direction, right_direction,
                                 ratio, clamp);
    }
}

JNI(jint, boardCommand)(JNIEnv *env, jclass type, jobject board, jobject line, jint length,
                        jdouble uptime_ms, jdouble random)
{
    kg_mobile_board_t *state = memory(env, board, sizeof(*state));
    const uint8_t *line_bytes = memory(env, line, positive(length));

    (void)type;
    return line_bytes != NULL ? kg_mobile_board_command(state, line_bytes, length, uptime_ms,
                                                        random) : 0;
}

JNI(jint, boardSample)(JNIEnv *env, jclass type, jobject board, jdouble uptime_ms, jint left_count,
                       jint right_count)
{
    kg_mobile_board_t *state = memory(env, board, sizeof(*state));

    (void)type;
    return state != NULL ? kg_mobile_board_sample(state, uptime_ms, left_count, right_count) : 0;
}

JNI(jint, boardPoll)(JNIEnv *env, jclass type, jobject board, jdouble uptime_ms, jobject frame)
{
    kg_mobile_board_t *state = memory(env, board, sizeof(*state));
    uint8_t *frame_bytes = memory(env, frame, KG_LOG_FRAME_MAX);

    (void)type;
    return frame_bytes != NULL ? kg_mobile_board_poll(state, uptime_ms, frame_bytes) : 0;
}

JNI(void, boardDisconnect)(JNIEnv *env, jclass type, jobject board)
{
    kg_mobile_board_t *state = memory(env, board, sizeof(*state));

    (void)type;
    if (state != NULL) {
        kg_mobile_board_disconnect(state);
    }
}

/* -------------------------------------------------------------- the figures */

JNI(void, bodyInit)(JNIEnv *env, jclass type, jobject body)
{
    kg_mobile_body_t *body_state = memory(env, body, sizeof(*body_state));

    (void)type;
    if (body_state != NULL) {
        kg_mobile_body_init(body_state);
    }
}

JNI(void, bodyReset)(JNIEnv *env, jclass type, jobject body)
{
    kg_mobile_body_t *body_state = memory(env, body, sizeof(*body_state));

    (void)type;
    if (body_state != NULL) {
        kg_mobile_body_reset(body_state);
    }
}

JNI(void, bodySitting)(JNIEnv *env, jclass type, jobject body, jint sitting)
{
    kg_mobile_body_t *body_state = memory(env, body, sizeof(*body_state));

    (void)type;
    if (body_state != NULL) {
        kg_mobile_body_sitting(body_state, sitting);
    }
}

JNI(void, bodyUpdate)(JNIEnv *env, jclass type, jobject body, jdouble now_ms, jobject input,
                      jobject out)
{
    kg_mobile_body_t *body_state = memory(env, body, sizeof(*body_state));
    const double *input_values = doubles(env, input, KG_MOBILE_BODY_VALUES);
    double *out_values = doubles(env, out, KG_MOBILE_POSE_VALUES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_body_update(body_state, now_ms, input_values, out_values);
    }
}

JNI(void, figureUpdate)(JNIEnv *env, jclass type, jobject body, jdouble now_ms, jobject input)
{
    kg_mobile_body_t *body_state = memory(env, body, sizeof(*body_state));
    const double *input_values = doubles(env, input, KG_MOBILE_BODY_VALUES);

    (void)type;
    if (input_values != NULL) {
        kg_mobile_figure_update(body_state, now_ms, input_values);
    }
}

JNI(void, figureLayout)(JNIEnv *env, jclass type, jobject body, jobject view, jobject out)
{
    const kg_mobile_body_t *body_state = memory(env, body, sizeof(*body_state));
    const double *view_values = doubles(env, view, KG_MOBILE_VIEW_VALUES);
    double *out_values = doubles(env, out, KG_MOBILE_LAYOUT_VALUES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_figure_layout(body_state, view_values, out_values);
    }
}

JNI(jdouble, flexionDragged)(JNIEnv *env, jclass type, jdouble hip_x, jdouble hip_y, jdouble knee_x,
                             jdouble knee_y, jdouble x, jdouble y, jint sign)
{
    (void)env;
    (void)type;
    return kg_mobile_flexion_dragged(hip_x, hip_y, knee_x, knee_y, x, y, sign);
}

JNI(void, person)(JNIEnv *env, jclass type, jdouble left_deg, jdouble right_deg, jint near_side,
                  jint sitting, jdouble aspect, jobject out)
{
    double *out_values = doubles(env, out, KG_MOBILE_PERSON_VALUES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_person(left_deg, right_deg, near_side, sitting, aspect, out_values);
    }
}

/* ---------------------------------------------------------------- movements */

JNI(void, movementExample)(JNIEnv *env, jclass type, jobject movement)
{
    kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));

    (void)type;
    if (movement_state != NULL) {
        kg_mobile_movement_example(movement_state);
    }
}

JNI(jint, movementRead)(JNIEnv *env, jclass type, jobject movement, jobject text, jint length)
{
    kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    const uint8_t *text_bytes = memory(env, text, positive(length));

    (void)type;
    return text_bytes != NULL ? kg_mobile_movement_read(movement_state, text_bytes, length) : 0;
}

JNI(jint, movementWrite)(JNIEnv *env, jclass type, jobject movement, jobject out, jint capacity)
{
    const kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    uint8_t *out_bytes = memory(env, out, positive(capacity));

    (void)type;
    return out_bytes != NULL ? kg_mobile_movement_write(movement_state, out_bytes, capacity) : 0;
}

JNI(void, movementInfo)(JNIEnv *env, jclass type, jobject movement, jobject out)
{
    const kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    double *out_values = doubles(env, out, KG_MOBILE_INFO_VALUES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_movement_info(movement_state, out_values);
    }
}

JNI(jint, movementText)(JNIEnv *env, jclass type, jobject movement, jint which, jobject out,
                        jint capacity)
{
    const kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    uint8_t *out_bytes = memory(env, out, positive(capacity));

    (void)type;
    return out_bytes != NULL
               ? kg_mobile_movement_text(movement_state, which, out_bytes, capacity)
               : 0;
}

JNI(jint, movementSetText)(JNIEnv *env, jclass type, jobject movement, jobject text, jint length)
{
    kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    const uint8_t *text_bytes = memory(env, text, positive(length));

    (void)type;
    return text_bytes != NULL ? kg_mobile_movement_set_text(movement_state, text_bytes, length) : 0;
}

JNI(void, movementSetVersion)(JNIEnv *env, jclass type, jobject movement, jint version)
{
    kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));

    (void)type;
    if (movement_state != NULL) {
        kg_mobile_movement_set_version(movement_state, version);
    }
}

JNI(void, movementPose)(JNIEnv *env, jclass type, jobject movement, jdouble fraction, jobject out)
{
    const kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    double *out_values = doubles(env, out, KG_MOBILE_ANGLES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_movement_pose(movement_state, fraction, out_values);
    }
}

JNI(void, movementCurve)(JNIEnv *env, jclass type, jobject movement, jobject out)
{
    const kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    double *out_values = doubles(env, out, 4 * KG_MOVEMENT_POINTS);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_movement_curve(movement_state, out_values);
    }
}

JNI(jdouble, movementWorkSize)(JNIEnv *env, jclass type, jint count)
{
    (void)env;
    (void)type;
    return kg_mobile_movement_work_size(count);
}

JNI(jint, movementBuild)(JNIEnv *env, jclass type, jobject movement, jobject work, jobject samples,
                         jint count, jobject options, jobject text, jint text_length, jobject out)
{
    kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));
    uint8_t *work_bytes = memory(env, work, (size_t)kg_mobile_movement_work_size(count));
    const double *samples_values = doubles(env, samples, positive(count) * KG_MOBILE_SAMPLE_VALUES);
    const double *options_values = doubles(env, options, KG_MOBILE_BUILD_OPTIONS);
    const uint8_t *text_bytes = memory(env, text, positive(text_length));
    double *out_values = doubles(env, out, KG_MOBILE_BUILT_VALUES);

    (void)type;
    return out_values != NULL
               ? kg_mobile_movement_build(movement_state, work_bytes, samples_values, count,
                                           options_values, text_bytes, text_length, out_values)
               : 0;
}

JNI(jint, scorerInit)(JNIEnv *env, jclass type, jobject scorer, jobject movement)
{
    kg_mobile_scorer_t *scorer_state = memory(env, scorer, sizeof(*scorer_state));
    const kg_mobile_movement_t *movement_state = memory(env, movement, sizeof(*movement_state));

    (void)type;
    return movement_state != NULL ? kg_mobile_scorer_init(scorer_state, movement_state) : 0;
}

JNI(jint, scorerPush)(JNIEnv *env, jclass type, jobject scorer, jobject sample, jobject live)
{
    kg_mobile_scorer_t *scorer_state = memory(env, scorer, sizeof(*scorer_state));
    const double *sample_values = doubles(env, sample, KG_MOBILE_SAMPLE_VALUES);
    double *live_values = doubles(env, live, KG_MOBILE_LIVE_VALUES);

    (void)type;
    return live_values != NULL
               ? kg_mobile_scorer_push(scorer_state, sample_values, live_values)
               : 0;
}

JNI(jint, scorerFinish)(JNIEnv *env, jclass type, jobject scorer, jobject live)
{
    kg_mobile_scorer_t *scorer_state = memory(env, scorer, sizeof(*scorer_state));
    double *live_values = doubles(env, live, KG_MOBILE_LIVE_VALUES);

    (void)type;
    return live_values != NULL ? kg_mobile_scorer_finish(scorer_state, live_values) : 0;
}

JNI(void, scorerResult)(JNIEnv *env, jclass type, jobject scorer, jint total, jobject out)
{
    const kg_mobile_scorer_t *scorer_state = memory(env, scorer, sizeof(*scorer_state));
    double *out_values = doubles(env, out, KG_MOBILE_SCORE_VALUES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_scorer_result(scorer_state, total, out_values);
    }
}

/* ---------------------------------------------------------- a whole session */

JNI(jint, csvRead)(JNIEnv *env, jclass type, jobject text, jint length, jobject rows, jint capacity)
{
    const uint8_t *text_bytes = memory(env, text, positive(length));
    double *rows_values = doubles(env, rows, positive(capacity) * KG_MOBILE_ROW_VALUES);

    (void)type;
    return rows_values != NULL ? kg_mobile_csv_read(text_bytes, length, rows_values, capacity) : 0;
}

JNI(void, sessionSummary)(JNIEnv *env, jclass type, jobject rows, jint count, jobject work,
                          jobject out)
{
    const double *rows_values = doubles(env, rows, positive(count) * KG_MOBILE_ROW_VALUES);
    double *work_values = doubles(env, work, positive(count) * (KG_MOBILE_ROW_VALUES + 2));
    double *out_values = doubles(env, out, KG_MOBILE_SUMMARY_VALUES);

    (void)type;
    if (out_values != NULL) {
        kg_mobile_session_summary(rows_values, count, work_values, out_values);
    }
}
