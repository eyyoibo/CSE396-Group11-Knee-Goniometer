/**
 * @file test_packet_core.c
 * @brief Module 1 host-side unit tests for packet_core.c (no ESP32 needed).
 *
 * packet_core.c deliberately contains no ESP-IDF includes, so the firmware's
 * CRC, angle conversion and packet framing can be compiled and tested with a
 * plain host compiler. This is Module 1's own test suite, the counterpart of
 * the pytest suites the Python modules have:
 *
 *     run\\test_module1.bat            (Windows, builds and runs this file)
 *     gcc -I core/include -I module1_hardware_encoder/include -o build/test_packet_core \\
 *         tests/module1_hardware_encoder/test_packet_core.c \\
 *         core/src/packet_core.c -lm && ./build/test_packet_core
 *
 * The suite has no external dependency: CHECK() records a failure, prints the
 * offending line and the program exits non-zero if anything failed, which is
 * all a CI step or a .bat needs.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "kg/packet_core.h"
#include "kg/telemetry_packet.h"

static int g_checks = 0;
static int g_failures = 0;

/** Records one assertion; prints file and line when it fails. */
static void check(bool condition, const char *expression, const char *file, int line)
{
    g_checks++;
    if (!condition) {
        g_failures++;
        printf("  FAIL  %s:%d  %s\n", file, line, expression);
    }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)

/** Float comparison with an absolute tolerance (angles are float32). */
static bool close_to(float actual, float expected, float tolerance)
{
    return fabsf(actual - expected) <= tolerance;
}

/* ----------------------------------------------------------------
 * compute_crc16
 * ---------------------------------------------------------------- */
static void test_crc16_reference_vector(void)
{
    /* The canonical CRC-16/CCITT-FALSE check value: the ASCII string
     * "123456789" must produce 0x29B1 (poly 0x1021, init 0xFFFF, no
     * reflection, no final XOR). If this fails, the firmware and
     * shared/packet_parser.py no longer agree on the checksum. */
    const uint8_t data[] = "123456789";
    CHECK(compute_crc16(data, 9) == 0x29B1);
}

static void test_crc16_empty_input_is_init_value(void)
{
    const uint8_t data[] = { 0x00 };
    CHECK(compute_crc16(data, 0) == 0xFFFF);
}

static void test_crc16_detects_a_single_bit_flip(void)
{
    uint8_t data[8] = { 0xAA, 0x55, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };
    uint16_t original = compute_crc16(data, sizeof(data));
    data[4] ^= 0x01; /* flip one bit in the middle of the buffer */
    CHECK(compute_crc16(data, sizeof(data)) != original);
}

/* ----------------------------------------------------------------
 * calculate_angle_from_counts
 * ---------------------------------------------------------------- */
static void test_angle_is_zero_at_the_zero_offset(void)
{
    /* Right after 'Z' the current count becomes the offset, so the
     * transmitted angle must read exactly 0. */
    CHECK(close_to(calculate_angle_from_counts(12345, 12345, +1, 1.0f, false),
                   0.0f, 1e-6f));
}

static void test_one_full_revolution_is_360_degrees(void)
{
    /* 5000 PPR x 4 edges = 20000 counts per mechanical revolution. */
    CHECK(COUNTS_PER_REV == 20000);
    CHECK(close_to(calculate_angle_from_counts(COUNTS_PER_REV, 0, +1, 1.0f, false),
                   360.0f, 1e-3f));
    /* Resolution: one count is 0.018 deg. */
    CHECK(close_to(calculate_angle_from_counts(1, 0, +1, 1.0f, false), 0.018f, 1e-5f));
}

static void test_bench_reference_angles(void)
{
    /* issue_04 bench points: 0, 30, 60, 90 and 120 degrees must come out of
     * the count that represents them (counts = deg / 0.018). */
    const float expected[] = { 0.0f, 30.0f, 60.0f, 90.0f, 120.0f };
    for (int i = 0; i < 5; i++) {
        int32_t counts = (int32_t)lrintf(expected[i] / (float)DEG_PER_COUNT);
        float angle = calculate_angle_from_counts(counts, 0, +1, 1.0f, false);
        CHECK(close_to(angle, expected[i], 0.02f)); /* well inside the 2 deg limit */
    }
}

static void test_direction_mirrors_the_sign(void)
{
    /* The two encoders are mounted as mirror images, so one of them needs
     * direction -1 for flexion to read positive on both knees. */
    float forward = calculate_angle_from_counts(5000, 0, +1, 1.0f, false);
    float reversed = calculate_angle_from_counts(5000, 0, -1, 1.0f, false);
    CHECK(close_to(forward, 90.0f, 1e-3f));
    CHECK(close_to(reversed, -90.0f, 1e-3f));
}

static void test_brace_ratio_scales_the_angle(void)
{
    /* A geared two-joint brace moves the knee twice the encoder shaft. */
    float single_axis = calculate_angle_from_counts(2500, 0, +1, 1.0f, false);
    float geared = calculate_angle_from_counts(2500, 0, +1, 2.0f, false);
    CHECK(close_to(single_axis, 45.0f, 1e-3f));
    CHECK(close_to(geared, 90.0f, 1e-3f));
}

