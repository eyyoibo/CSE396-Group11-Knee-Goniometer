/**
 * @file movement_build.c
 * @brief Makes the template of a movement from a recording (see kg/movement.h).
 *
 * The knees are put on a regular time grid. "Level" is the mean of the measured
 * knees, away from the start pose, as a share of the biggest distance; it cuts the
 * recording into repetitions.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <string.h>

#include "kg/vec3.h"
#include "movement_internal.h"

#define STEPS(seconds) ((int)((seconds)*KG_MOVEMENT_GRID_HZ + 0.5))

#define MIN_MEASURED 0.6      /* share of the time in which a knee must be known   */
#define STILL_DEG 5.0         /* spread of a knee that does not move               */
#define EDGE_LEVEL 0.03       /* a repetition is shown from and to here            */
#define EDGE_S 1.5            /* ... looked for this far outside                   */
#define SPLIT_LEVEL 0.5       /* coming back this far ends a repetition ...        */
#define PLATEAU_DEG 12.0      /* spread of a pose that is kept                     */
#define HOLD_S 3.0            /* kept this long, it is probably a HOLD             */
#define HOLD_BENT_DEG 30.0    /* ... if the knees are bent; standing is just waiting */
#define LANDMARKS 6

typedef struct {
    int start; /* last step below KG_LEAVE before it, or the turning point */
    int end;   /* first step below KG_LEAVE after it */
    double peak;
    bool closed;
    bool hole;
} segment_t;

typedef struct {
    kg_movement_work_t *work;
    const kg_movement_sample_t *samples;
    size_t count;
    int steps;
    bool used[2];
    double base[2];
    double direction;
    double range;
    segment_t segment[KG_MOVEMENT_MAX_REPETITIONS];
    int segments;
} recording_t;

/** Times on the grid that belong together in every repetition. */
typedef struct {
    double at[LANDMARKS];
    double peak;
} repetition_t;

/* ------------------------------------------------------------------ the grid */

static void fill_grid(recording_t *rec)
{
    const double t0 = rec->samples[0].t;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        double *knee = rec->work->knee[s];
        double last_t = NAN;
        double last = NAN;

        for (int g = 0; g < rec->steps; g++) {
            knee[g] = NAN;
        }
        for (size_t i = 0; i < rec->count; i++) {
            const double t = rec->samples[i].t - t0;
            const double value = rec->samples[i].knee_deg[s];
            int g;

            if (!isfinite(value)) {
                continue;
            }
            if (!(t - last_t <= KG_MAX_GAP_S)) { /* also the first one */
                last_t = t;
                last = value;
            }
            for (g = (int)ceil(last_t / KG_STEP_S - 1e-6);
                 g < rec->steps && g * KG_STEP_S <= t + 1e-6; g++) {
                const double weight = t > last_t ? (g * KG_STEP_S - last_t) / (t - last_t) : 1.0;

                knee[g] = kg_mix(last, value, kg_clamp(weight, 0.0, 1.0));
            }
            last_t = t;
            last = value;
        }
    }
}

/** Mean of the known values within two steps; NaN if the step itself is unknown. */
static double smooth_knee(const recording_t *rec, int side, int g)
{
    const double *knee = rec->work->knee[side];
    double sum = 0.0;
    int count = 0;

    if (isnan(knee[g])) {
        return NAN;
    }
    for (int i = g - 2; i <= g + 2; i++) {
        if (i >= 0 && i < rec->steps && !isnan(knee[i])) {
            sum += knee[i];
            count++;
        }
    }
    return sum / count;
}

static double knee_at(const recording_t *rec, int side, double position)
{
    const int g = (int)kg_clamp(position, 0.0, rec->steps - 1);
    const double a = smooth_knee(rec, side, g);
    const double b = g + 1 < rec->steps ? smooth_knee(rec, side, g + 1) : a;

    return kg_mix(a, b, kg_clamp(position - g, 0.0, 1.0));
}

/** Spread of the values first .. last; NaN if one is missing. */
static double spread(const double *values, int first, int last)
{
    double low = INFINITY;
    double high = -INFINITY;

    for (int g = first; g <= last; g++) {
        if (isnan(values[g])) {
            return NAN;
        }
        low = fmin(low, values[g]);
        high = fmax(high, values[g]);
    }
    return high - low;
}

