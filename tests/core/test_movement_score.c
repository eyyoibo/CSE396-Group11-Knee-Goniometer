/**
 * @file test_movement_score.c
 * @brief Tests of the score: good and bad repetitions, other movements with the same
 * knee angles, camera trouble, poses and single movements.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "../support/kg_test.h"
#include "test_movement_person.h"

static kg_movement_sample_t samples[MAX_SAMPLES];
static kg_movement_work_t work;
static kg_scorer_t scorer;
static unsigned all_events;
static int dropped;

static kg_movement_t template_of(const person_t *person, kg_movement_legs_t legs)
{
    kg_movement_options_t options = options_for(0);
    kg_movement_t movement;
    size_t count = record(person, samples);

    options.legs = legs;
    memset(&movement, 0, sizeof(movement));
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    return movement;
}

/** The squat of a person whose repetitions differ a little. */
static kg_movement_t squat(void)
{
    person_t person = good_person();

    person.period_change = 0.1;
    person.knee_noise = 0.3;
    person.body_noise = 2.0;
    return template_of(&person, KG_LEGS_AUTO);
}

static kg_total_t score_samples(const kg_movement_t *movement, size_t count)
{
    kg_total_t total;
    double sum = 0.0;

    all_events = 0;
    dropped = 0;
    CHECK(kg_scorer_init(&scorer, movement) == KG_OK);
    for (size_t i = 0; i < count; i++) {
        const unsigned events = kg_scorer_push(&scorer, &samples[i]);

        all_events |= events;
        dropped += (events & KG_EVENT_DROPPED) != 0;
        CHECK(scorer.live.progress >= 0.0 && scorer.live.progress <= 1.0);
        if (events & KG_EVENT_FINISHED) {
            double points = 0.0;

            for (int p = 0; p < KG_PART_COUNT; p++) {
                points += scorer.last.points[p];
            }
            CHECK_NEAR(points, scorer.last.score, 1e-9);
            CHECK(scorer.last.score >= 0.0 && scorer.last.score <= 100.0);
        }
    }
    all_events |= kg_scorer_finish(&scorer);
    total = kg_scorer_total(&scorer);
    for (int p = 0; p < KG_PART_COUNT; p++) {
        sum += total.points[p];
    }
    CHECK_NEAR(sum, total.score, 1e-9);
    return total;
}

static kg_total_t score(const kg_movement_t *movement, const person_t *person)
{
    return score_samples(movement, record(person, samples));
}

static bool check_between(double value, double low, double high, int line)
{
    const bool good = value >= low && value <= high;

    kg_check(good, "score inside its limits", __FILE__, line);
    if (!good) {
        printf("        %.2f is not in %.1f .. %.1f\n", value, low, high);
    }
    return good;
}

#define CHECK_BETWEEN(value, low, high) check_between((value), (low), (high), __LINE__)

static void test_good(void)
{
    const kg_movement_t movement = squat();
    person_t person = good_person();
    kg_total_t total = score(&movement, &person);

    CHECK_BETWEEN(total.score, 97.0, 100.0);
    CHECK(total.repetitions == 5 && total.target == 5 && dropped == 0);
    CHECK(total.advice.kind == KG_ADVICE_GOOD && total.match == KG_MATCH_SAME);
    CHECK(all_events == (KG_EVENT_READY | KG_EVENT_STARTED | KG_EVENT_FINISHED | KG_EVENT_DONE));
    CHECK(scorer.live.phase == KG_SCORER_DONE && !scorer.live.zero_doubtful);
    CHECK_NEAR(scorer.last.reached_deg[0], 90.0, 1.0);
    CHECK(kg_scorer_push(&scorer, &samples[0]) == 0); /* it is over */

    person.knee_noise = 1.0;
    person.body_noise = 5.0;
    person.period_change = 0.1;
    CHECK_BETWEEN(score(&movement, &person).score, 90.0, 100.0);
}

