/**
 * @file packet_core.c
 * @brief Knee Goniometer - Hardware-Independent Packet/Angle Math (impl.)
 *
 * See packet_core.h for why this file must stay free of ESP-IDF includes.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "packet_core.h"

uint16_t compute_crc16(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < length; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x8000) {
                crc = (uint16_t)((crc << 1) ^ 0x1021);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

float calculate_angle_from_counts(int32_t counts, int32_t offset, int32_t direction,
                                  float knee_per_encoder, bool clamp)
{
    float angle = (float)(direction * (counts - offset)) * (float)DEG_PER_COUNT
                  * knee_per_encoder;
    if (clamp) {
        if (angle < ANGLE_MIN_DEG) {
            angle = ANGLE_MIN_DEG;
        } else if (angle > ANGLE_MAX_DEG) {
            angle = ANGLE_MAX_DEG;
        }
    }
    return angle;
}

void build_telemetry_packet(telemetry_packet_t *pkt, uint32_t seq, uint32_t timestamp_ms,
                             int32_t left_count, int32_t right_count,
                             float left_angle, float right_angle)
{
    pkt->header[0] = PACKET_HEADER_0;
    pkt->header[1] = PACKET_HEADER_1;
    pkt->seq_num = seq;
    pkt->timestamp_ms = timestamp_ms;
    pkt->left_count = left_count;
    pkt->right_count = right_count;
    pkt->left_angle = left_angle;
    pkt->right_angle = right_angle;
    pkt->crc16 = compute_crc16((const uint8_t *)pkt, PACKET_SIZE - 2);
}
