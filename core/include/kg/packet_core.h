/**
 * @file packet_core.h
 * @brief Knee Goniometer - Packet/Angle Math (CRC-16, angle conversion,
 * packet framing). The only copy in the repository: the ESP32 firmware
 * (module1_hardware_encoder/src/CMakeLists.txt) and libkg both compile it.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef PACKET_CORE_H
#define PACKET_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "kg/telemetry_packet.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief CRC-16/CCITT-FALSE checksum (poly 0x1021, init 0xFFFF, no
 * reflection, no final XOR). Used over telemetry packet bytes 0-25.
 */
uint16_t compute_crc16(const uint8_t *data, size_t length);

/**
 * @brief Converts a raw quadrature count (relative to a zero offset)
 * into a knee flexion angle in degrees.
 *
 *   angle = direction * (counts - offset) * DEG_PER_COUNT * knee_per_encoder
 *
 * @param counts           Cumulative quadrature count of the encoder.
 * @param offset           Count latched by the 'Z' (zero) command.
 * @param direction        +1 or -1, so that flexion is positive on both
 *                         mirror-mounted knees.
 * @param knee_per_encoder Knee angle per encoder shaft angle: 1.0 for a
 *                         single-axis hinge, 2.0 for a geared two-joint brace.
 * @param clamp            If true, limit the result to
 *                         [ANGLE_MIN_DEG, ANGLE_MAX_DEG].
 */
float calculate_angle_from_counts(int32_t counts, int32_t offset, int32_t direction,
                                  float knee_per_encoder, bool clamp);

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
