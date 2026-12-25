/**
 * @file board_log_format.c
 * @brief How a recording lies in a flash sector (see kg/board_log.h).
 *
 * Image of a sector: a header of 64 bytes, then blocks. A block of samples
 * starts with one complete sample; the others are differences to the one before
 * (time, left, right) as numbers of 1 to 5 bytes. At 50 Hz a sample takes 3 to
 * 5 bytes instead of 12.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <string.h>

#include "board_log_internal.h"
#include "kg/packet_core.h"

#define MAGIC 0x314C474Bu /* "KGL1" */
#define VERSION 1u

#define FLAG_CLAMP 1u
#define FLAG_LEFT_NEGATIVE 2u
#define FLAG_RIGHT_NEGATIVE 4u

/* Header fields; the settings take the bytes of a settings block. */
enum {
    AT_MAGIC = 0,
    AT_VERSION = 4,
    AT_ID = 8,
    AT_NONCE = 12,
    AT_INDEX = 16,
    AT_WRITE_SEQ = 20,
    AT_BOOT = 24,
    AT_UPTIME = 28,
    AT_UNIX = 32,
    AT_SETTINGS = 40,
    AT_SAMPLES = 56,
    AT_CRC = 60
};

uint32_t kg_log_crc32(uint32_t crc, const void *data, size_t length)
{
    static const uint32_t table[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
        0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
        0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C
    };
    const uint8_t *bytes = data;

    crc = ~crc;
    for (size_t i = 0; i < length; i++) {
        crc ^= bytes[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return ~crc;
}

uint32_t kg_log_checksum_add(uint32_t checksum, uint32_t index, uint32_t length, uint32_t crc)
{
    uint8_t entry[12];

    put_u32(entry, index);
    put_u32(entry + 4, length);
    put_u32(entry + 8, crc);
    return kg_log_crc32(checksum, entry, sizeof(entry));
}

/* ----------------------------------------------------------------- writing */

void kg_log_settings_write(const kg_log_settings_t *settings, uint8_t out[SETTINGS_PAYLOAD])
{
    uint32_t ratio;

    memcpy(&ratio, &settings->knee_per_encoder, sizeof(ratio));
    put_u32(out, (uint32_t)settings->left_offset);
    put_u32(out + 4, (uint32_t)settings->right_offset);
    put_u32(out + 8, ratio);
    put_u16(out + 12, settings->period_ms);
    put_u16(out + 14, (settings->clamp ? FLAG_CLAMP : 0u)
                          | (settings->left_direction < 0 ? FLAG_LEFT_NEGATIVE : 0u)
                          | (settings->right_direction < 0 ? FLAG_RIGHT_NEGATIVE : 0u));
}

static void read_settings(const uint8_t *in, kg_log_settings_t *out)
{
    uint32_t ratio = get_u32(in + 8);
    uint32_t flags = get_u16(in + 14);

    out->left_offset = (int32_t)get_u32(in);
    out->right_offset = (int32_t)get_u32(in + 4);
    memcpy(&out->knee_per_encoder, &ratio, sizeof(ratio));
    out->period_ms = (uint16_t)get_u16(in + 12);
    out->clamp = (flags & FLAG_CLAMP) != 0;
    out->left_direction = (flags & FLAG_LEFT_NEGATIVE) != 0 ? -1 : 1;
    out->right_direction = (flags & FLAG_RIGHT_NEGATIVE) != 0 ? -1 : 1;
}

void kg_log_header_write(const kg_log_header_t *header, uint8_t out[KG_LOG_HEADER_SIZE])
{
    put_u32(out + AT_MAGIC, MAGIC);
    put_u32(out + AT_VERSION, VERSION | (uint32_t)KG_LOG_HEADER_SIZE << 16);
    put_u32(out + AT_ID, header->id);
    put_u32(out + AT_NONCE, header->nonce);
    put_u32(out + AT_INDEX, header->index);
    put_u32(out + AT_WRITE_SEQ, header->write_seq);
    put_u32(out + AT_BOOT, header->boot);
    put_u32(out + AT_UPTIME, header->start_uptime_ms);
    put_u64(out + AT_UNIX, header->start_unix_ms);
    kg_log_settings_write(&header->settings, out + AT_SETTINGS);
    put_u32(out + AT_SAMPLES, header->samples_before);
    put_u32(out + AT_CRC, kg_log_crc32(0, out, AT_CRC));
}

bool kg_log_header_read(const uint8_t *image, kg_log_header_t *out)
{
    if (get_u32(image + AT_MAGIC) != MAGIC
        || get_u32(image + AT_VERSION) != (VERSION | (uint32_t)KG_LOG_HEADER_SIZE << 16)
        || get_u32(image + AT_CRC) != kg_log_crc32(0, image, AT_CRC)) {
        return false;
    }
    out->id = get_u32(image + AT_ID);
    out->nonce = get_u32(image + AT_NONCE);
    out->index = get_u32(image + AT_INDEX);
    out->write_seq = get_u32(image + AT_WRITE_SEQ);
    out->boot = get_u32(image + AT_BOOT);
    out->start_uptime_ms = get_u32(image + AT_UPTIME);
    out->start_unix_ms = get_u64(image + AT_UNIX);
    read_settings(image + AT_SETTINGS, &out->settings);
    out->samples_before = get_u32(image + AT_SAMPLES);
    return true;
}

static size_t put_varint(uint8_t *out, uint32_t value)
{
    size_t length = 0;

    while (value >= 0x80) {
        out[length++] = (uint8_t)(value | 0x80);
        value >>= 7;
    }
    out[length++] = (uint8_t)value;
    return length;
}

/** Small numbers for small differences of either sign; wraps like uint32_t. */
static uint32_t zigzag(int32_t value, int32_t previous)
{
    uint32_t difference = (uint32_t)value - (uint32_t)previous;

    return difference << 1 ^ (0u - (difference >> 31));
}

static int32_t unzigzag(uint32_t code, int32_t previous)
{
    return (int32_t)((uint32_t)previous + (code >> 1 ^ (0u - (code & 1))));
}

size_t kg_log_sample_write(const kg_log_sample_t *sample, const kg_log_sample_t *previous,
                           uint8_t *out)
{
    size_t length;

    if (previous == NULL) {
        put_u32(out, sample->time_ms);
        put_u32(out + 4, (uint32_t)sample->left_count);
        put_u32(out + 8, (uint32_t)sample->right_count);
        return SAMPLE_ABSOLUTE;
    }
    length = put_varint(out, sample->time_ms - previous->time_ms);
    length += put_varint(out + length, zigzag(sample->left_count, previous->left_count));
    length += put_varint(out + length, zigzag(sample->right_count, previous->right_count));
    return length;
}

size_t kg_log_block_seal(uint8_t *block, uint32_t type, size_t payload)
{
    block[0] = (uint8_t)type;
    block[1] = (uint8_t)payload;
    put_u32(block + 2 + payload, kg_log_crc32(0, block, 2 + payload));
    return payload + BLOCK_OVERHEAD;
}

/* ----------------------------------------------------------------- reading */

size_t kg_log_block_check(const uint8_t *image, size_t length, size_t at)
{
    size_t payload;

    if (at + BLOCK_OVERHEAD > length || image[at] == 0xFF) {
        return 0;
    }
    payload = image[at + 1];
    if (payload > KG_LOG_BLOCK_MAX || at + BLOCK_OVERHEAD + payload > length
        || get_u32(image + at + 2 + payload) != kg_log_crc32(0, image + at, 2 + payload)) {
        return 0;
    }
    return payload + BLOCK_OVERHEAD;
}

size_t kg_log_image_length(const uint8_t *image, size_t capacity)
{
    kg_log_header_t header;
    size_t at = KG_LOG_HEADER_SIZE;
    size_t block;

    if (capacity < KG_LOG_HEADER_SIZE || !kg_log_header_read(image, &header)) {
        return 0;
    }
    while ((block = kg_log_block_check(image, capacity, at)) > 0) {
        at += block;
        if (image[at - block] == BLOCK_END) {
            break;
        }
    }
    return at;
}

bool kg_log_reader_open(kg_log_reader_t *reader, const uint8_t *image, size_t length)
{
    memset(reader, 0, sizeof(*reader));
    if (image == NULL || length < KG_LOG_HEADER_SIZE
        || !kg_log_header_read(image, &reader->header)) {
        return false;
    }
    reader->settings = reader->header.settings;
    reader->image = image;
    reader->length = length;
    reader->at = KG_LOG_HEADER_SIZE;
    reader->sample.index = reader->header.samples_before - 1; /* the next one adds 1 */
    return true;
}

static bool read_varint(kg_log_reader_t *reader, uint32_t *out)
{
    *out = 0;
    for (int shift = 0; shift < 35 && reader->at < reader->block_end; shift += 7) {
        uint8_t byte = reader->image[reader->at++];

        *out |= (uint32_t)(byte & 0x7F) << shift;
        if (byte < 0x80) {
            return true;
        }
    }
    return false;
}

static bool read_sample(kg_log_reader_t *reader)
{
    const uint8_t *in = reader->image + reader->at;
    kg_log_sample_t *sample = &reader->sample;
    uint32_t time;
    uint32_t left;
    uint32_t right;

    if (reader->absolute) {
        if (reader->block_end - reader->at < SAMPLE_ABSOLUTE) {
            return false;
        }
        sample->time_ms = get_u32(in);
        sample->left_count = (int32_t)get_u32(in + 4);
        sample->right_count = (int32_t)get_u32(in + 8);
        reader->at += SAMPLE_ABSOLUTE;
        reader->absolute = false;
        return true;
    }
    if (!read_varint(reader, &time) || !read_varint(reader, &left)
        || !read_varint(reader, &right)) {
        return false;
    }
    sample->time_ms += time;
    sample->left_count = unzigzag(left, sample->left_count);
    sample->right_count = unzigzag(right, sample->right_count);
    return true;
}

/** Enters the next block; false at the end of the valid data. */
static bool next_block(kg_log_reader_t *reader)
{
    size_t block = kg_log_block_check(reader->image, reader->length, reader->at);
    const uint8_t *payload = reader->image + reader->at + 2;

    if (block == 0) {
        return false;
    }
    switch (reader->image[reader->at]) {
        case BLOCK_SAMPLES:
            reader->block_end = reader->at + block - 4;
            reader->at += 2;
            reader->absolute = true;
            return true;
        case BLOCK_SETTINGS:
            if (block == SETTINGS_PAYLOAD + BLOCK_OVERHEAD) {
                read_settings(payload, &reader->settings);
            }
            break;
        case BLOCK_END:
            if (block == END_PAYLOAD + BLOCK_OVERHEAD) {
                reader->end = (kg_log_end_t)payload[0];
                reader->end_unix_ms = get_u64(payload + 9);
            }
            reader->length = reader->at + block; /* nothing follows */
            break;
        default:
            break; /* a kind this version does not know */
    }
    reader->at += block;
    return true;
}

bool kg_log_reader_next(kg_log_reader_t *reader, kg_log_sample_t *out)
{
    const kg_log_settings_t *settings = &reader->settings;

    while (reader->block_end == 0 || reader->at >= reader->block_end) {
        if (reader->block_end != 0) {
            reader->at = reader->block_end + 4;
            reader->block_end = 0;
        }
        if (!next_block(reader)) {
            return false;
        }
    }
    if (!read_sample(reader)) {
        reader->length = reader->at; /* a block that is intact but wrong: stop here */
        reader->block_end = 0;
        return false;
    }
    reader->sample.index++;
    *out = reader->sample;
    out->left_angle = calculate_angle_from_counts(out->left_count, settings->left_offset,
                                                  settings->left_direction,
                                                  settings->knee_per_encoder, settings->clamp);
    out->right_angle = calculate_angle_from_counts(out->right_count, settings->right_offset,
                                                   settings->right_direction,
                                                   settings->knee_per_encoder, settings->clamp);
    return true;
}
