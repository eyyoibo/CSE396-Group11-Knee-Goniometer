/**
 * @file png_canvas.c
 * @brief Drawing and PNG output, see png_canvas.h.
 *
 * The PNG data uses fixed Huffman codes and only repeats of the previous byte.
 * With the "up" row filter a plot is mostly zeros, so that is small enough.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "png_canvas.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tool_util.h"

/* ----------------------------------------------------------------
 * Drawing
 * ---------------------------------------------------------------- */
png_canvas canvas_new(int width, int height)
{
    png_canvas c = { width, height, NULL };
    const size_t size = (size_t)width * (size_t)height * 3;
    c.rgb = tool_alloc(size, 1);
    memset(c.rgb, 255, size);
    return c;
}

void canvas_free(png_canvas *c)
{
    free(c->rgb);
    c->rgb = NULL;
}

static void blend(png_canvas *c, int x, int y, png_colour colour, double opacity)
{
    if (x < 0 || y < 0 || x >= c->width || y >= c->height || opacity <= 0.0) {
        return;
    }
    uint8_t *p = c->rgb + ((size_t)y * (size_t)c->width + (size_t)x) * 3;
    const uint8_t want[3] = { colour.r, colour.g, colour.b };
    for (int i = 0; i < 3; i++) {
        p[i] = (uint8_t)lround(p[i] + (want[i] - p[i]) * fmin(opacity, 1.0));
    }
}

void canvas_rect(png_canvas *c, double x0, double y0, double x1, double y1, png_colour colour,
                 double opacity)
{
    for (int y = (int)lround(y0); y < (int)lround(y1); y++) {
        for (int x = (int)lround(x0); x < (int)lround(x1); x++) {
            blend(c, x, y, colour, opacity);
        }
    }
}

void canvas_line(png_canvas *c, double x0, double y0, double x1, double y1, double thickness,
                 png_colour colour, double dash)
{
    const double dx = x1 - x0, dy = y1 - y0, length = hypot(dx, dy);
    const double reach = thickness / 2.0 + 1.0;
    const int left = (int)floor(fmax(fmin(x0, x1) - reach, 0.0));
    const int right = (int)ceil(fmin(fmax(x0, x1) + reach, c->width - 1.0));
    const int top = (int)floor(fmax(fmin(y0, y1) - reach, 0.0));
    const int bottom = (int)ceil(fmin(fmax(y0, y1) + reach, c->height - 1.0));

    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            /* Distance of the pixel to the segment gives the coverage. */
            double along = length > 0.0 ? ((x - x0) * dx + (y - y0) * dy) / length : 0.0;
            along = fmin(fmax(along, 0.0), length);
            if (dash > 0.0 && fmod(along, dash * 1.5) > dash) {
                continue;
            }
            const double px = length > 0.0 ? x0 + dx * along / length : x0;
            const double py = length > 0.0 ? y0 + dy * along / length : y0;
            blend(c, x, y, colour, thickness / 2.0 + 0.5 - hypot(x - px, y - py));
        }
    }
}

/* 5 x 7 pixel characters, one byte per row, bit 4 = left column. */
typedef struct {
    char character;
    uint8_t rows[7];
} glyph;

