/**
 * @file bench_reader.c
 * @brief Background reader of the bench test (see bench_reader.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "bench_reader.h"

#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clock.h"
#include "console.h"
#include "kg/protocol.h"
#include "line_buffer.h"
#include "serial_port.h"
#include "tool_util.h"

#define BOOT_MESSAGE "Starting Knee Goniometer Firmware"
#define READ_SIZE 512

struct bench_reader {
    bool bluetooth;
    serial_port_t *port;
    double start;
    pthread_t thread;
    atomic_bool stop;

    /* Only the reading thread uses these. */
    FILE *log;
    line_buffer_t line;
    bool has_seq;
    uint32_t last_seq;

    pthread_mutex_t lock; /* guards everything below */
    kg_stream_decoder_t decoder;
    bench_sample_t *samples;
    size_t count;
    size_t capacity;
    uint64_t lost;
    int reboots;
};

/** Needs the lock. */
static bool add_sample(bench_reader_t *r, const bench_sample_t *sample)
{
    if (r->count == r->capacity) {
        const size_t capacity = r->capacity > 0 ? 2 * r->capacity : 1024;
        bench_sample_t *larger = realloc(r->samples, capacity * sizeof(*larger));

        if (larger == NULL) {
            return false;
        }
        r->samples = larger;
        r->capacity = capacity;
    }
    r->samples[r->count++] = *sample;
    return true;
}

static bool on_line(bench_reader_t *r, double t)
{
    bench_sample_t sample;
    char row[256];
    bool added;

    for (size_t i = 0; i < r->line.length; i++) {
        if (r->line.text[i] == '\0') {
            r->line.text[i] = '\x01'; /* noise must not end the line early */
        }
    }
    if (strstr(r->line.text, BOOT_MESSAGE) != NULL) {
        pthread_mutex_lock(&r->lock);
        r->reboots++;
        pthread_mutex_unlock(&r->lock);
    }
    if (!bench_parse_line(r->line.text, &sample)) {
        return true;
    }
    sample.t = t;
    pthread_mutex_lock(&r->lock);
    added = add_sample(r, &sample);
    pthread_mutex_unlock(&r->lock);
    if (r->log != NULL && bench_csv_row(&sample, row, sizeof(row))) {
        fprintf(r->log, "%s\r\n", row);
    }
    return added;
}

/** An angle with three decimals; the C library may write "-nan". */
static const char *angle_text(float angle, char *out, size_t capacity)
{
    snprintf(out, capacity, isnan(angle) ? "nan" : "%.3f", (double)angle);
    return out;
}

/** Needs the lock. */
static bool on_packet(bench_reader_t *r, const kg_packet_t *p, double t)
{
    const bench_sample_t sample = { t, p->left_count, p->right_count, (double)p->left_angle,
                                    (double)p->right_angle, 0 };
    const uint32_t gap = p->seq - r->last_seq; /* the counter wraps around */

    if (r->has_seq) {
        if (gap == 0 || gap > UINT32_C(0x80000000)) {
            r->reboots++;
        } else {
            r->lost += gap - 1;
        }
    }
    r->has_seq = true;
    r->last_seq = p->seq;
    if (r->log != NULL) {
        char left[64], right[64];

        fprintf(r->log, "%.3f,%" PRIu32 ",%" PRId32 ",%" PRId32 ",%s,%s\r\n", t, p->seq,
                p->left_count, p->right_count, angle_text(p->left_angle, left, sizeof(left)),
                angle_text(p->right_angle, right, sizeof(right)));
    }
    return add_sample(r, &sample);
}

static bool on_packets(bench_reader_t *r, const uint8_t *data, size_t length, double t)
{
    kg_packet_t packets[READ_SIZE / PACKET_SIZE + 1];
    size_t used, count;
    bool added = true;

    pthread_mutex_lock(&r->lock);
    count = kg_stream_decoder_feed(&r->decoder, data, length, packets,
                                   sizeof(packets) / sizeof(packets[0]), &used);
    for (size_t i = 0; i < count; i++) {
        added = on_packet(r, &packets[i], t) && added;
    }
    pthread_mutex_unlock(&r->lock);
    return added;
}

