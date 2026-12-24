/**
 * @file fake_board.h
 * @brief A simulated ESP32 with two encoders and a person who follows the
 * prompts. Replaces serial_port_*.c, clock.c and wait_enter.c; time runs faster.
 *
 * The name of the port chooses the board, see BOARDS in fake_board.c.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FAKE_BOARD_H
#define KG_FAKE_BOARD_H

#include <stddef.h>

/** The tool under test. */
int tool_main(int argc, char **argv);

/**
 * Starts this program again as the tool, with @p arguments. Several runs go on
 * at the same time; each has its own output.
 */
typedef struct tool_run tool_run_t;
tool_run_t *tool_start(const char *program, const char *arguments);

/** Waits for the end; returns what the tool printed (stdout and stderr, LF line ends). */
const char *tool_finish(tool_run_t *run, int *exit_code);

/** Contents of a text file, "" if it cannot be read; line ends as in the file. */
void read_text(const char *path, char *out, size_t capacity);

#endif /* KG_FAKE_BOARD_H */
