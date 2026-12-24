/**
 * @file visibility.h
 * @brief Which leg faces the camera, and whether its landmarks can be trusted.
 *
 * MediaPipe gives every landmark a visibility score in [0, 1]. Both decisions
 * here have hysteresis, so a score hovering around a limit does not make the
 * angle flicker or the measured leg jump.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_VISIBILITY_H
#define KG_VISIBILITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kg/status.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Landmarks per pose in the MediaPipe (BlazePose) model. */
#define KG_POSE_LANDMARKS 33

/** One landmark; x and y normalized to the image, or metres for world landmarks. */
typedef struct {
    double x;
    double y;
    double z;
    double visibility;
} kg_landmark_t;

/** The subject's anatomical side. */
typedef enum {
    KG_SIDE_NONE = -1,
    KG_SIDE_LEFT = 0,
    KG_SIDE_RIGHT = 1
} kg_side_t;

/** Landmark indices of one leg. */
typedef struct {
    int hip;
    int knee;
    int ankle;
    int foot_index;
} kg_leg_indices_t;

/** @return KG_ERR_ARGUMENT if side is not left or right. */
kg_status_t kg_leg_landmark_indices(kg_side_t side, kg_leg_indices_t *out);

/* ---- Valid / invalid decision ---- */

#define KG_VISIBILITY_ENTER 0.6
#define KG_VISIBILITY_EXIT 0.4
/** Groups one gate can hold (e.g. left knee, right knee, left ankle, right ankle). */
#define KG_VISIBILITY_MAX_GROUPS 32

/** Plain threshold: true if every score reaches it (also for an empty list). */
bool kg_all_visible(const double *visibility, size_t n, double threshold);

/**
 * @brief Hysteresis per group of landmarks.
 *
 * A group becomes valid when its lowest score reaches @c enter and stays valid
 * until it falls below @c exit.
 */
typedef struct {
    double enter;
    double exit;
    uint32_t valid; /**< one bit per group */
} kg_visibility_gate_t;

/** @return KG_ERR_RANGE unless 0 <= exit <= enter <= 1. */
kg_status_t kg_visibility_gate_init(kg_visibility_gate_t *g, double enter, double exit);

/**
 * @brief New decision for @p group from this frame's scores.
 * @param group 0 .. KG_VISIBILITY_MAX_GROUPS - 1; anything else is never valid.
 * @param n     With 0 scores the lowest one counts as 0.
 */
bool kg_visibility_gate_update(kg_visibility_gate_t *g, int group, const double *visibility,
                               size_t n);

/** Forgets one group: its next frame needs @c enter again. */
void kg_visibility_gate_reset_group(kg_visibility_gate_t *g, int group);
/** Forgets every group, e.g. when the person left the picture. */
void kg_visibility_gate_reset(kg_visibility_gate_t *g);

/* ---- Camera-facing leg ---- */

#define KG_SIDE_SWITCH_MARGIN 0.15
#define KG_SIDE_SWITCH_FRAMES 15

/**
 * @brief Picks the leg whose hip, knee and ankle are more visible on average.
 *
 * The far leg is partly hidden in a side view, so its scores are lower. The
 * current leg is kept unless the other one is more visible by @c margin for
 * @c frames consecutive frames.
 */
typedef struct {
    double margin;
    int frames;
    int votes;
    kg_side_t current;
} kg_side_selector_t;

/** @param frames Values below 1 count as 1. */
void kg_side_selector_init(kg_side_selector_t *s, double margin, int frames);
kg_side_t kg_side_selector_update(kg_side_selector_t *s,
                                const kg_landmark_t landmarks[KG_POSE_LANDMARKS]);

#ifdef __cplusplus
}
#endif

#endif /* KG_VISIBILITY_H */
