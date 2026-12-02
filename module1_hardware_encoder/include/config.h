/**
 * @file config.h
 * @brief Knee Goniometer Firmware - Hardware Pin Mapping & Build-Time Config
 *
 * Central place for everything that depends on the physical wiring and the
 * mechanical build (see module1_hardware_encoder/docs/WIRING.md for the full
 * schematic).
 *
 * Signal chain: one encoder per knee -> ONE AM26LV32 quad differential line
 * receiver (all four receivers used, powered from 3.3 V) -> ESP32 GPIO.
 * If the real wiring ends up different, this is the ONLY file that should
 * need editing - do not hardcode GPIO numbers anywhere else.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef CONFIG_H
#define CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* ===================== Left Knee Encoder (PCNT Unit 0) ===================== */
/* AM26LV32 receivers 1 and 2, see WIRING.md section 4 */
#define GPIO_LEFT_ENCODER_A      18   /* AM26LV32 pin 3  (1Y) - Channel A, 3.3 V logic */
#define GPIO_LEFT_ENCODER_B      19   /* AM26LV32 pin 5  (2Y) - Channel B, 3.3 V logic */

/* ===================== Right Knee Encoder (PCNT Unit 1) ===================== */
/* AM26LV32 receivers 3 and 4, see WIRING.md section 4 */
#define GPIO_RIGHT_ENCODER_A     22   /* AM26LV32 pin 11 (3Y) - Channel A, 3.3 V logic */
#define GPIO_RIGHT_ENCODER_B     23   /* AM26LV32 pin 13 (4Y) - Channel B, 3.3 V logic */

/* ===================== Mechanical Configuration ===================== */
/* Counting direction of each encoder. The two encoders are mounted as mirror
 * images on the left and right knee, so one of them normally counts negative
 * during flexion. Set to +1 or -1 during bench calibration so that knee
 * flexion produces a POSITIVE angle on both sides.
 * TODO(bench): bend each knee after 'Z'; if its angle goes negative,
 * flip the sign of that side here. */
#define LEFT_ENCODER_DIRECTION   (+1)
#define RIGHT_ENCODER_DIRECTION  (+1)

/* Knee angle per encoder shaft angle.
 *   1.0f -> single-axis hinge brace: the encoder shaft turns with the knee.
 *   2.0f -> geared two-joint (polycentric) brace with the encoder on one
 *           joint: the knee angle is twice the encoder shaft angle.
 * TODO(team): set this once the brace type is decided. */
#define KNEE_ANGLE_PER_ENCODER_ANGLE   1.0f

/* Clamp the transmitted angle to [ANGLE_MIN_DEG, ANGLE_MAX_DEG]
 * (telemetry_packet.h). Disabled by default: small negative angles
 * (hyperextension, zero drift) must stay visible when the encoder is used
 * as the reference for the camera comparison. The raw counts are never
 * clamped either way. */
#define ANGLE_CLAMP_ENABLE       0

/* ===================== PCNT Hardware Settings ===================== */
/* Glitch filter width in nanoseconds (~1 us, as required by issue_01) */
#define PCNT_GLITCH_FILTER_NS    1000

/* The ESP32 classic PCNT register is 16-bit signed. With accum_count
 * enabled the driver itself adds the limit to an internal accumulator
 * every time the counter reaches one of these values, so
 * pcnt_unit_get_count() always returns the full 32-bit position.
 * Large limits keep the number of overflow interrupts low. */
#define PCNT_HIGH_LIMIT          30000
#define PCNT_LOW_LIMIT           (-30000)

/* ===================== Bluetooth Classic SPP Settings ===================== */
#define BT_DEVICE_NAME           "ESP32_GONIOMETER"
#define BT_SPP_SERVER_NAME       "GONIOMETER_SPP_SERVER"

/* PIN for Bluetooth legacy pairing (SSP is disabled in sdkconfig.defaults).
 * Windows asks for it once when the ESP32 is first paired. */
#define BT_PAIRING_PIN           "1234"

/* Limit the BR/EDR transmit power to about 0 dBm. The host is 2-3 m away;
 * lower power reduces current spikes on the battery/boost converter and
 * extends battery life. Set to 0 to keep the ESP-IDF default. */
#define BT_LIMIT_TX_POWER        1

/* ===================== Quadrature Self-Test (optional) ===================== *
 * When the real encoder signal lines are unplugged (e.g. you are cutting/
 * soldering them), set this to 1 and reflash. The firmware will then
 * bit-bang a fake quadrature signal on GPIO_SELFTEST_A/B that you jumper
 * into an encoder's input pins INSTEAD of the real AM26LV32 output - see
 * docs/NEXT_STEPS.md section 1b. Leave at 0 for normal operation with the
 * real encoders connected. */
#define ENABLE_QUADRATURE_SELF_TEST   0

#define GPIO_SELFTEST_A          25   /* free GPIO, output only in this mode */
#define GPIO_SELFTEST_B          26   /* free GPIO, output only in this mode */
#define SELFTEST_STEP_DELAY_MS   5    /* ~50 steps/sec -> slow, easy to watch on the serial log */

#ifdef __cplusplus
}
#endif

#endif /* CONFIG_H */
