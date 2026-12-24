/**
 * @file clock.c
 * @brief Monotonic time and sleeping on Windows and POSIX (see clock.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "clock.h"

#ifdef _WIN32
#include <windows.h>

double clock_seconds(void)
{
    LARGE_INTEGER count, frequency;

    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return (double)count.QuadPart / (double)frequency.QuadPart;
}

void clock_sleep(double seconds)
{
    /* Sleep() rounds up to the 15.6 ms system tick, too coarse for 200 packets/s. */
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_ALL_ACCESS);
    LARGE_INTEGER due = { .QuadPart = -(LONGLONG)(seconds * 1e7) }; /* relative, 100 ns */

    if (seconds <= 0.0) {
        due.QuadPart = 0;
    }
    if (timer != NULL && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
        WaitForSingleObject(timer, INFINITE);
    } else if (seconds > 0.0) {
        Sleep((DWORD)(seconds * 1000.0));
    }
    if (timer != NULL) {
        CloseHandle(timer);
    }
}

#else
#include <time.h>

double clock_seconds(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

void clock_sleep(double seconds)
{
    struct timespec pause;

    if (seconds > 0.0) {
        pause.tv_sec = (time_t)seconds;
        pause.tv_nsec = (long)((seconds - (double)pause.tv_sec) * 1e9);
        nanosleep(&pause, NULL);
    }
}
#endif
