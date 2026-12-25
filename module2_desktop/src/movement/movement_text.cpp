/**
 * @file movement_text.cpp
 * @brief See movement_text.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/movement_text.hpp"

#include <QCoreApplication>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace movement_text {
namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("Movement", text);
}

QString degrees(double value)
{
    return QString::number(std::lround(value)) + QChar(0x00B0);
}

QString seconds(double value)
{
    return QString::number(value, 'f', 1) + QStringLiteral(" s");
}

} // namespace

QString score(double score)
{
    return QString::number(std::clamp(score, 0.0, 100.0) / 10.0, 'f', 1);
}

QString advice(const kg_advice_t &advice)
{
    const QString angle = degrees(advice.value);
    /* never "0.0 s" */
    const QString time = seconds(std::max(0.1, advice.value));

    switch (advice.kind) {
    case KG_ADVICE_GOOD:
        return tr("Good. Keep doing it like this.");
    case KG_ADVICE_BEND_DEEPER:
        return tr("Bend your knees about %1 more.").arg(angle);
    case KG_ADVICE_BEND_LESS:
        return tr("Bend your knees about %1 less.").arg(angle);
    case KG_ADVICE_STRAIGHTEN:
        return tr("Straighten your knees completely, %1 are missing.").arg(angle);
    case KG_ADVICE_SLOWER:
        return tr("Slower: take about %1 longer.").arg(time);
    case KG_ADVICE_FASTER:
        return tr("A little faster: about %1 less.").arg(time);
    case KG_ADVICE_LEFT_MORE:
        return tr("Bend your left knee about %1 more, like the right one.").arg(angle);
    case KG_ADVICE_RIGHT_MORE:
        return tr("Bend your right knee about %1 more, like the left one.").arg(angle);
    case KG_ADVICE_FOLLOW_FIGURE:
        return tr("Move evenly, in the same way as the figure.");
    case KG_ADVICE_KEEP_STILL:
        return tr("Keep still, your knees moved.");
    case KG_ADVICE_HOLD_LONGER:
        return tr("Hold the pose longer, %1 were missing.").arg(time);
    case KG_ADVICE_OTHER_MOVEMENT:
        return tr("This looks like another movement. Watch the hips and the upper body of the "
                  "figure.");
    case KG_ADVICE_TRUNK_UPRIGHT:
        return tr("Keep your upper body more upright, by about %1.").arg(angle);
    case KG_ADVICE_TRUNK_FORWARD:
        return tr("Lean your upper body forward by about %1.").arg(angle);
    case KG_ADVICE_HIP_DEEPER:
        return tr("Sit back more, so that your hips go lower.");
    case KG_ADVICE_GO_TO_START:
        return tr("Go to the start pose of the figure.");
    case KG_ADVICE_STAND_STILL:
        return tr("Keep still for a moment.");
    case KG_ADVICE_NO_DATA:
        return tr("Your knees are not measured. Check the device, or step into the picture.");
    case KG_ADVICE_COUNT:
        break;
    }
    return {};
}

QString match(kg_match_t match, const kg_movement_t &movement)
{
    if (match == KG_MATCH_SAME) {
        return tr("Same movement, checked with the camera");
    }
    if (match == KG_MATCH_OTHER) {
        return tr("Not the same movement");
    }
    const QString limit = tr("at most %1 of 10").arg(score(KG_MOVEMENT_UNCHECKED_LIMIT));
    return (movement.pose_from_camera
                ? tr("Movement not checked, the camera was off or did not see you: ")
                : tr("Movement not checked, it was recorded without a camera: "))
           + limit;
}

QString partName(kg_score_part_t part, kg_movement_kind_t kind)
{
    const bool hold = kind == KG_MOVEMENT_HOLD;

    switch (part) {
    case KG_PART_SHAPE:
        return hold ? tr("Keeping still") : tr("Course of the movement");
    case KG_PART_DEPTH:
        return hold ? tr("Knee angle") : tr("Depth");
    case KG_PART_TEMPO:
        return hold ? tr("Time in the pose") : tr("Tempo");
    default:
        return tr("Left and right alike");
    }
}

