/**
 * @file serial_port_posix.c
 * @brief Serial ports with termios on Linux and macOS (see serial_port.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32

#define _DEFAULT_SOURCE /* realpath(), the baud rates above 38400 */
#define _DARWIN_C_SOURCE

#include "serial_port.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "console.h"

struct serial_port {
    int file;
    int read_timeout_ms;
    int write_timeout_ms;
};

/* ------------------------------------------------------------------ list */

/** First line of a file; empty if there is none. */
static void read_line(const char *path, char *out, size_t capacity)
{
    FILE *file = fopen(path, "r");

    out[0] = '\0';
    if (file != NULL) {
        if (fgets(out, (int)capacity, file) != NULL) {
            out[strcspn(out, "\r\n")] = '\0';
        }
        fclose(file);
    }
}

/** Fills in the description; false for a built-in port that is not present. */
static bool describe(const char *name, serial_port_info_t *port)
{
    char path[512], product[128], interface[96];
    char *device, *subsystem;
    const char *kind;
    bool present = true;

    strcpy(port->description, "n/a");
    snprintf(path, sizeof(path), "/sys/class/tty/%s/device", name);
    device = realpath(path, NULL);
    snprintf(path, sizeof(path), "/sys/class/tty/%s/device/subsystem", name);
    subsystem = realpath(path, NULL);
    kind = subsystem != NULL ? strrchr(subsystem, '/') + 1 : "";
    if (strcmp(kind, "platform") == 0) {
        present = false;
    } else if (device != NULL && strncmp(kind, "usb", 3) == 0) {
        /* ttyUSB sits one level below the USB interface, ttyACM is the interface. */
        const char *up = strcmp(kind, "usb-serial") == 0 ? "/.." : "";

        snprintf(path, sizeof(path), "%s%s/../product", device, up);
        read_line(path, product, sizeof(product));
        snprintf(path, sizeof(path), "%s%s/interface", device, up);
        read_line(path, interface, sizeof(interface));
        snprintf(port->description, sizeof(port->description), "%s%s%s",
                 product[0] != '\0' ? product : name, interface[0] != '\0' ? " - " : "",
                 interface);
    }
    free(device);
    free(subsystem);
    return present;
}

static int by_device(const void *a, const void *b)
{
    return strcmp(((const serial_port_info_t *)a)->device,
                  ((const serial_port_info_t *)b)->device);
}

size_t serial_port_list(serial_port_info_t *out, size_t capacity)
{
    static const char *const PREFIXES[] = { "ttyS",   "ttyUSB", "ttyXRUSB", "ttyACM",
                                            "ttyAMA", "rfcomm", "ttyAP",    "cu." };
    DIR *folder = opendir("/dev");
    struct dirent *entry;
    size_t count = 0;

    while (folder != NULL && count < capacity && (entry = readdir(folder)) != NULL) {
        for (size_t i = 0; i < sizeof(PREFIXES) / sizeof(PREFIXES[0]); i++) {
            if (strncmp(entry->d_name, PREFIXES[i], strlen(PREFIXES[i])) == 0
                && strlen(entry->d_name) < sizeof(out->device) - 5) {
                snprintf(out[count].device, sizeof(out->device), "/dev/%.58s", entry->d_name);
                count += describe(entry->d_name, &out[count]) ? 1 : 0;
                break;
            }
        }
    }
    if (folder != NULL) {
        closedir(folder);
    }
    qsort(out, count, sizeof(*out), by_device);
    return count;
}

/* ------------------------------------------------------------------ open */

static bool find_speed(int baud, speed_t *out)
{
    static const struct {
        int baud;
        speed_t speed;
    } SPEEDS[] = { { 9600, B9600 },     { 19200, B19200 },   { 38400, B38400 },
                   { 57600, B57600 },   { 115200, B115200 }, { 230400, B230400 },
#ifdef B460800
                   { 460800, B460800 }, { 921600, B921600 },
#endif
    };

    for (size_t i = 0; i < sizeof(SPEEDS) / sizeof(SPEEDS[0]); i++) {
        if (SPEEDS[i].baud == baud) {
            *out = SPEEDS[i].speed;
            return true;
        }
    }
    return false;
}