static const glyph FONT[] = {
    { '0', { 14, 17, 19, 21, 25, 17, 14 } }, { '1', { 4, 12, 4, 4, 4, 4, 14 } },
    { '2', { 14, 17, 1, 2, 4, 8, 31 } },     { '3', { 31, 2, 4, 2, 1, 17, 14 } },
    { '4', { 2, 6, 10, 18, 31, 2, 2 } },     { '5', { 31, 16, 30, 1, 1, 17, 14 } },
    { '6', { 6, 8, 16, 30, 17, 17, 14 } },   { '7', { 31, 1, 2, 4, 8, 8, 8 } },
    { '8', { 14, 17, 17, 14, 17, 17, 14 } }, { '9', { 14, 17, 17, 15, 1, 2, 12 } },
    { '.', { 0, 0, 0, 0, 0, 12, 12 } },      { ',', { 0, 0, 0, 0, 12, 4, 8 } },
    { '-', { 0, 0, 0, 31, 0, 0, 0 } },       { '(', { 2, 4, 8, 8, 8, 4, 2 } },
    { ')', { 8, 4, 2, 2, 2, 4, 8 } },        { 'C', { 14, 17, 16, 16, 16, 17, 14 } },
    { 'K', { 17, 18, 20, 24, 20, 18, 17 } }, { 'R', { 30, 17, 17, 30, 20, 18, 17 } },
    { 'T', { 31, 4, 4, 4, 4, 4, 4 } },       { 'a', { 0, 0, 14, 1, 15, 17, 15 } },
    { 'c', { 0, 0, 14, 16, 16, 17, 14 } },   { 'd', { 1, 1, 13, 19, 17, 17, 15 } },
    { 'e', { 0, 0, 14, 17, 31, 16, 14 } },   { 'f', { 6, 9, 8, 28, 8, 8, 8 } },
    { 'g', { 0, 15, 17, 17, 15, 1, 14 } },   { 'h', { 16, 16, 22, 25, 17, 17, 17 } },
    { 'i', { 4, 0, 12, 4, 4, 4, 14 } },      { 'l', { 12, 4, 4, 4, 4, 4, 14 } },
    { 'm', { 0, 0, 26, 21, 21, 17, 17 } },   { 'n', { 0, 0, 22, 25, 17, 17, 17 } },
    { 'o', { 0, 0, 14, 17, 17, 17, 14 } },   { 'r', { 0, 0, 22, 25, 16, 16, 16 } },
    { 's', { 0, 0, 14, 16, 14, 1, 30 } },    { 'v', { 0, 0, 17, 17, 17, 10, 4 } },
    { 'w', { 0, 0, 17, 17, 21, 21, 10 } },   { 'x', { 0, 0, 17, 10, 4, 10, 17 } },
};

static bool glyph_pixel(char character, int column, int row)
{
    for (size_t i = 0; i < sizeof FONT / sizeof *FONT; i++) {
        if (FONT[i].character == character) {
            return (FONT[i].rows[row] >> (4 - column)) & 1;
        }
    }
    return false; /* also the space */
}

void canvas_text(png_canvas *c, int x, int y, const char *text, png_colour colour)
{
    for (int i = 0; text[i] != '\0'; i++) {
        for (int v = 0; v < CANVAS_CHAR_HEIGHT; v++) {
            for (int u = 0; u < 10; u++) {
                if (glyph_pixel(text[i], u / 2, v / 2)) {
                    blend(c, x + i * CANVAS_CHAR_WIDTH + u, y + v, colour, 1.0);
                }
            }
        }
    }
}

void canvas_text_up(png_canvas *c, int x, int y, const char *text, png_colour colour)
{
    for (int i = 0; text[i] != '\0'; i++) {
        for (int v = 0; v < CANVAS_CHAR_HEIGHT; v++) {
            for (int u = 0; u < 10; u++) {
                if (glyph_pixel(text[i], u / 2, v / 2)) {
                    blend(c, x + v, y - i * CANVAS_CHAR_WIDTH - u, colour, 1.0);
                }
            }
        }
    }
}

/* ----------------------------------------------------------------
 * PNG
 * ---------------------------------------------------------------- */
typedef struct {
    uint8_t *data;
    size_t size;
    uint32_t bits; /**< bits not written yet, lowest first */
    int bit_count;
} byte_writer;

static void put_bits(byte_writer *w, uint32_t value, int count)
{
    w->bits |= value << w->bit_count;
    w->bit_count += count;
    while (w->bit_count >= 8) {
        w->data[w->size++] = (uint8_t)w->bits;
        w->bits >>= 8;
        w->bit_count -= 8;
    }
}

/** Huffman codes go out highest bit first. */
static void put_code(byte_writer *w, uint32_t code, int length)
{
    uint32_t reversed = 0;
    for (int i = 0; i < length; i++) {
        reversed |= ((code >> i) & 1U) << (length - 1 - i);
    }
    put_bits(w, reversed, length);
}