static void test_mistakes(void)
{
    const kg_movement_t movement = squat();
    person_t person = good_person();
    kg_total_t total;

    person.depth[0] = person.depth[1] = 45.0;
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 40.0, 75.0);
    CHECK(total.advice.kind == KG_ADVICE_BEND_DEEPER && total.match == KG_MATCH_SAME);
    CHECK_NEAR(total.advice.value, 45.0, 1.5);
    CHECK(total.repetitions == 5);

    person.depth[0] = person.depth[1] = 112.0;
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 60.0, 80.0);
    CHECK(total.advice.kind == KG_ADVICE_BEND_LESS);

    person = good_person();
    person.period_s = 1.2;
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 80.0, 88.0);
    CHECK(total.advice.kind == KG_ADVICE_SLOWER);
    CHECK_NEAR(total.advice.value, 1.3, 0.3);
    person.period_s = 7.0;
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 80.0, 88.0);
    CHECK(total.advice.kind == KG_ADVICE_FASTER);

    person = good_person();
    person.depth[1] = 70.0;
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 60.0, 80.0);
    CHECK(total.advice.kind == KG_ADVICE_RIGHT_MORE);
    CHECK_NEAR(total.advice.value, 20.0, 1.0);
    person.depth[0] = 70.0;
    person.depth[1] = 90.0;
    CHECK(score(&movement, &person).advice.kind == KG_ADVICE_LEFT_MORE);

    /* drops down and comes up slower and slower: another course */
    person = good_person();
    {
        const size_t count = record(&person, samples);

        for (size_t i = 0; i < count; i++) {
            double part;
            const double share = course(&person, samples[i].t, &part);

            double knee[2] = { 0.0, 0.0 };

            if (share > 0.0) {
                knee[0] = 90.0 * (part < 0.12 ? part / 0.12 : pow(1.0 - (part - 0.12) / 0.88, 2.5));
                knee[1] = knee[0];
            }
            samples[i].knee_deg[0] = knee[0];
            samples[i].knee_deg[1] = knee[1];
            samples[i].pose = body_of(&person, knee);
        }
        total = score_samples(&movement, count);
        CHECK_BETWEEN(total.score, 0.0, 75.0);
        CHECK(total.points[KG_PART_SHAPE] < 0.5 * total.possible[KG_PART_SHAPE]);
        CHECK(total.advice.kind == KG_ADVICE_FOLLOW_FIGURE);
    }
}

/** More of one mistake never gives more points. */
static void test_monotone(void)
{
    const kg_movement_t movement = squat();
    double last[8];

    for (int k = 0; k < 8; k++) {
        last[k] = 101.0;
    }
    for (int i = 0; i <= 20; i++) {
        const double x = i / 20.0;

        for (int k = 0; k < 8; k++) {
            person_t person = good_person();
            double now;

            switch (k) {
            case 0: person.depth[0] = person.depth[1] = 90.0 - 65.0 * x; break;
            case 1: person.depth[0] = person.depth[1] = 90.0 + 50.0 * x; break;
            case 2: person.depth[0] = 90.0 - 60.0 * x; break;
            case 3: person.period_s = 2.8 * pow(0.35, x); break;
            case 4: person.period_s = 2.8 * pow(4.0, x); break;
            case 5: person.wobble_deg = 40.0 * x; break;
            case 6: person.trunk_factor = 1.0 + 2.0 * x; break;
            default: person.thigh_factor = 1.0 - x; break;
            }
            person.repetitions = 1;
            now = 5.0 * score(&movement, &person).score;
            if (!CHECK(now <= last[k] + 0.3)) { /* 0.3: the points in time differ */
                printf("        mistake %d, step %d: %.2f after %.2f\n", k, i, now, last[k]);
            }
            last[k] = now;
        }
    }
    for (int k = 0; k < 8; k++) {
        CHECK(last[k] < 88.0);
    }
}