QString kindName(kg_movement_kind_t kind)
{
    switch (kind) {
    case KG_MOVEMENT_CYCLIC:
        return tr("Down and up again");
    case KG_MOVEMENT_HOLD:
        return tr("Hold a pose");
    case KG_MOVEMENT_SINGLE:
        return tr("Once from start to end");
    default:
        return tr("Find out by itself");
    }
}

QString facts(const kg_movement_t &movement)
{
    static const char *const sides[2] = {"left", "right"};
    QStringList lines;
    QStringList depth;
    QStringList range;

    if (movement.kind == KG_MOVEMENT_HOLD) {
        lines += tr("%1 for %2").arg(kindName(movement.kind), seconds(movement.target_hold_s));
    } else {
        lines += tr("%1, %2 each time").arg(kindName(movement.kind), seconds(movement.duration_s));
    }
    lines += movement.target_repetitions == 1
                 ? tr("Do it once")
                 : tr("Do it %1 times").arg(movement.target_repetitions);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (kg_movement_measures(&movement, kg_side_t(s))) {
            const kg_movement_range_t r = kg_movement_range(&movement, kg_side_t(s));

            depth += tr(sides[s]) + ' ' + degrees(r.high);
            range += tr(sides[s]) + ' ' + degrees(r.rom);
        }
    }
    lines += tr("Knee bent up to: %1").arg(depth.join(QStringLiteral(", ")));
    if (movement.kind != KG_MOVEMENT_HOLD) {
        lines += tr("Range: %1").arg(range.join(QStringLiteral(", ")));
    }
    if (movement.recorded_repetitions == 0) {
        lines += tr("Calculated, not recorded from a person");
    } else {
        lines += (movement.recorded_repetitions == 1
                      ? tr("Recorded once")
                      : tr("Average of %1 recorded repetitions").arg(movement.recorded_repetitions))
                 + (movement.knee_source == KG_KNEE_CAMERA ? tr(", knees from the camera")
                                                           : tr(", knees from the device"));
    }
    lines += movement.pose_from_camera
                 ? tr("The camera checks that it is the same movement")
                 : tr("Without camera check: at most %1 of 10")
                       .arg(score(KG_MOVEMENT_UNCHECKED_LIMIT));
    return lines.join('\n');
}

QString problem(kg_build_result_t result, const kg_build_report_t &report)
{
    switch (result) {
    case KG_BUILD_OK:
        return {};
    case KG_BUILD_ARGUMENT:
        return tr("Check the name and the description, then record again.");
    case KG_BUILD_NO_ANGLES:
        return tr("The knees were not measured most of the time. Check the device or the camera "
                  "and record again.");
    case KG_BUILD_KNEE_MISSING:
        return report.missing == KG_LEFT
                   ? tr("The left knee was not measured. Record again, or choose the right leg.")
                   : tr("The right knee was not measured. Record again, or choose the left leg.");
    case KG_BUILD_TOO_SHORT:
        return tr("This was too short. Do the movement slower and record again.");
    case KG_BUILD_TOO_LONG:
        return tr("This was too long: one repetition may take 20 s, everything 3 minutes.");
    case KG_BUILD_NOTHING_MOVED:
        return tr("The knees hardly moved. At least 15%1 are needed.").arg(QChar(0x00B0));
    case KG_BUILD_NOT_CLOSED:
        return tr("The movement did not come to its end. Go back to the start pose before you "
                  "press Stop.");
    case KG_BUILD_NOT_HELD:
        return tr("No pose was held. Keep still for some seconds, or choose another kind.");
    case KG_BUILD_GAPS:
        return tr("There are holes in the measurement. Check the device or the camera and record "
                  "again.");
    }
    return {};
}

} // namespace movement_text
