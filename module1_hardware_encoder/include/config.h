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
 * POWER-ON DEFAULTS vs LIVE SETTINGS: the GPIO pin map is fixed at build
 * time, but the five measurement settings marked [runtime] below are only
 * the values the firmware boots with. A connected host (the Module 2
 * desktop app, "Device settings" panel) can change them while the device
 * is running with the R / F / G / D / C commands documented in
 * telemetry_packet.h, without a reflash. Nothing is stored in flash, so a
 * power cycle restores the defaults in this file - put the values that
 * worked on the bench here so they survive a restart.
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
/* [runtime: D<left>,<right>] Counting direction of each encoder. The two encoders are mounted as mirror
 * images on the left and right knee, so one of them normally counts negative
 * during flexion. Set to +1 or -1 during bench calibration so that knee
 * flexion produces a POSITIVE angle on both sides.
 * TODO(bench): bend each knee after 'Z'; if its angle goes negative,
 * flip the sign of that side here. */
#define LEFT_ENCODER_DIRECTION   (+1)
#define RIGHT_ENCODER_DIRECTION  (+1)

/* [runtime: G<ratio>] Knee angle per encoder shaft angle.
 *   1.0f -> single-axis hinge brace: the encoder shaft turns with the knee.
 *   2.0f -> geared two-joint (polycentric) brace with the encoder on one
 *           joint: the knee angle is twice the encoder shaft angle.
 * TODO(team): set this once the brace type is decided. */
#define KNEE_ANGLE_PER_ENCODER_ANGLE   1.0f

/* [runtime: C<0|1>] Clamp the transmitted angle to [ANGLE_MIN_DEG, ANGLE_MAX_DEG]
 * (telemetry_packet.h). Disabled by default: small negative angles
 * (hyperextension, zero drift) must stay visible when the encoder is used
 * as the reference for the camera comparison. The raw counts are never
 * clamped either way. */
#define ANGLE_CLAMP_ENABLE       0

/* ===================== PCNT Hardware Settings ===================== */
/* [runtime: F<nanoseconds>] Glitch filter width in nanoseconds (~1 us, as
 * required by issue_01). Pulses shorter than this are rejected by the
 * counter hardware itself, which kills contact bounce and HF noise. 0
 * disables the filter. The ESP32 counts APB (80 MHz) cycles in a 10-bit
 * field here, so about 12.7 us is the hardware ceiling; the host is limited
 * to 10 us (see PCNT_GLITCH_FILTER_MAX_NS). */
#define PCNT_GLITCH_FILTER_NS    1000

/* Upper bound accepted from a runtime F command, with margin to the ~12.7 us
 * hardware limit. Must match KG_FILTER_MAX_NS in kg/commands.h. */
#define PCNT_GLITCH_FILTER_MAX_NS 10000

/* The ESP32 classic PCNT register is 16-bit signed. With accum_count
 * enabled the driver itself adds the limit to an internal accumulator
 * every time the counter reaches one of these values, so
 * pcnt_unit_get_count() always returns the full 32-bit position.
 * Large limits keep the number of overflow interrupts low. */
#define PCNT_HIGH_LIMIT          30000
#define PCNT_LOW_LIMIT           (-30000)

/* ===================== Streaming Settings ===================== */
/* [runtime: R<hz>] Packet rate the device boots with. The actual constant
 * lives in telemetry_packet.h (TX_FREQ_HZ = 50 Hz) because the host and the
 * packet documentation share it; the bounds below are what a runtime R
 * command may ask for and must match KG_RATE_MIN_HZ / KG_RATE_MAX_HZ in
 * kg/commands.h. */
#define TX_FREQ_MIN_HZ           1
#define TX_FREQ_MAX_HZ           200

/* ===================== Recordings on the Board (recorder.c) ===================== */
/* Samples per second of a recording; the R command does not change it. 50 Hz
 * fill the 2.4 MB of partitions.csv in about 2.5 hours. */
#define LOG_RATE_HZ              50

/* Push button to GND that starts and stops a recording without a phone.
 * GPIO0 is the BOOT button of the DevKitC: do not hold it while the board
 * starts, that selects the download mode. -1 = no button. */
#define LOG_BUTTON_GPIO          0
#define LOG_BUTTON_DEBOUNCE_MS   30
#define LOG_BUTTON_SHORT_MS      1500 /* held longer = not meant */

/* LED, on at a high level. One flash per second = recording, two short ones
 * every 2 s = memory full. GPIO2 is the blue LED of many DevKitC copies (the
 * original has none); it must be low or open while the board starts, which an
 * LED to GND is. -1 = no LED. */
#define LOG_LED_GPIO             2

/* Name and subtype of the partition, as in partitions.csv */
#define LOG_PARTITION_NAME       "kg_log"
#define LOG_PARTITION_SUBTYPE    0x40

/* At least this long between two sectors erased ahead of time */
#define LOG_ERASE_PAUSE_MS       200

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
 * docs/BREADBOARD_ASSEMBLY.md section 2. Leave at 0 for normal operation with
 * real encoders connected. */
#define ENABLE_QUADRATURE_SELF_TEST   0

#define GPIO_SELFTEST_A          25   /* free GPIO, output only in this mode */
#define GPIO_SELFTEST_B          26   /* free GPIO, output only in this mode */
#define SELFTEST_STEP_DELAY_MS   5    /* ~50 steps/sec -> slow, easy to watch on the serial log */

#ifdef __cplusplus
}
#endif

#endif /* CONFIG_H */
