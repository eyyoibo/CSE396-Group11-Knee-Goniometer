/**
 * @file test_protocol.c
 * @brief kg/protocol.h against the Python reference and by hand.
 *
 * Ports tests/shared/test_packet_parser.py and test_packet_stream_decoder.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/packet_core.h"
#include "kg/protocol.h"
#include "kg_test.h"

#define OUT_MAX 64

static kg_packet_t sample_packet(uint32_t seq)
{
    kg_packet_t packet = { seq, seq * 20, (int32_t)seq, -(int32_t)seq, 10.0f, 20.0f };
    return packet;
}

/* ---- golden ------------------------------------------------------------- */

static void check_golden_packet(kg_golden_t *g)
{
    uint8_t raw[1024];
    uint8_t again[PACKET_SIZE];
    size_t length = kg_golden_bytes(g->field[1], raw, sizeof(raw));
    kg_packet_t packet;
    kg_status_t status = kg_packet_decode(raw, length, &packet);

    if (strcmp(g->field[2], "none") == 0) {
        CHECK(status != KG_OK);
        return;
    }
    if (!CHECK(status == KG_OK) || !CHECK(g->count == 9)) {
        return;
    }
    CHECK(packet.seq == (uint32_t)strtoull(g->field[2], NULL, 10));
    CHECK(packet.timestamp_ms == (uint32_t)strtoull(g->field[3], NULL, 10));
    CHECK(packet.left_count == (int32_t)strtoll(g->field[4], NULL, 10));
    CHECK(packet.right_count == (int32_t)strtoll(g->field[5], NULL, 10));
    CHECK_NEAR(packet.left_angle, strtod(g->field[6], NULL), 0.0);
    CHECK_NEAR(packet.right_angle, strtod(g->field[7], NULL), 0.0);
    CHECK(kg_packet_is_plausible(&packet) == (g->field[8][0] == '1'));
    CHECK(kg_packet_encode(&packet, again) == KG_OK);
    CHECK(memcmp(again, raw, PACKET_SIZE) == 0);
}

static void test_golden_packets(void)
{
    static kg_golden_t g;
    uint8_t raw[2048];

    if (!kg_golden_open(&g, "packets.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "packet") == 0) {
            check_golden_packet(&g);
        } else {
            size_t length = kg_golden_bytes(g.field[1], raw, sizeof(raw));
            CHECK(compute_crc16(raw, length) == strtoul(g.field[2], NULL, 10));
        }
    }
}

/** Feeds one chunk through @p capacity packets at a time, 0 = the documented size. */
static void check_golden_feed(kg_golden_t *g, kg_stream_decoder_t *decoder, size_t capacity)
{
    uint8_t raw[1024];
    size_t length = kg_golden_bytes(g->field[1], raw, sizeof(raw));
    size_t position = 0;
    bool single_call = false;
    kg_packet_t out[OUT_MAX];
    char seqs[512] = "";

    if (capacity == 0) {
        capacity = length / PACKET_SIZE + 1;
        single_call = true;
    }
    while (position < length) {
        size_t used = 0;
        size_t count = kg_stream_decoder_feed(decoder, raw + position, length - position, out,
                                              capacity, &used);
        for (size_t i = 0; i < count; i++) {
            size_t end = strlen(seqs);
            snprintf(seqs + end, sizeof(seqs) - end, "%s%lu", end ? "," : "",
                     (unsigned long)out[i].seq);
        }
        if (!CHECK(used > 0)) {
            return;
        }
        position += used;
        CHECK(!single_call || position == length);
    }
    CHECK(decoder->packets == strtoull(g->field[2], NULL, 10));
    CHECK(decoder->crc_errors == strtoull(g->field[3], NULL, 10));
    CHECK(decoder->bytes_discarded == strtoull(g->field[4], NULL, 10));
    CHECK_TEXT(seqs[0] ? seqs : "-", g->field[5]);
}

static void test_golden_stream(size_t capacity)
{
    static kg_golden_t g;
    kg_stream_decoder_t decoder;

    if (!kg_golden_open(&g, "stream.txt")) {
        return;
    }
    kg_stream_decoder_reset(&decoder);
    while (kg_golden_next(&g)) {
        if (strcmp(g.field[0], "start") == 0) {
            kg_stream_decoder_reset(&decoder);
        } else {
            check_golden_feed(&g, &decoder, capacity);
        }
    }
}

/* ---- packets ------------------------------------------------------------ */