/** The knee in the start pose: the first time it is still, or the first values. */
static double start_angle(const recording_t *rec, int side)
{
    const double *knee = rec->work->knee[side];
    const int window = STEPS(0.4);
    double value[STEPS(0.4)];
    int count = 0;

    for (int g = 0; g + window <= rec->steps && g < STEPS(3.0); g++) {
        if (spread(knee, g, g + window - 1) < STILL_DEG) {
            memcpy(value, knee + g, sizeof(value));
            return kg_median(value, window);
        }
    }
    for (int g = 0; g < rec->steps && count < STEPS(0.2); g++) {
        if (!isnan(knee[g])) {
            value[count++] = knee[g];
        }
    }
    return kg_median(value, count);
}

/** How far a knee moves away from its start angle. */
static double excursion(const recording_t *rec, int side)
{
    double furthest = 0.0;

    for (int g = 0; g < rec->steps; g++) {
        furthest = fmax(furthest, fabs(smooth_knee(rec, side, g) - rec->base[side]));
    }
    return furthest;
}

/** Decides which legs count. */
static kg_build_result_t choose_legs(recording_t *rec, kg_movement_legs_t *legs,
                                     kg_build_report_t *report)
{
    bool measured[2];
    double moved[2];

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        int known = 0;

        for (int g = 0; g < rec->steps; g++) {
            known += !isnan(rec->work->knee[s][g]);
        }
        measured[s] = known >= MIN_MEASURED * rec->steps;
        rec->base[s] = measured[s] ? start_angle(rec, s) : NAN;
        moved[s] = measured[s] ? excursion(rec, s) : 0.0;
    }
    if (!measured[KG_LEFT] && !measured[KG_RIGHT]) {
        return KG_BUILD_NO_ANGLES;
    }
    if (*legs == KG_LEGS_AUTO) {
        *legs = KG_LEGS_BOTH;
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            /* only beside a leg that moved: in a held pose both are still */
            const bool resting = moved[s] < KG_MIN_RANGE_DEG && moved[1 - s] >= KG_MIN_RANGE_DEG
                                 && moved[s] < 0.3 * moved[1 - s];

            if (!measured[s] || resting) {
                *legs = s == KG_LEFT ? KG_LEGS_RIGHT : KG_LEGS_LEFT;
            }
        }
    }
    rec->used[KG_LEFT] = *legs != KG_LEGS_RIGHT;
    rec->used[KG_RIGHT] = *legs != KG_LEGS_LEFT;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (rec->used[s] && !measured[s]) {
            report->missing = (kg_side_t)s;
            return KG_BUILD_KNEE_MISSING;
        }
    }
    return KG_BUILD_OK;
}

/** Fills work->master with the level; degrees if @c range is 0 afterwards. */
static void fill_level(recording_t *rec)
{
    double *master = rec->work->master;
    const double legs = rec->used[KG_LEFT] && rec->used[KG_RIGHT] ? 2.0 : 1.0;
    double low = 0.0;
    double high = 0.0;

    for (int g = 0; g < rec->steps; g++) {
        double sum = 0.0;

        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (rec->used[s]) {
                sum += smooth_knee(rec, s, g) - rec->base[s];
            }
        }
        master[g] = sum / legs;
        low = fmin(low, master[g]);
        high = fmax(high, master[g]);
    }
    rec->direction = high >= -low ? 1.0 : -1.0;
    rec->range = fmax(high, -low);
    if (rec->range >= KG_MIN_RANGE_DEG) {
        for (int g = 0; g < rec->steps; g++) {
            master[g] *= rec->direction / rec->range;
        }
    }
}

/* --------------------------------------------------------------- repetitions */

static void add_segment(recording_t *rec, segment_t segment)
{
    if (rec->segments < KG_MOVEMENT_MAX_REPETITIONS) {
        rec->segment[rec->segments++] = segment;
    }
}

