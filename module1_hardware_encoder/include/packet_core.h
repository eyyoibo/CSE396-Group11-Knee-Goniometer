/**
 * @file packet_core.h
 * @brief Knee Goniometer - Packet/Angle Math (CRC-16, angle conversion,
 * packet framing), kept separate from main.c for readability.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut
 */

#ifndef PACKET_CORE_H
#define PACKET_CORE_H

#include <stdint.h>
#include "telemetry_packet.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief CRC-16/CCITT-FALSE checksum (poly 0x1021, init 0xFFFF, no
 * reflection, no final XOR). Used over telemetry packet bytes 0-25.
 */
uint16_t compute_crc16(const uint8_t *data, uint16_t length);

/**
 * @brief Converts a raw quadrature count (relative to a zero offset)
 * into a knee flexion angle in degrees, clamped to
 * [ANGLE_MIN_DEG, ANGLE_MAX_DEG].
 */
float calculate_angle_from_counts(int32_t counts, int32_t offset);

/**
 * @brief Fills every field of a 28-byte telemetry_packet_t (header,
 * seq, timestamp, counts, angles) and computes/stores its CRC-16.
 *
 * NOTE: timestamp_ms is passed in (instead of read from esp_timer_get_time()
 * here) precisely so this function has zero hardware dependency and can
 * be unit-tested on a host machine.
 */
void build_telemetry_packet(telemetry_packet_t *pkt, uint32_t seq, uint32_t timestamp_ms,
                             int32_t left_count, int32_t right_count,
                             float left_angle, float right_angle);

#ifdef __cplusplus
}
#endif

#endif /* PACKET_CORE_H */
