/**
 * @file wait_enter.c
 * @brief console_wait_enter(), in its own file so that a test can replace it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "console.h"

#ifdef _WIN32
#include <io.h>
#define read_input(out) _read(0, (out), 1)
#else
#include <unistd.h>
#define read_input(out) read(0, (out), 1)
#endif

bool console_wait_enter(void)
{
    char c = 0;

    /* Not fgets(): a thread that waits in it can block exit(). */
    while (!console_interrupted() && read_input(&c) == 1) {
        if (c == '\n') {
            return true;
        }
    }
    return false;
}