static void test_counting(void)
{
    const kg_movement_t movement = squat();
    person_t person = good_person();
    kg_total_t total;
    size_t count;

    person.repetitions = 1;
    total = score(&movement, &person);
    CHECK(total.repetitions == 1 && !(all_events & KG_EVENT_DONE));
    CHECK_BETWEEN(total.score, 19.0, 20.0); /* one of five */

    person.repetitions = 0; /* nobody moves */
    total = score(&movement, &person);
    CHECK(total.repetitions == 0 && total.score == 0.0 && all_events == KG_EVENT_READY);

    person = good_person(); /* stops in the middle of the third one */
    count = record(&person, samples);
    count = (size_t)((1.0 + 2 * 3.5 + 1.4) * person.fps);
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 2);
    CHECK_BETWEEN(total.score, 38.0, 40.0);
    CHECK(scorer.live.phase == KG_SCORER_READY);

    person.bottom_s = 2.0; /* waits at the deepest point */
    total = score(&movement, &person);
    CHECK(total.repetitions == 5 && total.advice.kind == KG_ADVICE_FASTER);
    CHECK_BETWEEN(total.score, 70.0, 90.0);

    person = good_person(); /* much too slow: not counted */
    person.period_s = 40.0;
    person.repetitions = 1;
    total = score(&movement, &person);
    CHECK(total.repetitions == 0 && dropped == 1);

    person = good_person(); /* the first one begins at once */
    person.still_s = 0.1;
    CHECK(score(&movement, &person).repetitions == 5);

    /* sits at first, stands up later */
    person = good_person();
    person.still_s = 4.0;
    count = record(&person, samples);
    for (size_t i = 0; i < count && samples[i].t < 2.0; i++) {
        samples[i].knee_deg[0] = samples[i].knee_deg[1] = 85.0;
    }
    CHECK(kg_scorer_init(&scorer, &movement) == KG_OK);
    for (size_t i = 0; samples[i].t < 1.9; i++) {
        CHECK(!(kg_scorer_push(&scorer, &samples[i]) & KG_EVENT_READY));
    }
    CHECK(scorer.live.advice.kind == KG_ADVICE_GO_TO_START);
    CHECK_NEAR(scorer.live.advice.value, 85.0, 1.0);
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 5 && total.score > 95.0);
}

static void test_not_straight_between(void)
{
    const kg_movement_t movement = squat();
    size_t count = 0;
    kg_total_t total;

    for (double t = 0.0; t < 14.0; t += 0.025) {
        person_t person = good_person();
        double knee[2];
        double angle = 0.0;

        if (t >= 1.0 && t < 2.4) {
            angle = 90.0 * (1.0 - cos(PI * (t - 1.0) / 1.4)) / 2.0;
        } else if (t >= 2.4 && t < 11.0) {
            angle = 60.0 + 30.0 * cos(2.0 * PI * (t - 2.4) / 2.8);
        } else if (t >= 11.0 && t < 12.0) {
            angle = 60.0 + 30.0 * cos(2.0 * PI * (11.0 - 2.4) / 2.8);
            angle *= (1.0 + cos(PI * (t - 11.0))) / 2.0;
        }
        knee[0] = knee[1] = angle;
        samples[count] = sample_at(&person, t);
        samples[count].knee_deg[0] = samples[count].knee_deg[1] = angle;
        samples[count++].pose = body_of(&person, knee);
    }
    total = score_samples(&movement, count);
    CHECK(total.repetitions >= 3);
    CHECK(total.advice.kind == KG_ADVICE_STRAIGHTEN);
    CHECK_NEAR(total.advice.value, 30.0, 4.0);
}

