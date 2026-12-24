/**
 * @file test_run_log.c
 * @brief Tests of the command line, the run CSV and the run info.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "golden_tokens.h"

#include "run_log.h"
#include "tool_util.h"

/* Contents of a temporary file. */
static char *read_back(FILE *f)
{
    static char text[1 << 16];
    rewind(f);
    const size_t n = fread(text, 1, sizeof text - 1, f);
    text[n] = '\0';
    (void)fclose(f);
    return text;
}

static void test_golden(void)
{
    golden g = golden_open("run_log.txt");
    char expected[1024], text[64];

    while (golden_next(&g)) {
        if (golden_is(&g, "number")) {
            const double value = golden_number(&g);
            golden_text(&g, expected, sizeof expected);
            kg_format_number(value, text, sizeof text);
            CHECK_TEXT(text, expected);
            continue;
        }
        FILE *f = tmpfile();
        if (!CHECK(f != NULL)) {
            return;
        }
        if (golden_is(&g, "header")) {
            kg_csv_header(f);
        } else {
            kg_leg_analysis_t leg = { 0 };
            kg_frame_timing_t timing;
            double v[7], *const times[] = { &timing.capture_ms, &timing.inference_ms,
                                            &timing.display_ms, &timing.fps, &timing.sharpness,
                                            &timing.brightness };
            const double t = golden_number(&g);
            const long frame = golden_int(&g);
            const double filtered = golden_number(&g), ankle_filtered = golden_number(&g);
            const bool has_leg = golden_int(&g) != 0;
            for (int i = 0; i < 7; i++) {
                v[i] = golden_number(&g);
            }
            leg.side = golden_int(&g) ? KG_SIDE_LEFT : KG_SIDE_RIGHT;
            leg.valid = golden_int(&g) != 0;
            leg.ankle_valid = golden_int(&g) != 0;
            leg.visibility = v[0] / 160;
            leg.angle_deg = v[1];
            leg.ankle_deg = leg.ankle_valid ? v[2] : NAN;
            leg.angle_smoothed_deg = v[3];
            for (int i = 0; i < 3; i++) {
                leg.landmark_visibility[i] = v[4 + i] / 160;
            }
            const bool has_timing = golden_int(&g) != 0;
            for (int i = 0; i < 6; i++) {
                *times[i] = golden_number(&g);
            }
            kg_csv_row(f, t, frame, has_leg ? &leg : NULL, filtered, ankle_filtered,
                       has_timing ? &timing : NULL);
        }
        golden_text(&g, expected, sizeof expected - 2);
        strcat(expected, "\r\n");
        CHECK_TEXT(read_back(f), expected);
    }
    fclose(g.f);
}

/* Runs the parser with its messages in *messages. */
static int parse(kg_pipeline_options_t *o, int argc, char **argv, char **messages)
{
    FILE *out = tmpfile();
    if (!CHECK(out != NULL)) {
        exit(2);
    }
    const int result = kg_pipeline_options_parse(o, argc, argv, out, out);
    *messages = read_back(out);
    return result;
}
#define ARGS(...) \
    (int)(sizeof((char *[]){ "x", __VA_ARGS__ }) / sizeof(char *)), (char *[]){ "x", __VA_ARGS__ }

static void check_run_info(const char *name, const kg_run_info_t *info)
{
    char path[1024];
    size_t size = 0;
    (void)snprintf(path, sizeof path, "%s/vision/%s", KG_GOLDEN_DIR, name);
    FILE *golden_file = fopen(path, "r");
    FILE *f = tmpfile();
    if (!CHECK(golden_file != NULL && f != NULL)) {
        return;
    }
    static char expected[1 << 14];
    size = fread(expected, 1, sizeof expected - 1, golden_file);
    fclose(golden_file);
    expected[size] = '\0';
    kg_write_metadata(f, info);
    char *actual = read_back(f);
    /* "versions" comes last and is different; the golden file ends before it. */
    char *versions = strstr(actual, ",\n  \"versions\": {");
    if (CHECK(versions != NULL)) {
        CHECK(strstr(versions, "\"mediapipe\": \"0.10.35\"") != NULL);
        strcpy(versions, "\n}\n");
        CHECK_TEXT(actual, expected);
    }
}

