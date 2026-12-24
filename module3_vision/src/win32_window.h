/**
 * @file win32_window.h
 * @brief Resizable window that shows a picture (Windows only).
 *
 * The window of MSYS2's OpenCV is made with Qt, whose event loop costs 5 to
 * 15 ms per frame; this one needs less than 1 ms.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_WIN32_WINDOW_H
#define KG_WIN32_WINDOW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kg_window kg_window_t;

/** @param title ASCII. @return NULL without memory. */
kg_window_t *kg_window_create(const char *title);

/**
 * @brief Shows a picture, stretched to the size of the window.
 *
 * The first picture opens the window. A window that was closed with its X opens
 * again with the next one, as OpenCV's do.
 *
 * @param bgr    Rows from top to bottom, 3 bytes per pixel; it is copied.
 * @param stride Bytes from row to row.
 * @return false if the window could not be opened.
 */
bool kg_window_show(kg_window_t *window, const uint8_t *bgr, int width, int height,
                    size_t stride);

/** Handles waiting events; returns the last key as a character, or -1. Never waits. */
int kg_window_poll_key(kg_window_t *window);

/** Closes the window; NULL is allowed. */
void kg_window_destroy(kg_window_t *window);

#ifdef __cplusplus
}
#endif

#endif /* KG_WIN32_WINDOW_H */