static void find_segments(recording_t *rec)
{
    const double *level = rec->work->master;
    segment_t now = { 0, 0, 0.0, false, false };
    bool moving = false;
    double valley = 0.0;
    int valley_at = 0;

    for (int g = 0; g < rec->steps; g++) {
        const double a = level[g];

        if (isnan(a)) {
            now.hole = now.hole || moving;
            continue;
        }
        if (!moving) {
            if (a < KG_LEAVE) {
                now.start = g;
            } else if (a > KG_ENTER) {
                moving = true;
                now.peak = valley = a;
                now.hole = false;
            }
            continue;
        }
        if (a > now.peak) {
            now.peak = valley = a;
        } else if (a < valley) {
            valley = a;
            valley_at = g;
        }
        now.end = g;
        if (a < KG_LEAVE) {
            now.closed = true;
            add_segment(rec, now);
            now = (segment_t){ g, 0, 0.0, false, false };
            moving = false;
        } else if (valley < SPLIT_LEVEL * now.peak && a > valley + kg_split_rise(now.peak)) {
            now.end = valley_at; /* did not come back all the way, and goes on */
            now.closed = true;
            add_segment(rec, now);
            now = (segment_t){ valley_at, g, a, false, false };
            valley = a;
        }
    }
    if (moving) {
        now.end = rec->steps - 1;
        add_segment(rec, now);
    }
}

/** First step from @p from towards @p to at or below EDGE_LEVEL, else the lowest one. */
static int edge(const recording_t *rec, int from, int to)
{
    const double *level = rec->work->master;
    const int step = to >= from ? 1 : -1;
    int lowest = from;

    for (int g = from; g != to + step && (g - from) * step <= STEPS(EDGE_S); g += step) {
        if (isnan(level[g])) {
            break;
        }
        if (level[g] < level[lowest]) {
            lowest = g;
        }
        if (level[g] <= EDGE_LEVEL) {
            break;
        }
    }
    return lowest;
}

/** Where the level passes @p value between two steps; searches from @p from to @p to. */
static double crossing(const recording_t *rec, int from, int to, double value)
{
    const double *level = rec->work->master;
    const int step = to >= from ? 1 : -1;

    for (int g = from; g != to; g += step) {
        const double a = level[g];
        const double b = level[g + step];

        if (a >= value) {
            return g;
        }
        if (b >= value) {
            return g + step * (value - a) / (b - a);
        }
    }
    return to;
}

static repetition_t cyclic_landmarks(const recording_t *rec, int index)
{
    const segment_t *segment = &rec->segment[index];
    const int before = index > 0 ? rec->segment[index - 1].end : 0;
    const int after = index + 1 < rec->segments ? rec->segment[index + 1].start : rec->steps - 1;
    const int start = edge(rec, segment->start, before < segment->start ? before
                                                                        : segment->start);
    const int end = edge(rec, segment->end, after > segment->end ? after : segment->end);
    repetition_t repetition;

    repetition.peak = segment->peak;
    repetition.at[0] = start;
    repetition.at[1] = crossing(rec, start, end, 0.5 * segment->peak);
    repetition.at[2] = crossing(rec, start, end, 0.9 * segment->peak);
    repetition.at[3] = crossing(rec, end, start, 0.9 * segment->peak);
    repetition.at[4] = crossing(rec, end, start, 0.5 * segment->peak);
    repetition.at[5] = end;
    return repetition;
}

/** The way from the start pose to the end pose; false if it never settled there. */
static bool single_landmarks(const recording_t *rec, int index, repetition_t *out)
{
    static const double share[LANDMARKS] = { 0.0, 0.25, 0.5, 0.75, 0.9, 0.97 };
    const segment_t *segment = &rec->segment[index];
    const int start = edge(rec, segment->start, index > 0 ? rec->segment[index - 1].end : 0);
    const int window = STEPS(0.4);
    double value[STEPS(0.4)];
    double end_level = segment->peak;

    if (!segment->closed) {
        const int first = rec->steps - window;

        if (first <= segment->start
            || !(spread(rec->work->master, first, rec->steps - 1) * rec->range < STILL_DEG)) {
            return false;
        }
        memcpy(value, rec->work->master + first, sizeof(value));
        end_level = kg_median(value, window);
        if (end_level < 0.5 * segment->peak) {
            return false;
        }
    }
    out->peak = end_level;
    out->at[0] = start;
    for (int i = 1; i < LANDMARKS; i++) {
        out->at[i] = crossing(rec, start, segment->end, share[i] * end_level);
    }
    out->at[LANDMARKS - 1] = fmin(out->at[LANDMARKS - 1] + STEPS(0.1), segment->end);
    return true;
}