static void test_measurement_trouble(void)
{
    const kg_movement_t movement = squat();
    static const double rates[] = { 15.0, 30.0, 50.0, 100.0 };
    person_t person = good_person();
    double best;
    double lowest = 100.0;
    double highest = 0.0;
    size_t count;
    kg_total_t total;

    person.zero_deg = 15.0;
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 97.0, 100.0);
    CHECK(scorer.live.zero_doubtful);
    CHECK_NEAR(scorer.live.zero_deg[0], 15.0, 0.6);
    CHECK_NEAR(scorer.last.reached_deg[1], 90.0, 1.0);
    person.zero_deg = -15.0;
    CHECK_BETWEEN(score(&movement, &person).score, 97.0, 100.0);

    for (int mistake = 0; mistake < 2; mistake++) {
        lowest = 100.0;
        highest = 0.0;
        for (int i = 0; i < 4; i++) {
            double now;

            person = good_person();
            person.fps = rates[i];
            if (mistake == 1) {
                person.depth[0] = person.depth[1] = 78.0;
                person.period_s = 2.0;
            }
            now = score(&movement, &person).score;
            lowest = fmin(lowest, now);
            highest = fmax(highest, now);
        }
        CHECK(highest - lowest < 2.0);
    }

    /* short holes do not matter, a long one costs its repetition */
    person = good_person();
    best = score(&movement, &person).score;
    count = record(&person, samples);
    for (size_t i = 0; i < count; i++) {
        if (i % 40 < 10) {
            samples[i].knee_deg[0] = samples[i].knee_deg[1] = NAN;
        }
    }
    CHECK_NEAR(score_samples(&movement, count).score, best, 2.0);
    count = record(&person, samples);
    for (size_t i = 0; i < count; i++) {
        if (samples[i].t > 5.5 && samples[i].t < 6.5) {
            samples[i].knee_deg[0] = samples[i].knee_deg[1] = NAN;
        }
    }
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 4 && dropped == 1);
    CHECK_BETWEEN(total.score, 76.0, 80.0);

    /* the samples themselves are missing, or their times are wrong */
    count = record(&person, samples);
    for (size_t i = 0; i < count; i++) {
        samples[i].t += samples[i].t > 6.0 ? 30.0 : 0.0;
    }
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 4 && dropped == 1);
    CHECK(kg_scorer_init(&scorer, &movement) == KG_OK);
    kg_scorer_push(&scorer, &samples[5]);
    CHECK(kg_scorer_push(&scorer, &samples[2]) == 0);
    samples[6].t = NAN;
    CHECK(kg_scorer_push(&scorer, &samples[6]) == 0);

    /* one knee is not measured: left against right is left out */
    count = record(&person, samples);
    for (size_t i = 0; i < count; i++) {
        samples[i].knee_deg[1] = NAN;
    }
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 5 && total.possible[KG_PART_SYMMETRY] == 0.0);
    CHECK_BETWEEN(total.score, 97.0, 100.0);
    CHECK(isnan(scorer.last.reached_deg[1]));
    for (size_t i = 0; i < count; i++) {
        samples[i].knee_deg[0] = NAN;
    }
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 0 && scorer.live.advice.kind == KG_ADVICE_NO_DATA);

    /* the knees of the camera are less exact and get more room */
    person = good_person();
    person.depth[0] = person.depth[1] = 80.0;
    best = score(&movement, &person).score;
    person.source = KG_KNEE_CAMERA;
    CHECK(score(&movement, &person).score > best + 5.0);
    person.depth[0] = person.depth[1] = 90.0;
    person.knee_noise = 3.0;
    CHECK_BETWEEN(score(&movement, &person).score, 90.0, 100.0);
}

static void test_one_leg(void)
{
    person_t person = good_person();
    kg_movement_t movement;
    kg_total_t total;

    person.depth[1] = 2.0;
    movement = template_of(&person, KG_LEGS_AUTO);
    CHECK(movement.legs == KG_LEGS_LEFT);
    total = score(&movement, &person);
    CHECK_BETWEEN(total.score, 97.0, 100.0);
    CHECK(total.possible[KG_PART_SYMMETRY] == 0.0);
    CHECK_NEAR(total.possible[KG_PART_SHAPE], 4000.0 / 85.0, 1e-9);
    person.depth[1] = 40.0; /* the other leg may do what it wants */
    CHECK_BETWEEN(score(&movement, &person).score, 97.0, 100.0);
}

