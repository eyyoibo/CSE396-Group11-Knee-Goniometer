/**
 * @file console.h
 * @brief The terminal side of the interactive tools: UTF-8, Ctrl+C, Enter.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_CONSOLE_H
#define KG_TOOLS_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/**
 * @brief First call of main(): Ctrl+C sets console_interrupted() instead of
 * ending the program (a second one ends it), and on Windows arguments and
 * output become UTF-8.
 */
void console_start(int *argc, char ***argv);

/** True once Ctrl+C was pressed. */
bool console_interrupted(void);

/** What Ctrl+C does; for the tests. */
void console_interrupt(void);

/** Sleeps; returns false at once when Ctrl+C is pressed. */
bool console_sleep(double seconds);

/**
 * Waits for Enter; false at the end of the input. Call it in a thread of its own:
 * on Windows Ctrl+C does not end the wait.
 */
bool console_wait_enter(void);

/** fopen() for a UTF-8 path. */
FILE *console_open_file(const char *path, const char *mode);

/** Prints received bytes as UTF-8; each invalid sequence becomes U+FFFD. */
void console_print_bytes(const char *text, size_t length);

#endif /* KG_TOOLS_CONSOLE_H */
