/**
 * @file console.c
 * @brief UTF-8 output and Ctrl+C on Windows and POSIX (see console.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "console.h"

#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "clock.h"

static atomic_bool interrupted;

bool console_interrupted(void)
{
    return atomic_load(&interrupted);
}

void console_interrupt(void)
{
    atomic_store(&interrupted, true);
}

bool console_sleep(double seconds)
{
    const double end = clock_seconds() + seconds;

    while (!console_interrupted()) {
        const double left = end - clock_seconds();

        if (left <= 0.0) {
            return true;
        }
        clock_sleep(left < 0.05 ? left : 0.05);
    }
    return false;
}

#ifdef _WIN32
#include <windows.h>
/* shellapi.h needs windows.h first */
#include <shellapi.h>

static UINT previous_code_page;

static BOOL WINAPI on_control(DWORD event)
{
    if (event != CTRL_C_EVENT || console_interrupted()) {
        return FALSE; /* the default: end the program */
    }
    console_interrupt();
    return TRUE;
}

static void restore_code_page(void)
{
    SetConsoleOutputCP(previous_code_page);
}

/** argv in UTF-8; stays allocated until the program ends. */
static char **utf8_arguments(int *count)
{
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), count);
    char **out = wide != NULL ? calloc((size_t)*count + 1, sizeof(*out)) : NULL;

    for (int i = 0; out != NULL && i < *count; i++) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);

        out[i] = malloc((size_t)size);
        if (out[i] == NULL) {
            return NULL;
        }
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, out[i], size, NULL, NULL);
    }
    LocalFree(wide);
    return out;
}

void console_start(int *argc, char ***argv)
{
    int count = 0;
    char **arguments = utf8_arguments(&count);

    if (arguments != NULL) {
        *argc = count;
        *argv = arguments;
    }
    previous_code_page = GetConsoleOutputCP();
    if (previous_code_page != 0 && SetConsoleOutputCP(CP_UTF8)) {
        atexit(restore_code_page);
    }
    SetConsoleCtrlHandler(on_control, TRUE);
}

FILE *console_open_file(const char *path, const char *mode)
{
    wchar_t wide_path[1024], wide_mode[8];

    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide_path, 1024) == 0
        || MultiByteToWideChar(CP_UTF8, 0, mode, -1, wide_mode, 8) == 0) {
        return NULL;
    }
    return _wfopen(wide_path, wide_mode);
}

#else

static void on_interrupt(int signal_number)
{
    (void)signal_number;
    console_interrupt();
}

void console_start(int *argc, char ***argv)
{
    struct sigaction action;

    (void)argc;
    (void)argv;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_interrupt;
    action.sa_flags = (int)SA_RESETHAND; /* no SA_RESTART: a waiting read() returns */
    sigaction(SIGINT, &action, NULL);
    signal(SIGPIPE, SIG_IGN); /* a client that left is an error of send() */
}

FILE *console_open_file(const char *path, const char *mode)
{
    return fopen(path, mode);
}
#endif

/**
 * Length of the valid UTF-8 sequence at @p p, or minus the length of the
 * invalid piece that one replacement character stands for.
 */
static int sequence_length(const unsigned char *p, size_t left)
{
    const unsigned char first = p[0];
    unsigned char low = 0x80, high = 0xBF;
    int length;

    if (first < 0x80) {
        return 1;
    }
    if (first < 0xC2 || first > 0xF4) {
        return -1;
    }
    length = first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    /* No overlong forms, no surrogates, nothing above U+10FFFF. */
    low = first == 0xE0 ? 0xA0 : first == 0xF0 ? 0x90 : low;
    high = first == 0xED ? 0x9F : first == 0xF4 ? 0x8F : high;
    for (int i = 1; i < length; i++) {
        if ((size_t)i >= left || p[i] < low || p[i] > high) {
            return -i;
        }
        low = 0x80;
        high = 0xBF;
    }
    return length;
}

void console_print_bytes(const char *text, size_t length)
{
    for (size_t i = 0; i < length;) {
        const int n = sequence_length((const unsigned char *)text + i, length - i);

        if (n > 0) {
            fwrite(text + i, 1, (size_t)n, stdout);
        } else {
            fputs("\xEF\xBF\xBD", stdout);
        }
        i += (size_t)(n > 0 ? n : -n);
    }
}
