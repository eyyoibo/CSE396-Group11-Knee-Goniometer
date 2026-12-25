/**
 * @file simulated_person.h
 * @brief Camera landmarks of a person who is not there: a squat in side view.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_SIMULATED_PERSON_H
#define KG_SIMULATED_PERSON_H

#include "kg/body.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Lean of the shank (= dorsiflexion of the flat foot) per degree of knee flexion. */
#define KG_SIM_ANKLE_PER_KNEE 0.3

/**
 * @brief World landmarks of a person who squats with flat feet and looks to the
 * left of the picture, so the left leg is the one closer to the camera.
 */
void kg_sim_person_world(double left_knee_deg, double right_knee_deg,
                         kg_landmark_t out[KG_LANDMARK_COUNT]);

/**
 * @brief Image landmarks of the same person: the feet stay at the same place
 * of the picture, the body goes down.
 * @param aspect Frame width / height.
 */
void kg_sim_person_image(const kg_landmark_t world[KG_LANDMARK_COUNT], double aspect,
                         kg_landmark_t out[KG_LANDMARK_COUNT]);

#ifdef __cplusplus
}
#endif

#endif /* KG_SIMULATED_PERSON_H */
