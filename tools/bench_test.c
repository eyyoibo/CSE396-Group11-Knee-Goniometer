/**
 * @file bench_test.c
 * @brief Module 1 bench test: guided encoder test with a real ESP32.
 *
 * Walks through the hardware checks in a terminal and grades every step PASS /
 * WARN / FAIL. Two links:
 *
 *   USB (--port COM7): the firmware's console lines, 5 per second.
 *   Bluetooth (--bluetooth COM6, the paired ESP32's *Outgoing* port): the
 *   28-byte packets, 50 per second; also grades packet rate, loss and CRC errors.
 *
 * Steps per encoder: still, direction, one full turn = 20000 counts, return to
 * the mark after ten swings, crosstalk (both encoders only), cable. Each step
 * measures the change from its start, so the power-up position does not matter.
 *
 *     bench_test --port COM7
 *     bench_test --bluetooth COM6 --side both
 *     bench_test --port COM7 --live       angles only
 *     bench_test --list
 *
 * Close any other serial monitor on the port first.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "bench_grade.h"
#include "bench_reader.h"
#include "clock.h"
#include "console.h"
#include "options.h"
#include "serial_port.h"

#define RESULTS_MAX 24

typedef struct {
    bench_reader_t *reader;
    bool bluetooth;
    bench_result_t results[RESULTS_MAX];
    size_t count;
} bench_t;

/* ---------------------------------------------------------------- helpers */

/** The next result, named by @p first and @p second. */
static bench_result_t *new_result(bench_t *bench, const char *first, const char *second)
{
    bench_result_t *result = &bench->results[bench->count++];

    snprintf(result->name, sizeof(result->name), "%s%s", first, second);
    return result;
}

static void print_result(const char *label, const bench_result_t *result)
{
    printf("  %s: %s - %s\n", label, bench_grade_name(result->grade), result->detail);
}

/** Newest count of one encoder; false if nothing has arrived. */
static bool latest_count(bench_t *bench, bool left, int32_t *out)
{
    bench_sample_t sample;

    if (!bench_reader_latest(bench->reader, &sample)) {
        return false;
    }
    *out = left ? sample.left : sample.right;
    return true;
}

static void print_change(const char *side, int64_t change)
{
    printf("\r    %-5s %+7" PRId64 " counts  %+8.2f deg   ", side, change,
           (double)change * BENCH_DEG_PER_COUNT);
    fflush(stdout);
}

/* The steps return false when the user stops the test (Ctrl+C). */

enum { WAITING, PRESSED, ENDED };

static void *watch_enter(void *state)
{
    atomic_store((atomic_int *)state, console_wait_enter() ? PRESSED : ENDED);
    return NULL;
}

/**
 * Waits for Enter in a second thread, because on Windows Ctrl+C does not end the
 * wait itself. Meanwhile it shows the change of a count if @p start is given.
 */
static bool until_enter(bench_t *bench, bool left, const int32_t *start)
{
    static atomic_int enter; /* outlives this call if the test is stopped */
    pthread_t thread;
    int32_t count;

    fflush(stdout);
    atomic_store(&enter, WAITING);
    if (pthread_create(&thread, NULL, watch_enter, &enter) != 0) {
        return false;
    }
    while (atomic_load(&enter) == WAITING) {
        if (start != NULL && latest_count(bench, left, &count)) {
            print_change(left ? "left" : "right", (int64_t)count - *start);
        }
        if (!console_sleep(0.1)) {
            pthread_detach(thread); /* may still wait for the Enter key */
            return false;
        }
    }
    pthread_join(thread, NULL);
    return atomic_load(&enter) == PRESSED;
}

static bool wait_enter(const char *format, const char *side)
{
    printf("\n  ");
    printf(format, side);
    printf("\n  Press Enter when ready... ");
    return until_enter(NULL, false, NULL);
}

/** Shows the count for @p seconds and collects the values seen. */
static bool watch(bench_t *bench, bool left, double seconds, bench_range_t *range)
{
    const char *side = left ? "left" : "right";
    const double end = clock_seconds() + seconds;
    int32_t start = 0, count;
    bool going_on = true;

    *range = (bench_range_t){ 0 };
    latest_count(bench, left, &start);
    while (going_on && clock_seconds() < end) {
        if (latest_count(bench, left, &count)) {
            bench_range_add(range, count);
            print_change(side, (int64_t)count - start);
        }
        going_on = console_sleep(0.1);
    }
    printf("\n");
    return going_on;
}

