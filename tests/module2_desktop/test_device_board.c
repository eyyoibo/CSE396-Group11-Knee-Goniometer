/**
 * @file test_device_board.c
 * @brief The simulated board: settings, zeroing and packets, with a
 * clock that needs no waiting.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/simulated_board.h"
#include "kg_test.h"

typedef struct {
    kg_sim_board_t board;
    double now;
} bench_t;

static void power_on(bench_t *bench)
{
    bench->now = 1000.0;
    kg_sim_board_init(&bench->board, bench->now);
}

static void send(bench_t *bench, const char *text)
{
    kg_sim_board_write(&bench->board, bench->now, text, strlen(text));
}

/** Waits for the next sample; true if it was sent as a valid packet. */
static bool next_packet(bench_t *bench, kg_packet_t *packet)
{
    uint8_t bytes[PACKET_SIZE];
    size_t length;

    bench->now = fmax(bench->now, bench->board.next);
    length = kg_sim_board_poll(&bench->board, bench->now, bytes);
    if (length == 0) {
        return false;
    }
    CHECK(kg_packet_decode(bytes, length, packet) == KG_OK);
    return true;
}

static kg_packet_t packet_of(bench_t *bench)
{
    kg_packet_t packet = { 0 };

    CHECK(next_packet(bench, &packet));
    return packet;
}

static void test_streaming(void)
{
    bench_t bench;
    kg_packet_t first, second;
    uint8_t bytes[PACKET_SIZE];

    power_on(&bench);
    CHECK(!next_packet(&bench, &first)); /* idle after power-on */
    send(&bench, "S");
    first = packet_of(&bench);
    CHECK(first.seq == 0);
    CHECK(kg_sim_board_poll(&bench.board, bench.now, bytes) == 0); /* not due yet */
    second = packet_of(&bench);
    CHECK(second.seq == first.seq + 1);
    CHECK(second.timestamp_ms - first.timestamp_ms >= 19);
    CHECK(second.timestamp_ms - first.timestamp_ms <= 21);
    send(&bench, "P");
    CHECK(!next_packet(&bench, &first));
    send(&bench, "S");
    CHECK(packet_of(&bench).seq == second.seq + 1);
}

static void test_zero(void)
{
    bench_t bench;

    power_on(&bench);
    send(&bench, "S");
    CHECK(fabsf(packet_of(&bench).left_angle) > 1.0f);
    send(&bench, "Z");
    CHECK(fabsf(packet_of(&bench).left_angle) < 1.5f); /* the noise is 0.3 degrees */
}

static void test_motion(void)
{
    bench_t bench;
    double low = 1e9, high = -1e9;

    power_on(&bench);
    send(&bench, "S");
    for (int i = 0; i < 200; i++) { /* two squats of two seconds */
        const kg_packet_t packet = packet_of(&bench);
        const double left = (packet.left_count - 1500) * 0.018;

        low = fmin(low, left);
        high = fmax(high, left);
        CHECK_NEAR((packet.right_count + 800) * 0.018 - left, 2.0, 0.02);
    }
    CHECK(low >= 0.0 && low < 1.0);
    CHECK_NEAR(high, 120.0, 2.0);
}

static void test_settings(void)
{
    static const char *const INVALID[] = { "R0\n", "R9999\n", "D2,1\n", "G0\n", "X1\n", "\n",
                                           "R50000000000000000000000000000000000000050\n" };
    bench_t bench;
    kg_packet_t before, after;
    char line[KG_COMMAND_MAX];

    power_on(&bench);
    kg_sim_board_set_manual_knee(&bench.board, 60.0);
    send(&bench, "S");
    before = packet_of(&bench);

    kg_command_build_direction(-1, 1, line, sizeof(line));
    send(&bench, line);
    after = packet_of(&bench);
    CHECK_NEAR(after.left_angle, -before.left_angle, 1e-3);
    CHECK_NEAR(after.right_angle, before.right_angle, 1e-3);

    kg_command_build_clamp(true, line, sizeof(line));
    send(&bench, line);
    CHECK_NEAR(packet_of(&bench).left_angle, 0.0, 0.0);
    send(&bench, "C0\nD1,1\n");

    kg_command_build_ratio(2.0, line, sizeof(line));
    send(&bench, line);
    CHECK_NEAR(packet_of(&bench).left_angle, 2.0 * before.left_angle, 1e-3);

    kg_command_build_rate(100, line, sizeof(line));
    send(&bench, line);
    CHECK_NEAR(bench.board.period, 0.01, 1e-12);
    send(&bench, "R25\r\n");
    CHECK_NEAR(bench.board.period, 0.04, 1e-12);

    send(&bench, "F0\n");
    CHECK(bench.board.filter_ns == 0);
    CHECK_NEAR(packet_of(&bench).left_angle, 2.0 * before.left_angle, 1e-3);

    for (size_t i = 0; i < sizeof(INVALID) / sizeof(INVALID[0]); i++) {
        send(&bench, INVALID[i]);
        CHECK_NEAR(bench.board.period, 0.04, 1e-12);
        CHECK(bench.board.direction[0] == 1 && bench.board.direction[1] == 1);
        CHECK_NEAR(bench.board.ratio, 2.0, 0.0);
        CHECK(!bench.board.clamp);
    }

    /* Bluetooth delivers bytes, not messages; Z, S and P act inside a line. */
    send(&bench, "R1");
    send(&bench, "P");
    CHECK(!bench.board.streaming);
    send(&bench, "0");
    send(&bench, "0\n");
    CHECK_NEAR(bench.board.period, 0.01, 1e-12);
}