/** Literal, end or length symbol of the fixed Huffman code. */
static void put_symbol(byte_writer *w, uint32_t symbol)
{
    if (symbol < 144) {
        put_code(w, 48 + symbol, 8);
    } else if (symbol < 256) {
        put_code(w, 400 + symbol - 144, 9);
    } else if (symbol < 280) {
        put_code(w, symbol - 256, 7);
    } else {
        put_code(w, 192 + symbol - 280, 8);
    }
}

/** zlib stream of @p n bytes; w->data needs room for 9 bits per byte + 16. */
static void compress_bytes(byte_writer *w, const uint8_t *in, size_t n)
{
    uint32_t a = 1, b = 0;
    w->data[w->size++] = 0x78;
    w->data[w->size++] = 0x01;
    put_bits(w, 1, 1); /* last block */
    put_bits(w, 1, 2); /* fixed Huffman codes */
    for (size_t i = 0; i < n;) {
        size_t run = 0;
        while (i > 0 && run < 258 && i + run < n && in[i + run] == in[i - 1]) {
            run++;
        }
        if (run == 258) {
            put_symbol(w, 285);
        } else if (run >= 3) {
            run = run < 10 ? run : 10; /* lengths 3 - 10 have no extra bits */
            put_symbol(w, 257 + (uint32_t)run - 3);
        } else {
            put_symbol(w, in[i]);
            i++;
            continue;
        }
        put_code(w, 0, 5); /* distance 1: repeat the previous byte */
        i += run;
    }
    put_symbol(w, 256);
    put_bits(w, 0, (8 - w->bit_count) % 8);

    for (size_t i = 0; i < n; i++) {
        a = (a + in[i]) % 65521;
        b = (b + a) % 65521;
    }
    const uint32_t adler = b << 16 | a;
    for (int shift = 24; shift >= 0; shift -= 8) {
        w->data[w->size++] = (uint8_t)(adler >> shift);
    }
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = crc & 1U ? crc >> 1 ^ 0xEDB88320U : crc >> 1;
        }
    }
    return crc;
}

static void big_endian(uint8_t out[4], uint32_t value)
{
    for (int i = 0; i < 4; i++) {
        out[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

static bool write_chunk(FILE *f, const char *type, const uint8_t *data, size_t n)
{
    uint8_t number[4];
    uint32_t crc = crc32_update(0xFFFFFFFFU, (const uint8_t *)type, 4);
    crc = ~crc32_update(crc, data, n);
    big_endian(number, (uint32_t)n);
    bool ok = fwrite(number, 1, 4, f) == 4 && fwrite(type, 1, 4, f) == 4 &&
              fwrite(data, 1, n, f) == n;
    big_endian(number, crc);
    return ok && fwrite(number, 1, 4, f) == 4;
}

int canvas_save(const png_canvas *c, const char *path)
{
    static const uint8_t signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    const size_t stride = (size_t)c->width * 3, rows = (size_t)c->height;
    const size_t raw_size = (stride + 1) * rows;
    uint8_t *raw = tool_alloc(raw_size, 1);
    byte_writer w = { tool_alloc(raw_size + raw_size / 8 + 64, 1), 0, 0, 0 };
    uint8_t header[13] = { 0 };

    for (size_t y = 0; y < rows; y++) {
        uint8_t *line = raw + y * (stride + 1);
        const uint8_t *row = c->rgb + y * stride;
        line[0] = 2; /* filter "up": difference to the row above */
        for (size_t x = 0; x < stride; x++) {
            line[1 + x] = (uint8_t)(row[x] - (y > 0 ? c->rgb[(y - 1) * stride + x] : 0));
        }
    }
    compress_bytes(&w, raw, raw_size);
    big_endian(header, (uint32_t)c->width);
    big_endian(header + 4, (uint32_t)c->height);
    header[8] = 8; /* bits per channel */
    header[9] = 2; /* RGB */

    FILE *f = tool_fopen(path, "wb");
    bool ok = f != NULL;
    if (ok) {
        ok = fwrite(signature, 1, 8, f) == 8 && write_chunk(f, "IHDR", header, 13) &&
             write_chunk(f, "IDAT", w.data, w.size) && write_chunk(f, "IEND", header, 0);
        ok = fclose(f) == 0 && ok;
    }
    free(raw);
    free(w.data);
    return ok ? 0 : -1;
}