/** Live display while the user moves the shaft; the change goes to @p delta. */
static bool track_until_enter(bench_t *bench, bool left, const char *format, int64_t *delta)
{
    int32_t start = 0, count = 0;

    latest_count(bench, left, &start);
    printf("\n  ");
    printf(format, left ? "left" : "right");
    printf("\n  Press Enter when done.\n");
    if (!until_enter(bench, left, &start) || !console_sleep(0.3)) { /* one more console line */
        return false;
    }
    printf("\n");
    *delta = latest_count(bench, left, &count) ? (int64_t)count - start : 0;
    return true;
}

/* ------------------------------------------------------------------ steps */

/** Rate of the link; false also when nothing arrives. */
static bool step_link(bench_t *bench, bool *data)
{
    bench_result_t *result;
    size_t n;
    double t0;

    *data = false;
    if (!console_sleep(1.0)) { /* let the stream start */
        return false;
    }
    t0 = bench_reader_now(bench->reader);
    if (!console_sleep(3.0)) {
        return false;
    }
    n = bench_reader_since(bench->reader, t0, true).n;
    result = new_result(bench, "Link", "");
    bench_grade_link(result, (double)n / 3.0, bench->bluetooth ? 50.0 : 5.0,
                     bench->bluetooth ? "packets/s" : "console lines/s");
    printf("\n[1] Link: %s - %s\n", bench_grade_name(result->grade), result->detail);
    if (n == 0) {
        printf("    No data. Wrong port (USB: CP210x port; Bluetooth: the paired ESP32's\n"
               "    Outgoing port), firmware not flashed, or another program holds the port.\n");
    }
    *data = n > 0;
    return true;
}

static bool step_still(bench_t *bench, bool left, const char *side)
{
    bench_range_t range;
    bench_result_t *result;

    if (!wait_enter("Do not touch the %s shaft or its cable for 10 s.", side)
        || !watch(bench, left, 10.0, &range)) {
        return false;
    }
    result = new_result(bench, side, " still");
    bench_grade_still(result, &range);
    print_result("Still", result);
    return true;
}

static bool step_direction(bench_t *bench, bool left, const char *side)
{
    int64_t forward, backward;
    bench_result_t *result;

    if (!track_until_enter(bench, left,
                           "Turn the %s shaft about a QUARTER TURN one way (forward).", &forward)
        || !track_until_enter(bench, left,
                              "Now turn it back the OTHER way, past the start, about half a "
                              "turn.", &backward)) {
        return false;
    }
    result = new_result(bench, side, " direction");
    bench_grade_direction(result, forward, backward);
    print_result("Direction", result);
    return true;
}

static bool step_full_turn(bench_t *bench, bool left, const char *side)
{
    int64_t delta;
    bench_result_t *result;

    if (!wait_enter("Put a mark on the %s shaft and a matching mark on the body. Line them up.",
                    side)
        || !track_until_enter(bench, left,
                              "Turn EXACTLY one full revolution in one direction, back to the "
                              "mark.", &delta)) {
        return false;
    }
    result = new_result(bench, side, " full turn");
    bench_grade_full_turn(result, delta);
    print_result("Full turn", result);
    return true;
}

/** Ten swings back to the mark; meanwhile the other encoder must stay still. */
static bool step_return(bench_t *bench, bool left, const char *side, bool both)
{
    const char *other = left ? "right" : "left";
    bench_sample_t before;
    const bool has_before = bench_reader_latest(bench->reader, &before);
    bench_result_t *result;
    int64_t delta;

    if (!track_until_enter(bench, left,
                           "Line up the marks. Swing the shaft back and forth 10 times "
                           "(various speeds), then stop exactly on the mark.", &delta)) {
        return false;
    }
    result = new_result(bench, side, " return to mark");
    bench_grade_return(result, delta);
    print_result("Return", result);
    if (both && has_before) {
        const bench_range_t range = bench_reader_since(bench->reader, before.t, !left);
        char what[32], name[32];

        snprintf(name, sizeof(name), " -> %s crosstalk", other);
        snprintf(what, sizeof(what), "%s encoder", other);
        result = new_result(bench, side, name);
        bench_grade_quiet(result, bench_range_spread(&range), what);
        print_result("Crosstalk", result);
    }
    return true;
}