static bool configure(int file, speed_t speed)
{
    struct termios settings;

    if (tcgetattr(file, &settings) != 0) {
        return false;
    }
    settings.c_iflag &= (tcflag_t) ~(IGNBRK | BRKINT | PARMRK | INPCK | ISTRIP | INLCR | IGNCR
                                     | ICRNL | IXON | IXOFF | IXANY);
    settings.c_oflag &= (tcflag_t)~OPOST;
    settings.c_lflag &= (tcflag_t) ~(ECHO | ECHOE | ECHOK | ECHONL | ICANON | ISIG | IEXTEN);
    settings.c_cflag &= (tcflag_t) ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
    settings.c_cflag |= CS8 | CREAD | CLOCAL;
    settings.c_cc[VMIN] = 0;
    settings.c_cc[VTIME] = 0;
    return cfsetispeed(&settings, speed) == 0 && cfsetospeed(&settings, speed) == 0
           && tcsetattr(file, TCSANOW, &settings) == 0 && tcflush(file, TCIOFLUSH) == 0;
}

serial_port_t *serial_port_open(const char *name, int baud, int read_timeout_ms,
                                int write_timeout_ms, char *error, size_t error_size)
{
    serial_port_t *port;
    speed_t speed;
    int file;

    if (!find_speed(baud, &speed)) {
        snprintf(error, error_size, "could not open port '%s': unsupported baud rate %d", name,
                 baud);
        return NULL;
    }
    file = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (file < 0 || !configure(file, speed)) {
        snprintf(error, error_size, "could not open port '%s': %s", name, strerror(errno));
        if (file >= 0) {
            close(file);
        }
        return NULL;
    }
    port = calloc(1, sizeof(*port));
    if (port == NULL) {
        snprintf(error, error_size, "out of memory");
        close(file);
        return NULL;
    }
    port->file = file;
    port->read_timeout_ms = read_timeout_ms;
    port->write_timeout_ms = write_timeout_ms;
    return port;
}

/* ------------------------------------------------------------------- use */

int serial_port_read(serial_port_t *port, void *out, size_t capacity)
{
    struct pollfd wait = { .fd = port->file, .events = POLLIN };
    const int ready = poll(&wait, 1, port->read_timeout_ms);
    ssize_t count;

    if (ready <= 0) {
        return ready == 0 || errno == EINTR ? 0 : -1;
    }
    count = read(port->file, out, capacity);
    if (count < 0) {
        return errno == EAGAIN || errno == EINTR ? 0 : -1;
    }
    return count > 0 ? (int)count : -1; /* ready but empty: the device is gone */
}

bool serial_port_write(serial_port_t *port, const void *data, size_t length, char *error,
                       size_t error_size)
{
    const char *next = data;
    int waited = 0;

    while (length > 0) {
        const ssize_t count = write(port->file, next, length);

        if (count >= 0) {
            next += count;
            length -= (size_t)count;
        } else if (errno == EAGAIN || errno == EINTR) {
            struct pollfd wait = { .fd = port->file, .events = POLLOUT };

            if (console_interrupted()
                || (port->write_timeout_ms > 0 && waited >= port->write_timeout_ms)) {
                snprintf(error, error_size, "Write timeout");
                return false;
            }
            if (poll(&wait, 1, 50) == 0) {
                waited += 50;
            }
        } else {
            snprintf(error, error_size, "write failed: %s", strerror(errno));
            return false;
        }
    }
    return true;
}

void serial_port_close(serial_port_t *port)
{
    if (port != NULL) {
        close(port->file);
        free(port);
    }
}

#endif /* !_WIN32 */
