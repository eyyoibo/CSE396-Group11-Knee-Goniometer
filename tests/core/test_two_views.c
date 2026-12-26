/**
 * @file test_two_views.c
 * @brief kg/two_views.h with a synthetic person seen from two directions.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <string.h>

#include "kg/figure2d.h"
#include "kg/two_views.h"
#include "kg/vec3.h"
#include "kg_test.h"

/** The person as a camera sees them that stands @p deg further round. */
static void turn(const kg_landmark_t *in, double deg, kg_landmark_t *out)
{
    const double c = cos(deg * KG_RAD_PER_DEG);
    const double s = sin(deg * KG_RAD_PER_DEG);

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = in[i];
        out[i].x = c * in[i].x + s * in[i].z;
        out[i].z = c * in[i].z - s * in[i].x;
    }
}

static double knee(const kg_landmark_t *p, int s)
{
    const kg_landmark_t *h = &p[KG_L_HIP + s];
    const kg_landmark_t *k = &p[KG_L_KNEE + s];
    const kg_landmark_t *a = &p[KG_L_ANKLE + s];
    const kg_vec3_t thigh = kg_vec3(k->x - h->x, k->y - h->y, k->z - h->z);
    const kg_vec3_t shank = kg_vec3(a->x - k->x, a->y - k->y, a->z - k->z);
    const kg_vec3_t none = kg_vec3(0.0, 0.0, 0.0);

    return kg_vec3_angle_deg(kg_vec3_unit(thigh, none), kg_vec3_unit(shank, none));
}

/** Each camera guesses the leg it sees badly; together both legs are right. */
static void test_both_legs(void)
{
    kg_person_options_t options = kg_person_options();
    kg_landmark_t truth[KG_LANDMARK_COUNT];
    kg_landmark_t guess[KG_LANDMARK_COUNT];

    kg_synthetic_person(85.0, 25.0, &options, 1.0, NULL, truth);
    kg_synthetic_person(60.0, 60.0, &options, 1.0, NULL, guess);
    for (int a = 0; a < 360; a += 45) {
        for (int b = 0; b < 360; b += 45) {
            kg_landmark_t first[KG_LANDMARK_COUNT];
            kg_landmark_t second[KG_LANDMARK_COUNT];
            kg_landmark_t expected[KG_LANDMARK_COUNT];
            kg_landmark_t seen[KG_LANDMARK_COUNT];

            memcpy(seen, truth, sizeof(seen));
            for (int i = KG_R_KNEE; i < KG_LANDMARK_COUNT; i += 2) {
                seen[i].x = guess[i].x;
                seen[i].y = guess[i].y;
            }
            turn(seen, a, first);
            turn(truth, a, expected);
            turn(truth, b, second);
            CHECK(fabs(knee(first, KG_RIGHT) - 25.0) > 5.0);
            CHECK(kg_take_leg(first, second, KG_RIGHT));
            CHECK_NEAR(knee(first, KG_LEFT), 85.0, 1e-6);
            CHECK_NEAR(knee(first, KG_RIGHT), 25.0, 1e-6);
            for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
                CHECK_NEAR(first[i].x, expected[i].x, 1e-9);
                CHECK_NEAR(first[i].y, expected[i].y, 1e-9);
                CHECK_NEAR(first[i].z, expected[i].z, 1e-9);
            }
        }
    }
}

static void test_not_usable(void)
{
    kg_person_options_t options = kg_person_options();
    kg_landmark_t first[KG_LANDMARK_COUNT];
    kg_landmark_t second[KG_LANDMARK_COUNT];
    kg_landmark_t before[KG_LANDMARK_COUNT];
    kg_landmark_t bad[KG_LANDMARK_COUNT];

    kg_synthetic_person(40.0, 40.0, &options, 1.0, NULL, first);
    kg_synthetic_person(80.0, 80.0, &options, 1.0, NULL, second);
    memcpy(before, first, sizeof(before));

    CHECK(!kg_take_leg(first, second, KG_SIDE_NONE));
    memcpy(bad, second, sizeof(bad));
    bad[KG_L_ANKLE].visibility = 0.3;
    CHECK(!kg_take_leg(first, bad, KG_LEFT));
    memcpy(bad, second, sizeof(bad));
    bad[KG_L_KNEE].z = NAN;
    CHECK(!kg_take_leg(first, bad, KG_LEFT));
    memset(bad, 0, sizeof(bad)); /* everything at one place: no direction */
    CHECK(!kg_take_leg(first, bad, KG_LEFT));
    CHECK(memcmp(first, before, sizeof(before)) == 0);
    CHECK(kg_take_leg(first, second, KG_LEFT));
}

int main(void)
{
    test_both_legs();
    test_not_usable();
    return kg_test_result("test_two_views");
}
