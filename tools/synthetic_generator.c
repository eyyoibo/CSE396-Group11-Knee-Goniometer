/**
 * @file synthetic_generator.c
 * @brief Sends the telemetry packets of a synthetic squat, so the desktop app
 * can be tried without a board.
 *
 *     synthetic_generator --port COM_VIRTUAL --hz 50
 *     synthetic_generator --tcp 127.0.0.1:9000 --hz 50
 *
 * --port needs a virtual serial port pair. --tcp serves one client at a time.
 * Stop with Ctrl+C.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <winsock2.h>
/* ws2tcpip.h needs winsock2.h first */
#include <ws2tcpip.h>
typedef SOCKET socket_t;
#define close_socket closesocket
#define socket_error() WSAGetLastError()
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int socket_t;
#define INVALID_SOCKET (-1)
#define close_socket close
#define socket_error() errno
#endif

#include "clock.h"
#include "console.h"
#include "kg/protocol.h"
#include "kg/synthetic.h"
#include "options.h"
#include "serial_port.h"

#define TAG "[SyntheticDataGenerator] "

typedef struct {
    kg_synthetic_t squat;
    int hz;
    uint32_t seq;
    double start;
} generator_t;

/** Sends one packet; false ends the stream. */
typedef bool (*send_t)(void *target, const uint8_t *data, size_t length);

/** Sends packets at a steady rate until Ctrl+C or until @p send fails. */
static void stream(generator_t *g, send_t send_packet, void *target)
{
    const double period = 1.0 / g->hz;
    double next = clock_seconds();

    while (console_sleep(next - clock_seconds())) {
        uint8_t frame[PACKET_SIZE];
        kg_packet_t packet;
        double now;

        kg_synthetic_packet(&g->squat, g->seq, clock_seconds() - g->start, &packet);
        kg_packet_encode(&packet, frame);
        if (!send_packet(target, frame, sizeof(frame))) {
            return;
        }
        g->seq++;
        now = clock_seconds();
        do {
            next += period; /* skips the packets a stalled link has missed */
        } while (next <= now);
    }
}

/* ----------------------------------------------------------------- serial */

typedef struct {
    serial_port_t *port;
    char error[512];
} serial_target_t;

static bool send_serial(void *target, const uint8_t *data, size_t length)
{
    serial_target_t *t = target;

    return serial_port_write(t->port, data, length, t->error, sizeof(t->error));
}

static int run_serial(generator_t *g, const char *name)
{
    serial_target_t target = { 0 };

    target.port = serial_port_open(name, 115200, 1000, 0, target.error, sizeof(target.error));
    if (target.port != NULL) {
        stream(g, send_serial, &target);
        serial_port_close(target.port);
    }
    if (!console_interrupted()) {
        fprintf(stderr, TAG "%s\n", target.error);
        return 1;
    }
    printf("\n" TAG "Serial streaming stopped.\n");
    return 0;
}

/* -------------------------------------------------------------------- TCP */

/** Waits until the socket can be used; false after Ctrl+C. */
static bool wait_ready(socket_t s, bool to_write)
{
    while (!console_interrupted()) {
        struct timeval timeout = { 0, 100000 };
        fd_set sockets;

        FD_ZERO(&sockets);
        FD_SET(s, &sockets);
        if (select((int)s + 1, to_write ? NULL : &sockets, to_write ? &sockets : NULL, NULL,
                   &timeout) > 0) {
            return true;
        }
    }
    return false;
}

static bool send_tcp(void *target, const uint8_t *data, size_t length)
{
    const socket_t client = *(const socket_t *)target;

    while (length > 0) {
        int count;

        if (!wait_ready(client, true)) {
            return false;
        }
        count = (int)send(client, (const char *)data, (int)length, 0);
        if (count <= 0) {
            return false;
        }
        data += count;
        length -= (size_t)count;
    }
    return true;
}

/** A listening socket, or INVALID_SOCKET with the reason on stderr. */
static socket_t listen_on(const char *host, const char *port)
{
    const struct addrinfo wanted = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM };
    struct addrinfo *address = NULL;
    const int on = 1;
    const int code = getaddrinfo(host, port, &wanted, &address);
    socket_t s;

    if (code != 0) {
        fprintf(stderr, TAG "Unknown host '%s' (error %d)\n", host, code);
        return INVALID_SOCKET;
    }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s != INVALID_SOCKET) {
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof(on));
        if (bind(s, address->ai_addr, (int)address->ai_addrlen) != 0 || listen(s, 1) != 0) {
            fprintf(stderr, TAG "Cannot listen on %s:%s (error %d)\n", host, port,
                    socket_error());
            close_socket(s);
            s = INVALID_SOCKET;
        }
    }
    freeaddrinfo(address);
    return s;
}