static double seconds(const repetition_t *repetition)
{
    return (repetition->at[LANDMARKS - 1] - repetition->at[0]) * KG_STEP_S;
}

/** Leaves out repetitions that are not like the others; returns how many are kept. */
static int keep_similar(repetition_t *repetition, int count)
{
    double peak[KG_MOVEMENT_MAX_REPETITIONS];
    double time[KG_MOVEMENT_MAX_REPETITIONS];
    double middle_peak;
    double middle_time;
    int kept = 0;

    for (int i = 0; i < count; i++) {
        peak[i] = repetition[i].peak;
        time[i] = seconds(&repetition[i]);
    }
    middle_peak = kg_median(peak, count);
    middle_time = kg_median(time, count);
    for (int i = 0; i < count; i++) {
        const double ratio = seconds(&repetition[i]) / middle_time;

        if (repetition[i].peak >= 0.7 * middle_peak && ratio >= 0.5 && ratio <= 2.0) {
            repetition[kept++] = repetition[i];
        }
    }
    return kept;
}

/* ------------------------------------------------------------------- average */

/** The whole figure at a position on the grid. */
static kg_side_angles_t pose_at(const recording_t *rec, double position)
{
    const double t = rec->samples[0].t + position * KG_STEP_S;
    const kg_movement_sample_t *a;
    const kg_movement_sample_t *b;
    size_t low = 0;
    size_t high = rec->count - 1;
    double from[KG_POSE_FIELDS];
    double to[KG_POSE_FIELDS];

    while (high - low > 1) {
        const size_t middle = low + (high - low) / 2;

        if (rec->samples[middle].t <= t) {
            low = middle;
        } else {
            high = middle;
        }
    }
    a = &rec->samples[low];
    b = &rec->samples[high];
    if (!kg_pose_is_finite(&a->pose) || !kg_pose_is_finite(&b->pose)) {
        const double knee[2] = { knee_at(rec, KG_LEFT, position),
                                 knee_at(rec, KG_RIGHT, position) };

        return kg_side_pose_from_knees(knee, false);
    }
    kg_pose_to_array(&a->pose, from);
    kg_pose_to_array(&b->pose, to);
    for (int k = 0; k < KG_POSE_FIELDS; k++) {
        const double weight = b->t > a->t ? kg_clamp((t - a->t) / (b->t - a->t), 0.0, 1.0) : 0.0;

        from[k] = kg_clamp(kg_mix(from[k], to[k], weight), -180.0, 180.0);
    }
    return kg_pose_from_array(from);
}

/** Pose (three moments, against jitter) and measured knees at one position. */
static void values_at(const recording_t *rec, double position, double out[KG_POSE_FIELDS])
{
    kg_side_angles_t pose;

    memset(out, 0, KG_POSE_FIELDS * sizeof(*out));
    for (int i = -1; i <= 1; i++) {
        double value[KG_POSE_FIELDS];

        pose = pose_at(rec, kg_clamp(position + 2.0 * i, 0.0, rec->steps - 1));
        kg_pose_to_array(&pose, value);
        for (int k = 0; k < KG_POSE_FIELDS; k++) {
            out[k] += value[k] / 3.0;
        }
    }
    pose = kg_pose_from_array(out);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double knee = rec->used[s] ? knee_at(rec, s, position) : NAN;

        if (!isnan(knee)) {
            pose.knee[s] = knee;
        }
    }
    kg_pose_to_array(&pose, out);
}

static double tolerance(double squares, int count)
{
    const double sd = count > 1 ? sqrt(squares / (count - 1)) : 0.0;

    return kg_clamp(1.5 * sd, KG_MOVEMENT_MIN_TOLERANCE_DEG, KG_MOVEMENT_MAX_TOLERANCE_DEG);
}

