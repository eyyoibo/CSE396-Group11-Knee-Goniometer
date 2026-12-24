/**
 * @file test_camera_run.c
 * @brief Tests of the camera run analysis and the JSON reader. Writes its files
 * to the current directory and removes them.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "camera_run.h"
#include "json_reader.h"
#include "tool_test.h"

#define MAX_N 1300

static double t[MAX_N], a[MAX_N], v[MAX_N];

/** n frames at a rate, constant angle, all valid. */
static void steady(size_t n, double fps, double angle)
{
    for (size_t i = 0; i < n; i++) {
        t[i] = (double)i / fps;
        a[i] = angle;
        v[i] = 1.0;
    }
}

static void test_frame_rate(void)
{
    steady(301, 30.0, 0.0);
    rate_stats r = compute_frame_rate(t, 301);
    CHECK(kg_near(r.mean, 30.0, 1e-9) && r.min == 30.0 && r.max == 30.0);

    size_t n = 0; /* the middle second has 15 frames */
    for (int i = 0; i < 30; i++) {
        t[n++] = i / 30.0;
    }
    for (int i = 0; i < 15; i++) {
        t[n++] = 1.0 + i / 15.0;
    }
    for (int i = 0; i < 31; i++) {
        t[n++] = 2.0 + i / 30.0;
    }
    r = compute_frame_rate(t, n);
    CHECK(r.min == 15.0 && r.max == 30.0);

    steady(10, 30.0, 0.0);
    CHECK(isnan(compute_frame_rate(t, 1).mean));
    r = compute_frame_rate(t, 10);
    CHECK(isfinite(r.mean) && isnan(r.min) && isnan(r.max));
}

static void test_processed_ratio_and_stalls(void)
{
    steady(300, 30.0, 0.0);
    CHECK(kg_near(compute_processed_ratio(t, 300, 30.0), 1.0, 1e-9));
    CHECK(isnan(compute_processed_ratio(t, 300, NAN)));
    CHECK(isnan(compute_processed_ratio(t, 300, 0.0)));

    /* 21 FPS loop on a 30 FPS camera: no single gap, but 30 % never processed. */
    steady(1260, 21.0, 0.0);
    CHECK(kg_near(compute_processed_ratio(t, 1260, 30.0), 0.7, 0.01));
    CHECK(compute_stalls(t, 1260, 30.0).missing == 0);

    size_t n = 0; /* three frames missing */
    for (int i = 0; i < 100; i++) {
        if (i != 10 && i != 11 && i != 50) {
            t[n++] = i / 30.0;
        }
    }
    const stall_stats s = compute_stalls(t, n, NAN);
    CHECK(s.missing == 3 && kg_near(s.period_ms, 1000.0 / 30.0, 1e-9));

    steady(31, 15.0, 0.0);
    CHECK(compute_stalls(t, 31, NAN).missing == 0);
    CHECK(compute_stalls(t, 31, 30.0).missing == 30);
    CHECK(isnan(compute_stalls(t, 2, 30.0).period_ms));
}

static void test_noise_and_drift(void)
{
    steady(90, 30.0, 10.0);
    CHECK(kg_near(compute_knee_noise(t, a, v, 90), 0.0, 1e-9));
    CHECK(compute_knee_drift(t, a, v, 90) == 0.0);

    /* Slow squat, 0 - 140 deg, with 1 deg noise: the noise figure stays near 1. */
    uint32_t seed = 1;
    steady(252, 21.0, 0.0);
    for (int i = 0; i < 252; i++) {
        a[i] = 70.0 - 70.0 * cos(2.0 * 3.14159265358979 * t[i] / 12.0) + noise(&seed, 1.0);
    }
    const double jitter = compute_knee_noise(t, a, v, 252);
    CHECK(jitter > 0.8 && jitter < 1.1);
    CHECK(compute_knee_spread(a, v, 252).std > 40.0);

    steady(300, 30.0, 0.0); /* one level per second */
    for (int i = 0; i < 300; i++) {
        a[i] = i / 30;
    }
    CHECK(kg_near(compute_knee_drift(t, a, v, 300), 9.0, 1e-9));
    CHECK(compute_knee_noise(t, a, v, 300) < 0.5);

    steady(60, 30.0, 5.0); /* invalid frames are skipped */
    for (int i = 0; i < 60; i += 7) {
        a[i] = 90.0;
        v[i] = 0.0;
    }
    CHECK(kg_near(compute_knee_noise(t, a, v, 60), 0.0, 1e-9));
    CHECK(compute_knee_spread(a, v, 60).std == 0.0);

    CHECK(isnan(compute_knee_noise(t, a, v, 2)));
    CHECK(isnan(compute_knee_drift(t, a, v, 3)));
}

