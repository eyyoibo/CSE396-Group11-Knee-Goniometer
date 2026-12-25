/**
 * @file test_movement_person.h
 * @brief A synthetic person for the movement tests: knees and body of several
 * movements, with noise, holes, delay and a camera that is not level.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef TEST_MOVEMENT_PERSON_H
#define TEST_MOVEMENT_PERSON_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "kg/movement.h"

#define PI 3.14159265358979323846
#define MAX_SAMPLES 12000

/** All of them can have the same knee angles. */
typedef enum { SQUAT, LEG_EXTENSION, SEATED_BEND, LUNGE, HEEL_CURL } body_kind_t;

typedef struct {
    body_kind_t body;
    double fps;
    double still_s;      /* standing before and after       */
    double pause_s;      /* standing between repetitions    */
    double bottom_s;     /* pause at the deepest point      */
    double period_s;     /* one repetition                  */
    double depth[2];
    int repetitions;
    double wobble_deg;   /* a second bump in the course     */
    double period_change; /* repetitions differ by this part */
    double knee_noise;   /* SD, degrees */
    double zero_deg;     /* offset of the encoders */
    kg_knee_source_t source;
    bool camera;
    bool leg_seen[2];
    double body_noise;
    double trunk_factor; /* other proportions: another lean at the same depth */
    double thigh_factor;
    double lost;         /* share of frames without a body */
    double delay_s;      /* the body lags behind the knees */
    double tilt_deg;     /* the camera is not level */
    double swap_from;    /* part of a repetition with exchanged legs, in the body only */
    double swap_to;
    double rest_deg;     /* knee angle at the start */
    double noise_seed;
} person_t;

static uint32_t random_state = 1;

static inline double random_unit(void)
{
    random_state = random_state * 1664525u + 1013904223u;
    return (random_state >> 8) / 16777216.0;
}

static inline double random_normal(void)
{
    double sum = 0.0;

    for (int i = 0; i < 12; i++) {
        sum += random_unit();
    }
    return sum - 6.0;
}

static inline person_t good_person(void)
{
    person_t person;

    memset(&person, 0, sizeof(person));
    person.fps = 40.0;
    person.still_s = 1.0;
    person.pause_s = 0.5;
    person.period_s = 3.0;
    person.depth[0] = person.depth[1] = 90.0;
    person.repetitions = 5;
    person.source = KG_KNEE_ENCODER;
    person.camera = true;
    person.leg_seen[0] = person.leg_seen[1] = true;
    person.trunk_factor = person.thigh_factor = 1.0;
    return person;
}

/** Share of the depth 0 .. 1 at a time, and the part of the repetition 0 .. 1. */
static inline double course(const person_t *person, double t, double *part)
{
    double period = person->period_s + person->bottom_s;
    double begin = person->still_s;

    *part = 0.0;
    for (int r = 0; r < person->repetitions; r++) {
        const double factor = 1.0 + person->period_change * (r % 3 - 1);
        const double length = period * factor;

        if (t < begin) {
            return 0.0;
        }
        if (t < begin + length) {
            const double at = (t - begin) / factor;
            const double half = person->period_s / 2.0;
            double u;

            *part = (t - begin) / length;
            if (at < half) {
                u = at / person->period_s;
            } else if (at < half + person->bottom_s) {
                u = 0.5;
            } else {
                u = (at - person->bottom_s) / person->period_s;
            }
            return 0.5 * (1.0 - cos(2.0 * PI * u));
        }
        begin += length + person->pause_s;
    }
    return 0.0;
}

static inline double person_length(const person_t *person)
{
    return 2.0 * person->still_s
           + person->repetitions * (person->period_s + person->bottom_s + person->pause_s);
}

static inline kg_side_angles_t body_of(const person_t *person, const double knee[2])
{
    kg_side_angles_t pose = kg_side_pose_from_knees(knee, false);

    for (int s = 0; s < 2; s++) {
        if (person->body == LEG_EXTENSION || person->body == SEATED_BEND) {
            pose.hip[s] = 90.0;
        } else if (person->body == HEEL_CURL) {
            pose.hip[s] = 0.0;
        } else if (person->body == LUNGE) { /* left in front, the right thigh stays behind */
            pose.hip[s] = s == 0 ? 0.95 * knee[s] : -0.12 * knee[s];
        } else {
            pose.hip[s] *= person->thigh_factor;
        }
        pose.ankle[s] = knee[s] - pose.hip[s];
    }
    if (person->body == LEG_EXTENSION) {
        pose.trunk = 0.0;
    } else if (person->body == SEATED_BEND) {
        pose.trunk = -8.0;
    } else if (person->body == LUNGE) {
        pose.trunk = 4.0;
    } else if (person->body == HEEL_CURL) {
        pose.trunk = 5.0;
    } else {
        pose.trunk *= person->trunk_factor;
    }
    return pose;
}

static inline void knees_of(const person_t *person, double t, double knee[2], double *part)
{
    const double share = course(person, t, part);

    for (int s = 0; s < 2; s++) {
        knee[s] = person->rest_deg + (person->depth[s] - person->rest_deg) * share
                  + person->wobble_deg * share * sin(6.0 * PI * *part);
    }
}

static inline kg_movement_sample_t sample_at(const person_t *person, double t)
{
    kg_movement_sample_t sample;
    double part;
    double knee[2];

    memset(&sample, 0, sizeof(sample));
    sample.t = t;
    knees_of(person, t, knee, &part);
    for (int s = 0; s < 2; s++) {
        sample.knee_deg[s] = knee[s] + person->zero_deg + person->knee_noise * random_normal();
        sample.knee_source[s] = person->source;
    }
    knees_of(person, t - person->delay_s, knee, &part);
    sample.pose = body_of(person, knee);
    if (person->swap_to > person->swap_from && part >= person->swap_from
        && part < person->swap_to) {
        const double hip = sample.pose.hip[0];

        sample.pose.hip[0] = sample.pose.hip[1];
        sample.pose.hip[1] = hip;
    }
    if (person->body_noise > 0.0) {
        sample.pose.trunk += person->body_noise * random_normal();
        sample.pose.hip[0] += person->body_noise * random_normal();
        sample.pose.hip[1] += person->body_noise * random_normal();
    }
    sample.pose.trunk += person->tilt_deg;
    sample.pose.hip[0] -= person->tilt_deg;
    sample.pose.hip[1] -= person->tilt_deg;
    sample.pose_from_camera = person->camera && !(random_unit() < person->lost);
    sample.leg_seen[0] = person->camera && person->leg_seen[0];
    sample.leg_seen[1] = person->camera && person->leg_seen[1];
    return sample;
}

static inline size_t record(const person_t *person, kg_movement_sample_t *out)
{
    const double length = person_length(person);
    size_t count = 0;

    for (double t = 0.0; t < length && count < MAX_SAMPLES; t += 1.0 / person->fps) {
        out[count++] = sample_at(person, t);
    }
    return count;
}

static inline kg_movement_options_t options_for(int target)
{
    kg_movement_options_t options = { "3f2b8c1e-0000-4000-8000-00000000abcd", "Squat", "Slowly.",
                                      1766600000, KG_MOVEMENT_AUTO, KG_LEGS_AUTO, target, 0.0 };

    return options;
}

#endif /* TEST_MOVEMENT_PERSON_H */
