/**
 * @file body.h
 * @brief Names shared by everything that describes a person: the side of the
 * body and the MediaPipe Pose landmarks.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_BODY_H
#define KG_BODY_H

#ifdef __cplusplus
extern "C" {
#endif

/** The person's own left and right; also the index of arrays with one entry per side. */
typedef enum {
    KG_SIDE_NONE = -1,
    KG_LEFT = 0,
    KG_RIGHT = 1
} kg_side_t;

/** Landmark numbers of MediaPipe Pose; the right side follows the left one. */
enum {
    KG_NOSE = 0,
    KG_L_EAR = 7,
    KG_R_EAR = 8,
    KG_L_SHOULDER = 11,
    KG_R_SHOULDER = 12,
    KG_L_ELBOW = 13,
    KG_R_ELBOW = 14,
    KG_L_WRIST = 15,
    KG_R_WRIST = 16,
    KG_L_HIP = 23,
    KG_R_HIP = 24,
    KG_L_KNEE = 25,
    KG_R_KNEE = 26,
    KG_L_ANKLE = 27,
    KG_R_ANKLE = 28,
    KG_L_HEEL = 29,
    KG_R_HEEL = 30,
    KG_L_FOOT_INDEX = 31,
    KG_R_FOOT_INDEX = 32,
    KG_LANDMARK_COUNT = 33
};

/**
 * One landmark. Image landmarks: x and y as a fraction of the frame, z on the
 * scale of x. World landmarks: metres from the middle of the hips. In both, y
 * points down and z away from the camera.
 */
typedef struct {
    double x;
    double y;
    double z;
    double visibility; /**< 0 to 1 */
} kg_landmark_t;

#ifdef __cplusplus
}
#endif

#endif /* KG_BODY_H */
