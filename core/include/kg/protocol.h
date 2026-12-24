/**
 * @file protocol.h
 * @brief Host side of the 28-byte telemetry protocol: decoding, validation
 * and framing of the byte stream.
 *
 * The layout itself is defined in kg/telemetry_packet.h and shared with the
 * firmware. Hosts are little-endian, like the wire format.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_PROTOCOL_H
#define KG_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/status.h"
#include "kg/telemetry_packet.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Angles beyond one revolution cannot come from a knee: a corrupted frame
 *  that slipped past the CRC, or a firmware bug. */
#define KG_ANGLE_SANITY_LIMIT_DEG 360.0f

/** One decoded packet, naturally aligned (no header, no CRC). */
typedef struct {
    uint32_t seq;
    uint32_t timestamp_ms;
    int32_t left_count;
    int32_t right_count;
    float left_angle;
    float right_angle;
} kg_packet_t;

/**
 * @brief Decodes one packet.
 * @return KG_OK, KG_ERR_SIZE (not 28 bytes), KG_ERR_FORMAT (wrong header),
 *         KG_ERR_CRC or KG_ERR_ARGUMENT. @p out is written only on KG_OK.
 */
kg_status_t kg_packet_decode(const uint8_t *data, size_t length, kg_packet_t *out);

/** @brief Writes @p packet as 28 bytes with header and CRC. */
kg_status_t kg_packet_encode(const kg_packet_t *packet, uint8_t out[PACKET_SIZE]);

/**
 * @brief True if both angles are finite and within one revolution.
 *
 * The firmware does not clamp angles by default, so small negative angles
 * (hyperextension, zero drift) are valid.
 */
bool kg_packet_is_plausible(const kg_packet_t *packet);

/** @brief Index of the first 0xAA 0x55 in @p data, or -1. */
ptrdiff_t kg_packet_find_header(const uint8_t *data, size_t length);

/**
 * @brief Extracts packets from a continuous byte stream.
 *
 * Serial reads return arbitrary chunks: a packet can be split across reads,
 * and the stream may start in the middle of one. The decoder searches for the
 * header, checks each 28-byte candidate with the CRC and, when it is corrupt,
 * drops one byte and searches again. The counters are cumulative.
 */
typedef struct {
    uint64_t packets;         /**< Valid packets                                 */
    uint64_t crc_errors;      /**< 28-byte candidates with a header but bad CRC  */
    uint64_t bytes_discarded; /**< Bytes skipped while searching                 */
    size_t length;            /**< Bytes waiting in @c buffer                    */
    uint8_t buffer[PACKET_SIZE];
} kg_stream_decoder_t;

/** @brief Clears the buffer and the counters; also the initialiser. */
void kg_stream_decoder_reset(kg_stream_decoder_t *decoder);

/**
 * @brief Feeds received bytes and collects the packets they complete.
 *
 * Stops at a byte that may complete a packet when @p out is full; call again
 * with the rest of the input. With length / PACKET_SIZE + 1 entries the whole
 * input is always used.
 *
 * @param consumed Number of input bytes used.
 * @return Number of packets written to @p out.
 */
size_t kg_stream_decoder_feed(kg_stream_decoder_t *decoder, const uint8_t *data, size_t length,
                              kg_packet_t *out, size_t capacity, size_t *consumed);

#ifdef __cplusplus
}
#endif

#endif /* KG_PROTOCOL_H */
