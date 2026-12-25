/**
 * @file test_synthetic_generator.c
 * @brief The generator over a real TCP connection.
 *
 * Without arguments this is the test; it starts itself with arguments as the
 * tool, plus a client in a second thread that ends it as Ctrl+C would.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <pthread.h>

#ifdef _WIN32
#include <winsock2.h>
/* ws2tcpip.h needs winsock2.h first */
#include <ws2tcpip.h>
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define SOCKET int
#define close_socket close
#endif

#include "clock.h"
#include "console.h"
#include "kg/protocol.h"
#include "kg_test.h"

int tool_main(int argc, char **argv);

static struct sockaddr_in local(int port)
{
    struct sockaddr_in address = { 0 };

    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t)port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return address;
}

/** Receives @p wanted packets; the first and the last one go to @p ends. */
static void receive(int port, int wanted, kg_packet_t ends[2])
{
    const struct sockaddr_in address = local(port);
    kg_stream_decoder_t decoder;
    kg_packet_t packets[8];
    uint8_t data[100];
    uint32_t expected = 0;
    int count = 0;
    SOCKET s;

    for (int attempt = 0; attempt < 100; attempt++) { /* until the tool listens */
        s = socket(AF_INET, SOCK_STREAM, 0);
        if (connect(s, (const struct sockaddr *)&address, sizeof(address)) == 0) {
            break;
        }
        close_socket(s);
        clock_sleep(0.05);
    }
    kg_stream_decoder_reset(&decoder);
    while (count < wanted) {
        const int length = (int)recv(s, (char *)data, sizeof(data), 0);
        size_t used;
        size_t n;

        if (!CHECK(length > 0)) {
            break;
        }
        n = kg_stream_decoder_feed(&decoder, data, (size_t)length, packets, 8, &used);
        for (size_t i = 0; i < n; i++, count++) {
            CHECK(count == 0 || packets[i].seq == expected);
            CHECK(packets[i].left_angle >= 20.0f && packets[i].left_angle <= 40.0f);
            CHECK_NEAR((double)(packets[i].right_angle - packets[i].left_angle), 2.0, 1e-4);
            expected = packets[i].seq + 1;
            ends[count == 0 ? 0 : 1] = packets[i];
        }
    }
    CHECK(decoder.crc_errors == 0 && decoder.bytes_discarded == 0);
    close_socket(s);
}

static void *client(void *port)
{
    kg_packet_t first[2] = { 0 }, second[2] = { 0 };

    receive(*(const int *)port, 200, first);
    CHECK(first[0].seq == 0);
    /* 199 periods of 5 ms; a busy computer may skip some, never send faster. */
    CHECK(first[1].timestamp_ms - first[0].timestamp_ms >= 985);
    CHECK(first[1].timestamp_ms - first[0].timestamp_ms < 3000);
    receive(*(const int *)port, 5, second); /* a second client goes on where the first left */
    CHECK(second[0].seq > first[1].seq && second[0].timestamp_ms > first[1].timestamp_ms);
    console_interrupt();
    return NULL;
}

/** A TCP port nobody uses at the moment. */
static int free_port(void)
{
    struct sockaddr_in address = local(0);
    socklen_t size = sizeof(address);
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);

    CHECK(bind(s, (struct sockaddr *)&address, sizeof(address)) == 0);
    CHECK(getsockname(s, (struct sockaddr *)&address, &size) == 0);
    close_socket(s);
    return ntohs(address.sin_port);
}

static int run(const char *program, const char *arguments)
{
    char command[1024];

    fflush(stdout);
#ifdef _WIN32
    snprintf(command, sizeof(command), "\"\"%s\" %s\"", program, arguments);
    return system(command);
#else
    snprintf(command, sizeof(command), "\"%s\" %s", program, arguments);
    return system(command) >> 8;
#endif
}

int main(int argc, char **argv)
{
    char arguments[128];
    int port;

#ifdef _WIN32
    WSADATA data;
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
    if (argc > 2 && strcmp(argv[1], "--hz") == 0) { /* the tool with a client */
        pthread_t thread;
        const char *colon = strrchr(argv[argc - 1], ':');
        int code;

        port = colon != NULL ? atoi(colon + 1) : 0;
        pthread_create(&thread, NULL, client, &port);
        code = tool_main(argc, argv);
        pthread_join(thread, NULL);
        CHECK(code == 0);
        return kg_test_result("client");
    }
    if (argc > 1) {
        return tool_main(argc, argv);
    }
    port = free_port();
    snprintf(arguments, sizeof(arguments),
             "--hz 200 --min-angle 20 --max-angle 40 --noise 0 --tcp 127.0.0.1:%d", port);
    CHECK(run(argv[0], arguments) == 0);
    CHECK(run(argv[0], "--tcp 9000") == 2);
    CHECK(run(argv[0], "--tcp :9000") == 2);
    CHECK(run(argv[0], "--tcp 127.0.0.1:0") == 2);
    CHECK(run(argv[0], "--tcp 127.0.0.1:65536") == 2);
    CHECK(run(argv[0], "--tcp 127.0.0.1:1 --hz=0") == 2);
    CHECK(run(argv[0], "--tcp 127.0.0.1:1 --noise -1") == 2);
    CHECK(run(argv[0], "--tcp 127.0.0.1:1 --min-angle 130") == 2);
    CHECK(run(argv[0], "--port x --tcp 127.0.0.1:1") == 2);
    CHECK(run(argv[0], "--noise 1") == 2);
    CHECK(run(argv[0], "--port KG_NO_SUCH_PORT") == 1);
    return kg_test_result("test_synthetic_generator");
}