static void test_each_defect_has_its_own_status(void)
{
    kg_packet_t packet = sample_packet(1);
    uint8_t raw[PACKET_SIZE + 1] = { 0 };

    CHECK(kg_packet_encode(&packet, raw) == KG_OK);
    CHECK(kg_packet_decode(raw, PACKET_SIZE, &packet) == KG_OK);
    CHECK(kg_packet_decode(raw, PACKET_SIZE - 1, &packet) == KG_ERR_SIZE);
    CHECK(kg_packet_decode(raw, PACKET_SIZE + 1, &packet) == KG_ERR_SIZE);
    raw[10] ^= 0x01;
    CHECK(kg_packet_decode(raw, PACKET_SIZE, &packet) == KG_ERR_CRC);
    raw[0] = 0xBB;
    CHECK(kg_packet_decode(raw, PACKET_SIZE, &packet) == KG_ERR_FORMAT);
    CHECK(kg_packet_decode(NULL, PACKET_SIZE, &packet) == KG_ERR_ARGUMENT);
    CHECK(kg_packet_decode(raw, PACKET_SIZE, NULL) == KG_ERR_ARGUMENT);
    CHECK(kg_packet_encode(NULL, raw) == KG_ERR_ARGUMENT);
}

static void test_plausible_angles(void)
{
    static const struct {
        float left;
        bool plausible;
    } cases[] = { { 0.0f, true },    { 90.0f, true },  { 180.0f, true },   { -2.5f, true },
                  { 360.0f, true },  { 400.0f, false }, { -400.0f, false }, { NAN, false },
                  { INFINITY, false } };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        kg_packet_t packet = sample_packet(1);
        packet.left_angle = cases[i].left;
        CHECK(kg_packet_is_plausible(&packet) == cases[i].plausible);
        packet.left_angle = 0.0f;
        packet.right_angle = cases[i].left;
        CHECK(kg_packet_is_plausible(&packet) == cases[i].plausible);
    }
    CHECK(!kg_packet_is_plausible(NULL));
}

static void test_find_header(void)
{
    const uint8_t noise_then_header[] = { 0x00, 0x01, 0x02, 0xAA, 0x55, 0x00 };
    const uint8_t nothing[] = { 0x00, 0x01, 0x02, 0x03 };
    const uint8_t half[] = { 0x00, 0xAA };

    CHECK(kg_packet_find_header(noise_then_header, sizeof(noise_then_header)) == 3);
    CHECK(kg_packet_find_header(nothing, sizeof(nothing)) == -1);
    CHECK(kg_packet_find_header(half, sizeof(half)) == -1);
    CHECK(kg_packet_find_header(half, 0) == -1);
    CHECK(kg_packet_find_header(NULL, 5) == -1);
}

/* ---- stream ------------------------------------------------------------- */

static void test_reset_clears_buffer_and_counters(void)
{
    kg_stream_decoder_t decoder;
    kg_packet_t packet = sample_packet(1);
    kg_packet_t out[2];
    uint8_t raw[PACKET_SIZE];
    size_t used;

    kg_packet_encode(&packet, raw);
    kg_stream_decoder_reset(&decoder);
    CHECK(kg_stream_decoder_feed(&decoder, raw, 10, out, 2, &used) == 0);
    kg_stream_decoder_reset(&decoder);
    CHECK(kg_stream_decoder_feed(&decoder, raw + 10, PACKET_SIZE - 10, out, 2, &used) == 0);
    CHECK(decoder.packets == 0);
}

static void test_full_output_stops_the_feed(void)
{
    kg_stream_decoder_t decoder;
    kg_packet_t packet = sample_packet(1);
    kg_packet_t out[1];
    uint8_t raw[2 * PACKET_SIZE];
    size_t used;

    kg_packet_encode(&packet, raw);
    packet = sample_packet(2);
    kg_packet_encode(&packet, raw + PACKET_SIZE);
    kg_stream_decoder_reset(&decoder);
    CHECK(kg_stream_decoder_feed(&decoder, raw, sizeof(raw), out, 1, &used) == 1);
    CHECK(used == 2 * PACKET_SIZE - 1 && out[0].seq == 1);
    CHECK(kg_stream_decoder_feed(&decoder, raw + used, sizeof(raw) - used, out, 1, &used) == 1);
    CHECK(used == 1 && out[0].seq == 2);
    CHECK(kg_stream_decoder_feed(&decoder, raw, sizeof(raw), out, 0, &used) == 0);
    CHECK(used == PACKET_SIZE - 1); /* the next byte completes a packet */
}

int main(void)
{
    test_golden_packets();
    test_golden_stream(OUT_MAX);
    test_golden_stream(1);
    test_golden_stream(0);
    test_each_defect_has_its_own_status();
    test_plausible_angles();
    test_find_header();
    test_reset_clears_buffer_and_counters();
    test_full_output_stops_the_feed();
    return kg_test_result("protocol");
}
