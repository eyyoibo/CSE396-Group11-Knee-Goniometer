/**
 * @file line_buffer.h
 * @brief Collects received bytes until a line is complete.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_LINE_BUFFER_H
#define KG_TOOLS_LINE_BUFFER_H

#include <stdbool.h>
#include <stddef.h>

#define LINE_BUFFER_SIZE 4096

typedef struct {
    size_t length;
    char text[LINE_BUFFER_SIZE]; /**< NUL-terminated once a line is complete */
} line_buffer_t;

/**
 * Adds one byte. True when the line is complete, without its newline; use it and
 * set length to 0. A longer line (noise, wrong baud rate) comes in pieces.
 */
static inline bool line_buffer_add(line_buffer_t *line, char byte)
{
    if (byte != '\n') {
        line->text[line->length++] = byte;
        if (line->length < LINE_BUFFER_SIZE - 1) {
            return false;
        }
    }
    line->text[line->length] = '\0';
    return true;
}

#endif /* KG_TOOLS_LINE_BUFFER_H */