/* ------------------------------------------------------- is it the same one? */

/** The knees are identical; only the body tells the movements apart. */
static void test_other_movements(void)
{
    static const char *const names[] = { "squat", "leg extension", "seated bend", "lunge",
                                         "heel curl" };

    for (int wanted = 0; wanted < 5; wanted++) {
        person_t person = good_person();
        kg_movement_t movement;

        person.body = (body_kind_t)wanted;
        person.body_noise = 2.0;
        movement = template_of(&person, KG_LEGS_BOTH);
        for (int done = 0; done < 5; done++) {
            /* seated, only the lean of the trunk differs by 8 degrees: the same to a camera */
            const bool same = wanted == done || (wanted + done == 3 && wanted * done == 2);
            kg_total_t total;

            person = good_person();
            person.body = (body_kind_t)done;
            person.body_noise = 5.0;
            total = score(&movement, &person);
            printf("  template %-13s person %-13s score %5.1f  trunk %4.1f thigh %4.1f %4.1f\n",
                   names[wanted], names[done], total.score, scorer.last.match.trunk_deg,
                   scorer.last.match.thigh_deg[0], scorer.last.match.thigh_deg[1]);
            if (same) {
                CHECK_BETWEEN(total.score, 90.0, 100.0);
                CHECK(total.match == KG_MATCH_SAME);
            } else {
                CHECK_BETWEEN(total.score, 0.0, 40.0);
                CHECK(total.match == KG_MATCH_OTHER);
                CHECK(total.advice.kind == KG_ADVICE_OTHER_MOVEMENT);
            }
        }
    }
}

/** From the side the camera often sees one leg only. */
static void test_near_leg_only(void)
{
    const kg_movement_t movement = squat();

    for (int done = 0; done < 5; done++) {
        for (int side = 0; side < 2; side++) {
            person_t person = good_person();
            kg_total_t total;

            person.body = (body_kind_t)done;
            person.body_noise = 5.0;
            person.leg_seen[1 - side] = false;
            total = score(&movement, &person);
            CHECK(isnan(scorer.last.match.thigh_deg[1 - side]));
            if (done == SQUAT) {
                CHECK_BETWEEN(total.score, 90.0, 100.0);
            } else {
                printf("  only leg %d seen, movement %d: score %.1f\n", side, done, total.score);
                CHECK_BETWEEN(total.score, 0.0, 40.0);
            }
        }
    }
}

static void test_same_movement_other_person(void)
{
    const kg_movement_t movement = squat();

    for (int i = 0; i < 4; i++) {
        person_t person = good_person();

        person.body_noise = 5.0;
        person.trunk_factor = i % 2 ? 1.3 : 0.7;
        person.thigh_factor = i / 2 ? 1.12 : 0.88;
        CHECK_BETWEEN(score(&movement, &person).score, 85.0, 100.0);
    }
}

