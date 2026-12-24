/**
 * @file test_camera_policy.c
 * @brief Tests of kg/camera_policy.h.
 *
 * The golden file holds every call the Python reference made on a simulated
 * webcam. The driver below replays it: each call of the C code must be the
 * recorded one, in the recorded order, and gets the recorded answer.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"
#include "kg/camera_policy.h"

typedef struct {
    golden *g;
    int left; /**< recorded calls not made yet */
    bool lost; /**< the C code left the recorded path */
} replay;

/** Starts the next recorded call; false if it is not @p op. */
static bool expect_call(replay *r, const char *op)
{
    if (r->lost || r->left <= 0) {
        r->lost = true;
        return false;
    }
    golden_need(r->g);
    r->left--;
    if (!golden_is(r->g, op)) {
        printf("  call %s, recorded %s (golden line %d)\n", op, r->g->token, r->g->line);
        r->lost = true;
        return false;
    }
    return true;
}

static double replay_get(void *ctx, int prop)
{
    replay *r = ctx;
    if (!expect_call(r, "G")) {
        return -1.0;
    }
    CHECK(golden_int(r->g) == prop);
    return golden_number(r->g);
}

static bool replay_set(void *ctx, int prop, double value)
{
    replay *r = ctx;
    if (!expect_call(r, "S")) {
        return false;
    }
    CHECK(golden_int(r->g) == prop);
    CHECK(golden_number(r->g) == value);
    return golden_int(r->g) != 0;
}

static bool replay_read(void *ctx, kg_frame_means_t *means)
{
    replay *r = ctx;
    if (!expect_call(r, "R")) {
        return false;
    }
    const bool ok = golden_int(r->g) != 0;
    const double blue = golden_number(r->g), green = golden_number(r->g);
    const double red = golden_number(r->g);
    if (ok && means != NULL) {
        means->blue = blue;
        means->green = green;
        means->red = red;
    }
    return ok;
}

static double replay_clock(void *ctx)
{
    replay *r = ctx;
    /* Off the recorded path: end every wait. */
    return expect_call(r, "C") ? golden_number(r->g) : (double)INFINITY;
}

static kg_camera_setting_t read_setting(golden *g)
{
    kg_camera_setting_t s = { KG_CAM_SETTING_LOCK, 0.0 };
    golden_need(g);
    if (golden_is(g, "auto")) {
        s.kind = KG_CAM_SETTING_AUTO;
    } else if (golden_is(g, "value")) {
        s.kind = KG_CAM_SETTING_VALUE;
    } else {
        CHECK(golden_is(g, "lock"));
    }
    s.value = golden_number(g);
    return s;
}

typedef struct {
    char mode[16];
    bool changed;
    bool has_value;
    double value;
    char detail[KG_CAM_DETAIL_SIZE];
} expected_result;

static void read_result(golden *g, expected_result *e)
{
    golden_need(g);
    CHECK(golden_is(g, "result"));
    golden_need(g);
    (void)snprintf(e->mode, sizeof e->mode, "%.15s", g->token);
    e->changed = golden_int(g) != 0;
    e->has_value = golden_int(g) != 0;
    e->value = golden_number(g);
    golden_text(g, e->detail, sizeof e->detail);
}

static void check_result(const kg_camera_result_t *r, bool changed, const expected_result *e)
{
    CHECK(strcmp(kg_camera_mode_name(r->mode), e->mode) == 0);
    CHECK(changed == e->changed);
    CHECK(r->has_value == e->has_value);
    CHECK(kg_near(r->value, e->value, 0.0));
    CHECK(strcmp(r->detail, e->detail) == 0);
    if (strcmp(r->detail, e->detail) != 0) {
        printf("  got      '%s'\n  expected '%s'\n", r->detail, e->detail);
    }
}

static int test_golden(void)
{
    golden g = golden_open("camera_policy.txt");
    int cases = 0;
    while (golden_next(&g)) {
        kg_camera_settings_t s;
        kg_camera_report_t report;
        expected_result expected[3];
        char summary[200], got[200];

        CHECK(golden_is(&g, "case"));
        kg_camera_settings_default(&s);
        s.exposure = read_setting(&g);
        s.white_balance = read_setting(&g);
        s.focus = read_setting(&g);
        s.settle_s = golden_number(&g);
        s.step_s = golden_number(&g);
        s.measure_frames = golden_int(&g);
        s.verify_s = golden_number(&g);
        for (int i = 0; i < 3; i++) {
            read_result(&g, &expected[i]);
        }
        golden_need(&g);
        CHECK(golden_is(&g, "summary"));
        golden_text(&g, summary, sizeof summary);
        golden_need(&g);
        CHECK(golden_is(&g, "trace"));
        const int applied = golden_int(&g), total = golden_int(&g);

        replay r = { &g, applied, false };
        const kg_camera_driver_t cam = { &r, replay_get, replay_set, replay_read, replay_clock };
        kg_camera_apply_controls(&cam, &s, &report);
        CHECK(!r.lost);
        CHECK(r.left == 0);
        if (r.lost || r.left != 0) {
            printf("  case %d left the recorded path\n", cases + 1);
            break;
        }
        check_result(&report.exposure, report.exposure_changed, &expected[0]);
        check_result(&report.white_balance, report.white_balance_changed, &expected[1]);
        check_result(&report.focus, report.focus_changed, &expected[2]);
        CHECK(kg_camera_report_summary(&report, got, sizeof got) == (int)strlen(summary));
        CHECK(strcmp(got, summary) == 0);

        r.left = total - applied;
        kg_camera_restore_auto(&cam, &report);
        CHECK(!r.lost && r.left == 0);
        CHECK(!report.exposure_changed && !report.white_balance_changed &&
              !report.focus_changed);
        cases++;
    }
    (void)fclose(g.f);
    return cases;
}

static void test_setting_parse(void)
{
    kg_camera_setting_t s;
    CHECK(kg_camera_setting_parse("Lock", &s) == KG_OK && s.kind == KG_CAM_SETTING_LOCK);
    CHECK(kg_camera_setting_parse(" auto ", &s) == KG_OK && s.kind == KG_CAM_SETTING_AUTO);
    CHECK(kg_camera_setting_parse("-6", &s) == KG_OK && s.kind == KG_CAM_SETTING_VALUE);
    CHECK(s.value == -6.0);
    CHECK(kg_camera_setting_parse("4.5e3", &s) == KG_OK && s.value == 4500.0);
    CHECK(kg_camera_setting_parse("dark", &s) == KG_ERR_FORMAT);
    CHECK(kg_camera_setting_parse("", &s) == KG_ERR_FORMAT);
    CHECK(kg_camera_setting_parse("0x10", &s) == KG_ERR_FORMAT);
    CHECK(kg_camera_setting_parse("5 5", &s) == KG_ERR_FORMAT);
}

static void test_summary_is_cut_to_the_buffer(void)
{
    kg_camera_report_t report;
    char small[12];
    memset(&report, 0, sizeof report);
    CHECK(kg_camera_report_summary(&report, small, sizeof small) ==
          (int)strlen("exposure auto, white balance auto, focus auto"));
    CHECK(strcmp(small, "exposure au") == 0);
}

int main(void)
{
    CHECK(test_golden() == 19);
    test_setting_parse();
    test_summary_is_cut_to_the_buffer();
    return kg_test_result("camera_policy");
}