static void test_stats(void)
{
    const double values[] = { 4, NAN, 1, 3, 2, 5 };
    const column_stats s = compute_stats(values, 6);
    CHECK(s.mean == 3.0 && s.min == 1.0 && s.max == 5.0);
    CHECK(kg_near(s.p95, 4.8, 1e-12) && kg_near(s.std, sqrt(2.0), 1e-12));
    CHECK(isnan(compute_stats(values + 1, 1).mean));
}

static void test_json(void)
{
    const char *json = "{\"a\": {\"n\": -1.5e1, \"s\": \"x\\n\\u011f\\ud83d\\ude00\"}, "
                       "\"b\": [1, {\"n\": 2}], \"c\": null, \"d\": true}";
    CHECK(json_is_object(json));
    json_value x = json_get(json, "a.n");
    CHECK(x.type == JSON_NUMBER && x.number == -15.0 && strcmp(x.text, "-1.5e1") == 0);
    json_free(&x);
    x = json_get(json, "a.s");
    CHECK(x.type == JSON_STRING && strcmp(x.text, "x\n\xC4\x9F\xF0\x9F\x98\x80") == 0);
    json_free(&x);
    CHECK(json_get(json, "b").type == JSON_CONTAINER);
    CHECK(json_get(json, "c").type == JSON_NULL);
    CHECK(json_get(json, "d").type == JSON_TRUE);
    CHECK(json_get(json, "c.n").type == JSON_MISSING);
    CHECK(json_get(json, "n").type == JSON_MISSING);
    const char *bad[] = { "", "[]", "{", "{\"a\" 1}", "{\"a\": 1,}", "{\"a\": 01}", "{} x",
                          "{\"a\": \"\\x\"}", "{\"a\": nul}" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(!json_is_object(bad[i]));
    }
}

/** A run of n frames; timing and quality columns only if @p full. */
static void write_run(const char *path, size_t n, bool full, bool gaps)
{
    uint32_t seed = 5;
    FILE *f = create(path);
    (void)fputs("timestamp_s,angle_raw_deg,angle_filtered_deg,valid", f);
    (void)fputs(full ? ",inference_ms,ankle_visibility,sharpness,brightness\r\n" : "\r\n", f);
    for (size_t i = 0; i < n; i++) {
        const bool valid = !gaps || i % 10 != 0;
        (void)fprintf(f, "%.4f,", (double)i / 30.0);
        if (valid) {
            const double raw = 5.0 + noise(&seed, 0.5);
            (void)fprintf(f, "%.3f,%.3f,1", raw, 5.0 + (raw - 5.0) * 0.2);
        } else {
            (void)fputs(",,0", f);
        }
        if (full) {
            (void)fprintf(f, ",25.00,0.85,%d,120", i < n / 2 ? 500 : 300);
        }
        (void)fputs("\r\n", f);
    }
    (void)fclose(f);
}