/** Every repetition is bent in time so that its landmarks fall on the mean ones. */
static void average(const recording_t *rec, const repetition_t *repetition, int count,
                    kg_movement_t *out)
{
    double mean_mark[LANDMARKS] = { 0 };

    for (int r = 0; r < count; r++) {
        const double *at = repetition[r].at;

        for (int j = 0; j < LANDMARKS; j++) {
            mean_mark[j] += (at[j] - at[0]) / (at[LANDMARKS - 1] - at[0]) / count;
        }
    }
    for (int i = 0; i < KG_POINTS; i++) {
        const double u = (double)i / (KG_POINTS - 1);
        double mean[KG_POSE_FIELDS] = { 0 };
        double squares[KG_POSE_FIELDS] = { 0 };
        int j = 0;
        double width;
        double weight;

        while (j < LANDMARKS - 2 && u > mean_mark[j + 1]) {
            j++;
        }
        width = mean_mark[j + 1] - mean_mark[j];
        weight = width > 0.0 ? kg_clamp((u - mean_mark[j]) / width, 0.0, 1.0) : 1.0;
        for (int r = 0; r < count; r++) {
            const double *at = repetition[r].at;
            double value[KG_POSE_FIELDS];

            values_at(rec, kg_mix(at[j], at[j + 1], weight), value);
            for (int k = 0; k < KG_POSE_FIELDS; k++) {
                const double delta = value[k] - mean[k];

                mean[k] += delta / (r + 1);
                squares[k] += delta * (value[k] - mean[k]);
            }
        }
        out->pose[i] = kg_pose_from_array(mean);
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            out->tolerance_deg[s][i] = rec->used[s] ? tolerance(squares[4 + s], count)
                                                    : KG_MOVEMENT_MIN_TOLERANCE_DEG;
        }
    }
}

/* ---------------------------------------------------------------------- kinds */

static kg_build_result_t build_repetitions(const recording_t *rec, kg_movement_t *out,
                                           kg_build_report_t *report)
{
    repetition_t repetition[KG_MOVEMENT_MAX_REPETITIONS];
    double time[KG_MOVEMENT_MAX_REPETITIONS];
    kg_build_result_t reason = KG_BUILD_NOT_CLOSED;
    int count = 0;

    for (int i = 0; i < rec->segments; i++) {
        const segment_t *segment = &rec->segment[i];
        const double time_s = (segment->end - segment->start) * KG_STEP_S;
        repetition_t *next = &repetition[count];

        if (out->kind == KG_MOVEMENT_CYCLIC) {
            if (!segment->closed) {
                continue; /* the recording was stopped inside it */
            }
            report->found++;
        }
        if (segment->hole) {
            reason = KG_BUILD_GAPS;
            continue;
        }
        if (out->kind == KG_MOVEMENT_CYCLIC) {
            *next = cyclic_landmarks(rec, i);
        } else if (single_landmarks(rec, i, next)) {
            report->found++;
        } else {
            continue;
        }
        if ((out->kind == KG_MOVEMENT_CYCLIC ? time_s : seconds(next)) > KG_MAX_REPETITION_S) {
            reason = KG_BUILD_TOO_LONG;
        } else if (seconds(next) < KG_MIN_REPETITION_S) {
            reason = KG_BUILD_TOO_SHORT;
        } else {
            count++;
        }
    }
    if (count > 0) {
        count = keep_similar(repetition, count);
    }
    report->left_out = report->found - count;
    if (count == 0) {
        return reason;
    }
    average(rec, repetition, count, out);
    for (int i = 0; i < count; i++) {
        time[i] = seconds(&repetition[i]);
    }
    out->duration_s = kg_median(time, count);
    out->recorded_repetitions = count;
    return KG_BUILD_OK;
}

/** The longest time in one pose at least @p away from the start pose. */
static int find_plateau(const recording_t *rec, double away, int *first)
{
    const double *level = rec->work->master;
    const double width = PLATEAU_DEG / (rec->range >= KG_MIN_RANGE_DEG ? rec->range : 1.0);
    int longest = 0;

    for (int i = 0; i + longest < rec->steps; i += 5) {
        double low = INFINITY;
        double high = -INFINITY;
        int j = i;

        for (; j < rec->steps && !isnan(level[j]) && fabs(level[j]) >= away; j++) {
            low = fmin(low, level[j]);
            high = fmax(high, level[j]);
            if (high - low > width) {
                break;
            }
        }
        if (j - i > longest) {
            longest = j - i;
            *first = i;
        }
    }
    return longest;
}

