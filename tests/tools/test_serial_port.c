/**
 * @file test_serial_port.c
 * @brief Serial ports: choosing one, errors, and on Linux and macOS real traffic
 * through a pseudo-terminal. Windows has no such pair without a driver.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _XOPEN_SOURCE 700
#include <fcntl.h>
#include <unistd.h>
#endif

#include "clock.h"
#include "kg_test.h"
#include "serial_port.h"

static void test_pick(void)
{
    const serial_port_info_t ports[] = {
        { "COM3", "Standard Serial over Bluetooth link (COM3)" },
        { "COM7", "Silicon Labs CP210x USB to UART Bridge (COM7)" },
        { "COM8", "USB-SERIAL CH340 (COM8)" },
        { "COM9", "n/a" },
    };

    CHECK_TEXT(serial_port_pick(ports, 4), "COM7");
    CHECK_TEXT(serial_port_pick(ports + 2, 2), "COM8");
    CHECK_TEXT(serial_port_pick(ports, 1), "COM3"); /* the only one */
    CHECK(serial_port_pick(ports, 0) == NULL);
    CHECK(serial_port_pick((serial_port_info_t[]){ ports[0], ports[3] }, 2) == NULL);
}

static void test_list(void)
{
    static serial_port_info_t ports[SERIAL_PORTS_MAX];
    const size_t count = serial_port_list(ports, SERIAL_PORTS_MAX);

    CHECK(count <= SERIAL_PORTS_MAX);
    for (size_t i = 0; i < count; i++) {
        CHECK(ports[i].device[0] != '\0' && ports[i].description[0] != '\0');
    }
}

static void test_missing_port(void)
{
    char error[512] = "";

    CHECK(serial_port_open("KG_NO_SUCH_PORT", 115200, 100, 100, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "could not open port 'KG_NO_SUCH_PORT': ") == error);
    CHECK(strlen(error) > strlen("could not open port 'KG_NO_SUCH_PORT': "));
}

#ifndef _WIN32
static void test_traffic(void)
{
    /* Bytes a terminal in text mode would change or swallow. */
    static const char bytes[] = { '\r', '\n', 0x00, 0x03, 0x04, 0x11, 0x13, 0x1A, 0x7F,
                                  (char)0xAA, (char)0xFF };
    const int board = posix_openpt(O_RDWR | O_NOCTTY);
    char data[64], error[512] = "";
    serial_port_t *port;
    double start;

    if (!CHECK(board >= 0 && grantpt(board) == 0 && unlockpt(board) == 0)) {
        return;
    }
    port = serial_port_open(ptsname(board), 115200, 200, 500, error, sizeof(error));
    if (!CHECK(port != NULL)) {
        printf("        %s\n", error);
        close(board);
        return;
    }
    start = clock_seconds();
    CHECK(serial_port_read(port, data, sizeof(data)) == 0); /* nothing: the timeout */
    CHECK(clock_seconds() - start > 0.15 && clock_seconds() - start < 2.0);

    CHECK(write(board, bytes, sizeof(bytes)) == (ssize_t)sizeof(bytes));
    start = clock_seconds();
    CHECK(serial_port_read(port, data, sizeof(data)) == (int)sizeof(bytes));
    CHECK(memcmp(data, bytes, sizeof(bytes)) == 0);
    CHECK(clock_seconds() - start < 0.15); /* does not wait for more */

    CHECK(serial_port_write(port, bytes, sizeof(bytes), error, sizeof(error)));
    CHECK(read(board, data, sizeof(data)) == (ssize_t)sizeof(bytes));
    CHECK(memcmp(data, bytes, sizeof(bytes)) == 0);

    /* Nobody reads: the buffer fills up and the write gives up. */
    for (int i = 0; i < 10000; i++) {
        if (!serial_port_write(port, bytes, sizeof(bytes), error, sizeof(error))) {
            break;
        }
    }
    CHECK_TEXT(error, "Write timeout");

    close(board); /* unplugged */
    for (int i = 0; i < 100 && serial_port_read(port, data, sizeof(data)) > 0; i++) {
    }
    CHECK(serial_port_read(port, data, sizeof(data)) == -1);
    serial_port_close(port);
    CHECK(serial_port_open("/dev/null", 12345, 1, 1, error, sizeof(error)) == NULL);
    CHECK(strstr(error, "unsupported baud rate 12345") != NULL);
}
#endif

int main(void)
{
    test_pick();
    test_list();
    test_missing_port();
#ifndef _WIN32
    test_traffic();
#endif
    serial_port_close(NULL);
    return kg_test_result("test_serial_port");
}