static void test_counts(void)
{
    bench_t bench;
    kg_packet_t packet;

    power_on(&bench);
    send(&bench, "S");
    packet = packet_of(&bench);
    CHECK_NEAR(packet.left_angle, packet.left_count * 0.018, 0.01);
    CHECK_NEAR(packet.right_angle, packet.right_count * 0.018, 0.01);
}

static void test_manual_knee(void)
{
    bench_t bench;
    kg_packet_t packet;

    power_on(&bench);
    send(&bench, "S");
    kg_sim_board_set_manual_knee(&bench.board, 60.0);
    packet = packet_of(&bench);
    CHECK_NEAR(packet.left_angle, 60.0, 0.05);
    CHECK_NEAR(packet.right_angle, 62.0, 0.05);
    CHECK(packet_of(&bench).left_count == packet.left_count);
    send(&bench, "Z");
    CHECK_NEAR(packet_of(&bench).left_angle, 0.0, 0.05);

    /* The held angle is the displayed one, whatever the settings are. */
    send(&bench, "D-1,1\nG2.5\n");
    kg_sim_board_set_manual_knee(&bench.board, 45.0);
    CHECK_NEAR(packet_of(&bench).left_angle, 45.0, 0.05);

    power_on(&bench); /* the automatic motion starts near zero degrees */
    send(&bench, "S");
    kg_sim_board_set_manual_knee(&bench.board, 90.0);
    packet_of(&bench);
    kg_sim_board_set_manual_knee(&bench.board, NAN);
    CHECK(fabs(packet_of(&bench).left_angle - 90.0) > 20.0);
}

/** Asked to stand still, the person finishes the squat and stays at zero degrees. */
static void test_standing(void)
{
    bench_t bench;
    kg_packet_t packet;
    double largest_step = 0.0;
    double before;

    power_on(&bench);
    send(&bench, "S");
    for (int i = 0; i < 30; i++) {
        packet = packet_of(&bench);
    }
    before = packet.left_count * 0.018;
    kg_sim_board_set_standing(&bench.board, bench.now, true);
    for (int i = 0; i < 250; i++) {
        packet = packet_of(&bench);
        largest_step = fmax(largest_step, fabs(packet.left_count * 0.018 - before));
        before = packet.left_count * 0.018;
        if (i > 100) { /* a squat takes two seconds */
            CHECK_NEAR((packet.left_count - 1500) * 0.018, 0.0, 2.0);
        }
    }
    kg_sim_board_set_standing(&bench.board, bench.now, false);
    for (int i = 0; i < 50; i++) {
        packet = packet_of(&bench);
        largest_step = fmax(largest_step, fabs(packet.left_count * 0.018 - before));
        before = packet.left_count * 0.018;
    }
    CHECK(largest_step < 6.0); /* nobody jumps: 3.8 degrees per packet, and noise */
    CHECK_NEAR((packet.left_count - 1500) * 0.018, 120.0, 3.0); /* half a squat later */
}

/** The caller slept for a second: the board does not send 50 packets at once. */
static void test_late_caller(void)
{
    bench_t bench;
    uint8_t bytes[PACKET_SIZE];
    int packets = 0;

    power_on(&bench);
    send(&bench, "S");
    packet_of(&bench);
    bench.now += 1.0;
    while (kg_sim_board_poll(&bench.board, bench.now, bytes) != 0) {
        packets++;
    }
    CHECK(packets >= 1 && packets <= 3);
}

/** A busy computer loses no samples, and each keeps the time at which it was due. */
static void test_short_delay(void)
{
    bench_t bench;
    kg_packet_t last, packet;
    uint8_t bytes[PACKET_SIZE];
    size_t length;
    int packets = 0;

    power_on(&bench);
    send(&bench, "S");
    last = packet_of(&bench);
    bench.now += 0.09;
    while ((length = kg_sim_board_poll(&bench.board, bench.now, bytes)) != 0) {
        CHECK(kg_packet_decode(bytes, length, &packet) == KG_OK);
        CHECK(packet.seq == last.seq + 1);
        CHECK(packet.timestamp_ms - last.timestamp_ms >= 19);
        CHECK(packet.timestamp_ms - last.timestamp_ms <= 21);
        last = packet;
        packets++;
    }
    CHECK(packets == 4);
}

int main(void)
{
    test_streaming();
    test_zero();
    test_motion();
    test_settings();
    test_counts();
    test_manual_knee();
    test_standing();
    test_late_caller();
    test_short_delay();
    return kg_test_result("test_device_board");
}