static void test_camera_trouble(void)
{
    const kg_movement_t movement = squat();
    person_t person = good_person();
    double best;
    kg_total_t total;

    person.body_noise = 5.0;
    best = score(&movement, &person).score;
    person.lost = 0.3;
    total = score(&movement, &person);
    CHECK_NEAR(total.score, best, 5.0);
    CHECK(total.match == KG_MATCH_SAME);

    for (int i = 0; i <= 2; i++) { /* the camera is late */
        person = good_person();
        person.body_noise = 5.0;
        person.delay_s = 0.1 * i;
        person.period_s = 2.4;
        total = score(&movement, &person);
        CHECK_BETWEEN(total.score, 90.0, 100.0);
        CHECK_NEAR(scorer.last.match.delay_s, person.delay_s, 0.09);
        person.body = HEEL_CURL;
        CHECK_BETWEEN(score(&movement, &person).score, 0.0, 40.0);
    }
    for (int i = -1; i <= 1; i += 2) { /* it is not level */
        person = good_person();
        person.body_noise = 5.0;
        person.tilt_deg = 10.0 * i;
        CHECK_BETWEEN(score(&movement, &person).score, 90.0, 100.0);
        person.body = LUNGE;
        CHECK_BETWEEN(score(&movement, &person).score, 0.0, 40.0);
    }

    /* leans much too far, but it is a squat */
    person = good_person();
    person.trunk_factor = 1.75;
    total = score(&movement, &person);
    CHECK(total.advice.kind == KG_ADVICE_TRUNK_UPRIGHT && total.match == KG_MATCH_SAME);
    CHECK_BETWEEN(total.score, 40.0, 80.0);
}

/** The detector takes left for right in the middle of a repetition. */
static void test_exchanged_legs(void)
{
    person_t person = good_person();
    kg_movement_t movement = squat();
    kg_movement_t lunge;

    person.body_noise = 3.0;
    person.swap_from = 0.35;
    person.swap_to = 0.65;
    CHECK_BETWEEN(score(&movement, &person).score, 90.0, 100.0);
    person.swap_from = 0.0;
    person.swap_to = 0.0;
    person.body = LUNGE;
    lunge = template_of(&person, KG_LEGS_BOTH);
    person.swap_from = 0.35;
    person.swap_to = 0.65;
    CHECK_BETWEEN(score(&lunge, &person).score, 85.0, 100.0);
}

static void test_not_checked(void)
{
    kg_movement_t movement = squat();
    kg_movement_t example;
    person_t person = good_person();
    kg_total_t total;

    person.camera = false;
    total = score(&movement, &person);
    CHECK(total.match == KG_MATCH_NOT_CHECKED);
    CHECK_NEAR(total.score, KG_MOVEMENT_UNCHECKED_LIMIT, 1e-9);
    person.depth[0] = person.depth[1] = 45.0; /* never better than with a camera */
    CHECK(score(&movement, &person).score <= KG_MOVEMENT_UNCHECKED_LIMIT);

    person = good_person(); /* the camera lost the body most of the time */
    person.lost = 0.7;
    total = score(&movement, &person);
    CHECK(total.match == KG_MATCH_NOT_CHECKED && total.score <= KG_MOVEMENT_UNCHECKED_LIMIT);

    /* a calculated body is no camera, neither in the template nor in the person */
    kg_movement_example(&example);
    person = good_person();
    total = score(&example, &person);
    CHECK(total.match == KG_MATCH_NOT_CHECKED && total.repetitions == 5);
    CHECK_NEAR(total.score, KG_MOVEMENT_UNCHECKED_LIMIT, 1e-9);
}

/* -------------------------------------------------------------- other kinds */

/** Goes from one angle to another within two seconds after @p start_s, then stays. */
static size_t way(double from, double to, double start_s, double length, double way_s,
                  double shake)
{
    size_t count = 0;

    for (double t = 0.0; t < length; t += 0.025) {
        kg_movement_sample_t sample;
        const double u = kg_near(t, start_s, 0.0) || t < start_s ? 0.0
                         : t > start_s + way_s ? 1.0 : (t - start_s) / way_s;
        double knee[2];

        memset(&sample, 0, sizeof(sample));
        knee[0] = knee[1] = from + (to - from) * 0.5 * (1.0 - cos(PI * u))
                            + (u >= 1.0 ? shake * sin(2.0 * PI * t / 1.3) : 0.0);
        sample.t = t;
        sample.knee_deg[0] = sample.knee_deg[1] = knee[0];
        sample.pose = kg_side_pose_from_knees(knee, false);
        sample.pose_from_camera = sample.leg_seen[0] = sample.leg_seen[1] = true;
        samples[count++] = sample;
    }
    return count;
}

