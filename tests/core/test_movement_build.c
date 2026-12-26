/**
 * @file test_movement_build.c
 * @brief Tests of kg_movement_build(): a template from a recording.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "../support/kg_test.h"
#include "test_movement_person.h"

static kg_movement_sample_t samples[MAX_SAMPLES];
static kg_movement_work_t work;
static kg_movement_t movement;
static kg_build_report_t report;

static kg_build_result_t build(const person_t *person, const kg_movement_options_t *options)
{
    const size_t count = record(person, samples);

    return kg_movement_build(&work, samples, count, options, &movement, &report);
}

static void test_squat(void)
{
    const kg_movement_options_t options = options_for(0);
    person_t person = good_person();
    kg_movement_range_t range;
    int deepest = 0;

    person.period_change = 0.15;
    person.knee_noise = 0.5;
    person.body_noise = 3.0;
    CHECK(build(&person, &options) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_CYCLIC && movement.legs == KG_LEGS_BOTH);
    CHECK(report.found == 5 && report.left_out == 0 && !report.zero_doubtful);
    CHECK(movement.recorded_repetitions == 5 && movement.target_repetitions == 5);
    CHECK(movement.pose_from_camera && movement.leg_seen[0] && movement.leg_seen[1]);
    CHECK(movement.knee_source == KG_KNEE_ENCODER);
    CHECK_NEAR(movement.duration_s, 2.8, 0.25); /* without the standing still */
    range = kg_movement_range(&movement, KG_LEFT);
    CHECK_NEAR(range.high, 90.0, 1.5); /* repetitions of other lengths do not blunt it */
    CHECK_NEAR(range.low, 1.5, 2.0);
    CHECK_NEAR(movement.rest_deg[KG_LEFT], 0.0, 0.5);
    for (int i = 0; i < KG_MOVEMENT_POINTS; i++) {
        deepest = movement.pose[i].knee[0] > movement.pose[deepest].knee[0] ? i : deepest;
        CHECK_NEAR(movement.tolerance_deg[0][i], 5.0, 3.0);
    }
    CHECK_NEAR(deepest, 50.0, 4.0);
    CHECK_NEAR(movement.pose[deepest].trunk, 36.0, 4.0);
    CHECK_TEXT(movement.name, "Squat");
    CHECK(kg_movement_check(&movement) == KG_OK);
    CHECK_NEAR(kg_movement_pose_at(&movement, 0.505).knee[0],
               0.5 * (movement.pose[50].knee[0] + movement.pose[51].knee[0]), 1e-9);
    CHECK_NEAR(kg_movement_pose_at(&movement, NAN).knee[0], movement.pose[0].knee[0], 0.0);
}

/** The spread of the repetitions makes the band wider. */
static void test_tolerance(void)
{
    const kg_movement_options_t options = options_for(0);
    person_t person = good_person();
    size_t count;
    double widest = 0.0;

    count = record(&person, samples);
    for (size_t i = 0; i < count; i++) { /* 78, 84, 90, 96, 102 degrees */
        const int repetition = (int)((samples[i].t - 0.75) / 3.5);

        for (int s = 0; s < 2; s++) {
            samples[i].knee_deg[s] *= 1.0 + (repetition - 2) * 6.0 / 90.0;
        }
    }
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    for (int i = 0; i < KG_MOVEMENT_POINTS; i++) {
        widest = fmax(widest, movement.tolerance_deg[0][i]);
    }
    CHECK_NEAR(widest, 1.5 * 9.49, 0.5); /* SD of the five depths */
    CHECK_NEAR(kg_movement_range(&movement, KG_LEFT).high, 90.0, 1.0);
}

static void test_legs(void)
{
    kg_movement_options_t options = options_for(3);
    person_t person = good_person();

    person.depth[1] = 3.0;
    CHECK(build(&person, &options) == KG_BUILD_OK);
    CHECK(movement.legs == KG_LEGS_LEFT && movement.target_repetitions == 3);
    CHECK(kg_movement_measures(&movement, KG_LEFT) && !kg_movement_measures(&movement, KG_RIGHT));

    person = good_person();
    {
        const size_t count = record(&person, samples);

        for (size_t i = 0; i < count; i++) {
            samples[i].knee_deg[KG_LEFT] = NAN;
        }
        CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report)
              == KG_BUILD_OK);
        CHECK(movement.legs == KG_LEGS_RIGHT);
        options.legs = KG_LEGS_BOTH;
        CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report)
              == KG_BUILD_KNEE_MISSING);
        CHECK(report.missing == KG_LEFT);
        for (size_t i = 0; i < count; i++) {
            samples[i].knee_deg[KG_RIGHT] = NAN;
        }
        CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report)
              == KG_BUILD_NO_ANGLES);
    }
}

