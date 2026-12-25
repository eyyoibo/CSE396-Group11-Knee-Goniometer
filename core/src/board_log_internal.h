/**
 * @file board_log_internal.h
 * @brief Internal to libkg: the bytes shared by the parts of board_log*.c.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_BOARD_LOG_INTERNAL_H
#define KG_BOARD_LOG_INTERNAL_H

#include "kg/board_log.h"

/* A block in a sector: type, payload length, payload, CRC-32 of all before. */
#define BLOCK_SAMPLES 1u
#define BLOCK_SETTINGS 2u
#define BLOCK_END 3u
#define BLOCK_OVERHEAD 6u

#define SAMPLE_ABSOLUTE 12u /* first sample of a block                   */
#define SAMPLE_DELTA_MAX 15u /* three numbers of at most 5 bytes          */
#define SETTINGS_PAYLOAD 16u
#define END_PAYLOAD 17u

/* All numbers are little-endian, whatever the processor is. */
static inline void put_u16(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static inline void put_u32(uint8_t *out, uint32_t value)
{
    put_u16(out, value);
    put_u16(out + 2, value >> 16);
}

static inline void put_u64(uint8_t *out, uint64_t value)
{
    put_u32(out, (uint32_t)value);
    put_u32(out + 4, (uint32_t)(value >> 32));
}

static inline uint32_t get_u16(const uint8_t *in)
{
    return (uint32_t)in[0] | (uint32_t)in[1] << 8;
}

static inline uint32_t get_u32(const uint8_t *in)
{
    return get_u16(in) | get_u16(in + 2) << 16;
}

static inline uint64_t get_u64(const uint8_t *in)
{
    return (uint64_t)get_u32(in) | (uint64_t)get_u32(in + 4) << 32;
}

void kg_log_header_write(const kg_log_header_t *header, uint8_t out[KG_LOG_HEADER_SIZE]);
bool kg_log_header_read(const uint8_t *image, kg_log_header_t *out);

/** Writes the payload of a settings block. */
void kg_log_settings_write(const kg_log_settings_t *settings, uint8_t out[SETTINGS_PAYLOAD]);

/** Writes the first (@p previous NULL) or a further sample; returns the bytes. */
size_t kg_log_sample_write(const kg_log_sample_t *sample, const kg_log_sample_t *previous,
                           uint8_t *out);

/** Completes a block whose payload is at block + 2; returns its length. */
size_t kg_log_block_seal(uint8_t *block, uint32_t type, size_t payload);

/** Length of the intact block at @p at, 0 if there is none. */
size_t kg_log_block_check(const uint8_t *image, size_t length, size_t at);

/** A line of at most KG_LOG_COMMAND_MAX - 1 characters: letter and up to 3 numbers. */
typedef struct {
    char letter; /* 0: not one of these commands */
    int count;
    uint64_t number[3];
} kg_log_command_t;

kg_log_command_t kg_log_command_read(const char *line);

/** Writes "Q1,2,3"; X takes its second number in hexadecimal. */
void kg_log_command_write(char letter, const uint64_t *numbers, int count,
                          char out[KG_LOG_COMMAND_MAX]);

#endif /* KG_BOARD_LOG_INTERNAL_H */
