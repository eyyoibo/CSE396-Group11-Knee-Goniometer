/**
 * @file figure_rig.h
 * @brief Poses the 3D person: joint angles of the side view to joint positions.
 *
 * Every joint only turns about the x axis (the axis through both knees), so a
 * turned joint is one angle and one shift in the y-z plane. A positive turn takes
 * "up" towards "forwards"; the thigh is therefore turned by minus the hip angle and
 * the shank by the knee angle more than the thigh.
 *
 * Angles are those of the lines between the joint centres: with a knee angle of 40
 * degrees the lines hip-knee and knee-ankle of the drawn person enclose 40 degrees,
 * even if the joints of the character are not exactly on one line when it stands.
 *
 * Standing, the lowest foot is on the floor and the feet stay in place while the
 * pelvis moves. Sitting, the pelvis rests on a stool at z = 0; a person who gets up
 * keeps the feet in front of the stool.
 *
 * Nothing here allocates memory or keeps state between two calls.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_FIGURE_RIG_H
#define KG_FIGURE_RIG_H

#include "kg/body.h"
#include "kg/side_pose.h"
#include "kg/vec3.h"
#include "view3d/character_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KG_RIG_DIRECTIONS 64

/*
 * The shoulder blade of a raised arm turns and takes the arm towards the head. The cap of the
 * shoulder, on top while the arm hangs, comes to lie below; it sinks into the side of the chest
 * and does not hang beside it. Metres; the cap lies above KG_CAP_LOW in the bind pose.
 */
#define KG_GIRDLE_IN 0.030
#define KG_CAP_IN 0.040
#define KG_CAP_LOW 1.33
#define KG_CAP_HIGH 1.47

/** Half depth of the stool's seat, metres. */
#define KG_STOOL_RADIUS 0.18

/** The outline of the surface that belongs to one joint, seen from the side. */
typedef struct {
    bool used;
    double x_low;
    double x_high;
    double y[KG_RIG_DIRECTIONS]; /**< Outermost points, relative to the joint, */
    double z[KG_RIG_DIRECTIONS]; /**< counter-clockwise from +y towards +z     */
} kg_rig_outline_t;

/** What the posing needs to know about a character. */
typedef struct {
    kg_vec3_t bind[KG_JOINT_COUNT];
    kg_rig_outline_t outline[KG_JOINT_COUNT];
    double thigh_tilt[2]; /**< Turn of the lines hip-knee and knee-ankle that */
    double shank_tilt[2]; /**< the character has when it stands, radians      */
    double height;        /**< Top of the head when standing, metres          */
    double seat_height;   /**< Height of the stool for thighs that are level  */
    double seat_ankle_z;  /**< Where the ankles are then                      */
    double seat_gap;      /**< The soft surface is this far above the outlines there */
} kg_rig_t;

/** A posed character in world coordinates. */
typedef struct {
    double turn[KG_JOINT_COUNT]; /**< Turn about x against the bind pose, radians */
    kg_vec3_t joint[KG_JOINT_COUNT];
    kg_vec3_t low;       /**< Box around the person */
    kg_vec3_t high;
    double stool_height; /**< Top of the seat */
    float tension[KG_MUSCLE_COUNT][2]; /**< -0.5 stretched and flat, 0 at rest, 1 tense */
} kg_rig_pose_t;

void kg_rig_init(kg_rig_t *rig, const kg_character_model_t *model);

/**
 * @brief Poses the character.
 *
 * @param angles   Values that are not finite count as 0; impossible ones are limited
 *                 (knee -10 to 165 degrees).
 * @param sitting  0 = on the feet, 1 = on the stool, between = on the way.
 */
void kg_rig_pose(const kg_rig_t *rig, const kg_side_angles_t *angles, double sitting,
                 kg_rig_pose_t *pose);

/** Bends one knee of a pose to another angle; thigh, hip and ankle stay as they are. */
void kg_rig_bend_knee(const kg_rig_t *rig, kg_rig_pose_t *pose, kg_side_t side, double knee_deg);

/**
 * @brief The movement of each joint for the graphics card, as a dual quaternion.
 *
 * All turns are about x, so four of its eight numbers are left: cos and sin of half
 * the turn, and the shift turned back by it. Mixed for a vertex between two joints they
 * give a turn about the joint again. Mixed matrices do not: a shoulder with the arm
 * raised above the head would shrink to a point.
 */
void kg_rig_skin(const kg_rig_t *rig, const kg_rig_pose_t *pose, float skin[KG_JOINT_COUNT][4]);

/** Where a vertex is drawn: the same calculation as on the graphics card. */
kg_vec3_t kg_rig_vertex(const float skin[KG_JOINT_COUNT][4],
                        const float tension[KG_MUSCLE_COUNT][2], const kg_model_vertex_t *vertex);

#ifdef __cplusplus
}
#endif

#endif /* KG_FIGURE_RIG_H */
