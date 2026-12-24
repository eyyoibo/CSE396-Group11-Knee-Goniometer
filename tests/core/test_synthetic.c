/**
 * @file test_synthetic.c
 * @brief Synthetic squats against the original generator, and their noise.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/synthetic.h"
#include "kg_test.h"

static void test_golden_synthetic(void)
{
    static kg_golden_t g;
    kg_synthetic_t squat;
    kg_synthetic_config_t config;
    kg_packet_t p;
    uint32_t seq = 0;

    kg_synthetic_defaults(&config);
    config.noise_deg = 0.0;
    if (!kg_golden_open(&g, "synthetic.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        const double first = kg_golden_number(&g, 1);

        if (strcmp(g.field[0], "config") == 0) {
            config.motion_hz = first;
            config.min_angle_deg = kg_golden_number(&g, 2);
            config.max_angle_deg = kg_golden_number(&g, 3);
            config.left_right_offset_deg = kg_golden_number(&g, 4);
            CHECK(kg_synthetic_init(&squat, &config, 1) == KG_OK);
        } else if (strcmp(g.field[0], "counts") == 0) {
            CHECK((double)kg_synthetic_counts(first) == kg_golden_number(&g, 2));
        } else {
            CHECK_NEAR(kg_synthetic_angle(&squat, first), kg_golden_number(&g, 2), 1e-9);
            kg_synthetic_packet(&squat, seq, first, &p);
            CHECK(p.seq == seq++);
            CHECK((double)p.timestamp_ms == kg_golden_number(&g, 3));
            CHECK((double)p.left_count == kg_golden_number(&g, 4));
            CHECK((double)p.right_count == kg_golden_number(&g, 5));
            CHECK_NEAR((double)p.left_angle, kg_golden_number(&g, 6), 1e-4);
            CHECK_NEAR((double)p.right_angle, kg_golden_number(&g, 7), 1e-4);
        }
    }
}

static void test_squat_goes_from_minimum_to_maximum(void)
{
    const kg_synthetic_config_t config = { 0.5, 10.0, 90.0, 0.0, 2.0 };
    kg_synthetic_t squat;

    CHECK(kg_synthetic_init(&squat, &config, 1) == KG_OK);
    CHECK_NEAR(kg_synthetic_angle(&squat, 0.0), 10.0, 1e-9);
    CHECK_NEAR(kg_synthetic_angle(&squat, 1.0), 90.0, 1e-9);
}

static void test_packet_survives_the_wire(void)
{
    kg_synthetic_config_t config;
    kg_synthetic_t squat;
    kg_packet_t sent, received;
    uint8_t frame[PACKET_SIZE];

    kg_synthetic_defaults(&config);
    CHECK(kg_synthetic_init(&squat, &config, 7) == KG_OK);
    kg_synthetic_packet(&squat, 12, 1.5, &sent);
    CHECK(kg_packet_encode(&sent, frame) == KG_OK);
    CHECK(kg_packet_decode(frame, sizeof(frame), &received) == KG_OK);
    CHECK(received.seq == 12 && received.timestamp_ms == 1500);
    CHECK(received.left_angle == sent.left_angle && received.right_angle == sent.right_angle);
    frame[18] ^= 0x01;
    CHECK(kg_packet_decode(frame, sizeof(frame), &received) == KG_ERR_CRC);
}

static void test_same_seed_gives_the_same_angles(void)
{
    kg_synthetic_config_t config;
    kg_synthetic_t a, b, other;
    int different = 0;

    kg_synthetic_defaults(&config);
    kg_synthetic_init(&a, &config, 42);
    kg_synthetic_init(&b, &config, 42);
    kg_synthetic_init(&other, &config, 43);
    for (int i = 0; i < 100; i++) {
        const double angle = kg_synthetic_angle(&a, i * 0.1);

        CHECK(angle == kg_synthetic_angle(&b, i * 0.1));
        different += angle != kg_synthetic_angle(&other, i * 0.1);
    }
    CHECK(different > 80); /* both are cut off at 0 degrees now and then */
}

static void test_noise_is_gaussian(void)
{
    enum { N = 200000 };
    const kg_synthetic_config_t config = { 0.0, 90.0, 90.0, 2.0, 0.0 };
    kg_synthetic_t squat;
    double sum = 0.0, squares = 0.0, previous = 0.0, products = 0.0;
    int within_one = 0, within_two = 0;

    kg_synthetic_init(&squat, &config, 5);
    for (int i = 0; i < N; i++) {
        const double z = (kg_synthetic_angle(&squat, i * 0.02) - 90.0) / 2.0;

        sum += z;
        squares += z * z;
        products += z * previous;
        previous = z;
        within_one += fabs(z) < 1.0;
        within_two += fabs(z) < 2.0;
    }
    CHECK_NEAR(sum / N, 0.0, 0.01);
    CHECK_NEAR(squares / N, 1.0, 0.02);
    CHECK_NEAR(products / N, 0.0, 0.01); /* successive values are independent */
    CHECK_NEAR((double)within_one / N, 0.6827, 0.005);
    CHECK_NEAR((double)within_two / N, 0.9545, 0.005);
}

static void test_refused_settings(void)
{
    const kg_synthetic_config_t slow = { -0.1, 0.0, 1.0, 0.0, 0.0 };
    const kg_synthetic_config_t noise = { 0.1, 0.0, 1.0, -0.1, 0.0 };
    const kg_synthetic_config_t range = { 0.1, 2.0, 1.0, 0.0, 0.0 };
    kg_synthetic_t squat;

    CHECK(kg_synthetic_init(&squat, &slow, 1) == KG_ERR_RANGE);
    CHECK(kg_synthetic_init(&squat, &noise, 1) == KG_ERR_RANGE);
    CHECK(kg_synthetic_init(&squat, &range, 1) == KG_ERR_RANGE);
    CHECK(kg_synthetic_init(NULL, &range, 1) == KG_ERR_ARGUMENT);
    CHECK(kg_synthetic_init(&squat, NULL, 1) == KG_ERR_ARGUMENT);
}

int main(void)
{
    test_golden_synthetic();
    test_squat_goes_from_minimum_to_maximum();
    test_packet_survives_the_wire();
    test_same_seed_gives_the_same_angles();
    test_noise_is_gaussian();
    test_refused_settings();
    return kg_test_result("test_synthetic");
}
