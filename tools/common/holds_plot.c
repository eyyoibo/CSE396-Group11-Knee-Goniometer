/**
 * @file holds_plot.c
 * @brief Plot of the static-hold analysis: angle over time, holds, references.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <stdio.h>

#include "png_canvas.h"
#include "static_holds.h"

enum { WIDTH = 1500, HEIGHT = 600, LEFT = 90, RIGHT = 1475, TOP = 20, BOTTOM = 535 };

static const png_colour BLACK = { 40, 40, 40 }, GREY = { 102, 102, 102 },
                        LIGHT = { 225, 225, 225 }, WHITE = { 255, 255, 255 },
                        BLUE = { 31, 119, 180 }, RED = { 214, 39, 40 };

typedef struct {
    double low;
    double high;
    double from; /**< pixel of low */
    double to;   /**< pixel of high */
} axis;

static double to_pixel(const axis *a, double value)
{
    return a->from + (value - a->low) / (a->high - a->low) * (a->to - a->from);
}

/** 5 % of room on both ends, and never an empty range. */
static axis make_axis(double low, double high, double from, double to)
{
    const double room = high > low ? 0.05 * (high - low) : 1.0;
    const axis a = { low - room, high + room, from, to };
    return a;
}

/** 1, 2 or 5 times a power of ten, for about eight ticks. */
static double tick_step(const axis *a)
{
    const double raw = (a->high - a->low) / 8.0, power = pow(10.0, floor(log10(raw)));
    const double ratio = raw / power;
    return power * (ratio <= 1.0 ? 1.0 : ratio <= 2.0 ? 2.0 : ratio <= 5.0 ? 5.0 : 10.0);
}

static void draw_axes(png_canvas *c, const axis *x, const axis *y)
{
    char label[32];
    const double x_step = tick_step(x), y_step = tick_step(y);

    for (double k = ceil(x->low / x_step); k * x_step <= x->high; k++) {
        const double p = to_pixel(x, k * x_step);
        const int n = snprintf(label, sizeof label, "%g", k * x_step + 0.0);
        canvas_line(c, p, TOP, p, BOTTOM, 1.0, LIGHT, 0.0);
        canvas_text(c, (int)p - n * CANVAS_CHAR_WIDTH / 2, BOTTOM + 10, label, BLACK);
    }
    for (double k = ceil(y->low / y_step); k * y_step <= y->high; k++) {
        const double p = to_pixel(y, k * y_step);
        const int n = snprintf(label, sizeof label, "%g", k * y_step + 0.0);
        canvas_line(c, LEFT, p, RIGHT, p, 1.0, LIGHT, 0.0);
        canvas_text(c, LEFT - 8 - n * CANVAS_CHAR_WIDTH, (int)p - CANVAS_CHAR_HEIGHT / 2, label,
                    BLACK);
    }
    canvas_text(c, (LEFT + RIGHT) / 2 - 4 * CANVAS_CHAR_WIDTH, HEIGHT - 28, "Time (s)", BLACK);
    canvas_text_up(c, 10, (TOP + BOTTOM) / 2 + 9 * CANVAS_CHAR_WIDTH, "Knee flexion (deg)",
                   BLACK);
}

static void draw_frame(png_canvas *c)
{
    canvas_line(c, LEFT, TOP, RIGHT, TOP, 1.0, BLACK, 0.0);
    canvas_line(c, LEFT, BOTTOM, RIGHT, BOTTOM, 1.0, BLACK, 0.0);
    canvas_line(c, LEFT, TOP, LEFT, BOTTOM, 1.0, BLACK, 0.0);
    canvas_line(c, RIGHT, TOP, RIGHT, BOTTOM, 1.0, BLACK, 0.0);
}

static void draw_legend(png_canvas *c, int with_reference, int with_holds)
{
    const int x = LEFT + 15, text_x = x + 65;
    int y = TOP + 15;
    const int entries = 1 + with_reference + with_holds;

    canvas_rect(c, x - 8, y - 8, text_x + 26 * CANVAS_CHAR_WIDTH + 8, y + 24 * entries, WHITE,
                0.8);
    canvas_line(c, x, y + 7, x + 50, y + 7, 1.5, GREY, 0.0);
    canvas_text(c, text_x, y, "Camera (raw, valid frames)", BLACK);
    if (with_reference) {
        y += 24;
        canvas_line(c, x, y + 7, x + 50, y + 7, 4.0, RED, 0.0);
        canvas_text(c, text_x, y, "Reference", BLACK);
    }
    if (with_holds) {
        y += 24;
        canvas_line(c, x, y + 7, x + 50, y + 7, 4.0, BLUE, 12.0);
        canvas_text(c, text_x, y, "Camera hold mean", BLACK);
    }
}

int save_holds_plot(const char *path, const double *t, const double *angle, size_t n,
                    const static_hold *holds, size_t hold_count, const double *refs,
                    size_t ref_count)
{
    const size_t drawn_refs = ref_count < hold_count ? ref_count : hold_count;
    double low = angle[0], high = angle[0];
    for (size_t i = 1; i < n; i++) {
        low = fmin(low, angle[i]);
        high = fmax(high, angle[i]);
    }
    for (size_t i = 0; i < drawn_refs; i++) {
        low = fmin(low, refs[i]);
        high = fmax(high, refs[i]);
    }
    const axis x = make_axis(t[0], t[n - 1], LEFT, RIGHT);
    const axis y = make_axis(low, high, BOTTOM, TOP);
    png_canvas c = canvas_new(WIDTH, HEIGHT);

    for (size_t i = 0; i < hold_count; i++) {
        canvas_rect(&c, to_pixel(&x, holds[i].start_s), TOP, to_pixel(&x, holds[i].end_s),
                    BOTTOM, BLUE, 0.12);
    }
    draw_axes(&c, &x, &y);
    for (size_t i = 1; i < n; i++) {
        canvas_line(&c, to_pixel(&x, t[i - 1]), to_pixel(&y, angle[i - 1]), to_pixel(&x, t[i]),
                    to_pixel(&y, angle[i]), 1.5, GREY, 0.0);
    }
    for (size_t i = 0; i < hold_count; i++) {
        const double from = to_pixel(&x, holds[i].start_s), to = to_pixel(&x, holds[i].end_s);
        const double mean = to_pixel(&y, holds[i].mean_deg);
        if (i < drawn_refs) {
            const double ref = to_pixel(&y, refs[i]);
            canvas_line(&c, from, ref, to, ref, 4.0, RED, 0.0);
        }
        canvas_line(&c, from, mean, to, mean, 4.0, BLUE, 12.0);
    }
    draw_frame(&c);
    draw_legend(&c, drawn_refs > 0, hold_count > 0);
    const int status = canvas_save(&c, path);
    canvas_free(&c);
    return status;
}
