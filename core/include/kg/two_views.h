/**
 * @file two_views.h
 * @brief Two cameras that look at the same person: each measures one leg.
 *
 * The cameras need no calibration. The hips and shoulders say how the person is
 * turned in each of the two views, so a leg can be taken from one view into the
 * other. That gives both knees at the same time, each from the camera that sees
 * it better. It does not make the depth of a single camera more exact: that would
 * need calibrated cameras and triangulated landmarks.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TWO_VIEWS_H
#define KG_TWO_VIEWS_H

#include <stdbool.h>

#include "kg/body.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief The landmarks of the first camera, with one leg from the second one.
 *
 * Knee, ankle, heel and toes keep their place against the hip and the direction
 * the person looks. Everything else, the hips too, stays as the first camera sees it.
 *
 * @param first Landmarks in metres, y down; is changed.
 * @param second The same person at the same moment from another direction.
 * @param side The leg to take over.
 * @return False, and nothing is changed, if the second camera does not see this leg
 *         well enough or one of the views does not show how the person is turned.
 */
bool kg_take_leg(kg_landmark_t first[KG_LANDMARK_COUNT],
                 const kg_landmark_t second[KG_LANDMARK_COUNT], kg_side_t side);

#ifdef __cplusplus
}
#endif

#endif /* KG_TWO_VIEWS_H */