static double mean_knee(const recording_t *rec, int first, int steps)
{
    double sum = 0.0;
    int count = 0;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        for (int g = first; rec->used[s] && g < first + steps; g++) {
            sum += rec->work->knee[s][g];
            count++;
        }
    }
    return sum / count;
}

/** One pose: the mean over the time it was kept, without the way into and out of it. */
static void build_hold(const recording_t *rec, int first, int steps, bool from_start,
                       kg_movement_t *out)
{
    const int margin = steps / 10 < STEPS(0.5) ? steps / 10 : STEPS(0.5);
    double mean[KG_POSE_FIELDS] = { 0 };
    double squares[KG_POSE_FIELDS] = { 0 };
    int count = 0;

    for (int g = first + margin; g < first + steps - margin; g++) {
        double value[KG_POSE_FIELDS];

        values_at(rec, g, value);
        count++;
        for (int k = 0; k < KG_POSE_FIELDS; k++) {
            const double delta = value[k] - mean[k];

            mean[k] += delta / count;
            squares[k] += delta * (value[k] - mean[k]);
        }
    }
    for (int i = 0; i < KG_POINTS; i++) {
        out->pose[i] = kg_pose_from_array(mean);
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            out->tolerance_deg[s][i] = rec->used[s] ? tolerance(squares[4 + s], count)
                                                    : KG_MOVEMENT_MIN_TOLERANCE_DEG;
        }
    }
    if (from_start) {
        out->rest_deg[KG_LEFT] = out->rest_deg[KG_RIGHT] = NAN;
    }
    out->target_hold_s = steps * KG_STEP_S;
    out->recorded_repetitions = 1;
}

static kg_build_result_t build_kind(const recording_t *rec, const kg_movement_options_t *options,
                                    kg_movement_t *out, kg_build_report_t *report)
{
    const bool moved = rec->range >= KG_MIN_RANGE_DEG;
    int first = 0;
    int steps = find_plateau(rec, moved ? KG_ENTER : 0.0, &first);
    int away = 0;
    bool any_closed = false;
    kg_movement_kind_t kind = options->kind;

    for (int g = 0; moved && g < rec->steps; g++) {
        away += rec->work->master[g] > KG_ENTER;
    }
    for (int i = 0; i < rec->segments; i++) {
        any_closed = any_closed || rec->segment[i].closed;
    }
    if (kind == KG_MOVEMENT_AUTO) {
        if (steps >= STEPS(HOLD_S) && 2 * steps >= away
            && mean_knee(rec, first, steps) >= HOLD_BENT_DEG) {
            kind = KG_MOVEMENT_HOLD;
        } else {
            kind = any_closed || rec->segments == 0 ? KG_MOVEMENT_CYCLIC : KG_MOVEMENT_SINGLE;
        }
    }
    out->kind = kind;
    if (kind != KG_MOVEMENT_HOLD) {
        return moved ? build_repetitions(rec, out, report) : KG_BUILD_NOTHING_MOVED;
    }
    if (steps < STEPS(1.0)) {
        return KG_BUILD_NOT_HELD;
    }
    build_hold(rec, first, steps, !moved, out);
    report->found = 1;
    if (options->target_hold_s > 0.0) {
        out->target_hold_s = options->target_hold_s;
    }
    out->target_hold_s = fmin(out->target_hold_s, KG_MOVEMENT_MAX_HOLD_S);
    out->duration_s = out->target_hold_s;
    return KG_BUILD_OK;
}

/* ---------------------------------------------------------------------- main */

/** Majority of the samples; a knee that does not count has no say. */
static void find_sources(const recording_t *rec, kg_movement_t *out)
{
    size_t pose = 0;
    size_t camera = 0;
    size_t known = 0;
    size_t leg[2] = { 0, 0 };

    for (size_t i = 0; i < rec->count; i++) {
        const kg_movement_sample_t *sample = &rec->samples[i];

        pose += sample->pose_from_camera;
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            leg[s] += sample->pose_from_camera && sample->leg_seen[s];
            if (rec->used[s] && isfinite(sample->knee_deg[s])) {
                known++;
                camera += sample->knee_source[s] == KG_KNEE_CAMERA;
            }
        }
    }
    out->pose_from_camera = 2 * pose > rec->count;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        out->leg_seen[s] = out->pose_from_camera && 2 * leg[s] > rec->count;
    }
    out->knee_source = 2 * camera > known ? KG_KNEE_CAMERA : KG_KNEE_ENCODER;
}

