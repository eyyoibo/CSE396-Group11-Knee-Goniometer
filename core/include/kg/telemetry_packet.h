/**
 * @file telemetry_packet.h
 * @brief Knee Goniometer - Binary Telemetry Packet Definitions & Constants
 *
 * Defines the packed 28-byte binary telemetry frame, command codes,
 * and hardware encoder resolution conversion parameters.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef TELEMETRY_PACKET_H
#define TELEMETRY_PACKET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ===================== Hardware Constants ===================== */

#define PACKET_HEADER_0         0xAA
#define PACKET_HEADER_1         0x55

/** Encoder resolution parameters */
#define ENCODER_PPR             5000        /* Pulses Per Revolution            */
#define QUADRATURE_MULTIPLIER   4           /* 4x quadrature edge decoding      */
#define COUNTS_PER_REV          (ENCODER_PPR * QUADRATURE_MULTIPLIER)  /* 20000 */
#define DEG_PER_COUNT           (360.0f / (float)COUNTS_PER_REV)       /* 0.018 */

/** Streaming frequency (power-on default; a host 'R' command can change
 *  the live rate at runtime - see config_command_t below) */
#define TX_FREQ_HZ              50          /* 50 Hz streaming rate             */
#define TX_PERIOD_MS            (1000 / TX_FREQ_HZ)                    /* 20 ms */

/** Exact packet payload size */
#define PACKET_SIZE             28

/** Physiological knee flexion range, used only when ANGLE_CLAMP_ENABLE
 *  is set in config.h (issue_04: "configurable clamping"). */
#define ANGLE_MIN_DEG            0.0f
#define ANGLE_MAX_DEG            180.0f

/* ===================== Command Definitions ===================== */

/**
 * @brief Single-byte ASCII control commands received over Bluetooth SPP.
 *
 * These act the instant the byte arrives and need no terminator.
 */
typedef enum {
    CMD_ZERO    = 'Z',   /**< Calibrate current encoder counts to 0.0 degrees */
    CMD_START   = 'S',   /**< Start continuous telemetry streaming            */
    CMD_PAUSE   = 'P'    /**< Pause telemetry streaming                       */
} command_t;

/**
 * @brief First letter of a settings command line, terminated by a newline.
 *
 * These change, while the device runs, the measurement settings that
 * config.h only supplies power-on defaults for. Nothing is written to
 * flash: a restart returns to the config.h values.
 *
 *   R<hz>          stream rate in Hz, TX_FREQ_MIN_HZ..TX_FREQ_MAX_HZ  ("R50")
 *   F<nanoseconds> PCNT glitch filter width, 0 = off                  ("F1000")
 *   G<ratio>       knee angle per encoder shaft angle                 ("G2.0")
 *   D<left>,<right> counting direction of each encoder, +1 or -1      ("D1,-1")
 *   C<0|1>         clamp the angle to [ANGLE_MIN_DEG, ANGLE_MAX_DEG]  ("C1")
 *
 * The host-side encoder/decoder for exactly these lines lives in
 * shared/device_commands.py; keep the two in step.
 */
typedef enum {
    CFG_RATE      = 'R',  /**< Telemetry packet rate (Hz)                     */
    CFG_FILTER    = 'F',  /**< PCNT glitch filter width (ns), 0 = disabled    */
    CFG_RATIO     = 'G',  /**< Knee angle per encoder shaft angle             */
    CFG_DIRECTION = 'D',  /**< Per-encoder counting direction, +1 / -1        */
    CFG_CLAMP     = 'C'   /**< Angle clamping on / off                        */
} config_command_t;

/** Longest settings line accepted, including the terminator. */
#define CONFIG_LINE_MAX         32

/* ===================== Device State Definitions ===================== */

typedef enum {
    STATE_IDLE        = 0,  /**< Waiting for connection / paused                */
    STATE_STREAMING   = 1,  /**< Actively transmitting 50 Hz telemetry packets  */
    STATE_CALIBRATING = 2   /**< Processing zero-calibration command            */
} device_state_t;

/* ===================== Telemetry Packet Structure ===================== */

/**
 * @brief 28-byte packed binary telemetry frame transmitted over Bluetooth SPP.
 */
typedef struct __attribute__((packed)) {
    uint8_t  header[2];      /**< Fixed magic bytes: {0xAA, 0x55}               */
    uint32_t seq_num;        /**< Incremental packet counter                    */
    uint32_t timestamp_ms;   /**< Uptime timestamp in milliseconds              */
    int32_t  left_count;     /**< Left knee cumulative quadrature count         */
    int32_t  right_count;    /**< Right knee cumulative quadrature count        */
    float    left_angle;     /**< Left knee calculated angle (degrees)          */
    float    right_angle;    /**< Right knee calculated angle (degrees)         */
    uint16_t crc16;          /**< CRC-16/CCITT checksum over bytes 0-25         */
} telemetry_packet_t;

#ifdef __cplusplus
static_assert(sizeof(telemetry_packet_t) == PACKET_SIZE, "telemetry_packet_t must be exactly 28 bytes");
#else
_Static_assert(sizeof(telemetry_packet_t) == PACKET_SIZE, "telemetry_packet_t must be exactly 28 bytes");
#endif

/* This header only defines data layout (struct/enum/#define). The actual
 * logic functions (CRC-16, angle conversion, packet builder) live in
 * packet_core.h / packet_core.c. */

#ifdef __cplusplus
}
#endif

#endif /* TELEMETRY_PACKET_H */