/** What the camera did not see must not look as if it had. */
static void test_body_source(void)
{
    const kg_movement_options_t options = options_for(0);
    person_t person = good_person();

    person.camera = false;
    CHECK(build(&person, &options) == KG_BUILD_OK);
    CHECK(!movement.pose_from_camera && !movement.leg_seen[0] && !movement.leg_seen[1]);
    person = good_person();
    person.leg_seen[1] = false;
    person.source = KG_KNEE_CAMERA;
    CHECK(build(&person, &options) == KG_BUILD_OK);
    CHECK(movement.pose_from_camera && movement.leg_seen[0] && !movement.leg_seen[1]);
    CHECK(movement.knee_source == KG_KNEE_CAMERA);
}

static size_t stand_up(double from, double to, double length)
{
    size_t count = 0;

    for (double t = 0.0; t < length; t += 0.025) {
        kg_movement_sample_t sample;
        double knee[2];

        memset(&sample, 0, sizeof(sample));
        knee[0] = knee[1] = t < 1.0 ? from : t > 2.5 ? to
                                : from + (to - from) * 0.5 * (1.0 - cos(PI * (t - 1.0) / 1.5));
        sample.t = t;
        sample.knee_deg[0] = sample.knee_deg[1] = knee[0];
        sample.pose = kg_side_pose_from_knees(knee, false);
        samples[count++] = sample;
    }
    return count;
}

static void test_kinds(void)
{
    kg_movement_options_t options = options_for(0);
    size_t count = stand_up(90.0, 0.0, 6.0);

    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_SINGLE);
    CHECK_NEAR(movement.pose[0].knee[0], 90.0, 3.0);
    CHECK_NEAR(movement.pose[KG_MOVEMENT_POINTS - 1].knee[0], 0.0, 3.0);
    CHECK_NEAR(movement.duration_s, 1.5, 0.3);

    /* cut off on the way */
    CHECK(kg_movement_build(&work, samples, 70, &options, &movement, &report)
          == KG_BUILD_NOT_CLOSED);
    options.kind = KG_MOVEMENT_CYCLIC;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report)
          == KG_BUILD_NOT_CLOSED);

    /* stands, goes down, stays there: a pose */
    options = options_for(0);
    count = stand_up(0.0, 85.0, 12.0);
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_HOLD);
    CHECK_NEAR(movement.target_hold_s, 9.7, 0.5);
    CHECK_NEAR(movement.pose[0].knee[0], 85.0, 1.0);
    CHECK_NEAR(movement.rest_deg[0], 0.0, 0.1);
    options.target_hold_s = 30.0;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.target_hold_s == 30.0 && movement.duration_s == 30.0);
    options.kind = KG_MOVEMENT_SINGLE;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_SINGLE && movement.target_hold_s == 0.0);

    /* recorded in the pose from the first moment on */
    options = options_for(0);
    count = stand_up(85.0, 86.0, 8.0);
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_HOLD && isnan(movement.rest_deg[0]));

    /* the same with one knee a little less still: it is a pose of both legs */
    for (size_t i = 0; i < count; i++) {
        samples[i].knee_deg[1] += 3.0 * sin(samples[i].t);
    }
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.legs == KG_LEGS_BOTH);
}

