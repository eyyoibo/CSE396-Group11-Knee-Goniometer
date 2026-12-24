/**
 * @file serial_monitor.c
 * @brief Module 1 console without PlatformIO: prints the ESP32's USB log.
 *
 *     serial_monitor --list               show the serial ports
 *     serial_monitor                      pick a port automatically
 *     serial_monitor --port COM5
 *     serial_monitor --port COM5 --send S
 *
 * --send writes one command (Z / S / P, or a settings line such as R50, see
 * kg/commands.h) before monitoring. Stop with Ctrl+C.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "console.h"
#include "kg/commands.h"
#include "line_buffer.h"
#include "options.h"
#include "serial_port.h"

/** Sends one command after checking it; false if the port refused it. */
static bool send_command(serial_port_t *port, const char *text)
{
    static const char BLANKS[] = " \t\r\n\v\f";
    char command[64], line[72], description[128], error[512];
    kg_command_t parsed;
    size_t length;

    text += strspn(text, BLANKS);
    length = strlen(text);
    while (length > 0 && strchr(BLANKS, text[length - 1]) != NULL) {
        length--;
    }
    snprintf(command, sizeof(command), "%.*s", (int)length, text);
    if (length >= sizeof(command) || kg_command_parse(command, &parsed) != KG_OK) {
        fprintf(stderr, "Refusing to send '%s': not a known command "
                        "(Z / S / P, or R / F / G / D / C with a value).\n", command);
        return true;
    }
    /* Z, S and P act at once; everything else is a line. */
    snprintf(line, sizeof(line), "%s%s", command,
             length == 1 && strchr("ZSP", command[0]) != NULL ? "" : "\n");
    if (!serial_port_write(port, line, strlen(line), error, sizeof(error))) {
        fprintf(stderr, "Could not send '%s': %s\n", command, error);
        return false;
    }
    kg_command_describe(command, description, sizeof(description));
    printf("Sent: %s\n", description);
    return true;
}

static void print_line(const line_buffer_t *line)
{
    const time_t now = time(NULL);
    const struct tm *local = localtime(&now);
    size_t length = line->length;
    char clock[16] = "";

    while (length > 0 && line->text[length - 1] == '\r') {
        length--;
    }
    if (local != NULL) {
        strftime(clock, sizeof(clock), "%H:%M:%S", local);
    }
    printf("[%s] ", clock);
    console_print_bytes(line->text, length);
    printf("\n");
}

/** Prints every line until Ctrl+C; returns the exit code. */
static int monitor(const char *name, int baud, const char *send)
{
    static line_buffer_t line;
    char error[512], data[512];
    serial_port_t *port = serial_port_open(name, baud, 200, 0, error, sizeof(error));
    int code = 0;

    if (port == NULL) {
        fprintf(stderr, "Could not open %s: %s\n"
                        "Is another monitor, the Arduino IDE or the Module 2 app using it?\n",
                name, error);
        return 1;
    }
    printf("Listening on %s at %d baud. Ctrl+C to stop.\n", name, baud);
    if (send[0] != '\0' && !send_command(port, send)) {
        code = 1;
    }
    fflush(stdout);
    while (code == 0 && !console_interrupted()) {
        const int length = serial_port_read(port, data, sizeof(data));

        for (int i = 0; i < length; i++) {
            if (line_buffer_add(&line, data[i])) {
                print_line(&line);
                line.length = 0;
            }
        }
        fflush(stdout);
        if (length < 0 && !console_interrupted()) {
            fprintf(stderr, "Lost the connection to %s.\n", name);
            code = 1;
        }
    }
    if (code == 0) {
        printf("\nStopped.\n");
    }
    serial_port_close(port);
    return code;
}

int main(int argc, char **argv)
{
    const char *port = "", *send = "";
    int baud = 115200;
    bool list = false;
    const option_t options[] = {
        { "--port", OPTION_TEXT, &port, "PORT", "serial port, e.g. COM5 (default: auto-detect)",
          NULL, false },
        { "--baud", OPTION_INT, &baud, "BAUD",
          "bit rate (default 115200, matches platformio.ini)", NULL, false },
        { "--list", OPTION_FLAG, &list, NULL, "list the serial ports and exit", NULL, false },
        { "--send", OPTION_TEXT, &send, "SEND",
          "command to send once after opening (e.g. S, Z, R50)", NULL, false },
    };
    const option_table_t table = { "serial_monitor",
                                   "Module 1 serial console (PlatformIO-free fallback)", options,
                                   sizeof(options) / sizeof(options[0]) };
    static serial_port_info_t ports[SERIAL_PORTS_MAX];
    size_t count;
    int code;

    console_start(&argc, &argv);
    code = options_parse(&table, argc, argv);
    if (code >= 0) {
        return code;
    }
    count = serial_port_list(ports, SERIAL_PORTS_MAX);
    if (list) {
        printf(count > 0 ? "Serial ports:\n" : "No serial ports found.\n");
        for (size_t i = 0; i < count; i++) {
            printf("  %-10s %s\n", ports[i].device, ports[i].description);
        }
        return count > 0 ? 0 : 1;
    }
    if (port[0] == '\0') {
        if (count == 0) {
            fprintf(stderr, "No serial ports found. Is the ESP32 plugged in over USB?\n");
            return 1;
        }
        port = serial_port_pick(ports, count);
        if (port == NULL) {
            fprintf(stderr, "Several serial ports found; pick one with --port:\n");
            for (size_t i = 0; i < count; i++) {
                fprintf(stderr, "  %-10s %s\n", ports[i].device, ports[i].description);
            }
            return 1;
        }
        printf("Auto-selected %s.\n", port);
    }
    return monitor(port, baud, send);
}