static bool step_cable(bench_t *bench, bool left, const char *side)
{
    bench_range_t range;
    bench_result_t *result;

    if (!wait_enter("Next: wiggle and bend the %s encoder CABLE for 10 s (near the connector "
                    "and the breadboard) WITHOUT turning the shaft.", side)
        || !watch(bench, left, 10.0, &range)) {
        return false;
    }
    result = new_result(bench, side, " cable wiggle");
    bench_grade_quiet(result, range.n > 0 ? bench_range_spread(&range) : 999, "count");
    print_result("Cable", result);
    return true;
}

static void grade_connection(bench_t *bench)
{
    const bench_link_t link = bench_reader_link(bench->reader);
    bench_result_t *result;

    if (bench->bluetooth) {
        bench_grade_loss(new_result(bench, "Lost packets", ""), link.received, link.lost);
        bench_grade_crc(new_result(bench, "CRC errors", ""), link.crc_errors);
    }
    result = new_result(bench, "Reboots", "");
    result->grade = link.reboots > 0 ? BENCH_FAIL : BENCH_PASS;
    if (link.reboots > 0) {
        snprintf(result->detail, sizeof(result->detail), "ESP32 restarted %d time(s)",
                 link.reboots);
    } else {
        snprintf(result->detail, sizeof(result->detail), "none during the test");
    }
}

static bool run_steps(bench_t *bench, bool test_left, bool test_right)
{
    const bool both = test_left && test_right;
    bool data;

    if (!step_link(bench, &data)) {
        return false;
    }
    if (!data) {
        return true;
    }
    for (int i = 0; i < 2; i++) {
        const bool left = i == 0;
        const char *side = left ? "left" : "right";

        if (left ? !test_left : !test_right) {
            continue;
        }
        printf("\n========== %s ENCODER ==========\n", left ? "LEFT" : "RIGHT");
        if (!step_still(bench, left, side) || !step_direction(bench, left, side)
            || !step_full_turn(bench, left, side) || !step_return(bench, left, side, both)
            || !step_cable(bench, left, side)) {
            return false;
        }
    }
    grade_connection(bench);
    return true;
}

/* ----------------------------------------------------------------- output */

static int print_summary(const bench_t *bench)
{
    int counts[3] = { 0 };
    int width = 0;

    for (size_t i = 0; i < bench->count; i++) {
        const int length = (int)strlen(bench->results[i].name);

        width = length > width ? length : width;
        counts[bench->results[i].grade]++;
    }
    printf("\n================ SUMMARY ================\n");
    for (size_t i = 0; i < bench->count; i++) {
        const bench_result_t *r = &bench->results[i];

        printf("  %-*s  %-4s  %s\n", width, r->name, bench_grade_name(r->grade), r->detail);
    }
    printf("\n  PASS %d   WARN %d   FAIL %d\n", counts[BENCH_PASS], counts[BENCH_WARN],
           counts[BENCH_FAIL]);
    if (counts[BENCH_FAIL] > 0) {
        printf("  Hints: no counts -> check signal wires and REF (1.5-1.8 V); "
               "half counts -> one channel missing;\n"
               "  noise / cable fails -> loose jumpers, keep cables away from the "
               "MT3608, add 100 nF REF-GND.\n");
    }
    return counts[BENCH_FAIL] > 0 ? 1 : 0;
}

