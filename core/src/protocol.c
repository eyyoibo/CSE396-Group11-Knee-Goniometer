/**
 * @file protocol.c
 * @brief Host side of the 28-byte telemetry protocol (see kg/protocol.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/protocol.h"

#include <math.h>
#include <string.h>

#include "kg/packet_core.h"

kg_status_t kg_packet_decode(const uint8_t *data, size_t length, kg_packet_t *out)
{
    telemetry_packet_t raw;

    if (data == NULL || out == NULL) {
        return KG_ERR_ARGUMENT;
    }
    if (length != PACKET_SIZE) {
        return KG_ERR_SIZE;
    }
    if (data[0] != PACKET_HEADER_0 || data[1] != PACKET_HEADER_1) {
        return KG_ERR_FORMAT;
    }
    memcpy(&raw, data, sizeof(raw));
    if (compute_crc16(data, PACKET_SIZE - sizeof(raw.crc16)) != raw.crc16) {
        return KG_ERR_CRC;
    }
    out->seq = raw.seq_num;
    out->timestamp_ms = raw.timestamp_ms;
    out->left_count = raw.left_count;
    out->right_count = raw.right_count;
    out->left_angle = raw.left_angle;
    out->right_angle = raw.right_angle;
    return KG_OK;
}

kg_status_t kg_packet_encode(const kg_packet_t *packet, uint8_t out[PACKET_SIZE])
{
    telemetry_packet_t raw;

    if (packet == NULL || out == NULL) {
        return KG_ERR_ARGUMENT;
    }
    build_telemetry_packet(&raw, packet->seq, packet->timestamp_ms, packet->left_count,
                           packet->right_count, packet->left_angle, packet->right_angle);
    memcpy(out, &raw, sizeof(raw));
    return KG_OK;
}

static bool angle_is_plausible(float angle)
{
    return isfinite(angle) && fabsf(angle) <= KG_ANGLE_SANITY_LIMIT_DEG;
}

bool kg_packet_is_plausible(const kg_packet_t *packet)
{
    return packet != NULL && angle_is_plausible(packet->left_angle)
           && angle_is_plausible(packet->right_angle);
}

ptrdiff_t kg_packet_find_header(const uint8_t *data, size_t length)
{
    if (data == NULL) {
        return -1;
    }
    for (size_t i = 0; i + 1 < length; i++) {
        if (data[i] == PACKET_HEADER_0 && data[i + 1] == PACKET_HEADER_1) {
            return (ptrdiff_t)i;
        }
    }
    return -1;
}

void kg_stream_decoder_reset(kg_stream_decoder_t *decoder)
{
    memset(decoder, 0, sizeof(*decoder));
}

/** Drops @p count bytes from the front of the buffer. */
static void discard(kg_stream_decoder_t *decoder, size_t count)
{
    decoder->length -= count;
    decoder->bytes_discarded += count;
    memmove(decoder->buffer, decoder->buffer + count, decoder->length);
}

/** Bytes in front of the first header; a trailing 0xAA may be half a header. */
static size_t bytes_before_header(const kg_stream_decoder_t *decoder)
{
    ptrdiff_t index = kg_packet_find_header(decoder->buffer, decoder->length);

    if (index >= 0) {
        return (size_t)index;
    }
    if (decoder->length > 0 && decoder->buffer[decoder->length - 1] == PACKET_HEADER_0) {
        return decoder->length - 1;
    }
    return decoder->length;
}

/** Adds one byte; true if it completed a valid packet, stored in @p out. */
static bool push_byte(kg_stream_decoder_t *decoder, uint8_t byte, kg_packet_t *out)
{
    decoder->buffer[decoder->length++] = byte;
    for (;;) {
        discard(decoder, bytes_before_header(decoder));
        if (decoder->length < PACKET_SIZE) {
            return false;
        }
        if (kg_packet_decode(decoder->buffer, PACKET_SIZE, out) == KG_OK) {
            decoder->packets++;
            decoder->length = 0;
            return true;
        }
        decoder->crc_errors++;
        discard(decoder, 1);
    }
}

size_t kg_stream_decoder_feed(kg_stream_decoder_t *decoder, const uint8_t *data, size_t length,
                              kg_packet_t *out, size_t capacity, size_t *consumed)
{
    size_t count = 0;
    size_t used = 0;

    /* With @p out full, bytes that cannot complete a packet are still taken. */
    while (used < length && (count < capacity || decoder->length < PACKET_SIZE - 1)) {
        kg_packet_t packet;

        if (push_byte(decoder, data[used++], &packet)) {
            out[count++] = packet;
        }
    }
    *consumed = used;
    return count;
}
