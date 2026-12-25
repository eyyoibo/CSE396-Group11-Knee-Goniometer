/**
 * @file recorder.h
 * @brief Recordings on the board itself: sampling, storage, button, LED and
 * the transfer to a host. The storage and the frames are core/src/board_log*.c.
 *
 * STATUS: never run on a board. docs/board_recording.md lists what has to be
 * tried by hand.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef RECORDER_H
#define RECORDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/pulse_cnt.h"
#include "kg/board_log.h"

#ifdef __cplusplus
extern "C" {
#endif

/** What the recorder needs from main.c. The functions are called from its task. */
typedef struct {
    pcnt_unit_handle_t left;
    pcnt_unit_handle_t right;
    void (*read_settings)(kg_log_settings_t *out); /**< Zero, directions, ratio, clamp      */
    bool (*is_streaming)(void);                    /**< Live packets are being sent         */
    bool (*can_send)(void);                        /**< Host connected, last data accepted  */
    bool (*send)(const uint8_t *data, size_t length);
} recorder_config_t;

/**
 * @brief Finds the recordings and starts the task.
 *
 * Without the kg_log partition (an old partition table) the firmware goes on
 * without recordings and tells a host that asks.
 */
void recorder_init(const recorder_config_t *config);

/**
 * @brief Hands a command line of the host to the task. Does not block.
 * @return false if it is not one of the recorder's commands.
 */
bool recorder_command(const char *line);

/** @brief A host connected or left: what was being sent to the last one is dropped. */
void recorder_link_changed(void);

/** @brief The link can take data again. */
void recorder_wake(void);

/** @brief Zero, direction, ratio or clamp changed just now. */
void recorder_settings_changed(void);

#ifdef __cplusplus
}
#endif

#endif /* RECORDER_H */
