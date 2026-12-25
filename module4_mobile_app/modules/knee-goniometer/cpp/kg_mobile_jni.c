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
