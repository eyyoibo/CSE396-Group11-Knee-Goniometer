/**
 * @file test_zeroing.c
 * @brief kg/zeroing.h: the zero is only taken while both knees keep still.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>

#include "kg/zeroing.h"
#include "kg_test.h"

#define COUNTS(deg) ((int32_t)((deg) / 0.018))

/** One packet of a board whose zero is @p offset degrees away. */
static kg_zero_state_t packet(kg_zeroing_t *z, double t, double left, double right, double offset)
{
    const int32_t count[2] = { COUNTS(left + 27.0), COUNTS(right - 14.0) };
    const double angle[2] = { left + offset, right + offset };

    return kg_zeroing_packet(z, t, count, angle);
}

static void test_still_knees(void)
{
    kg_zeroing_t z = { KG_ZERO_IDLE, 0.0, 0.0, { 0, 0 }, { 0, 0 } };
    int sent = 0;
    double sent_at = NAN;

    CHECK(!kg_zeroing_active(&z));
    kg_zeroing_start(&z, 5.0);
    CHECK(kg_zeroing_active(&z));
    for (int i = 0; i < 100 && z.state != KG_ZERO_DONE; i++) {
        const double t = 5.0 + 0.02 * i;
        const double sway = 1.2 * sin(3.0 * t); /* nobody is a statue */
        const kg_zero_state_t state = packet(&z, t, sway, -sway, sent ? 0.0 : 27.0);
        if (state == KG_ZERO_SEND) {
            sent++;
            sent_at = t;
        }
    }
    CHECK(sent == 1);
    CHECK_NEAR(sent_at, 6.0, 0.05);
    CHECK(z.state == KG_ZERO_DONE);
    CHECK(!kg_zeroing_active(&z));
}

/** Squats without a pause: nothing is sent, not even at the turning points. */
static void test_moving_knees(void)
{
    kg_zeroing_t z;
    kg_zero_state_t state = KG_ZERO_IDLE;

    kg_zeroing_start(&z, 0.0);
    for (int i = 0; i < 600; i++) {
        const double t = 0.02 * i;
        const double knee = 60.0 - 60.0 * cos(3.14159 * t);
        state = packet(&z, t, knee, knee, 0.0);
        CHECK(state != KG_ZERO_SEND);
    }
    CHECK(state == KG_ZERO_MOVED);
}

/** One leg stands, the other moves slowly. */
static void test_one_moving_knee(void)
{
    kg_zeroing_t z;

    kg_zeroing_start(&z, 0.0);
    for (int i = 0; i < 400; i++) {
        CHECK(packet(&z, 0.02 * i, 0.0, 0.02 * i * 8.0, 0.0) != KG_ZERO_SEND);
    }
}

/** The person finishes a movement first; the second counts from the last movement on. */
static void test_movement_then_still(void)
{
    kg_zeroing_t z;
    double sent_at = NAN;

    kg_zeroing_start(&z, 0.0);
    for (int i = 0; i < 300 && isnan(sent_at); i++) {
        const double t = 0.02 * i;
        const double knee = t < 2.0 ? 60.0 - 30.0 * t : 0.0;
        if (packet(&z, t, knee, knee, 40.0) == KG_ZERO_SEND) {
            sent_at = t;
        }
    }
    CHECK(sent_at > 2.8 && sent_at < 3.1);
}

static void test_board_that_does_not_answer(void)
{
    kg_zeroing_t z;
    kg_zero_state_t state = KG_ZERO_IDLE;

    kg_zeroing_start(&z, 0.0);
    CHECK(kg_zeroing_tick(&z, 9.9) == KG_ZERO_WAITING);
    CHECK(kg_zeroing_tick(&z, 10.1) == KG_ZERO_NO_DATA);

    kg_zeroing_start(&z, 0.0);
    for (int i = 0; i < 200; i++) {
        state = packet(&z, 0.02 * i, 0.0, 0.0, 27.0); /* the angles never change */
    }
    CHECK(state == KG_ZERO_REFUSED);
}

static void test_cancel(void)
{
    kg_zeroing_t z;

    kg_zeroing_start(&z, 0.0);
    kg_zeroing_cancel(&z);
    CHECK(packet(&z, 5.0, 0.0, 0.0, 0.0) == KG_ZERO_IDLE);
    CHECK(kg_zeroing_tick(&z, 50.0) == KG_ZERO_IDLE);
}

int main(void)
{
    test_still_knees();
    test_moving_knees();
    test_one_moving_knee();
    test_movement_then_still();
    test_board_that_does_not_answer();
    test_cancel();
    return kg_test_result("test_zeroing");
}