static void test_refusals(void)
{
    kg_movement_options_t options = options_for(0);
    person_t person = good_person();
    kg_movement_t before;
    size_t count;

    CHECK(build(&person, &options) == KG_BUILD_OK);
    before = movement;
    person.depth[0] = person.depth[1] = 8.0;
    CHECK(build(&person, &options) == KG_BUILD_NOTHING_MOVED);
    CHECK(memcmp(&before, &movement, sizeof(before)) == 0); /* nothing is changed */
    options.kind = KG_MOVEMENT_HOLD;
    person = good_person();
    person.period_s = 1.0;
    person.pause_s = 0.1;
    CHECK(build(&person, &options) == KG_BUILD_NOT_HELD);
    options = options_for(0);
    person = good_person();
    person.period_s = 0.5;
    CHECK(build(&person, &options) == KG_BUILD_TOO_SHORT);
    person = good_person();
    person.period_s = 35.0;
    person.repetitions = 1;
    CHECK(build(&person, &options) == KG_BUILD_TOO_LONG);
    person = good_person();
    count = record(&person, samples);
    CHECK(kg_movement_build(&work, samples, 20, &options, &movement, NULL) == KG_BUILD_TOO_SHORT);
    CHECK(kg_movement_build(&work, NULL, 0, &options, &movement, NULL) == KG_BUILD_TOO_SHORT);
    CHECK(kg_movement_build(&work, samples, 90, &options, &movement, NULL) == KG_BUILD_NOT_CLOSED);
    samples[count - 1].t = 500.0;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL)
          == KG_BUILD_TOO_LONG);
    samples[count - 1].t = 0.0;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL)
          == KG_BUILD_ARGUMENT);
    count = record(&person, samples);
    options.name = "  ";
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL)
          == KG_BUILD_ARGUMENT);
    options = options_for(0);
    options.id = "../x";
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL)
          == KG_BUILD_ARGUMENT);
}

/** Holes, a half repetition at the end, a much smaller one. */
static void test_bad_repetitions(void)
{
    const kg_movement_options_t options = options_for(0);
    person_t person = good_person();
    size_t count = record(&person, samples);
    size_t half = (size_t)((1.0 + 4 * 3.5 + 1.2) * person.fps);

    CHECK(kg_movement_build(&work, samples, half, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(movement.recorded_repetitions == 4);
    for (size_t i = 0; i < count; i++) {
        const double t = samples[i].t - 1.0;

        if (t > 3.5 && t < 7.0) { /* the second one is small */
            samples[i].knee_deg[0] *= 0.55;
            samples[i].knee_deg[1] *= 0.55;
        }
        if (t > 8.0 && t < 9.0) { /* the third one has a hole */
            samples[i].knee_deg[0] = NAN;
        }
    }
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(report.found == 5 && report.left_out == 2 && movement.recorded_repetitions == 3);
    CHECK_NEAR(kg_movement_range(&movement, KG_LEFT).high, 90.0, 0.5);

    person.zero_deg = 15.0;
    CHECK(build(&person, &options) == KG_BUILD_OK && report.zero_doubtful);
}

/** People who do not stand up completely in between: the squats are still counted. */
static void test_not_straight_between(void)
{
    const kg_movement_options_t options = options_for(0);
    size_t count = 0;

    for (double t = 0.0; t < 14.0; t += 0.025) {
        kg_movement_sample_t sample;
        double knee[2];
        double angle = 0.0;

        if (t >= 1.0 && t < 2.0) {
            angle = 55.0 * (1.0 - cos(PI * (t - 1.0))) / 2.0;
        } else if (t >= 2.0 && t < 12.0) {
            angle = 55.0 - 35.0 * sin(2.0 * PI * (t - 2.0) / 2.5 + PI);
        } else if (t >= 12.0 && t < 13.0) {
            angle = 55.0 * (1.0 + cos(PI * (t - 12.0))) / 2.0;
        }
        memset(&sample, 0, sizeof(sample));
        knee[0] = knee[1] = angle;
        sample.t = t;
        sample.knee_deg[0] = sample.knee_deg[1] = angle;
        sample.pose = kg_side_pose_from_knees(knee, false);
        samples[count++] = sample;
    }
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, &report) == KG_BUILD_OK);
    CHECK(report.found >= 4 && movement.recorded_repetitions >= 3);
    CHECK_NEAR(movement.duration_s, 2.5, 0.5);
}

int main(void)
{
    test_squat();
    test_tolerance();
    test_legs();
    test_body_source();
    test_kinds();
    test_refusals();
    test_bad_repetitions();
    test_not_straight_between();
    return kg_test_result("test_movement_build");
}
