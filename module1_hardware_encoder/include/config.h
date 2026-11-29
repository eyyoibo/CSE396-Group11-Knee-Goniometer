/**
 * @file config.h
 * @brief Knee Goniometer Firmware - Hardware Pin Mapping & Build-Time Config
 *
 * Central place for everything that depends on the physical wiring
 * (see module1_hardware_encoder/docs/WIRING.md for the full schematic).
 *
 * NOTE: The encoders / AM26C32 breadboard wiring is assumed to already match
 * WIRING.md. If the real wiring ends up different, this is the ONLY file
 * that should need editing - do not hardcode GPIO numbers anywhere else.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut
 */

#ifndef CONFIG_H
#define CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* ===================== Left Knee Encoder (PCNT Unit 0) ===================== */
/* AM26C32 #1 -> ESP32, see WIRING.md section 3 */
#define GPIO_LEFT_ENCODER_A      34   /* AM26C32 #1 Pin 3 (1Y) - Channel A TTL */
#define GPIO_LEFT_ENCODER_B      35   /* AM26C32 #1 Pin 6 (2Y) - Channel B TTL */

/* ===================== Right Knee Encoder (PCNT Unit 1) ===================== */
/* AM26C32 #2 -> ESP32, see WIRING.md section 3 */
#define GPIO_RIGHT_ENCODER_A     32   /* AM26C32 #2 Pin 3 (1Y) - Channel A TTL */
#define GPIO_RIGHT_ENCODER_B     33   /* AM26C32 #2 Pin 6 (2Y) - Channel B TTL */

/* ===================== PCNT Hardware Settings ===================== */
/* Glitch filter width in nanoseconds (~1us as required by issue_01) */
#define PCNT_GLITCH_FILTER_NS    1000

/* Hardware PCNT counter on the ESP32 classic is a 16-bit signed register.
 * We arm "watch points" at these limits and accumulate into a 32-bit
 * software counter every time either limit is reached (see main.c). */
#define PCNT_HIGH_LIMIT          1000
#define PCNT_LOW_LIMIT           -1000

/* ===================== Bluetooth Classic SPP Settings ===================== */
#define BT_DEVICE_NAME           "ESP32_GONIOMETER"
#define BT_SPP_SERVER_NAME       "GONIOMETER_SPP_SERVER"

/* ===================== Quadrature Self-Test (optional) ===================== *
 * When the real encoder signal lines are unplugged (e.g. you are cutting/
 * soldering them), set this to 1 and reflash. The firmware will then
 * bit-bang a fake quadrature signal on GPIO_SELFTEST_A/B that you jumper
 * into an encoder's input pins INSTEAD of the real AM26C32 output - see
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