static void *read_loop(void *argument)
{
    bench_reader_t *r = argument;
    uint8_t data[READ_SIZE];
    bool going_on = true;

    while (going_on && !atomic_load(&r->stop)) {
        const int length = serial_port_read(r->port, data, sizeof(data));
        const double t = bench_reader_now(r);

        if (length < 0) {
            break; /* the board was unplugged: the readings stand still */
        }
        if (r->bluetooth) {
            going_on = on_packets(r, data, (size_t)length, t);
            continue;
        }
        for (int i = 0; i < length; i++) {
            if (line_buffer_add(&r->line, (char)data[i])) {
                going_on = on_line(r, t) && going_on;
                r->line.length = 0;
            }
        }
    }
    return NULL;
}

/** Everything except the thread. */
static void release(bench_reader_t *r)
{
    serial_port_close(r->port);
    if (r->log != NULL) {
        fclose(r->log);
    }
    pthread_mutex_destroy(&r->lock);
    free(r->samples);
    free(r);
}

bench_reader_t *bench_reader_open(const char *port, bool bluetooth, int baud,
                                  const char *log_path, char *error, size_t error_size)
{
    bench_reader_t *r = calloc(1, sizeof(*r));

    if (r == NULL) {
        snprintf(error, error_size, "out of memory");
        return NULL;
    }
    r->bluetooth = bluetooth;
    pthread_mutex_init(&r->lock, NULL);
    kg_stream_decoder_reset(&r->decoder);
    r->port = bluetooth ? serial_port_open(port, 115200, 100, 2000, error, error_size)
                        : serial_port_open(port, baud, 200, 2000, error, error_size);
    if (r->port == NULL) {
        release(r);
        return NULL;
    }
    if (log_path != NULL) {
        r->log = tool_fopen(log_path, "wb");
        if (r->log == NULL) {
            snprintf(error, error_size, "cannot write '%s'", log_path);
            release(r);
            return NULL;
        }
        fputs(bluetooth ? "t_s,seq,left_count,right_count,left_deg,right_deg\r\n"
                        : "t_s,left_count,right_count,left_deg,right_deg,dropped\r\n",
              r->log);
    }
    r->start = clock_seconds();
    if (pthread_create(&r->thread, NULL, read_loop, r) != 0) {
        snprintf(error, error_size, "cannot start a thread");
        release(r);
        return NULL;
    }
    if (bluetooth) {
        bool sent = serial_port_write(r->port, "S", 1, error, error_size);

        clock_sleep(0.3);
        if (!sent || !serial_port_write(r->port, "Z", 1, error, error_size)) {
            bench_reader_close(r);
            return NULL;
        }
    }
    return r;
}

bool bench_reader_latest(bench_reader_t *r, bench_sample_t *out)
{
    bool found;

    pthread_mutex_lock(&r->lock);
    found = r->count > 0;
    if (found) {
        *out = r->samples[r->count - 1];
    }
    pthread_mutex_unlock(&r->lock);
    return found;
}

double bench_reader_now(const bench_reader_t *r)
{
    return clock_seconds() - r->start;
}

bench_range_t bench_reader_since(bench_reader_t *r, double t, bool left)
{
    bench_range_t range = { 0 };

    pthread_mutex_lock(&r->lock);
    for (size_t i = r->count; i > 0 && r->samples[i - 1].t >= t; i--) {
        bench_range_add(&range, left ? r->samples[i - 1].left : r->samples[i - 1].right);
    }
    pthread_mutex_unlock(&r->lock);
    return range;
}

bench_link_t bench_reader_link(bench_reader_t *r)
{
    bench_link_t link;

    pthread_mutex_lock(&r->lock);
    link = (bench_link_t){ r->count, r->lost, r->decoder.crc_errors, r->reboots };
    pthread_mutex_unlock(&r->lock);
    return link;
}

void bench_reader_close(bench_reader_t *r)
{
    if (r->bluetooth) {
        char ignored[256];

        serial_port_write(r->port, "P", 1, ignored, sizeof(ignored));
    }
    atomic_store(&r->stop, true);
    pthread_join(r->thread, NULL);
    release(r);
}
