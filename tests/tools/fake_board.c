/**
 * @file fake_board.c
 * @brief Simulated board and person (see fake_board.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#include <sys/wait.h>
#endif

#include "fake_board.h"

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "clock.h"
#include "console.h"
#include "kg/protocol.h"
#include "serial_port.h"

#define TIME_SCALE 10.0

/** What the shafts do after one press of Enter. */
typedef struct {
    int left;
    int right;
    int noise; /**< The tested encoder jumps by this for 8 s */
} move_t;

typedef struct {
    const char *port;
    bool bluetooth;
    const move_t *moves;
    size_t move_count;
    int lose_every;       /**< Every n-th packet is missing                */
    int damage_at;        /**< Number of a packet with a bit error         */
    int reboot_at;        /**< Number of the packet or line after a reboot */
    double interrupt_after; /**< Ctrl+C after so many seconds, 0 = never   */
    double unplug_after;
} board_t;

/* Enter is pressed: still, forward, back, marks, full turn, swings, cable. */
static const move_t GOOD[] = {
    { 0, 0, 1 }, { 5100, 0, 0 }, { -9900, 0, 0 }, { 0, 0, 0 }, { 20012, 0, 0 }, { -3, 1, 0 },
    { 0, 0, 1 },
    { 0, 0, 0 }, { 0, -4900, 0 }, { 0, 10050, 0 }, { 0, 0, 0 }, { 0, -19990, 0 }, { 0, 7, 0 },
    { 0, 0, 0 },
};
/* One channel missing, a loose cable, and the right encoder follows the left one. */
static const move_t BAD[] = {
    { 0, 0, 6 },     { 2500, 0, 0 },    { 5000, 0, 0 }, { 0, 0, 0 },     { 10010, 0, 0 },
    { -40, 120, 0 }, { 0, 0, 30 },      { 0, 0, 0 },    { 0, 100, 0 },   { 0, -100, 0 },
    { 0, 0, 0 },     { 0, -19400, 0 },  { 0, 300, 0 },  { 0, 0, 0 },
};
#define MOVES(list) list, sizeof(list) / sizeof(list[0])

static const board_t BOARDS[] = {
    { .port = "USB", .moves = MOVES(GOOD) },
    { .port = "BT", .bluetooth = true, .moves = MOVES(GOOD) },
    { .port = "USB_BAD", .moves = MOVES(BAD), .reboot_at = 100 },
    { .port = "BT_BAD", .bluetooth = true, .moves = MOVES(BAD), .lose_every = 10,
      .damage_at = 95, .reboot_at = 505 },
    { .port = "SILENT", .bluetooth = true, .interrupt_after = 1e9 },
    { .port = "LEAVES", .moves = GOOD, .move_count = 3 }, /* the input ends */
    { .port = "CTRL_C", .interrupt_after = 5.0 },
    { .port = "CTRL_C_BT", .bluetooth = true, .interrupt_after = 5.0, .lose_every = 10 },
    { .port = "UNPLUG", .unplug_after = 2.0 },
};

