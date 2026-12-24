/**
 * @file test_static_holds.c
 * @brief Tests of the static-hold analysis. Writes its files to the current
 * directory and removes them.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "static_holds.h"
#include "tool_test.h"

#define FS 30
#define MOVE 45  /* 1.5 s */
#define HOLD 150 /* 5 s */

/** Ramps to each level and holds it; returns the number of samples. */
static size_t synthetic(const double *levels, size_t count, double *t, double *a)
{
    uint32_t seed = 1;
    double from = levels[0] + 20.0;
    size_t n = 0;
    for (size_t k = 0; k < count; k++) {
        for (int i = 0; i < MOVE + HOLD; i++, n++) {
            const double part = i < MOVE ? (double)i / (MOVE - 1) : 1.0;
            t[n] = (double)n / FS;
            a[n] = from + (levels[k] - from) * part + noise(&seed, 0.5);
        }
        from = levels[k];
    }
    return n;
}

static void test_finds_each_hold_and_its_mean(void)
{
    const double levels[] = { 0, 30, 60, 90 };
    double t[4 * (MOVE + HOLD)], a[4 * (MOVE + HOLD)];
    static_hold holds[4 * (MOVE + HOLD)];
    const size_t n = synthetic(levels, 4, t, a);
    CHECK(find_static_holds(t, a, n, 2.0, 2.5, holds) == 4);
    for (int i = 0; i < 4; i++) {
        CHECK(kg_near(holds[i].mean_deg, levels[i], 0.5));
    }
    CHECK(find_static_holds(t, a, 2, 2.0, 2.5, holds) == 0);
}

static void test_summary_metrics(void)
{
    const static_hold holds[] = { { 0, 1, 2.0, 0, 10 }, { 0, 1, 28.0, 0, 10 },
                                  { 0, 1, 61.0, 0, 10 } };
    const double refs[] = { 0.0, 30.0, 60.0 };
    const hold_errors e = summarize_holds(holds, refs, 3);
    CHECK(kg_near(e.mae, 5.0 / 3, 1e-12));
    CHECK(kg_near(e.rmse, sqrt(3.0), 1e-12));
    CHECK(kg_near(e.bias, 1.0 / 3, 1e-12));
    CHECK(kg_near(e.max_abs, 2.0, 1e-12));
}

static void test_continuous_motion_has_no_holds(void)
{
    double t[300], a[300];
    static_hold holds[300];
    for (int i = 0; i < 300; i++) {
        t[i] = i / 30.0;
        a[i] = 45.0 + 40.0 * sin(3.14159265358979 * t[i]);
    }
    CHECK(find_static_holds(t, a, 300, 2.0, 2.5, holds) == 0);
}

static void test_command_line(void)
{
    const double levels[] = { 0, 45 };
    double t[2 * (MOVE + HOLD)], a[2 * (MOVE + HOLD)];
    char text[2000];
    const size_t n = synthetic(levels, 2, t, a);
    FILE *f = create("test_holds.csv");
    (void)fputs("timestamp_s,angle_raw_deg,valid\r\n", f);
    for (size_t i = 0; i < n; i++) {
        (void)fprintf(f, i % 20 ? "%.4f,%.3f,1\r\n" : "%.4f,,0\r\n", t[i], a[i]);
    }
    (void)fclose(f);

    const char *good[] = { "test_holds.csv", "--ref", "0", "45", "--plot", "test_holds.png",
                           NULL };
    CHECK(run_tool(static_holds_main, good, text, sizeof text) == 0);
    CHECK(strstr(text, "2 holds found") != NULL);
    CHECK(strstr(text, "Plot saved to test_holds.png") != NULL);
    CHECK(strstr(text, "MAE  0.") != NULL);

    unsigned char head[8] = { 0 };
    f = fopen("test_holds.png", "rb");
    CHECK(f != NULL && fread(head, 1, 8, f) == 8 && memcmp(head, "\x89PNG\r\n\x1a\n", 8) == 0);
    if (f != NULL) {
        (void)fclose(f);
    }

    const char *no_ref[] = { "test_holds.csv", NULL };
    CHECK(run_tool(static_holds_main, no_ref, text, sizeof text) == 0);
    CHECK(strstr(text, "Pass --ref to compute errors.") != NULL);
    const char *wrong_count[] = { "test_holds.csv", "--ref", "0", NULL };
    CHECK(run_tool(static_holds_main, wrong_count, text, sizeof text) == 2);
    CHECK(strstr(text, "WARNING: 2 holds found but 1 reference angles given.") != NULL);
    const char *unknown[] = { "test_holds.csv", "--nope", NULL };
    CHECK(run_tool(static_holds_main, unknown, text, sizeof text) == 2);
    const char *missing[] = { "no_such_file.csv", NULL };
    CHECK(run_tool(static_holds_main, missing, text, sizeof text) == 1);
    (void)remove("test_holds.csv");
    (void)remove("test_holds.png");
}

int main(void)
{
    test_finds_each_hold_and_its_mean();
    test_summary_metrics();
    test_continuous_motion_has_no_holds();
    test_command_line();
    return kg_test_result("static_holds");
}