/** Both encoders on one updating line until Ctrl+C; no steps, no grading. */
static void live_view(bench_t *bench)
{
    const double start = bench_reader_now(bench->reader);
    bench_sample_t s;
    bench_link_t link;

    printf("Live view - both encoders. Ctrl+C to stop.\n\n");
    do {
        if (!bench_reader_latest(bench->reader, &s)) {
            printf("\r  waiting for data...");
        } else {
            const double now = bench_reader_now(bench->reader);
            const size_t recent = bench_reader_since(bench->reader, now - 2.0, true).n;

            printf("\r  LEFT %+8.2f deg (%+7" PRId32 ")   RIGHT %+8.2f deg (%+7" PRId32
                   ")   %5.1f Hz",
                   s.left_deg, s.left, s.right_deg, s.right,
                   now - start > 2.0 ? (double)recent / 2.0 : 0.0);
            if (bench->bluetooth) {
                link = bench_reader_link(bench->reader);
                printf("  lost %" PRIu64, link.lost);
            }
            printf("   ");
        }
        fflush(stdout);
    } while (console_sleep(0.1));
    printf("\nStopped.\n");
    link = bench_reader_link(bench->reader);
    if (link.reboots > 0) {
        printf("Note: the ESP32 restarted %d time(s) during the view.\n", link.reboots);
    }
}

int main(int argc, char **argv)
{
    static const char *const SIDES[] = { "left", "right", "both", NULL };
    const char *port = "", *bluetooth = "", *side = "left", *log = "module1_bench_log.csv";
    int baud = 115200;
    bool list = false, live = false, finished;
    const option_t options[] = {
        { "--port", OPTION_TEXT, &port, "PORT",
          "USB serial port, e.g. COM7 (auto-detected if omitted)", NULL, false },
        { "--bluetooth", OPTION_TEXT, &bluetooth, "PORT",
          "test over Bluetooth instead: the ESP32's Outgoing SPP port, e.g. COM6", NULL, false },
        { "--baud", OPTION_INT, &baud, "BAUD", "bit rate of the USB console (default 115200)",
          NULL, false },
        { "--side", OPTION_TEXT, &side, "SIDE",
          "encoder(s) to test: left, right or both (default: left)", SIDES, false },
        { "--log", OPTION_TEXT, &log, "FILE",
          "CSV of every reading (default module1_bench_log.csv, '' to disable)", NULL, false },
        { "--list", OPTION_FLAG, &list, NULL, "list serial ports and exit", NULL, false },
        { "--live", OPTION_FLAG, &live, NULL,
          "just show both angles live (no guided steps); Ctrl+C to stop", NULL, false },
    };
    const option_table_t table = { "bench_test",
                                   "Guided Module 1 encoder bench test (USB console or Bluetooth)",
                                   options, sizeof(options) / sizeof(options[0]) };
    static serial_port_info_t ports[SERIAL_PORTS_MAX];
    static bench_t bench;
    char error[512];
    size_t port_count;
    int code;

    console_start(&argc, &argv);
    code = options_parse(&table, argc, argv);
    if (code >= 0) {
        return code;
    }
    port_count = serial_port_list(ports, SERIAL_PORTS_MAX);
    if (list) {
        for (size_t i = 0; i < port_count; i++) {
            printf("%-10s %s\n", ports[i].device, ports[i].description);
        }
        return 0;
    }
    bench.bluetooth = bluetooth[0] != '\0';
    if (bench.bluetooth) {
        port = bluetooth;
        printf("Module 1 bench test over Bluetooth on %s.\n"
               "ESP32 powered (battery OR USB, not both), paired, and not connected to\n"
               "another app (close the Module 2 window / phone app first).\n"
               "Opening %s (Bluetooth can take up to ~10 s)...\n", port, port);
    } else {
        port = port[0] != '\0' ? port : serial_port_pick(ports, port_count);
        if (port == NULL) {
            printf("Could not pick a port automatically; pass --port (see --list).\n");
            return 1;
        }
        printf("Module 1 bench test on %s (USB console). Battery switch OFF.\n", port);
    }
    fflush(stdout);
    bench.reader = bench_reader_open(port, bench.bluetooth, baud, log[0] != '\0' ? log : NULL,
                                     error, sizeof(error));
    if (bench.reader == NULL) {
        printf("Could not open the port: %s\nClose any other program using it first.\n", error);
        return 1;
    }
    if (live) {
        live_view(&bench);
        bench_reader_close(bench.reader);
        return 0;
    }
    finished = run_steps(&bench, strcmp(side, "right") != 0, strcmp(side, "left") != 0);
    if (!finished) {
        printf("\nStopped.\n");
    }
    bench_reader_close(bench.reader);
    if (!finished) {
        return 1;
    }
    code = print_summary(&bench);
    if (log[0] != '\0') {
        printf("\n  Raw readings saved to %s\n", log);
    }
    return code;
}
