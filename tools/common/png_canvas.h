/**
 * @file png_canvas.h
 * @brief A small RGB canvas with lines, rectangles and text, written as PNG.
 *
 * Just enough for the plot of the analysis tools, without an image library.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_PNG_CANVAS_H
#define KG_PNG_CANVAS_H

#include <stdint.h>

typedef struct {
    int width;
    int height;
    uint8_t *rgb; /**< width x height x 3 */
} png_canvas;

typedef struct {
    uint8_t r, g, b;
} png_colour;

/** White canvas; free with canvas_free(). */
png_canvas canvas_new(int width, int height);
void canvas_free(png_canvas *c);

/** Filled rectangle [x0, x1) x [y0, y1), blended with @p opacity (0 .. 1). */
void canvas_rect(png_canvas *c, double x0, double y0, double x1, double y1, png_colour colour,
                 double opacity);

/** Smooth line; with dash > 0 it alternates dash pixels drawn, dash / 2 left out. */
void canvas_line(png_canvas *c, double x0, double y0, double x1, double y1, double thickness,
                 png_colour colour, double dash);

#define CANVAS_CHAR_WIDTH 12 /**< advance of one character, pixels */
#define CANVAS_CHAR_HEIGHT 14

/** Text with its top left corner at (x, y). Holds the characters the plot needs. */
void canvas_text(png_canvas *c, int x, int y, const char *text, png_colour colour);
/** The same, turned 90 degrees to read from bottom to top; (x, y) is where it starts. */
void canvas_text_up(png_canvas *c, int x, int y, const char *text, png_colour colour);

/** @return 0, or -1 if the file cannot be written. */
int canvas_save(const png_canvas *c, const char *path);

#endif /* KG_PNG_CANVAS_H */