static int run_tcp(generator_t *g, const char *host, const char *port)
{
    const socket_t server = listen_on(host, port);

    if (server == INVALID_SOCKET) {
        return 1;
    }
    printf(TAG "Listening on %s:%s\n", host, port);
    fflush(stdout);
    while (wait_ready(server, false)) {
        struct sockaddr_in from = { 0 };
        socklen_t size = sizeof(from);
        socket_t client = accept(server, (struct sockaddr *)&from, &size);
        char text[INET_ADDRSTRLEN] = "";

        if (client == INVALID_SOCKET) {
            continue;
        }
        inet_ntop(AF_INET, &from.sin_addr, text, sizeof(text));
        printf(TAG "Client connected: ('%s', %d)\n", text, ntohs(from.sin_port));
        fflush(stdout);
        stream(g, send_tcp, &client);
        close_socket(client);
        if (!console_interrupted()) {
            printf(TAG "Client disconnected.\n");
            fflush(stdout);
        }
    }
    close_socket(server);
    printf("\n" TAG "TCP streaming stopped.\n");
    return 0;
}

/* ------------------------------------------------------------------- main */

/** What is wrong with the settings, or NULL. */
static const char *config_error(int hz, const kg_synthetic_config_t *config)
{
    if (hz <= 0) {
        return "output_hz must be greater than zero";
    }
    if (config->motion_hz < 0.0) {
        return "motion_freq cannot be negative";
    }
    if (config->noise_deg < 0.0) {
        return "noise_std cannot be negative";
    }
    return config->min_angle_deg > config->max_angle_deg ? "min_angle cannot exceed max_angle"
                                                         : NULL;
}

int main(int argc, char **argv)
{
    generator_t g = { .hz = 50 };
    kg_synthetic_config_t config;
    const char *port = NULL, *tcp = NULL, *problem, *separator;
    const option_t options[] = {
        { "--port", OPTION_TEXT, &port, "PORT", "serial port name (e.g. COM3 or /dev/ttyUSB0)",
          NULL, true },
        { "--tcp", OPTION_TEXT, &tcp, "HOST:PORT", "TCP server address (e.g. 127.0.0.1:9000)",
          NULL, true },
        { "--hz", OPTION_INT, &g.hz, "HZ", "packet rate in Hz (default: 50)", NULL, false },
        { "--motion-freq", OPTION_NUMBER, &config.motion_hz, "HZ",
          "squat cycle frequency in Hz (default: 0.5)", NULL, false },
        { "--noise", OPTION_NUMBER, &config.noise_deg, "DEG",
          "noise standard deviation (default: 0.3)", NULL, false },
        { "--min-angle", OPTION_NUMBER, &config.min_angle_deg, "DEG",
          "minimum angle in degrees (default: 0)", NULL, false },
        { "--max-angle", OPTION_NUMBER, &config.max_angle_deg, "DEG",
          "maximum angle in degrees (default: 120)", NULL, false },
    };
    const option_table_t table = { "synthetic_generator",
                                   "Synthetic Knee Goniometer Telemetry Packet Generator",
                                   options, sizeof(options) / sizeof(options[0]) };
    char host[256], port_text[16];
    int code, port_number;

    console_start(&argc, &argv);
    kg_synthetic_defaults(&config);
    code = options_parse(&table, argc, argv);
    if (code >= 0) {
        return code;
    }
    problem = config_error(g.hz, &config);
    if (problem != NULL) {
        return options_error(&table, "%s", problem);
    }
    g.start = clock_seconds();
    kg_synthetic_init(&g.squat, &config, (uint64_t)time(NULL) ^ (uint64_t)(g.start * 1e6));
    if (port != NULL) {
        return run_serial(&g, port);
    }
    separator = strrchr(tcp, ':');
    if (separator == NULL || separator == tcp || (size_t)(separator - tcp) >= sizeof(host)) {
        return options_error(&table, "--tcp must be in host:port format");
    }
    if (!options_int(separator + 1, &port_number) || port_number < 1 || port_number > 65535) {
        return options_error(&table, "--tcp port must be an integer between 1 and 65535");
    }
    snprintf(host, sizeof(host), "%.*s", (int)(separator - tcp), tcp);
    snprintf(port_text, sizeof(port_text), "%d", port_number);
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        fprintf(stderr, TAG "Windows Sockets is not available\n");
        return 1;
    }
#endif
    return run_tcp(&g, host, port_text);
}
