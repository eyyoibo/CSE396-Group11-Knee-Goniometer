/**
 * @file test_angles.c
 * @brief Tests of kg/angles.h: known angles and the golden data of the Python
 * reference.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"
#include "kg/angles.h"

#define TOLERANCE 1e-9

static double knee(double hx, double hy, double kx, double ky, double ax, double ay)
{
    const kg_point2_t h = { hx, hy }, k = { kx, ky }, a = { ax, ay };
    return kg_knee_angle(h, k, a);
}

static double ankle(double kx, double ky, double ax, double ay, double fx, double fy)
{
    const kg_point2_t k = { kx, ky }, a = { ax, ay }, f = { fx, fy };
    return kg_ankle_angle(k, a, f);
}

static void test_known_angles(void)
{
    CHECK(kg_near(knee(0, 0, 0, 1, 0, 2), 0.0, 1e-9));    /* straight leg */
    CHECK(kg_near(knee(0, 2, 0, 0, 2, 0), 90.0, 1e-9));   /* right angle */
    CHECK(kg_near(knee(-1, 0, 0, 0, 1, 1), 45.0, 1e-9));  /* 135 deg interior */
    CHECK(isnan(knee(0, 0, 0, 0, 1, 0)));              /* no thigh: NaN, not 0 */
    CHECK(isnan(knee(1, 0, 0, 0, 0, 0)));
}

static void test_ankle_sign(void)
{
    CHECK(kg_near(ankle(0, 0, 0, 100, 50, 100), 0.0, 1e-9)); /* foot at 90 deg to the shank */
    CHECK(ankle(0, 0, 0, 100, 50, 80) > 0.0);             /* toes up: dorsiflexion */
    CHECK(ankle(0, 0, 0, 100, 50, 130) < 0.0);            /* toes down: plantarflexion */
    CHECK(isnan(ankle(0, 0, 0, 0, 1, 1)));
}

static void test_to_pixels_scales_each_axis(void)
{
    const kg_point2_t p = kg_to_pixels(0.5, 0.25, 1280, 720);
    CHECK(p.x == 640.0 && p.y == 180.0);

    /* The same 45 deg line needs pixels to be 45 deg on a 16:9 frame. */
    const kg_point2_t hip = kg_to_pixels(0.5, 0.5 - 100.0 / 720, 1280, 720);
    const kg_point2_t mid = kg_to_pixels(0.5, 0.5, 1280, 720);
    const kg_point2_t end = kg_to_pixels(0.5 + 100.0 / 1280, 0.5 + 100.0 / 720, 1280, 720);
    CHECK(kg_near(kg_knee_angle(hip, mid, end), 45.0, 1e-9));
}

static void test_interpolation_rules(void)
{
    const double t[] = { 0, 1, 2, 3 }, a[] = { 0, NAN, 20, 30 };
    const double q[] = { 0.5, 1.5, 1.0, 2.0, 2.5, -0.5, 3.5 };
    const double expected[] = { NAN, NAN, NAN, 20, 25, NAN, NAN };
    double out[7];
    CHECK(kg_interpolate_angles(t, a, 4, q, out, 7) == KG_OK);
    for (int i = 0; i < 7; i++) {
        CHECK(kg_near(out[i], expected[i], TOLERANCE));
    }
    const double backwards[] = { 0, 2, 1 }, repeated[] = { 0, 1, 1 };
    CHECK(kg_interpolate_angles(backwards, a, 3, q, out, 1) == KG_ERR_ARGUMENT);
    CHECK(kg_interpolate_angles(repeated, a, 3, q, out, 1) == KG_ERR_ARGUMENT);
}

static void test_golden(void)
{
    golden g = golden_open("angles.txt");
    while (golden_next(&g)) {
        const int line = g.line;
        if (golden_is(&g, "angle")) {
            double *v = golden_array(&g, 8);
            check_near(knee(v[0], v[1], v[2], v[3], v[4], v[5]), v[6], TOLERANCE, "knee", line);
            check_near(ankle(v[0], v[1], v[2], v[3], v[4], v[5]), v[7], TOLERANCE, "ankle",
                       line);
            free(v);
        } else if (golden_is(&g, "interp")) {
            const size_t n = (size_t)golden_int(&g), m = (size_t)golden_int(&g);
            const int status = golden_int(&g);
            double *t = golden_array(&g, n), *a = golden_array(&g, n);
            double *q = golden_array(&g, m), *expected = golden_array(&g, m);
            double *out = calloc(m ? m : 1, sizeof *out);
            CHECK(out != NULL);
            CHECK((kg_interpolate_angles(t, a, n, q, out, m) == KG_OK) == (status == 0));
            for (size_t i = 0; status == 0 && i < m; i++) {
                check_near(out[i], expected[i], TOLERANCE, "interpolation", line);
            }
            free(t);
            free(a);
            free(q);
            free(expected);
            free(out);
        } else {
            CHECK(!"unknown record");
            break;
        }
    }
    (void)fclose(g.f);
}

int main(void)
{
    test_known_angles();
    test_ankle_sign();
    test_to_pixels_scales_each_axis();
    test_interpolation_rules();
    test_golden();
    return kg_test_result("angles");
}
