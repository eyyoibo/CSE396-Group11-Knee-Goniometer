/**
 * @file test_link_stats.c
 * @brief kg/link_stats.h against the Python reference, by hand, and behind the
 * stream decoder with lost and corrupt packets.
 *
 * Ports test_link_stats.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/link_stats.h"
#include "kg/protocol.h"
#include "kg_test.h"

static kg_link_stats_t stats;

static uint32_t u32(const char *text)
{
    return (uint32_t)strtoull(text, NULL, 10);
}

static void check_snapshot(const kg_golden_t *g)
{
    kg_link_snapshot_t s;

    kg_link_stats_snapshot(&stats, kg_golden_number(g, 1), &s);
    kg_golden_compare(g, 2, &s.rate_hz, 1);
    CHECK(s.received == strtoull(g->field[3], NULL, 10));
    CHECK(s.lost == strtoull(g->field[4], NULL, 10));
    kg_golden_compare(g, 5, &s.loss_percent, 1);
    CHECK(s.restarts == strtoull(g->field[6], NULL, 10));
    kg_golden_compare(g, 7, (double[]){ s.spacing_mean_ms, s.spacing_max_ms }, 2);
    CHECK((stats.primed ? (long long)stats.last_seq : -1) == strtoll(g->field[9], NULL, 10));
    kg_golden_compare(g, 10, &s.age_s, 1);
}

static void test_golden_link_stats(void)
{
    static kg_golden_t g;

    if (!kg_golden_open(&g, "link_stats.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "start") == 0) {
            kg_link_stats_init(&stats);
            stats.rate_window_s = kg_golden_number(&g, 1);
            stats.spacing_window = strtoul(g.field[2], NULL, 10);
        } else if (strcmp(g.field[0], "update") == 0) {
            kg_link_stats_update(&stats, u32(g.field[1]), u32(g.field[2]),
                                 kg_golden_number(&g, 3));
        } else if (CHECK(strcmp(g.field[0], "snapshot") == 0)) {
            check_snapshot(&g);
        }
    }
}

static void feed(const uint32_t *seq, int count)
{
    kg_link_stats_init(&stats);
    for (int i = 0; i < count; i++) {
        kg_link_stats_update(&stats, seq[i], seq[i] * 20u, i * 0.02);
    }
}

static void test_losses_restarts_and_wrap(void)
{
    kg_link_snapshot_t s;

    feed((uint32_t[]){ 0, 1, 2, 5, 6, 10 }, 6);
    kg_link_stats_snapshot(&stats, 0.1, &s);
    CHECK(s.lost == 5 && s.received == 6 && s.restarts == 0);
    CHECK_NEAR(s.loss_percent, 500.0 / 11.0, 1e-12);
    feed((uint32_t[]){ 100, 101, 102, 0, 1 }, 5);
    CHECK(stats.restarts == 1 && stats.lost == 0);
    feed((uint32_t[]){ UINT32_MAX - 1, UINT32_MAX, 0, 1 }, 4);
    CHECK(stats.restarts == 0 && stats.lost == 0);
    kg_link_stats_snapshot(&stats, 0.1, &s);
    CHECK(s.spacing_mean_ms == 20.0 && s.spacing_max_ms == 20.0); /* across the wrap */
    feed((uint32_t[]){ UINT32_MAX, 2 }, 2);
    CHECK(stats.lost == 2);
}

static void test_rate(void)
{
    kg_link_snapshot_t s;

    kg_link_stats_init(&stats);
    for (uint32_t i = 0; i < 200; i++) {
        kg_link_stats_update(&stats, i, i * 20u, i * 0.02);
    }
    CHECK_NEAR(kg_link_stats_rate_hz(&stats, 199 * 0.02), 50.0, 0.5);
    kg_link_stats_snapshot(&stats, 10.0, &s);
    CHECK(s.rate_hz == 0.0); /* silence */
    CHECK_NEAR(s.age_s, 10.0 - 199 * 0.02, 1e-9);
    kg_link_stats_reset(&stats);
    kg_link_stats_snapshot(&stats, 10.0, &s);
    CHECK(s.received == 0 && s.loss_percent == 0.0 && isnan(s.age_s) && isnan(s.spacing_max_ms));
}

/** A burst larger than the buffer still gives the right rate. */
static void test_rate_of_a_burst(void)
{
    kg_link_stats_init(&stats);
    for (uint32_t i = 0; i < 3 * KG_LINK_ARRIVAL_CAPACITY; i++) {
        kg_link_stats_update(&stats, i, i, i / 4096.0);
    }
    CHECK_NEAR(kg_link_stats_rate_hz(&stats, 0.75), 4096.0, 1e-6);
}

/**
 * The whole receiving side: sequence number and timestamp wrap in the middle,
 * every 10th packet never arrives, every 7th arrives with a flipped bit.
 */
static void test_damaged_stream(void)
{
    kg_stream_decoder_t decoder;
    uint64_t missing = 0;
    uint64_t corrupt = 0;

    kg_stream_decoder_reset(&decoder);
    kg_link_stats_init(&stats);
    for (uint32_t i = 0; i < 700; i++) {
        uint32_t seq = i - 350u;
        kg_packet_t packet = { seq, seq * 20u, 0, 0, 1.0f, 2.0f };
        kg_packet_t out[2];
        uint8_t raw[PACKET_SIZE];
        size_t used;
        size_t count;

        if (i % 10 == 5) {
            missing++;
            continue;
        }
        kg_packet_encode(&packet, raw);
        if (i % 7 == 3) {
            raw[15] ^= 0x04;
            corrupt++;
        }
        count = kg_stream_decoder_feed(&decoder, raw, sizeof(raw), out, 2, &used);
        for (size_t k = 0; k < count; k++) {
            kg_link_stats_update(&stats, out[k].seq, out[k].timestamp_ms, i * 0.02);
        }
    }
    CHECK(decoder.crc_errors == corrupt);
    CHECK(decoder.packets == stats.received);
    CHECK(stats.received == 700 - missing - corrupt);
    CHECK(stats.lost == missing + corrupt);
    CHECK(stats.restarts == 0);
}

int main(void)
{
    test_golden_link_stats();
    test_losses_restarts_and_wrap();
    test_rate();
    test_rate_of_a_burst();
    test_damaged_stream();
    return kg_test_result("link_stats");
}