static void test_hold(void)
{
    kg_movement_options_t options = options_for(0);
    kg_movement_t movement;
    kg_total_t total;
    size_t count = way(0.0, 85.0, 1.0, 16.0, 1.5, 0.0);
    double last = 101.0;

    options.target_hold_s = 10.0;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_HOLD);
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 1 && total.match == KG_MATCH_SAME);
    CHECK_BETWEEN(total.score, 97.0, 100.0);
    CHECK_NEAR(scorer.last.hold_s, 10.0, 0.1);

    count = way(0.0, 85.0, 1.0, 6.5, 1.5, 0.0); /* only about 4 of 10 seconds */
    total = score_samples(&movement, count);
    CHECK_BETWEEN(total.score, 20.0, 45.0);
    CHECK(total.advice.kind == KG_ADVICE_HOLD_LONGER);
    count = way(0.0, 70.0, 1.0, 25.0, 1.5, 0.0); /* not low enough */
    total = score_samples(&movement, count);
    CHECK_BETWEEN(total.score, 50.0, 80.0);
    CHECK(total.advice.kind == KG_ADVICE_BEND_DEEPER || total.advice.kind == KG_ADVICE_HOLD_LONGER);
    CHECK(scorer.last.hold_s < 1.0);
    for (double shake = 0.0; shake <= 16.0; shake += 4.0) {
        count = way(0.0, 85.0, 1.0, 25.0, 1.5, shake);
        total = score_samples(&movement, count);
        CHECK(total.repetitions == 1 && total.score <= last + 0.3);
        last = total.score;
    }
    CHECK(last < 75.0);
    CHECK(total.advice.kind == KG_ADVICE_KEEP_STILL);
    count = way(0.0, 30.0, 1.0, 20.0, 1.5, 0.0);
    CHECK(score_samples(&movement, count).repetitions == 0);

    count = way(0.0, 85.0, 1.0, 16.0, 1.5, 0.0); /* zero not set */
    for (size_t i = 0; i < count; i++) {
        samples[i].knee_deg[0] += 15.0;
        samples[i].knee_deg[1] += 15.0;
    }
    CHECK_BETWEEN(score_samples(&movement, count).score, 97.0, 100.0);
    CHECK(scorer.live.zero_doubtful);

    count = way(85.0, 85.0, 1.0, 14.0, 1.5, 0.0); /* already in the pose */
    CHECK_BETWEEN(score_samples(&movement, count).score, 97.0, 100.0);
    for (size_t i = 0; i < count; i++) { /* sits on a chair with straight legs in front */
        samples[i].pose.hip[0] = samples[i].pose.hip[1] = 0.0;
        samples[i].pose.trunk = 0.0;
    }
    CHECK(score_samples(&movement, count).match == KG_MATCH_OTHER);
}

/** Stop is pressed by somebody else while the pose is still held. */
static void test_hold_stopped(void)
{
    kg_movement_options_t options = options_for(0);
    kg_movement_t movement;
    size_t count = way(0.0, 85.0, 1.0, 16.0, 1.5, 0.0);

    options.target_hold_s = 5.0;
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    count = way(0.0, 85.0, 1.0, 5.5, 1.5, 0.0); /* in the pose for about 3 seconds */
    CHECK(score_samples(&movement, count).repetitions == 1);
    CHECK_BETWEEN(scorer.last.hold_s, 2.9, 3.4);
    CHECK_NEAR(scorer.last.points[KG_PART_SHAPE], 40.0 * scorer.last.completion, 0.1);

    options.target_hold_s = 1.0;
    count = way(0.0, 85.0, 1.0, 16.0, 1.5, 0.0);
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    count = way(0.0, 85.0, 1.0, 3.7, 1.5, 0.0); /* long enough, and stopped at once */
    CHECK(score_samples(&movement, count).repetitions == 1);
    CHECK(scorer.last.hold_s >= 1.0);

    /* no samples for 0.4 seconds: the camera did not see the person then */
    options.target_hold_s = 5.0;
    count = way(0.0, 85.0, 1.0, 16.0, 1.5, 0.0);
    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    memmove(samples + 160, samples + 176, (count - 176) * sizeof(samples[0]));
    CHECK(score_samples(&movement, count - 16).repetitions == 1);
    CHECK_BETWEEN(scorer.last.match.seen, 0.88, 0.96);
}