struct serial_port {
    const board_t *board;
    double start;
    int sent; /**< Packets or lines since the start, the missing ones included */
    bool streaming;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* guards the next five */
static const board_t *current;
static int counts[2] = { 1500, -800 };
static int noise[2];
static double noise_end;
static size_t enters;

/* ------------------------------------------------------------------- time */

double clock_seconds(void)
{
    struct timespec now;

    timespec_get(&now, TIME_UTC);
    return ((double)(now.tv_sec % 100000) + (double)now.tv_nsec / 1e9) * TIME_SCALE;
}

void clock_sleep(double seconds)
{
    const double real = seconds / TIME_SCALE;
    struct timespec pause;

    if (real > 0.0) {
        pause.tv_sec = (time_t)real;
        pause.tv_nsec = (long)((real - (double)pause.tv_sec) * 1e9);
        nanosleep(&pause, NULL);
    }
}

/* ----------------------------------------------------------------- person */

bool console_wait_enter(void)
{
    bool pressed;

    pthread_mutex_lock(&lock);
    pressed = current != NULL && enters < current->move_count;
    if (pressed) {
        const move_t *move = &current->moves[enters++];
        const int side = enters > 7 ? 1 : 0;

        counts[0] += move->left;
        counts[1] += move->right;
        noise[side] = move->noise;
        noise[1 - side] = 0;
        noise_end = clock_seconds() + 8.0;
    }
    pthread_mutex_unlock(&lock);
    clock_sleep(0.6); /* a few console lines */
    return pressed;
}

/* ------------------------------------------------------------------- port */

size_t serial_port_list(serial_port_info_t *out, size_t capacity)
{
    if (capacity < 2) {
        return 0;
    }
    strcpy(out[0].device, "OTHER");
    strcpy(out[0].description, "Bluetooth ba\xC4\x9Flant\xC4\xB1s\xC4\xB1");
    strcpy(out[1].device, "USB");
    strcpy(out[1].description, "Silicon Labs CP210x (USB)");
    return 2;
}

serial_port_t *serial_port_open(const char *name, int baud, int read_timeout_ms,
                                int write_timeout_ms, char *error, size_t error_size)
{
    static struct serial_port port;

    (void)read_timeout_ms;
    (void)write_timeout_ms;
    for (size_t i = 0; i < sizeof(BOARDS) / sizeof(BOARDS[0]); i++) {
        if (strcmp(BOARDS[i].port, name) == 0 && baud == 115200) {
            pthread_mutex_lock(&lock);
            current = &BOARDS[i];
            pthread_mutex_unlock(&lock);
            port = (struct serial_port){ &BOARDS[i], clock_seconds(), 0, !BOARDS[i].bluetooth };
            return &port;
        }
    }
    snprintf(error, error_size, "could not open port '%s': no such board", name);
    return NULL;
}

static int make_line(const serial_port_t *port, const int now[2], char *out, size_t capacity)
{
    if (port->sent == port->board->reboot_at && port->sent > 0) {
        return snprintf(out, capacity,
                        "\xFF\x80I (1) GONIO: Starting Knee Goniometer Firmware (Group 11)\r\n");
    }
    return snprintf(out, capacity,
                    "\x1b[0;32mI (%d) GONIO: LEFT  count=%6d angle=%7.2f deg | RIGHT count=%6d "
                    "angle=%7.2f deg | dropped=0\x1b[0m\r\n",
                    port->sent * 200, now[0], now[0] * 0.018, now[1], now[1] * 0.018);
}

static int make_packet(const serial_port_t *port, const int now[2], uint8_t *out)
{
    const board_t *b = port->board;
    const int restarted = b->reboot_at > 0 && port->sent >= b->reboot_at ? b->reboot_at : 0;
    /* The counter wraps around during the test. */
    const uint32_t seq = restarted > 0 ? (uint32_t)(port->sent - restarted)
                                       : UINT32_C(0xFFFFFF00) + (uint32_t)port->sent;
    const kg_packet_t packet = { seq, (uint32_t)port->sent * 20, now[0], now[1],
                                 (float)now[0] * 0.018f, (float)now[1] * 0.018f };

    kg_packet_encode(&packet, out);
    if (port->sent == b->damage_at && port->sent > 0) {
        out[12] ^= 0x10;
    }
    return b->lose_every > 0 && port->sent % b->lose_every == b->lose_every - 1 ? 0
                                                                                : PACKET_SIZE;
}

int serial_port_read(serial_port_t *port, void *out, size_t capacity)
{
    const board_t *b = port->board;
    const double period = b->bluetooth ? 0.02 : 0.2;
    double wait = port->start + (port->sent + 1) * period - clock_seconds();
    int now[2];

    if (b->interrupt_after > 0.0 && clock_seconds() - port->start > b->interrupt_after) {
        console_interrupt();
    }
    if (b->unplug_after > 0.0 && clock_seconds() - port->start > b->unplug_after) {
        return -1;
    }
    clock_sleep(wait < 0.1 ? wait : 0.1);
    pthread_mutex_lock(&lock);
    if (wait > 0.1 || !port->streaming || b->interrupt_after == 1e9) {
        pthread_mutex_unlock(&lock);
        return 0;
    }
    port->sent++;
    for (int i = 0; i < 2; i++) {
        now[i] = counts[i] + (port->sent % 2 == 0 && clock_seconds() < noise_end ? noise[i] : 0);
    }
    pthread_mutex_unlock(&lock);
    return b->bluetooth ? make_packet(port, now, out) : make_line(port, now, out, capacity);
}

bool serial_port_write(serial_port_t *port, const void *data, size_t length, char *error,
                       size_t error_size)
{
    (void)error;
    (void)error_size;
    pthread_mutex_lock(&lock);
    if (memcmp(data, "S", 1) == 0) {
        port->streaming = true;
        port->start = clock_seconds();
    }
    pthread_mutex_unlock(&lock);
    fprintf(stderr, "[board] received %.*s\n", (int)length, (const char *)data);
    return true;
}

void serial_port_close(serial_port_t *port)
{
    if (port != NULL) {
        fprintf(stderr, "[board] closed\n");
    }
}

/* ------------------------------------------------------------- run a tool */

void read_text(const char *path, char *out, size_t capacity)
{
    FILE *file = fopen(path, "rb");

    out[0] = '\0';
    if (file != NULL) {
        out[fread(out, 1, capacity - 1, file)] = '\0';
        fclose(file);
    }
}

struct tool_run {
    pthread_t thread;
    char command[1024];
    char path[512];
    int code;
    char output[1 << 17];
};

static void *run_command(void *argument)
{
    tool_run_t *run = argument;

    run->code = system(run->command);
    return NULL;
}

tool_run_t *tool_start(const char *program, const char *arguments)
{
    static int number = 0;
    tool_run_t *run = calloc(1, sizeof(*run));

    if (run == NULL) {
        exit(1);
    }
    snprintf(run->path, sizeof(run->path), "%s.%d.txt", program, ++number);
#ifdef _WIN32 /* cmd removes the outer pair of quotes */
    snprintf(run->command, sizeof(run->command), "\"\"%s\" %s > \"%s\" 2>&1\"", program,
             arguments, run->path);
#else
    snprintf(run->command, sizeof(run->command), "\"%s\" %s > \"%s\" 2>&1", program, arguments,
             run->path);
#endif
    if (pthread_create(&run->thread, NULL, run_command, run) != 0) {
        exit(1);
    }
    return run;
}

const char *tool_finish(tool_run_t *run, int *exit_code)
{
    char *to = run->output;

    pthread_join(run->thread, NULL);
    read_text(run->path, run->output, sizeof(run->output));
    remove(run->path);
    for (const char *from = run->output; *from != '\0'; from++) {
        if (from[0] != '\r' || from[1] != '\n') {
            *to++ = *from;
        }
    }
    *to = '\0';
#ifdef _WIN32
    *exit_code = run->code;
#else
    *exit_code = WIFEXITED(run->code) ? WEXITSTATUS(run->code) : -1;
#endif
    return run->output;
}
