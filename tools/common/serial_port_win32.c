/**
 * @file serial_port_win32.c
 * @brief Serial ports with the Win32 API (see serial_port.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifdef _WIN32

/* initguid.h puts the device class GUIDs into this file. */
#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "console.h"
#include "serial_port.h"

struct serial_port {
    HANDLE handle;
    HANDLE read_done;
    HANDLE write_done;
    int write_timeout_ms;
};

static void to_utf8(const wchar_t *wide, char *out, size_t capacity)
{
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)capacity, NULL, NULL) == 0) {
        out[0] = '\0';
    }
}

/** "<what>: <Windows error text> (<code>)". */
static void describe_error(DWORD code, const char *what, char *out, size_t capacity)
{
    wchar_t wide[256] = L"";
    char text[512];

    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0,
                   wide, 256, NULL);
    to_utf8(wide, text, sizeof(text));
    text[strcspn(text, "\r\n")] = '\0';
    snprintf(out, capacity, "%s: %s (%lu)", what, text, code);
}

/* ------------------------------------------------------------------ list */

static bool read_port_name(HDEVINFO devices, SP_DEVINFO_DATA *device, char *out, size_t capacity)
{
    wchar_t name[64] = L"";
    DWORD size = sizeof(name) - sizeof(wchar_t);
    HKEY key = SetupDiOpenDevRegKey(devices, device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    LSTATUS status;

    if (key == INVALID_HANDLE_VALUE) {
        return false;
    }
    status = RegQueryValueExW(key, L"PortName", NULL, NULL, (BYTE *)name, &size);
    RegCloseKey(key);
    to_utf8(name, out, capacity);
    return status == ERROR_SUCCESS && out[0] != '\0' && strncmp(out, "LPT", 3) != 0;
}

static size_t list_class(const GUID *class_guid, serial_port_info_t *out, size_t capacity)
{
    HDEVINFO devices = SetupDiGetClassDevsW(class_guid, NULL, NULL, DIGCF_PRESENT);
    SP_DEVINFO_DATA device = { .cbSize = sizeof(device) };
    size_t count = 0;

    if (devices == INVALID_HANDLE_VALUE) {
        return 0;
    }
    for (DWORD i = 0; count < capacity && SetupDiEnumDeviceInfo(devices, i, &device); i++) {
        serial_port_info_t *port = &out[count];
        wchar_t text[256] = L"";

        if (!read_port_name(devices, &device, port->device, sizeof(port->device))) {
            continue;
        }
        if (SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_FRIENDLYNAME, NULL,
                                              (BYTE *)text, sizeof(text) - sizeof(wchar_t),
                                              NULL)) {
            to_utf8(text, port->description, sizeof(port->description));
        } else {
            strcpy(port->description, "n/a");
        }
        count++;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return count;
}

size_t serial_port_list(serial_port_info_t *out, size_t capacity)
{
    const size_t count = list_class(&GUID_DEVCLASS_PORTS, out, capacity);

    return count + list_class(&GUID_DEVCLASS_MODEM, out + count, capacity - count);
}

/* ------------------------------------------------------------------ open */

static bool configure(HANDLE handle, int baud, int read_timeout_ms)
{
    /* A read returns what has arrived, or waits for the first byte. */
    COMMTIMEOUTS timeouts = { .ReadIntervalTimeout = MAXDWORD,
                              .ReadTotalTimeoutMultiplier = MAXDWORD,
                              .ReadTotalTimeoutConstant = (DWORD)read_timeout_ms };
    DCB dcb = { .DCBlength = sizeof(dcb) };

    if (!GetCommState(handle, &dcb)) {
        return false;
    }
    dcb.BaudRate = (DWORD)baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fErrorChar = FALSE;
    dcb.fAbortOnError = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    SetupComm(handle, 4096, 4096);
    return SetCommState(handle, &dcb) && SetCommTimeouts(handle, &timeouts)
           && PurgeComm(handle, PURGE_RXCLEAR | PURGE_RXABORT | PURGE_TXCLEAR | PURGE_TXABORT);
}

serial_port_t *serial_port_open(const char *name, int baud, int read_timeout_ms,
                                int write_timeout_ms, char *error, size_t error_size)
{
    char path[128], what[160];
    serial_port_t *port = calloc(1, sizeof(*port));

    snprintf(what, sizeof(what), "could not open port '%s'", name);
    if (port == NULL) {
        snprintf(error, error_size, "out of memory");
        return NULL;
    }
    /* COM10 and above only exist under this prefix. */
    snprintf(path, sizeof(path), "%s%s", strncmp(name, "\\\\.\\", 4) == 0 ? "" : "\\\\.\\", name);
    port->write_timeout_ms = write_timeout_ms;
    port->handle = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED, NULL);
    if (port->handle == INVALID_HANDLE_VALUE) {
        describe_error(GetLastError(), what, error, error_size);
        free(port);
        return NULL;
    }
    port->read_done = CreateEventW(NULL, TRUE, FALSE, NULL);
    port->write_done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (port->read_done == NULL || port->write_done == NULL
        || !configure(port->handle, baud, read_timeout_ms)) {
        describe_error(GetLastError(), what, error, error_size);
        serial_port_close(port);
        return NULL;
    }
    return port;
}

/* ------------------------------------------------------------------- use */

int serial_port_read(serial_port_t *port, void *out, size_t capacity)
{
    OVERLAPPED request = { .hEvent = port->read_done };
    DWORD count = 0, errors;

    if (!ReadFile(port->handle, out, (DWORD)capacity, NULL, &request)
        && GetLastError() != ERROR_IO_PENDING) {
        return -1;
    }
    if (!GetOverlappedResult(port->handle, &request, &count, TRUE)) {
        return -1;
    }
    /* Some drivers report an unplugged device only here. */
    if (count == 0 && !ClearCommError(port->handle, &errors, NULL)) {
        return -1;
    }
    return (int)count;
}

bool serial_port_write(serial_port_t *port, const void *data, size_t length, char *error,
                       size_t error_size)
{
    OVERLAPPED request = { .hEvent = port->write_done };
    DWORD count = 0;
    int waited = 0;
    bool given_up = false;

    if (!WriteFile(port->handle, data, (DWORD)length, NULL, &request)
        && GetLastError() != ERROR_IO_PENDING) {
        describe_error(GetLastError(), "write failed", error, error_size);
        return false;
    }
    while (WaitForSingleObject(port->write_done, 50) == WAIT_TIMEOUT) {
        waited += 50;
        if (console_interrupted()
            || (port->write_timeout_ms > 0 && waited >= port->write_timeout_ms)) {
            CancelIoEx(port->handle, &request);
            given_up = true;
            break;
        }
    }
    if (GetOverlappedResult(port->handle, &request, &count, TRUE) && count == length) {
        return true;
    }
    if (given_up) {
        snprintf(error, error_size, "Write timeout");
    } else {
        describe_error(GetLastError(), "write failed", error, error_size);
    }
    return false;
}

void serial_port_close(serial_port_t *port)
{
    if (port == NULL) {
        return;
    }
    CloseHandle(port->handle);
    if (port->read_done != NULL) {
        CloseHandle(port->read_done);
    }
    if (port->write_done != NULL) {
        CloseHandle(port->write_done);
    }
    free(port);
}

#endif /* _WIN32 */