static void test_single(void)
{
    kg_movement_options_t options = options_for(1);
    kg_movement_t movement;
    kg_total_t total;
    size_t count = way(90.0, 0.0, 1.0, 5.0, 1.8, 0.0);

    CHECK(kg_movement_build(&work, samples, count, &options, &movement, NULL) == KG_BUILD_OK);
    CHECK(movement.kind == KG_MOVEMENT_SINGLE);
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 1 && total.advice.kind == KG_ADVICE_GOOD);
    CHECK_BETWEEN(total.score, 97.0, 100.0);

    count = way(90.0, 25.0, 1.0, 6.0, 1.8, 0.0); /* does not stand up completely */
    total = score_samples(&movement, count);
    CHECK(total.repetitions == 1);
    CHECK_BETWEEN(total.score, 50.0, 80.0);
    CHECK(total.advice.kind == KG_ADVICE_STRAIGHTEN);
    CHECK_NEAR(total.advice.value, 25.0, 3.0);
    count = way(90.0, 0.0, 1.0, 5.0, 0.7, 0.0);
    CHECK(score_samples(&movement, count).advice.kind == KG_ADVICE_SLOWER);
    count = way(90.0, 75.0, 1.0, 5.0, 1.0, 0.0); /* only leans forward a little */
    CHECK(score_samples(&movement, count).repetitions == 0);
}

static void test_arguments(void)
{
    kg_movement_t movement = squat();

    CHECK(kg_scorer_init(NULL, &movement) == KG_ERR_ARGUMENT);
    CHECK(kg_scorer_init(&scorer, NULL) == KG_ERR_ARGUMENT);
    movement.duration_s = NAN;
    CHECK(kg_scorer_init(&scorer, &movement) == KG_ERR_RANGE);
}

/** Nonsense from the sensors must not end in a crash or a score outside 0 .. 100. */
static void test_nonsense(void)
{
    const kg_movement_t movement = squat();

    for (int round = 0; round < 40; round++) {
        person_t person = good_person();
        const size_t count = record(&person, samples);

        for (size_t i = 0; i < count; i++) {
            const double what = random_unit();

            if (what < 0.02) {
                samples[i].knee_deg[0] = 1e300;
            } else if (what < 0.04) {
                samples[i].knee_deg[1] = INFINITY;
            } else if (what < 0.06) {
                samples[i].pose.hip[0] = -INFINITY;
            } else if (what < 0.08) {
                samples[i].pose.trunk = NAN;
            } else if (what < 0.09) {
                samples[i].t += 1e9 * (random_unit() - 0.5);
            } else if (what < 0.12) {
                samples[i].knee_deg[0] = 400.0 * random_unit() - 200.0;
            }
        }
        score_samples(&movement, count);
    }
}

int main(void)
{
    test_good();
    test_mistakes();
    test_monotone();
    test_counting();
    test_not_straight_between();
    test_measurement_trouble();
    test_one_leg();
    test_other_movements();
    test_near_leg_only();
    test_same_movement_other_person();
    test_camera_trouble();
    test_exchanged_legs();
    test_not_checked();
    test_hold();
    test_hold_stopped();
    test_single();
    test_arguments();
    test_nonsense();
    return kg_test_result("test_movement_score");
}
