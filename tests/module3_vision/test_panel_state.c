/**
 * @file test_panel_state.c
 * @brief Tests of the side panel's values and leg geometry.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"

#include "panel_state.h"

static kg_panel_input_t frame(double t, double angle, kg_side_t side)
{
    const kg_panel_input_t in = { .t = t, .angle = angle, .ankle = NAN, .side = side };
    return in;
}

static void test_golden(void)
{
    golden g = golden_open("panel.txt");
    kg_panel_state_t panel;

    kg_panel_init(&panel, KG_PANEL_HISTORY_S);
    while (golden_next(&g)) {
        if (golden_is(&g, "panel")) {
            const int n = golden_int(&g);
            for (int i = 0; i < n; i++) {
                kg_panel_input_t in = { 0 };
                if (i == 200) {
                    kg_panel_reset_range(&panel);
                }
                in.t = golden_number(&g);
                in.angle = golden_number(&g);
                in.side = (kg_side_t)golden_int(&g);
                in.direction = golden_int(&g);
                kg_panel_update(&panel, &in);
                check_near(panel.min_angle, golden_number(&g), 1e-9, "min", g.line);
                check_near(panel.max_angle, golden_number(&g), 1e-9, "max", g.line);
                check_near(kg_panel_rom(&panel), golden_number(&g), 1e-9, "rom", g.line);
                check_near(kg_panel_valid_ratio(&panel), golden_number(&g), 1e-9, "valid",
                           g.line);
                CHECK((int)panel.count == golden_int(&g));
                check_near(panel.history[panel.first].t, golden_number(&g), 0.0, "oldest",
                           g.line);
                CHECK((int)panel.leg == golden_int(&g));
                CHECK(panel.direction == golden_int(&g));
                check_near(panel.last_valid_angle, golden_number(&g), 0.0, "last valid", g.line);
            }
        } else if (golden_is(&g, "direction")) {
            kg_point2_t p[KG_LEG_POINTS] = { { 0.0, 0.0 } };
            for (int k = KG_LEG_HIP; k <= KG_LEG_ANKLE; k++) {
                p[k].x = golden_number(&g);
                p[k].y = golden_number(&g);
            }
            CHECK(kg_leg_direction(p) == golden_int(&g));
        } else {
            const kg_point2_t knee = { 180.0, 265.0 };
            kg_point2_t p[KG_LEG_POINTS];
            const double angle = golden_number(&g);
            kg_panel_leg_points(angle, knee, 95.0, 105.0, golden_int(&g), p);
            for (int k = 0; k < KG_LEG_POINTS; k++) {
                check_near(p[k].x, golden_number(&g), 1e-9, "x", g.line);
                check_near(p[k].y, golden_number(&g), 1e-9, "y", g.line);
            }
        }
    }
    kg_panel_free(&panel);
    fclose(g.f);
}

static void test_leg_change_starts_a_new_range(void)
{
    kg_panel_state_t panel;
    kg_panel_input_t in;

    kg_panel_init(&panel, 10.0);
    CHECK(kg_panel_valid_ratio(&panel) == 0.0 && isnan(kg_panel_rom(&panel)));
    in = frame(0.0, 20.0, KG_SIDE_RIGHT);
    kg_panel_update(&panel, &in);
    in = frame(0.1, 90.0, KG_SIDE_RIGHT);
    kg_panel_update(&panel, &in);
    in = frame(0.2, NAN, KG_SIDE_NONE); /* nobody in the picture: not a change */
    kg_panel_update(&panel, &in);
    in = frame(0.3, 60.0, KG_SIDE_RIGHT);
    kg_panel_update(&panel, &in);
    CHECK(panel.min_angle == 20.0 && panel.max_angle == 90.0);
    in = frame(0.4, 50.0, KG_SIDE_LEFT);
    kg_panel_update(&panel, &in);
    CHECK(panel.min_angle == 50.0 && panel.max_angle == 50.0);
    CHECK(panel.history[2].leg == KG_SIDE_RIGHT && panel.history[4].leg == KG_SIDE_LEFT);
    kg_panel_free(&panel);
}

/* Hours of frames do not need more memory than the plot. */
static void test_history_does_not_grow(void)
{
    kg_panel_state_t panel;

    kg_panel_init(&panel, 10.0);
    for (int i = 0; i < 200000; i++) {
        const kg_panel_input_t in = frame(i / 60.0, i, KG_SIDE_LEFT);
        kg_panel_update(&panel, &in);
    }
    CHECK(panel.count == 601 && panel.capacity <= 2048);
    CHECK(panel.history[panel.first].angle == 199399.0);
    CHECK(panel.history[panel.first + 600].angle == 199999.0);
    kg_panel_free(&panel);
}

int main(void)
{
    test_golden();
    test_leg_change_starts_a_new_range();
    test_history_does_not_grow();
    return kg_test_result("panel_state");
}
