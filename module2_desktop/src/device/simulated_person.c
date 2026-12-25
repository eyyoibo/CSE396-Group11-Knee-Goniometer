/**
 * @file simulated_person.c
 * @brief Landmarks of a squatting person (see simulated_person.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/simulated_person.h"

#include <math.h>
#include <stddef.h>

static const double PI = 3.14159265358979323846;
static const double VISIBILITY = 0.95;
static const double TRUNK_LEAN_PER_KNEE = 0.33;

/* Metres, a person of 1.75 m. */
static const double THIGH = 0.43;
static const double SHANK = 0.42;
static const double HALF_HIPS = 0.10;
static const double HALF_SHOULDERS = 0.18;

/* The picture: 2.1 m high, the ankles 85 % down. */
static const double FRAME_HEIGHTS_PER_METRE = 1.0 / 2.1;
static const double ANKLE_IN_PICTURE = 0.85;

/** A point @p forward and @p up from the hips, turned forwards with the trunk. */
static kg_landmark_t on_trunk(double forward, double up, double side, double lean)
{
    const double x = forward * cos(lean) + up * sin(lean);
    const double y = up * cos(lean) - forward * sin(lean);

    /* The person looks along -x, and the left side is closer: -z. */
    return (kg_landmark_t){ -x, -y, side, VISIBILITY };
}

static kg_landmark_t below(kg_landmark_t from, double length, double angle)
{
    from.x -= length * sin(angle);
    from.y += length * cos(angle);
    return from;
}

static void put_leg(kg_landmark_t *out, int side, double knee_deg, double depth)
{
    const double shank_lean = KG_SIM_ANKLE_PER_KNEE * knee_deg * PI / 180.0;
    const double thigh_lift = knee_deg * PI / 180.0 - shank_lean;
    const kg_landmark_t hip = { 0.0, 0.0, depth, VISIBILITY };
    const kg_landmark_t knee = below(hip, THIGH, thigh_lift);
    const kg_landmark_t ankle = below(knee, SHANK, -shank_lean);

    out[KG_L_HIP + side] = hip;
    out[KG_L_KNEE + side] = knee;
    out[KG_L_ANKLE + side] = ankle;
    out[KG_L_HEEL + side] = (kg_landmark_t){ ankle.x + 0.05, ankle.y + 0.05, depth, VISIBILITY };
    out[KG_L_FOOT_INDEX + side] =
        (kg_landmark_t){ ankle.x - 0.15, ankle.y + 0.05, depth, VISIBILITY };
}

static void put_arm(kg_landmark_t *out, int side, double lean, double depth)
{
    /* The arms reach forwards for the balance, more in a deeper squat. */
    const double lift = lean * 1.6;
    const kg_landmark_t shoulder = on_trunk(0.0, 0.50, depth, lean);
    const kg_landmark_t elbow = below(shoulder, 0.29, lift);
    const kg_landmark_t wrist = below(elbow, 0.25, lift + 0.2);

    out[KG_L_SHOULDER + side] = shoulder;
    out[KG_L_ELBOW + side] = elbow;
    out[KG_L_WRIST + side] = wrist;
    for (int finger = 17; finger <= 21; finger += 2) { /* pinky, index, thumb */
        out[finger + side] = below(wrist, finger == 21 ? 0.04 : 0.08, lift + 0.2);
    }
}

void kg_sim_person_world(double left_knee_deg, double right_knee_deg,
                         kg_landmark_t out[KG_LANDMARK_COUNT])
{
    const double lean =
        TRUNK_LEAN_PER_KNEE * (left_knee_deg + right_knee_deg) / 2.0 * PI / 180.0;

    out[KG_NOSE] = on_trunk(0.12, 0.68, 0.0, lean);
    for (int side = KG_LEFT; side <= KG_RIGHT; side++) {
        const double outwards = side == KG_LEFT ? -1.0 : 1.0;

        for (int eye = 0; eye < 3; eye++) { /* inner, middle, outer */
            out[1 + 3 * side + eye] = on_trunk(0.09, 0.71, outwards * (0.02 + 0.012 * eye), lean);
        }
        out[KG_L_EAR + side] = on_trunk(0.0, 0.69, outwards * 0.075, lean);
        out[9 + side] = on_trunk(0.10, 0.64, outwards * 0.025, lean); /* mouth */
        put_arm(out, side, lean, outwards * HALF_SHOULDERS);
        put_leg(out, side, side == KG_LEFT ? left_knee_deg : right_knee_deg,
                outwards * HALF_HIPS);
    }
}

void kg_sim_person_image(const kg_landmark_t world[KG_LANDMARK_COUNT], double aspect,
                         kg_landmark_t out[KG_LANDMARK_COUNT])
{
    const double x = (world[KG_L_ANKLE].x + world[KG_R_ANKLE].x) / 2.0;
    const double y = fmax(world[KG_L_ANKLE].y, world[KG_R_ANKLE].y);

    for (int i = 0; i < KG_LANDMARK_COUNT; i++) {
        out[i] = (kg_landmark_t){
            .x = 0.5 + (world[i].x - x) * FRAME_HEIGHTS_PER_METRE / aspect,
            .y = ANKLE_IN_PICTURE + (world[i].y - y) * FRAME_HEIGHTS_PER_METRE,
            .z = world[i].z * FRAME_HEIGHTS_PER_METRE / aspect,
            .visibility = world[i].visibility,
        };
    }
}