static bool zero_doubtful(const kg_movement_t *movement)
{
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        double low = kg_movement_range(movement, (kg_side_t)s).low;

        if (!kg_movement_measures(movement, (kg_side_t)s)) {
            continue;
        }
        low = fmin(low, movement->rest_deg[s]); /* a NaN is left out */
        if (low < -KG_ZERO_DOUBTFUL_DEG || (low > KG_ZERO_DOUBTFUL_DEG && low < 30.0)) {
            return true;
        }
    }
    return false;
}

static bool times_ok(const kg_movement_sample_t *samples, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (!isfinite(samples[i].t) || (i > 0 && samples[i].t < samples[i - 1].t)) {
            return false;
        }
    }
    return true;
}

kg_build_result_t kg_movement_build(kg_movement_work_t *work, const kg_movement_sample_t *samples,
                                    size_t count, const kg_movement_options_t *options,
                                    kg_movement_t *out, kg_build_report_t *report)
{
    recording_t rec = { 0 };
    kg_movement_t movement;
    kg_build_report_t own_report;
    kg_build_result_t result;
    double length;

    if (report == NULL) {
        report = &own_report;
    }
    *report = (kg_build_report_t){ 0, 0, false, KG_SIDE_NONE };
    memset(&movement, 0, sizeof(movement));
    if (work == NULL || options == NULL || out == NULL || (samples == NULL && count > 0)
        || options->id == NULL || !kg_movement_id_ok(options->id)
        || kg_movement_set_text(&movement, options->name, options->description) != KG_OK
        || options->created_s < 0 || options->kind < KG_MOVEMENT_AUTO
        || options->kind > KG_MOVEMENT_SINGLE || options->legs < KG_LEGS_AUTO
        || options->legs > KG_LEGS_RIGHT || options->target_repetitions < 0
        || options->target_repetitions > KG_MOVEMENT_MAX_REPETITIONS
        || !(options->target_hold_s == 0.0
             || (options->target_hold_s >= 1.0
                 && options->target_hold_s <= KG_MOVEMENT_MAX_HOLD_S))
        || !times_ok(samples, count)) {
        return KG_BUILD_ARGUMENT;
    }
    if (count < 2) {
        return KG_BUILD_TOO_SHORT;
    }
    length = samples[count - 1].t - samples[0].t;
    if (length < 1.0) {
        return KG_BUILD_TOO_SHORT;
    }
    if (length > KG_MOVEMENT_MAX_RECORD_S) {
        return KG_BUILD_TOO_LONG;
    }
    rec.work = work;
    rec.samples = samples;
    rec.count = count;
    rec.steps = (int)(length / KG_STEP_S + 1e-6) + 1;
    if (rec.steps > KG_MOVEMENT_GRID) {
        rec.steps = KG_MOVEMENT_GRID;
    }
    fill_grid(&rec);
    movement.legs = options->legs;
    result = choose_legs(&rec, &movement.legs, report);
    if (result != KG_BUILD_OK) {
        return result;
    }
    fill_level(&rec);
    if (rec.range >= KG_MIN_RANGE_DEG) {
        find_segments(&rec);
    }
    memcpy(movement.id, options->id, strlen(options->id));
    movement.version = 1;
    movement.created_s = options->created_s;
    movement.rest_deg[KG_LEFT] = rec.base[KG_LEFT];
    movement.rest_deg[KG_RIGHT] = rec.base[KG_RIGHT];
    find_sources(&rec, &movement);
    result = build_kind(&rec, options, &movement, report);
    if (result != KG_BUILD_OK) {
        return result;
    }
    movement.target_repetitions = options->target_repetitions > 0 ? options->target_repetitions
                                                                  : movement.recorded_repetitions;
    report->zero_doubtful = zero_doubtful(&movement);
    if (kg_movement_check(&movement) != KG_OK) { /* e.g. angles beyond 180 degrees */
        return KG_BUILD_NO_ANGLES;
    }
    *out = movement;
    return KG_BUILD_OK;
}