static void test_clamping_only_applies_when_enabled(void)
{
    /* Hyperextension / zero drift must stay visible with clamping off
     * (the encoder is the reference for the camera comparison), and be
     * limited to the physiological range when it is on. */
    float negative_counts = -5000;
    CHECK(calculate_angle_from_counts((int32_t)negative_counts, 0, +1, 1.0f, false) < 0.0f);
    CHECK(close_to(calculate_angle_from_counts((int32_t)negative_counts, 0, +1, 1.0f, true),
                   ANGLE_MIN_DEG, 1e-6f));
    CHECK(close_to(calculate_angle_from_counts(4 * COUNTS_PER_REV, 0, +1, 1.0f, true),
                   ANGLE_MAX_DEG, 1e-6f));
}

/* ----------------------------------------------------------------
 * build_telemetry_packet
 * ---------------------------------------------------------------- */
static void test_packet_is_exactly_28_bytes(void)
{
    /* The host parsers (shared/packet_parser.py, Module 4's
     * PacketStreamParser.ts) hardcode this layout. */
    CHECK(sizeof(telemetry_packet_t) == 28);
    CHECK(PACKET_SIZE == 28);
}

static void test_packet_fields_and_crc(void)
{
    telemetry_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    build_telemetry_packet(&pkt, 7, 140, -1234, 5678, -12.5f, 97.25f);

    CHECK(pkt.header[0] == 0xAA);
    CHECK(pkt.header[1] == 0x55);
    CHECK(pkt.seq_num == 7u);
    CHECK(pkt.timestamp_ms == 140u);
    CHECK(pkt.left_count == -1234);
    CHECK(pkt.right_count == 5678);
    CHECK(close_to(pkt.left_angle, -12.5f, 1e-6f));
    CHECK(close_to(pkt.right_angle, 97.25f, 1e-6f));

    /* The CRC covers bytes 0-25 and must verify against a fresh calculation
     * over the same range - this is exactly what the host checks. */
    uint16_t expected = compute_crc16((const uint8_t *)&pkt, PACKET_SIZE - 2);
    CHECK(pkt.crc16 == expected);
}

static void test_sequence_number_changes_the_crc(void)
{
    telemetry_packet_t a;
    telemetry_packet_t b;
    build_telemetry_packet(&a, 1, 20, 0, 0, 0.0f, 0.0f);
    build_telemetry_packet(&b, 2, 20, 0, 0, 0.0f, 0.0f);
    CHECK(a.crc16 != b.crc16);
}

/* ----------------------------------------------------------------
 * Build-time configuration sanity
 * ---------------------------------------------------------------- */
static void test_configuration_constants_are_consistent(void)
{
    /* The streaming period the host expects (20 ms) must follow from the
     * configured rate, and the runtime bounds must be sane. */
    CHECK(TX_FREQ_HZ == 50);
    CHECK(TX_PERIOD_MS == 20);
    CHECK(TX_FREQ_MIN_HZ >= 1);
    CHECK(TX_FREQ_MAX_HZ > TX_FREQ_HZ);
    /* Must match FILTER_MAX_NS in shared/device_commands.py. */
    CHECK(PCNT_GLITCH_FILTER_MAX_NS == 10000);
    CHECK(PCNT_GLITCH_FILTER_NS <= PCNT_GLITCH_FILTER_MAX_NS);
    /* The four GPIOs must be distinct, or one encoder would read the other. */
    CHECK(GPIO_LEFT_ENCODER_A != GPIO_LEFT_ENCODER_B);
    CHECK(GPIO_RIGHT_ENCODER_A != GPIO_RIGHT_ENCODER_B);
    CHECK(GPIO_LEFT_ENCODER_A != GPIO_RIGHT_ENCODER_A);
    CHECK(GPIO_LEFT_ENCODER_B != GPIO_RIGHT_ENCODER_B);
    /* Direction defaults must be the only two values the maths accepts. */
    CHECK(LEFT_ENCODER_DIRECTION == 1 || LEFT_ENCODER_DIRECTION == -1);
    CHECK(RIGHT_ENCODER_DIRECTION == 1 || RIGHT_ENCODER_DIRECTION == -1);
}

int main(void)
{
    printf("Module 1 (firmware) unit tests - packet_core.c\n");

    test_crc16_reference_vector();
    test_crc16_empty_input_is_init_value();
    test_crc16_detects_a_single_bit_flip();

    test_angle_is_zero_at_the_zero_offset();
    test_one_full_revolution_is_360_degrees();
    test_bench_reference_angles();
    test_direction_mirrors_the_sign();
    test_brace_ratio_scales_the_angle();
    test_clamping_only_applies_when_enabled();

    test_packet_is_exactly_28_bytes();
    test_packet_fields_and_crc();
    test_sequence_number_changes_the_crc();

    test_configuration_constants_are_consistent();

    printf("%d checks, %d failed\n", g_checks, g_failures);
    if (g_failures == 0) {
        printf("MODULE 1 TESTS PASSED\n");
        return 0;
    }
    printf("MODULE 1 TESTS FAILED\n");
    return 1;
}