static void test_run_info(void)
{
    kg_pipeline_options_t o;
    char *messages;
    kg_camera_report_t report;
    kg_run_info_t info = { .options = &o, .started_at = "2026-12-15T10:00:00+03:00",
                           .model_path = "models/pose_landmarker_full.task", .frames = 1176,
                           .duration_s = 54.98765, .opencv_version = "5.1.0" };

    memset(&report, 0, sizeof report);
    report.exposure.mode = KG_CAM_MODE_LOCKED;
    report.exposure.has_value = true;
    report.exposure.value = -6.0;
    strcpy(report.exposure.detail, "value reported by auto-exposure");
    report.white_balance.mode = KG_CAM_MODE_UNSUPPORTED;
    strcpy(report.white_balance.detail, "driver has no white balance control");

    CHECK(parse(&o, ARGS("--camera", "2", "--csv", "x.csv", "--exposure", "-6", "--note",
                         "lab \"A\", \xc4\xb1\xc5\x9f\xc4\xb1k 3 m \\ \xf0\x9f\x98\x80\t."),
                &messages) == -1);
    info.backend = "DSHOW";
    info.width = 640;
    info.height = 480;
    info.driver_fps = 29.97003;
    info.frames_skipped = 12;
    info.controls = &report;
    check_run_info("run_info_1.json", &info);

    CHECK(parse(&o, ARGS("--video", "klas\xc3\xb6r/a.mp4", "--timestamps=a.csv", "--side", "left",
                         "--no-display", "--no-landmark-smoothing", "--angle-min-cutoff", "0",
                         "--cutoff", "6", "--median", "5", "--rotate", "180", "--record",
                         "b.mp4"),
                &messages) == -1);
    info.backend = "FFMPEG";
    info.width = 1280;
    info.height = 720;
    info.driver_fps = 21.4;
    info.frames_skipped = 0;
    info.controls = NULL;
    check_run_info("run_info_2.json", &info);
}

static void test_options(void)
{
    kg_pipeline_options_t o;
    char *messages;

    CHECK(parse(&o, ARGS("--exposure", "AUTO", "--focus=25", "--duration", "2.5"), &messages)
          == -1);
    CHECK(o.camera == 0 && o.video == NULL && o.side == KG_SIDE_NONE);
    CHECK(o.width == 640 && o.height == 480 && o.fps == 30 && o.visibility == 0.6);
    CHECK(o.exposure.kind == KG_CAM_SETTING_AUTO);
    CHECK(o.white_balance.kind == KG_CAM_SETTING_LOCK);
    CHECK(o.focus.kind == KG_CAM_SETTING_VALUE && o.focus.value == 25.0);
    CHECK(o.duration == 2.5);
    const kg_smoothing_t s = kg_pipeline_smoothing(&o);
    CHECK(s.cutoff_hz == 0.0 && s.median_window == 1 && s.angle_min_cutoff_hz == 0.2
          && s.angle_beta == 0.05);

    CHECK(parse(&o, ARGS("--help"), &messages) == 0);
    CHECK(strstr(messages, "--no-capture-thread") != NULL);
    CHECK(parse(&o, ARGS("--timestamps", "run.csv", "--no-display"), &messages) == 2);
    CHECK(strstr(messages, "--timestamps needs --video") != NULL);
    CHECK(parse(&o, ARGS("--camera", "0", "--video", "a.mp4"), &messages) == 2);
    CHECK(parse(&o, ARGS("--unknown"), &messages) == 2);
    CHECK(strstr(messages, "unrecognized arguments: --unknown") != NULL);
    CHECK(parse(&o, ARGS("--csv", "--no-display"), &messages) == 2);
    CHECK(parse(&o, ARGS("--csv"), &messages) == 2);
    CHECK(parse(&o, ARGS("--rotate", "45"), &messages) == 2);
    CHECK(parse(&o, ARGS("--backend", "v4l"), &messages) == 2);
    CHECK(parse(&o, ARGS("--side", "middle"), &messages) == 2);
    CHECK(parse(&o, ARGS("--width", "640.5"), &messages) == 2);
    CHECK(parse(&o, ARGS("--cutoff", "fast"), &messages) == 2);
    CHECK(parse(&o, ARGS("--exposure", "dark"), &messages) == 2);
    CHECK(parse(&o, ARGS("--no-panel=1"), &messages) == 2);
}

static void test_timestamps_and_paths(void)
{
    const char *path = "kg_test_run.csv";
    double *times = NULL;
    size_t n = 0;
    char now[40];

    FILE *f = fopen(path, "wb");
    if (!CHECK(f != NULL)) {
        return;
    }
    fputs("timestamp_s,frame\n0.0000,0\n0.0470,1\n", f);
    fclose(f);
    CHECK(kg_load_csv_timestamps(path, &times, &n) == 0);
    CHECK(n == 2 && times[0] == 0.0 && times[1] == 0.047);
    free(times);
    f = fopen(path, "wb");
    fputs("time,frame\n0.0000,0\n", f);
    fclose(f);
    CHECK(kg_load_csv_timestamps(path, &times, &n) == -2 && times == NULL);
    remove(path);
    CHECK(kg_load_csv_timestamps(path, &times, &n) == -1);

    char *meta = kg_metadata_path("runs/still_01.csv");
    CHECK_TEXT(meta, "runs/still_01.meta.json");
    free(meta);
    kg_time_now(now, sizeof now);
    CHECK(strlen(now) == 25 && now[10] == 'T' && now[22] == ':');
}

int main(void)
{
    test_golden();
    test_run_info();
    test_options();
    test_timestamps_and_paths();
    return kg_test_result("run_log");
}
