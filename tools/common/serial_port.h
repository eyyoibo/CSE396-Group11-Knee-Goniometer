/**
 * @file serial_port.h
 * @brief Serial ports of the console tools: 8N1, no flow control, DTR and RTS
 * on, so opening the port does not reset an ESP32 board.
 *
 * One thread may read while another one writes.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_SERIAL_PORT_H
#define KG_TOOLS_SERIAL_PORT_H

#include <stdbool.h>
#include <stddef.h>

#define SERIAL_PORTS_MAX 64

typedef struct {
    char device[64];       /**< "COM5", "/dev/ttyUSB0"                  */
    char description[256]; /**< UTF-8, e.g. "Silicon Labs CP210x (COM5)" */
} serial_port_info_t;

typedef struct serial_port serial_port_t;

/** Lists the ports of this computer; returns how many were written. */
size_t serial_port_list(serial_port_info_t *out, size_t capacity);

/**
 * @brief The port that is probably the ESP32: the first one behind a USB-UART
 * bridge its boards use, or the only one. NULL when it would be a guess.
 */
const char *serial_port_pick(const serial_port_info_t *ports, size_t count);

/**
 * @param read_timeout_ms  Longest wait of serial_port_read().
 * @param write_timeout_ms Longest wait of serial_port_write(), 0 = no limit.
 * @return NULL with the reason in @p error if the port cannot be used.
 */
serial_port_t *serial_port_open(const char *name, int baud, int read_timeout_ms,
                                int write_timeout_ms, char *error, size_t error_size);

/** Waits for the first byte; returns the number of bytes, 0 = timeout, -1 = port lost. */
int serial_port_read(serial_port_t *port, void *out, size_t capacity);

/** Writes everything; Ctrl+C ends the wait. */
bool serial_port_write(serial_port_t *port, const void *data, size_t length, char *error,
                       size_t error_size);

/** Closes the port; NULL is allowed. No other thread may still use it. */
void serial_port_close(serial_port_t *port);

#endif /* KG_TOOLS_SERIAL_PORT_H */