static void test_report(void)
{
    char text[4000];
    camera_run run;
    write_run("test_run.csv", 300, true, true);
    FILE *f = create("test_run.meta.json");
    (void)fputs("{\"note\": \"lab, ceiling light\", \"source\": {\"kind\": \"camera\", "
                "\"camera_index\": 0, \"backend\": \"MSMF\"}, \"actual\": {\"width\": 1280, "
                "\"height\": 720, \"driver_fps\": 30.0}, "
                "\"model\": \"pose_landmarker_full.task\"}", f);
    (void)fclose(f);

    CHECK(camera_run_load("test_run.csv", &run) == 0);
    const quality_source quality = camera_run_fill_quality(&run, "test_run.csv");
    CHECK(quality == QUALITY_CSV);
    run_report r = camera_run_analyze(&run, "test_run.csv", quality, "raw");
    CHECK(r.frames == 300 && kg_near(r.fps.mean, 30.0, 0.01));
    CHECK(kg_near(r.processed_ratio, 1.0, 0.01) && kg_near(r.inference.mean, 25.0, 1e-9));
    CHECK(kg_near(r.valid_ratio, 0.9, 1e-9) && kg_near(r.noise_deg, 0.5, 0.1));
    CHECK(kg_near(r.sharpness.mean, 400.0, 1e-9) && kg_near(r.visibility[2].mean, 0.85, 1e-9));
    CHECK(isnan(r.capture.mean)); /* column missing */
    const double raw_noise = r.noise_deg;
    run_report_free(&r);
    r = camera_run_analyze(&run, "test_run.csv", quality, "filtered");
    CHECK(r.noise_deg < 0.5 * raw_noise);
    run_report_free(&r);
    camera_run_free(&run);

    const char *markdown[] = { "test_run.csv", "--markdown", "--from", "0", NULL };
    CHECK(run_tool(camera_run_main, markdown, text, sizeof text) == 0);
    CHECK(strstr(text, "| test_run | cam 0 / MSMF, 1280x720, full | 30.0 (30-30) | 100 | "
                       "25.0 /") != NULL);
    CHECK(strstr(text, "| 25 | 120-120 |") != NULL);

    const char *report[] = { "test_run.csv", "--from=0", "--angle", "filtered", NULL };
    CHECK(run_tool(camera_run_main, report, text, sizeof text) == 0);
    CHECK(strstr(text, "Note:       lab, ceiling light") != NULL);
    CHECK(strstr(text, "sharpness 400 (CV 25 %, min 300)") != NULL);
    CHECK(strstr(text, "Knee angle (filtered)") != NULL);

    const char *empty[] = { "test_run.csv", "--from", "100", NULL };
    CHECK(run_tool(camera_run_main, empty, text, sizeof text) == 1);
    const char *bad_angle[] = { "test_run.csv", "--angle", "red", NULL };
    CHECK(run_tool(camera_run_main, bad_angle, text, sizeof text) == 2);
    (void)remove("test_run.csv");
    (void)remove("test_run.meta.json");
}

static void test_time_window_and_old_csv(void)
{
    char text[4000];
    camera_run run;
    write_run("test_old.csv", 300, false, false);
    CHECK(camera_run_load("test_old.csv", &run) == 0);
    CHECK(camera_run_fill_quality(&run, "test_old.csv") == QUALITY_NONE);
    camera_run_select(&run, 2.0, 5.0);
    CHECK(run.frames == 91);
    CHECK(run.columns[COL_TIMESTAMP][0] >= 2.0 && run.columns[COL_TIMESTAMP][90] <= 5.0);
    camera_run_free(&run);

    const char *report[] = { "test_old.csv", NULL };
    CHECK(run_tool(camera_run_main, report, text, sizeof text) == 0);
    CHECK(strstr(text, "no sharpness / brightness data") != NULL);
    const char *markdown[] = { "test_old.csv", "--markdown", NULL };
    CHECK(run_tool(camera_run_main, markdown, text, sizeof text) == 0);
    CHECK(strstr(text, "| test_old | - |") != NULL);
    (void)remove("test_old.csv");
}

static void test_default_skips_the_model_loading_frame(void)
{
    char text[4000];
    FILE *f = create("test_warmup.csv");
    (void)fputs("timestamp_s,angle_raw_deg,valid\n0.0,5,1\n", f);
    for (int i = 0; i < 90; i++) {
        (void)fprintf(f, "%.4f,5,1\n", 2.0 + i / 30.0);
    }
    (void)fclose(f);
    const char *cut[] = { "test_warmup.csv", "--markdown", NULL };
    CHECK(run_tool(camera_run_main, cut, text, sizeof text) == 0);
    CHECK(strstr(text, "| 30.0 (30-30) |") != NULL);
    const char *all[] = { "test_warmup.csv", "--markdown", "--from", "0", NULL };
    CHECK(run_tool(camera_run_main, all, text, sizeof text) == 0);
    CHECK(strstr(text, "(0-30)") != NULL); /* the loading gap is an empty second */
    (void)remove("test_warmup.csv");
}

int main(void)
{
    test_frame_rate();
    test_processed_ratio_and_stalls();
    test_noise_and_drift();
    test_stats();
    test_json();
    test_report();
    test_time_window_and_old_csv();
    test_default_skips_the_model_loading_frame();
    return kg_test_result("camera_run");
}
