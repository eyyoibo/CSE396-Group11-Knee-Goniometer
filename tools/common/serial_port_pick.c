/**
 * @file serial_port_pick.c
 * @brief Recognises the port of an ESP32 board (see serial_port.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <ctype.h>

#include "serial_port.h"

/* The USB-UART bridges the DevKitC boards are built with, in lowercase. */
static const char *const HINTS[] = { "cp210", "ch340", "ch910", "ftdi", "ft232", "usb-serial",
                                     "usb serial" };

static bool contains(const char *text, const char *lowercase)
{
    for (; *text != '\0'; text++) {
        size_t i = 0;

        while (lowercase[i] != '\0' && tolower((unsigned char)text[i]) == lowercase[i]) {
            i++;
        }
        if (lowercase[i] == '\0') {
            return true;
        }
    }
    return false;
}

const char *serial_port_pick(const serial_port_info_t *ports, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        for (size_t k = 0; k < sizeof(HINTS) / sizeof(HINTS[0]); k++) {
            if (contains(ports[i].description, HINTS[k])) {
                return ports[i].device;
            }
        }
    }
    return count == 1 ? ports[0].device : NULL;
}
