/**
 * @file movement_score.c
 * @brief Scores somebody who does the movement of a template (see kg/movement.h).
 *
 * The samples are put on a regular time grid, so that the score does not depend on
 * their rate. The grid is kept for one repetition; it is judged when it is over.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <string.h>

#include "kg/vec3.h"
#include "movement_internal.h"

#define STEPS(seconds) ((long)((seconds)*KG_MOVEMENT_GRID_HZ + 0.5))

#define CAMERA_FACTOR 1.5     /* knees of the camera: this much more tolerance     */
#define STILL_DEG 5.0
#define ZERO_LIMIT_DEG 30.0   /* further away it is not the start pose             */
#define SURE_START_DEG 12.0   /* start without standing still first                */
#define STRAIGHT_DEG 10.0     /* the start is the straightest pose, within this    */
#define SPLIT_LEVEL 0.5       /* like in movement_build.c                          */
#define SMOOTH_S 0.06
#define MAX_BODY_GAP_S 0.3
#define MAX_DELAY_S 0.2       /* of the camera behind the encoders                 */
#define MAX_TILT_DEG 12.0     /* of the camera, taken from the start pose          */
#define MIN_KNOWN 0.7         /* share of a repetition in which a knee is known    */

/* A part is full up to the first number and gives nothing from the second one on. */
#define DEPTH_FULL_DEG 5.0
#define DEPTH_ZERO_DEG 25.0
#define TEMPO_FULL 0.2
#define TEMPO_ZERO 0.6
#define SYMMETRY_FULL_DEG 5.0
#define SYMMETRY_ZERO_DEG 20.0

#define HOLD_NEAR_DEG 25.0    /* further away the pose was left                    */
#define HOLD_LEAVE_S 0.5
#define HOLD_MIN_S 1.0        /* shorter is only passing through                   */

#define ADVICE_POINTS 3.0     /* loss that is worth a sentence                     */

static const double part_points[KG_PART_COUNT] = { 40.0, 30.0, 15.0, 15.0 };

/** What cost how many points. */
typedef struct {
    double loss;
    kg_advice_t advice;
} loss_t;

/* ----------------------------------------------------------------- the grid */

static kg_scorer_step_t *step_at(kg_scorer_t *scorer, long g)
{
    return &scorer->ring[g % KG_SCORER_RING];
}

static const kg_scorer_step_t *look(const kg_scorer_t *scorer, long g)
{
    return &scorer->ring[g % KG_SCORER_RING];
}

static long oldest(const kg_scorer_t *scorer)
{
    return scorer->steps > KG_SCORER_RING ? scorer->steps - KG_SCORER_RING : 0;
}

/** Mean of the known values within two steps, NaN if the step itself is unknown. */
static double knee_smooth(const kg_scorer_t *scorer, int side, long g)
{
    double sum = 0.0;
    int count = 0;

    if (isnan(look(scorer, g)->knee[side])) {
        return NAN;
    }
    for (long i = g - 2; i <= g + 2; i++) {
        if (i >= oldest(scorer) && i < scorer->steps && !isnan(look(scorer, i)->knee[side])) {
            sum += look(scorer, i)->knee[side];
            count++;
        }
    }
    return sum / count;
}

static double knee_between(const kg_scorer_t *scorer, int side, double position)
{
    const long g = (long)position;
    const double a = knee_smooth(scorer, side, g);

    return position > g && g + 1 < scorer->steps
               ? kg_mix(a, knee_smooth(scorer, side, g + 1), position - g) : a;
}

/** The body around a step; jitter of the camera is averaged over a fifth of a second. */
static double body_smooth(const kg_scorer_t *scorer, int channel, long g)
{
    double sum = 0.0;
    int count = 0;

    if (isnan(look(scorer, g)->body[channel])) {
        return NAN;
    }
    for (long i = g - 5; i <= g + 5; i++) {
        if (i >= oldest(scorer) && i < scorer->steps && !isnan(look(scorer, i)->body[channel])) {
            sum += look(scorer, i)->body[channel];
            count++;
        }
    }
    return sum / count;
}

/** Mean of the known knees, degrees away from the start; NaN if none is known. */
static double level_of(const kg_scorer_t *scorer, const double knee[2])
{
    double sum = 0.0;
    int count = 0;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double away = knee[s] - scorer->base[s]; /* the base of an unused leg is NaN */

        if (!isnan(away)) {
            sum += away;
            count++;
        }
    }
    return count > 0 ? scorer->direction * sum / count : NAN;
}

static double level_smooth(const kg_scorer_t *scorer, long g)
{
    const double knee[2] = { knee_smooth(scorer, KG_LEFT, g), knee_smooth(scorer, KG_RIGHT, g) };

    return level_of(scorer, knee);
}

static void clear_step(kg_scorer_step_t *step)
{
    step->knee[KG_LEFT] = step->knee[KG_RIGHT] = NAN;
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        step->body[c] = NAN;
    }
    step->camera_knee = 0;
    step->body_seen = 0;
}

/** Straight line from the last known value to this one over the steps in between. */
static void fill_knee(kg_scorer_t *scorer, int side, const kg_movement_sample_t *sample)
{
    const double value = sample->knee_deg[side];
    double from_t = scorer->known_t[side];
    double from = scorer->known_deg[side];
    long g;

    if (!isfinite(value) || !kg_movement_measures(&scorer->movement, (kg_side_t)side)) {
        return;
    }
    if (!(sample->t - from_t <= KG_MAX_GAP_S)) {
        from_t = sample->t;
        from = value;
    }
    g = (long)ceil((from_t - scorer->origin) / KG_STEP_S - 1e-6);
    for (g = g < 0 ? 0 : g; g < scorer->steps; g++) {
        const double t = scorer->origin + g * KG_STEP_S;
        const double weight = sample->t > from_t ? (t - from_t) / (sample->t - from_t) : 1.0;
        kg_scorer_step_t *step = step_at(scorer, g);

        step->knee[side] = kg_mix(from, value, kg_clamp(weight, 0.0, 1.0));
        if (sample->knee_source[side] == KG_KNEE_CAMERA) {
            step->camera_knee |= (uint8_t)(1 << side);
        }
    }
    scorer->known_t[side] = sample->t;
    scorer->known_deg[side] = value;
}

static void fill_body(kg_scorer_t *scorer, const kg_movement_sample_t *sample)
{
    double value[KG_SCORER_BODY];

    if (!sample->pose_from_camera) {
        return;
    }
    kg_match_channels(&sample->pose, sample->leg_seen, value);
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        double from_t = scorer->body_t[c];
        double from = scorer->body_deg[c];
        long g;

        if (!isfinite(value[c]) || fabs(value[c]) > 360.0) {
            continue;
        }
        if (!(sample->t - from_t <= MAX_BODY_GAP_S)) {
            from_t = sample->t;
            from = value[c];
        }
        g = (long)ceil((from_t - scorer->origin) / KG_STEP_S - 1e-6);
        for (g = g < 0 ? 0 : g; g < scorer->steps; g++) {
            const double t = scorer->origin + g * KG_STEP_S;
            const double weight = sample->t > from_t ? (t - from_t) / (sample->t - from_t) : 1.0;

            step_at(scorer, g)->body[c] = (float)kg_mix(from, value[c],
                                                        kg_clamp(weight, 0.0, 1.0));
        }
        scorer->body_t[c] = sample->t;
        scorer->body_deg[c] = (float)value[c];
    }
}

/* ------------------------------------------------------------- the template */

/** First (or last) position at which the template is this far from its start. */
static double template_crossing(const double *away, double value, bool last)
{
    const int step = last ? -1 : 1;

    for (int i = last ? KG_POINTS - 1 : 0; i >= 0 && i < KG_POINTS; i += step) {
        if (away[i] >= value) {
            const int before = i - step;

            if (before < 0 || before >= KG_POINTS || away[i] == away[before]) {
                return i;
            }
            return i - step * (away[i] - value) / (away[i] - away[before]);
        }
    }
    return last ? KG_POINTS - 1 : 0;
}

/** The knee of the template that is furthest from its rest angle. */
static double furthest_knee(const kg_movement_t *movement, int side)
{
    double furthest = movement->rest_deg[side];

    for (int i = 0; i < KG_POINTS; i++) {
        const double knee = movement->pose[i].knee[side];

        if (fabs(knee - movement->rest_deg[side])
            > fabs(furthest - movement->rest_deg[side])) {
            furthest = knee;
        }
    }
    return furthest;
}

kg_status_t kg_scorer_init(kg_scorer_t *scorer, const kg_movement_t *movement)
{
    kg_status_t status;
    double start;
    double low = INFINITY;
    double high = -INFINITY;

    if (scorer == NULL) {
        return KG_ERR_ARGUMENT;
    }
    status = kg_movement_check(movement);
    if (status != KG_OK) {
        return status;
    }
    memset(scorer, 0, sizeof(*scorer));
    scorer->movement = *movement;
    scorer->last_t = NAN;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        scorer->base[s] = NAN;
        scorer->known_t[s] = scorer->known_deg[s] = NAN;
        scorer->live.knee_deg[s] = NAN;
    }
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        scorer->body_t[c] = NAN;
        scorer->body_base[c] = NAN;
    }
    scorer->live.elapsed_s = NAN;
    scorer->live.advice.kind = KG_ADVICE_NO_DATA;
    scorer->reached_at = -1;

    kg_movement_curve(movement, scorer->curve);
    start = scorer->curve[0];
    for (int i = 0; i < KG_POINTS; i++) {
        low = fmin(low, scorer->curve[i]);
        high = fmax(high, scorer->curve[i]);
    }
    scorer->direction = high - start >= start - low ? 1.0 : -1.0;
    scorer->range = fmax(high - start, start - low);
    if (movement->kind == KG_MOVEMENT_SINGLE) {
        const double end = scorer->curve[KG_POINTS - 1] - start;

        scorer->direction = end >= 0.0 ? 1.0 : -1.0;
        scorer->range = fabs(end);
    }
    scorer->start_straight = movement->kind == KG_MOVEMENT_HOLD || start - low < STRAIGHT_DEG;
    for (int i = 0; i < KG_POINTS; i++) {
        scorer->curve[i] = scorer->direction * (scorer->curve[i] - start);
    }
    return KG_OK;
}

/* ------------------------------------------------------------------- results */

static double falling(double value, double full, double zero)
{
    return kg_clamp((zero - value) / (zero - full), 0.0, 1.0);
}

/** 1 without an excess, a half at @p scale; always falling, never a sudden edge. */
static double smooth_decay(double excess, double scale)
{
    const double x = excess / scale;

    return 1.0 / (1.0 + x * x);
}

/**
 * Turns the quality 0 .. 1 of the parts into points, applies the check of the body
 * and picks the advice. A quality of NaN leaves the part out.
 */
static void set_points(kg_repetition_t *repetition, const double quality[KG_PART_COUNT],
                       loss_t reason[KG_PART_COUNT], kg_advice_t body)
{
    double all = 0.0;
    double sum = 0.0;
    double scale;
    loss_t worst = { ADVICE_POINTS, { KG_ADVICE_GOOD, 0.0 } };

    for (int p = 0; p < KG_PART_COUNT; p++) {
        all += isnan(quality[p]) ? 0.0 : part_points[p];
    }
    for (int p = 0; p < KG_PART_COUNT; p++) {
        const bool judged = !isnan(quality[p]);

        repetition->possible[p] = judged ? part_points[p] * 100.0 / all : 0.0;
        repetition->points[p] = judged ? repetition->possible[p] * quality[p] : 0.0;
        sum += repetition->points[p];
        reason[p].loss = repetition->possible[p] - repetition->points[p];
        if (reason[p].loss > worst.loss) {
            worst = reason[p];
        }
    }
    repetition->score = sum * repetition->match.factor * repetition->completion;
    if (sum - sum * repetition->match.factor > worst.loss) {
        worst.advice = body;
    }
    if (sum * (1.0 - repetition->completion) > worst.loss
        && reason[KG_PART_TEMPO].advice.kind == KG_ADVICE_HOLD_LONGER) {
        worst.advice = reason[KG_PART_TEMPO].advice;
    }
    if (repetition->match.result == KG_MATCH_OTHER && body.kind == KG_ADVICE_OTHER_MOVEMENT) {
        worst.advice = body;
    }
    if (repetition->match.result == KG_MATCH_NOT_CHECKED) {
        repetition->score = fmin(repetition->score, KG_MOVEMENT_UNCHECKED_LIMIT);
    }
    scale = sum > 0.0 ? repetition->score / sum : 0.0;
    for (int p = 0; p < KG_PART_COUNT; p++) {
        repetition->points[p] *= scale;
    }
    repetition->advice = worst.advice;
}

static unsigned add_repetition(kg_scorer_t *scorer, const kg_repetition_t *repetition)
{
    const kg_advice_kind_t kind = repetition->advice.kind;

    scorer->last = *repetition;
    scorer->repetitions++;
    for (int p = 0; p < KG_PART_COUNT; p++) {
        scorer->sum_points[p] += repetition->points[p];
        scorer->sum_possible[p] += repetition->possible[p];
    }
    scorer->matches[repetition->match.result]++;
    scorer->advice_loss[kind] += 100.0 - repetition->score;
    scorer->advice_value[kind] += repetition->advice.value;
    scorer->advice_count[kind]++;
    scorer->live.progress = 1.0;
    if (scorer->repetitions >= scorer->movement.target_repetitions) {
        scorer->live.phase = KG_SCORER_DONE;
        return KG_EVENT_FINISHED | KG_EVENT_DONE;
    }
    scorer->live.phase = KG_SCORER_READY;
    return KG_EVENT_FINISHED;
}

kg_total_t kg_scorer_total(const kg_scorer_t *scorer)
{
    kg_total_t total;
    double worst = 0.0;

    memset(&total, 0, sizeof(total));
    total.repetitions = scorer->repetitions;
    total.target = scorer->movement.target_repetitions;
    if (scorer->repetitions == 0) {
        return total;
    }
    for (int p = 0; p < KG_PART_COUNT; p++) {
        total.points[p] = scorer->sum_points[p] / total.target;
        total.possible[p] = scorer->sum_possible[p] / scorer->repetitions;
        total.score += total.points[p];
    }
    for (int m = 1; m < 3; m++) {
        if (scorer->matches[m] > scorer->matches[total.match]) {
            total.match = (kg_match_t)m;
        }
    }
    for (int a = KG_ADVICE_GOOD + 1; a < KG_ADVICE_COUNT; a++) {
        if (scorer->advice_loss[a] > worst) {
            worst = scorer->advice_loss[a];
            total.advice.kind = (kg_advice_kind_t)a;
            total.advice.value = scorer->advice_value[a] / scorer->advice_count[a];
        }
    }
    return total;
}

/* ----------------------------------------------------- judging a repetition */

/** The compared part of a repetition, on the grid and on the points of the template. */
typedef struct {
    double from;
    double to;
    double wanted_from;
    double wanted_to;
    double amplitude; /* degrees */
    double return_deg; /* did not come back by this much */
} cut_t;

/** A leg does not come back exactly: both are cut at the same share of their way. */
static cut_t find_cut(const kg_scorer_t *scorer, long end)
{
    const bool single = scorer->movement.kind == KG_MOVEMENT_SINGLE;
    const double limit = KG_LEAVE * scorer->range;
    const long begin = scorer->begin > oldest(scorer) + 5 ? scorer->begin : oldest(scorer) + 5;
    cut_t cut = { 0 };
    double first = 0.0;
    double last = 0.0;

    if (single) {
        for (long g = end - STEPS(0.2); g <= end; g++) {
            cut.amplitude += level_smooth(scorer, g) / (STEPS(0.2) + 1);
        }
    } else {
        for (long g = scorer->entered; g <= end; g++) {
            cut.amplitude = fmax(cut.amplitude, level_smooth(scorer, g));
        }
    }
    /* back from the point where it was certain to the point where it began */
    cut.from = begin;
    first = level_smooth(scorer, begin < end ? begin : end);
    for (long g = scorer->entered; g > begin; g--) {
        const double a = level_smooth(scorer, g - 1);
        const double b = level_smooth(scorer, g);

        if (a < limit) {
            cut.from = b > limit ? g - 1 + (limit - a) / (b - a) : g;
            first = limit;
            break;
        }
    }
    cut.to = end;
    if (single) {
        const double target = (1.0 - KG_LEAVE) * cut.amplitude;

        last = target;
        for (long g = scorer->entered; g < end; g++) {
            const double a = level_smooth(scorer, g);
            const double b = level_smooth(scorer, g + 1);

            if (b >= target) {
                cut.to = a < target ? g + (target - a) / (b - a) : g;
                break;
            }
        }
    } else {
        last = level_smooth(scorer, end);
        if (last > limit) {
            cut.return_deg = last;
        }
        for (long g = end; last <= limit && g > scorer->entered; g--) {
            const double a = level_smooth(scorer, g - 1);
            const double b = level_smooth(scorer, g);

            if (a >= limit) {
                cut.to = a > b ? g - 1 + (a - limit) / (a - b) : g;
                last = limit;
                break;
            }
        }
    }
    if (cut.amplitude > 0.0) {
        first = kg_clamp(first / cut.amplitude, 0.0, 0.9) * scorer->range;
        last = kg_clamp(last / cut.amplitude, 0.0, 0.95) * scorer->range;
    }
    cut.wanted_from = template_crossing(scorer->curve, first, false);
    cut.wanted_to = template_crossing(scorer->curve, last, !single);
    return cut;
}

/** One knee on KG_POINTS points; holes are bridged. False if too much is missing. */
static bool knee_course(const kg_scorer_t *scorer, int side, const cut_t *cut,
                        double out[KG_POINTS])
{
    int known = 0;
    int last = -1;

    if (isnan(scorer->base[side])) {
        return false;
    }
    for (int i = 0; i < KG_POINTS; i++) {
        out[i] = knee_between(scorer, side,
                              kg_mix(cut->from, cut->to, (double)i / (KG_POINTS - 1)));
        known += !isnan(out[i]);
    }
    if (known < MIN_KNOWN * KG_POINTS) {
        return false;
    }
    for (int i = 0; i < KG_POINTS; i++) {
        if (isnan(out[i])) {
            continue;
        }
        for (int k = last + 1; k < i; k++) {
            out[k] = last < 0 ? out[i]
                              : kg_mix(out[last], out[i], (double)(k - last) / (i - last));
        }
        last = i;
    }
    for (int k = last + 1; k < KG_POINTS; k++) {
        out[k] = out[last];
    }
    return true;
}

/** Tolerance factor: did the camera measure the knees, now or for the template? */
static double tolerance_factor(const kg_scorer_t *scorer, const cut_t *cut)
{
    long camera = 0;
    long known = 0;

    for (long g = (long)cut->from; g <= (long)cut->to; g++) {
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (!isnan(look(scorer, g)->knee[s])) {
                known++;
                camera += look(scorer, g)->camera_knee >> s & 1;
            }
        }
    }
    return 2 * camera > known || scorer->movement.knee_source == KG_KNEE_CAMERA ? CAMERA_FACTOR
                                                                               : 1.0;
}

/** Adds one knee's difference to the depth part. */
static void judge_depth(const kg_scorer_t *scorer, double missing, double factor, double *quality,
                        double *lack)
{
    *quality += falling(fabs(missing), DEPTH_FULL_DEG * factor, DEPTH_ZERO_DEG * factor);
    *lack += missing * scorer->direction; /* + = should bend more */
}

static kg_advice_t depth_advice(const kg_scorer_t *scorer, double bend_more, double return_deg)
{
    kg_advice_t advice = { KG_ADVICE_BEND_DEEPER, fabs(bend_more) };

    if (return_deg > fabs(bend_more)) {
        advice.value = return_deg;
        bend_more = -scorer->direction;
        advice.kind = scorer->direction > 0.0 ? KG_ADVICE_STRAIGHTEN : KG_ADVICE_BEND_DEEPER;
    } else if (bend_more < 0.0) {
        advice.kind = scorer->direction > 0.0 ? KG_ADVICE_BEND_LESS : KG_ADVICE_STRAIGHTEN;
    }
    return advice;
}

/** How much more left and right differ than in the template; + = left bends more. */
static double extra_difference(double own, double wanted)
{
    if (own > fmax(wanted, 0.0)) {
        return own - fmax(wanted, 0.0);
    }
    return own < fmin(wanted, 0.0) ? own - fmin(wanted, 0.0) : 0.0;
}

static double judge_symmetry(double extra, double factor, loss_t *reason)
{
    reason->advice.kind = extra < 0.0 ? KG_ADVICE_LEFT_MORE : KG_ADVICE_RIGHT_MORE;
    reason->advice.value = fabs(extra);
    return falling(fabs(extra), SYMMETRY_FULL_DEG * factor, SYMMETRY_ZERO_DEG * factor);
}

/** How the camera sees the start pose turned, against @p wanted; 0 if not known. */
static double tilt(const kg_scorer_t *scorer, int channel, double wanted)
{
    const double base = scorer->body_base[channel];

    return isnan(base) || isnan(wanted) ? 0.0
                                        : kg_clamp(base - wanted, -MAX_TILT_DEG, MAX_TILT_DEG);
}

/** Remembers the body in the start pose as soon as the camera sees it. */
static void take_body_base(kg_scorer_t *scorer, long g)
{
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        if (isnan(scorer->body_base[c])) {
            scorer->body_base[c] = body_smooth(scorer, c, g);
        }
    }
}

/** The body at the moments that belong together. */
static kg_match_report_t check_body(const kg_scorer_t *scorer, const cut_t *cut,
                                    const int partner[KG_POINTS], kg_advice_t *advice)
{
    /* Half a squat is still a squat: the template is scaled to the depth reached. */
    const double depth = kg_clamp(cut->amplitude / scorer->range, 0.3, 1.3);
    const kg_movement_t *movement = &scorer->movement;
    double own[KG_POINTS][KG_SCORER_BODY];
    double wanted[KG_POINTS][KG_SCORER_BODY];
    double start[KG_SCORER_BODY];
    kg_match_report_t best = { 0 };
    long seen = 0;
    long steps = 0;

    kg_match_channels(&movement->pose[0], movement->leg_seen, start);
    for (int i = 0; i < KG_POINTS; i++) {
        const double at = kg_mix(cut->wanted_from, cut->wanted_to, (double)i / (KG_POINTS - 1));
        const kg_side_angles_t pose = kg_movement_pose_at(movement, at / (KG_POINTS - 1));

        kg_match_channels(&pose, movement->leg_seen, wanted[i]);
        for (int c = 0; c < KG_SCORER_BODY; c++) {
            wanted[i][c] = start[c] + (wanted[i][c] - start[c]) * depth;
        }
    }
    for (long g = (long)cut->from; g <= (long)cut->to; g++) {
        steps++;
        seen += look(scorer, g)->body_seen;
    }
    /* The camera lags behind the encoders, now and in the recording: the best delay counts. */
    for (long delay = -STEPS(MAX_DELAY_S); delay <= STEPS(MAX_DELAY_S); delay += 2) {
        kg_match_report_t report;
        kg_advice_t what;

        for (int i = 0; i < KG_POINTS; i++) {
            const long g = lround(kg_mix(cut->from, cut->to,
                                         (double)partner[i] / (KG_POINTS - 1))) + delay;

            for (int c = 0; c < KG_SCORER_BODY; c++) {
                own[i][c] = g < oldest(scorer) || g >= scorer->steps
                                ? NAN : body_smooth(scorer, c, g) - tilt(scorer, c, start[c]);
            }
        }
        report = kg_match_body(movement, own, wanted, KG_POINTS, (double)seen / steps, &what);
        report.delay_s = delay * KG_STEP_S;
        if (delay == -STEPS(MAX_DELAY_S)
            || (report.result != KG_MATCH_NOT_CHECKED
                && (best.result == KG_MATCH_NOT_CHECKED || report.factor > best.factor
                    || (report.factor == best.factor && report.trunk_deg < best.trunk_deg)))) {
            best = report;
            *advice = what;
        }
    }
    return best;
}

/** Judges begin .. end; false if there is too little to judge. */
static bool judge(kg_scorer_t *scorer, long end, kg_repetition_t *out)
{
    const kg_movement_t *movement = &scorer->movement;
    const cut_t cut = find_cut(scorer, end);
    const double factor = tolerance_factor(scorer, &cut);
    const double shape_scale = kg_clamp(0.045 * scorer->range, 2.0, 6.0) * factor;
    const double wanted_s = (cut.wanted_to - cut.wanted_from) / (KG_POINTS - 1)
                            * movement->duration_s;
    double quality[KG_PART_COUNT] = { 0.0, 0.0, 0.0, NAN };
    loss_t reason[KG_PART_COUNT] = { { 0 } };
    double own_mean[KG_POINTS] = { 0 };
    double wanted_mean[KG_POINTS] = { 0 };
    const double no_tolerance[KG_POINTS] = { 0 };
    int partner[KG_POINTS];
    double wanted_reach[2] = { NAN, NAN };
    double excess = 0.0;
    double bend_more = 0.0;
    double ratio;
    kg_advice_t body;
    int knees = 0;

    memset(out, 0, sizeof(*out));
    out->completion = 1.0;
    out->duration_s = (cut.to - cut.from) * KG_STEP_S;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double rest = movement->rest_deg[s];
        double own[KG_POINTS];
        double wanted[KG_POINTS];
        double tolerance[KG_POINTS];
        double reach;
        double way;
        double wanted_way;
        double gain = 1.0;
        double missing;

        out->reached_deg[s] = NAN;
        if (!kg_movement_measures(movement, (kg_side_t)s)
            || !knee_course(scorer, s, &cut, own)) {
            continue;
        }
        knees++;
        wanted_reach[s] = movement->kind == KG_MOVEMENT_SINGLE
                              ? movement->pose[KG_POINTS - 1].knee[s]
                              : furthest_knee(movement, s);
        wanted_way = wanted_reach[s] - rest;
        way = 0.0;
        if (movement->kind == KG_MOVEMENT_SINGLE) {
            int count = 0;

            for (long g = end - STEPS(0.2); g <= end; g++) {
                const double knee = knee_smooth(scorer, s, g);

                if (!isnan(knee)) {
                    way += knee - scorer->base[s];
                    count++;
                }
            }
            way = count > 0 ? way / count : own[KG_POINTS - 1] - scorer->base[s];
        } else {
            for (int i = 0; i < KG_POINTS; i++) { /* the furthest in the same direction */
                const double away = own[i] - scorer->base[s];

                way = wanted_way >= 0.0 ? fmax(way, away) : fmin(way, away);
            }
        }
        reach = scorer->base[s] + way - scorer->live.zero_deg[s];
        out->reached_deg[s] = reach;

        /* depth */
        missing = (wanted_reach[s] - reach) * scorer->direction;
        if (!scorer->start_straight) {
            const double start = (rest - scorer->base[s]) * scorer->direction;

            missing = fabs(start) > fabs(missing) ? -start : missing;
        }
        if (cut.return_deg > fabs(missing)) {
            double ignored = 0.0;

            judge_depth(scorer, cut.return_deg, factor, &quality[KG_PART_DEPTH], &ignored);
            bend_more += missing * scorer->direction;
        } else {
            judge_depth(scorer, missing, factor, &quality[KG_PART_DEPTH], &bend_more);
        }

        /* shape: the same way as the template, then the distance */
        if (fabs(wanted_way) >= STRAIGHT_DEG) {
            gain = fabs(way) > 0.0 ? kg_clamp(wanted_way / way, 0.2, 2.5) : 2.5;
        }
        for (int i = 0; i < KG_POINTS; i++) {
            const double at = kg_mix(cut.wanted_from, cut.wanted_to, (double)i / (KG_POINTS - 1));

            wanted[i] = kg_movement_pose_at(movement, at / (KG_POINTS - 1)).knee[s];
            tolerance[i] = factor * kg_curve_at(movement->tolerance_deg[s], KG_POINTS, at);
            own[i] = rest + (own[i] - scorer->base[s]) * gain;
            own_mean[i] += own[i];
            wanted_mean[i] += wanted[i];
        }
        excess += kg_compare_curves(own, wanted, tolerance, NULL);
    }
    if (knees == 0) {
        return false;
    }
    excess /= knees;
    bend_more /= knees;
    quality[KG_PART_SHAPE] = smooth_decay(excess, shape_scale);
    reason[KG_PART_SHAPE].advice = (kg_advice_t){ KG_ADVICE_FOLLOW_FIGURE, excess };
    quality[KG_PART_DEPTH] /= knees;
    reason[KG_PART_DEPTH].advice = depth_advice(scorer, bend_more, cut.return_deg);
    ratio = out->duration_s / wanted_s;
    quality[KG_PART_TEMPO] = falling(fabs(ratio - 1.0), TEMPO_FULL, TEMPO_ZERO);
    reason[KG_PART_TEMPO].advice.kind = ratio < 1.0 ? KG_ADVICE_SLOWER : KG_ADVICE_FASTER;
    reason[KG_PART_TEMPO].advice.value = fabs(wanted_s - out->duration_s);
    if (knees == 2) {
        const double extra = extra_difference(out->reached_deg[KG_LEFT]
                                                  - out->reached_deg[KG_RIGHT],
                                              wanted_reach[KG_LEFT] - wanted_reach[KG_RIGHT]);

        quality[KG_PART_SYMMETRY] = judge_symmetry(extra, factor, &reason[KG_PART_SYMMETRY]);
    }
    for (int i = 0; i < KG_POINTS; i++) {
        own_mean[i] /= knees;
        wanted_mean[i] /= knees;
    }
    kg_compare_curves(own_mean, wanted_mean, no_tolerance, partner);
    out->match = check_body(scorer, &cut, partner, &body);
    set_points(out, quality, reason, body);
    return true;
}

/* ------------------------------------------------------------ repetitions */

static unsigned drop(kg_scorer_t *scorer, kg_advice_kind_t kind, double value)
{
    scorer->live.phase = KG_SCORER_READY;
    scorer->live.progress = 0.0;
    scorer->live.elapsed_s = NAN;
    scorer->live.advice = (kg_advice_t){ kind, value };
    scorer->reached_at = -1;
    return KG_EVENT_DROPPED;
}

static unsigned start_repetition(kg_scorer_t *scorer, long g, double level)
{
    scorer->entered = g;
    scorer->peak = scorer->valley = level;
    scorer->peak_at = scorer->valley_at = g;
    scorer->reached_at = -1;
    scorer->armed = false;
    scorer->live.phase = KG_SCORER_MOVING;
    scorer->live.progress = 0.0;
    scorer->live.advice = (kg_advice_t){ KG_ADVICE_GOOD, 0.0 };
    return KG_EVENT_STARTED;
}

static unsigned end_repetition(kg_scorer_t *scorer, long end)
{
    const bool single = scorer->movement.kind == KG_MOVEMENT_SINGLE;
    kg_repetition_t repetition;
    unsigned events;

    scorer->live.elapsed_s = NAN;
    if (scorer->peak * scorer->range < KG_MIN_RANGE_DEG) {
        scorer->live.phase = KG_SCORER_READY; /* a twitch, not a repetition */
        scorer->live.progress = 0.0;
        return 0;
    }
    if (!judge(scorer, end, &repetition)) {
        return drop(scorer, KG_ADVICE_NO_DATA, 0.0);
    }
    if (repetition.duration_s < (single ? 0.5 : 1.0) * KG_MIN_REPETITION_S) {
        return drop(scorer, KG_ADVICE_SLOWER, KG_MIN_REPETITION_S - repetition.duration_s);
    }
    events = add_repetition(scorer, &repetition);
    scorer->begin = end;
    return events;
}

/** Between two repetitions; true if one begins. */
static bool enters(kg_scorer_t *scorer, long g, double level)
{
    if (level < KG_LEAVE) {
        scorer->armed = true;
        if (level < 0.5 * KG_LEAVE) {
            scorer->begin = g; /* the last time near the start pose */
            take_body_base(scorer, g);
        }
    }
    return scorer->armed && level > KG_ENTER;
}

static unsigned step_cyclic(kg_scorer_t *scorer, long g, double level)
{
    unsigned events = 0;

    if (scorer->live.phase != KG_SCORER_MOVING) {
        return enters(scorer, g, level) ? start_repetition(scorer, g, level) : 0;
    }
    if (level > scorer->peak) {
        scorer->peak = scorer->valley = level;
        scorer->peak_at = scorer->valley_at = g;
    } else if (level < scorer->valley) {
        scorer->valley = level;
        scorer->valley_at = g;
    }
    if (level < KG_LEAVE) {
        events = end_repetition(scorer, g);
        scorer->armed = true;
        return events;
    }
    if (scorer->valley < SPLIT_LEVEL * scorer->peak
        && level > scorer->valley + kg_split_rise(scorer->peak)) {
        const long turn = scorer->valley_at; /* the next one began without coming back */

        events = end_repetition(scorer, turn);
        if (scorer->live.phase == KG_SCORER_DONE) {
            return events;
        }
        scorer->begin = turn;
        return events | start_repetition(scorer, g, level);
    }
    if (level > scorer->peak - 0.1) {
        scorer->live.progress = fmax(scorer->live.progress, 0.5 * kg_clamp(level, 0.0, 1.0));
    } else {
        scorer->live.progress = fmax(scorer->live.progress, 1.0 - 0.5 * level / scorer->peak);
    }
    return 0;
}

/** Spread of the level over the last steps, degrees; NaN with a hole in it. */
static double level_spread(const kg_scorer_t *scorer, long g, long steps)
{
    double low = INFINITY;
    double high = -INFINITY;

    for (long i = g - steps + 1; i <= g; i++) {
        const double level = i >= oldest(scorer) ? level_smooth(scorer, i) : NAN;

        if (isnan(level)) {
            return NAN;
        }
        low = fmin(low, level);
        high = fmax(high, level);
    }
    return high - low;
}

static unsigned step_single(kg_scorer_t *scorer, long g, double level)
{
    const double near_end = 1.0 - KG_LEAVE;
    unsigned events;

    if (scorer->live.phase != KG_SCORER_MOVING) {
        return enters(scorer, g, level) ? start_repetition(scorer, g, level) : 0;
    }
    if (level > scorer->peak) {
        scorer->peak = level;
        scorer->peak_at = g;
    }
    scorer->live.progress = fmax(scorer->live.progress, kg_clamp(level, 0.0, 1.0));
    if (level >= near_end && scorer->reached_at < 0) {
        scorer->reached_at = g;
    }
    if (scorer->reached_at < 0) {
        if (level < KG_LEAVE) { /* went back */
            scorer->live.phase = KG_SCORER_READY;
            scorer->live.progress = 0.0;
            scorer->live.elapsed_s = NAN;
            scorer->armed = true;
            return 0;
        }
        if (level < 0.35 || !(level_spread(scorer, g, STEPS(1.0)) < STILL_DEG)) {
            return 0;
        }
        events = end_repetition(scorer, g); /* stopped on the way */
    } else if (level < scorer->peak - 0.1) {
        events = end_repetition(scorer, scorer->peak_at);
    } else if (level_spread(scorer, g, STEPS(0.4)) < 2.0
               || g - scorer->reached_at >= STEPS(1.5)) {
        events = end_repetition(scorer, g);
    } else {
        return 0;
    }
    scorer->armed = false; /* has to go back to the start first */
    return events;
}

/* ------------------------------------------------------------------- a pose */

/** Distance of the knees from the kept pose; false if nothing is known. */
static bool hold_distance(const kg_scorer_t *scorer, long g, double *mean, bool *in_band)
{
    const kg_scorer_step_t *step = look(scorer, g);
    int known = 0;

    *mean = 0.0;
    *in_band = true;
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double knee = knee_smooth(scorer, s, g) - scorer->live.zero_deg[s];
        const double away = knee - scorer->movement.pose[0].knee[s];
        const bool camera = (step->camera_knee >> s & 1) != 0
                            || scorer->movement.knee_source == KG_KNEE_CAMERA;

        if (isnan(away)) {
            continue;
        }
        known++;
        *mean += away;
        if (fabs(away) > scorer->movement.tolerance_deg[s][0] * (camera ? CAMERA_FACTOR : 1.0)) {
            *in_band = false;
        }
    }
    if (known > 0) {
        *mean /= known;
    }
    *in_band = *in_band && known > 0;
    return known > 0;
}

static void hold_add(kg_scorer_t *scorer, long g)
{
    kg_scorer_hold_t *hold = &scorer->hold;
    const kg_scorer_step_t *step = look(scorer, g);
    double mean;
    bool in_band;

    if (hold_distance(scorer, g, &mean, &in_band)) {
        hold->steps++;
        hold->inside += in_band;
        hold->camera += step->camera_knee != 0;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double knee = knee_smooth(scorer, s, g) - scorer->live.zero_deg[s];

        if (!isnan(knee)) {
            const double delta = knee - hold->mean[s];

            hold->count[s]++;
            hold->mean[s] += delta / hold->count[s];
            hold->squares[s] += delta * (knee - hold->mean[s]);
        }
    }
    hold->body_seen += step->body_seen;
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        if (!isnan(step->body[c])) {
            hold->body[c] += step->body[c];
            hold->body_count[c]++;
        }
    }
}

static unsigned end_hold(kg_scorer_t *scorer)
{
    const kg_scorer_hold_t *hold = &scorer->hold;
    const kg_movement_t *movement = &scorer->movement;
    const double target = movement->target_hold_s;
    const double near_s = hold->steps * KG_STEP_S;
    const double factor = 2 * hold->camera > hold->steps
                                  || movement->knee_source == KG_KNEE_CAMERA
                              ? CAMERA_FACTOR : 1.0;
    double quality[KG_PART_COUNT] = { 0.0, 0.0, 0.0, NAN };
    loss_t reason[KG_PART_COUNT] = { { 0 } };
    double own[1][KG_SCORER_BODY];
    double wanted[1][KG_SCORER_BODY];
    double unrest = 0.0;
    double excess = 0.0;
    double bend_more = 0.0;
    kg_repetition_t repetition;
    kg_advice_t body;
    int knees = 0;

    scorer->armed = false;
    scorer->live.elapsed_s = NAN;
    if (near_s < HOLD_MIN_S) {
        scorer->live.phase = KG_SCORER_READY;
        scorer->live.progress = scorer->live.hold_s = 0.0;
        return 0;
    }
    memset(&repetition, 0, sizeof(repetition));
    repetition.duration_s = near_s;
    repetition.hold_s = hold->inside * KG_STEP_S;
    repetition.completion = fmin(1.0, near_s / target);
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double band = movement->tolerance_deg[s][0] * factor;
        double sd;

        repetition.reached_deg[s] = NAN;
        if (hold->count[s] < MIN_KNOWN * hold->steps) {
            continue;
        }
        knees++;
        sd = sqrt(hold->squares[s] / hold->count[s]);
        repetition.reached_deg[s] = hold->mean[s];
        unrest += sd;
        excess += fmax(0.0, sd - 0.4 * band);
        judge_depth(scorer, (movement->pose[0].knee[s] - hold->mean[s]) * scorer->direction,
                    factor, &quality[KG_PART_DEPTH], &bend_more);
    }
    if (knees == 0) {
        return drop(scorer, KG_ADVICE_NO_DATA, 0.0);
    }
    quality[KG_PART_SHAPE] = smooth_decay(excess / knees, 4.0 * factor);
    reason[KG_PART_SHAPE].advice = (kg_advice_t){ KG_ADVICE_KEEP_STILL, unrest / knees };
    quality[KG_PART_DEPTH] /= knees;
    bend_more /= knees;
    reason[KG_PART_DEPTH].advice = (kg_advice_t){
        bend_more >= 0.0 ? KG_ADVICE_BEND_DEEPER : KG_ADVICE_BEND_LESS, fabs(bend_more)
    };
    quality[KG_PART_TEMPO] = falling(1.0 - repetition.hold_s / target, TEMPO_FULL, TEMPO_ZERO);
    reason[KG_PART_TEMPO].advice = (kg_advice_t){ KG_ADVICE_HOLD_LONGER,
                                                  fmax(0.0, target - repetition.hold_s) };
    if (knees == 2) {
        const double extra = extra_difference(
            hold->mean[KG_LEFT] - hold->mean[KG_RIGHT],
            movement->pose[0].knee[KG_LEFT] - movement->pose[0].knee[KG_RIGHT]);

        quality[KG_PART_SYMMETRY] = judge_symmetry(extra, factor, &reason[KG_PART_SYMMETRY]);
    }
    kg_match_channels(&movement->pose[0], movement->leg_seen, wanted[0]);
    for (int c = 0; c < KG_SCORER_BODY; c++) {
        own[0][c] = 2 * hold->body_count[c] >= hold->steps && hold->body_count[c] > 0
                        ? hold->body[c] / hold->body_count[c] - tilt(scorer, c, 0.0) : NAN;
    }
    repetition.match = kg_match_body(movement, own, wanted, 1,
                                     fmin(1.0, (double)hold->body_seen / hold->steps), &body);
    set_points(&repetition, quality, reason, body);
    return add_repetition(scorer, &repetition);
}

/** Adds the steps of the pose up to @p last that were not added yet. */
static void add_hold_steps(kg_scorer_t *scorer, long last)
{
    long next = scorer->valley_at > scorer->entered ? scorer->valley_at : scorer->entered;

    for (; next <= last; next++) {
        hold_add(scorer, next);
    }
    scorer->valley_at = next;
}

/**
 * Steps are added half a second late, so that the way out of the pose does not count
 * as unrest.
 */
static unsigned step_hold(kg_scorer_t *scorer, long g)
{
    const double target = scorer->movement.target_hold_s;
    double mean;
    bool in_band;
    const bool known = hold_distance(scorer, g, &mean, &in_band);
    const bool near = known && fabs(mean) <= HOLD_NEAR_DEG;

    if (scorer->live.phase != KG_SCORER_MOVING) {
        scorer->armed = scorer->armed || (known && !near);
        scorer->outside = near ? scorer->outside + 1 : 0; /* here: steps near the pose */
        if (!scorer->armed || !near
            || !(scorer->outside >= STEPS(0.4)
                 && (in_band || level_spread(scorer, g, STEPS(0.4)) < 2.0 * STILL_DEG))) {
            return 0;
        }
        memset(&scorer->hold, 0, sizeof(scorer->hold));
        scorer->entered = g;
        scorer->outside = 0;
        scorer->live.phase = KG_SCORER_MOVING;
        scorer->live.progress = scorer->live.hold_s = 0.0;
        scorer->live.advice = (kg_advice_t){ KG_ADVICE_GOOD, 0.0 };
        return KG_EVENT_STARTED;
    }
    scorer->outside = near ? 0 : scorer->outside + 1;
    if (scorer->outside >= STEPS(HOLD_LEAVE_S)) {
        return end_hold(scorer);
    }
    if (g - STEPS(HOLD_LEAVE_S) >= scorer->entered && scorer->outside == 0) {
        add_hold_steps(scorer, g - STEPS(HOLD_LEAVE_S));
    }
    scorer->live.hold_s = scorer->hold.inside * KG_STEP_S;
    scorer->live.progress = kg_clamp(scorer->live.hold_s / target, 0.0, 1.0);
    if (known && !in_band) {
        scorer->live.advice = (kg_advice_t){ mean < 0.0 ? KG_ADVICE_BEND_DEEPER
                                                        : KG_ADVICE_BEND_LESS, fabs(mean) };
    } else {
        scorer->live.advice = (kg_advice_t){ KG_ADVICE_GOOD, 0.0 };
    }
    if (scorer->live.hold_s >= target || scorer->hold.steps * KG_STEP_S >= 1.5 * target) {
        return end_hold(scorer);
    }
    return 0;
}

/* --------------------------------------------------------------- start pose */

static double angle_from(double value, double target)
{
    return isnan(target) ? INFINITY : fabs(value - target);
}

/** Median of a knee over the steps up to @p g, if it was known and still; else NaN. */
static double still_angle(const kg_scorer_t *scorer, int side, long g, long steps)
{
    double value[STEPS(0.4)];
    const double limit = STILL_DEG
                         * ((look(scorer, g)->camera_knee >> side & 1) != 0 ? CAMERA_FACTOR : 1.0);
    double low = INFINITY;
    double high = -INFINITY;

    for (long i = 0; i < steps; i++) {
        value[i] = look(scorer, g - i)->knee[side];
        if (isnan(value[i])) {
            return NAN;
        }
        low = fmin(low, value[i]);
        high = fmax(high, value[i]);
    }
    return high - low < limit ? kg_median(value, (int)steps) : NAN;
}

/** The value nearest to the rest angle in the last second; for people who start at once. */
static double nearest_angle(const kg_scorer_t *scorer, int side, long g, long *at)
{
    const double rest = scorer->movement.rest_deg[side];
    double nearest = NAN;
    int known = 0;

    for (long i = g - STEPS(1.0) + 1; i <= g; i++) {
        const double knee = i >= 0 ? knee_smooth(scorer, side, i) : NAN;

        if (!isnan(knee)) {
            known++;
            if (isnan(nearest) || fabs(knee - rest) < fabs(nearest - rest)) {
                nearest = knee;
                *at = i;
            }
        }
    }
    return known >= MIN_KNOWN * STEPS(1.0) ? nearest : NAN;
}

static void accept_start(kg_scorer_t *scorer, const double knee[2])
{
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        const double rest = scorer->movement.rest_deg[s];
        const double pose = scorer->movement.pose[0].knee[s];
        double zero = 0.0;

        if (isnan(knee[s])) {
            continue;
        }
        if (scorer->start_straight && angle_from(knee[s], rest) <= ZERO_LIMIT_DEG
            && (scorer->movement.kind != KG_MOVEMENT_HOLD
                || angle_from(knee[s], rest) < fabs(knee[s] - pose))) {
            zero = knee[s] - rest;
        }
        scorer->base[s] = knee[s];
        scorer->live.zero_deg[s] = zero;
        if (fabs(zero) > KG_ZERO_DOUBTFUL_DEG) {
            scorer->live.zero_doubtful = true;
        }
    }
}

/** Looks for the start pose; returns the step from which it goes on, or -1. */
static long find_start(kg_scorer_t *scorer, long g)
{
    const bool hold = scorer->movement.kind == KG_MOVEMENT_HOLD;
    const long window = STEPS(0.4);
    const long waited = g - scorer->waiting_since + 1;
    double knee[2] = { NAN, NAN };
    double off = 0.0;
    long start = g - window + 1;
    bool missing = false;
    bool any = false;

    if (isnan(look(scorer, g)->knee[KG_LEFT]) && isnan(look(scorer, g)->knee[KG_RIGHT])) {
        if (++scorer->unknown > STEPS(KG_MAX_GAP_S)) {
            scorer->live.advice = (kg_advice_t){ KG_ADVICE_NO_DATA, 0.0 };
            scorer->waiting_since = g + 1;
        }
        return -1;
    }
    scorer->unknown = 0;
    if (waited < window) {
        return -1;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (!kg_movement_measures(&scorer->movement, (kg_side_t)s)) {
            continue;
        }
        knee[s] = still_angle(scorer, s, g, window);
        missing = missing || isnan(knee[s]);
        any = any || !isnan(knee[s]);
    }
    if (missing && waited < STEPS(1.0)) {
        return -1;
    }
    if (missing && !hold) { /* a knee is not measured, or the person already moves */
        long at = g;

        any = false;
        start = g;
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (!kg_movement_measures(&scorer->movement, (kg_side_t)s) || !isnan(knee[s])) {
                any = any || !isnan(knee[s]);
                continue;
            }
            knee[s] = nearest_angle(scorer, s, g, &at);
            if (isnan(knee[s])) {
                continue;
            }
            if (angle_from(knee[s], scorer->movement.rest_deg[s]) > SURE_START_DEG) {
                scorer->live.advice.value = angle_from(knee[s], scorer->movement.rest_deg[s]);
                scorer->live.advice.kind = scorer->live.advice.value > ZERO_LIMIT_DEG
                                               ? KG_ADVICE_GO_TO_START : KG_ADVICE_STAND_STILL;
                return -1;
            }
            any = true;
            start = at < start ? at : start;
        }
    }
    if (hold) { /* the way into the pose is free */
        bool standing = true;

        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            standing = standing && !(fabs(knee[s]) > ZERO_LIMIT_DEG);
        }
        if (standing) {
            take_body_base(scorer, g);
        }
        for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
            if (isnan(knee[s]) && kg_movement_measures(&scorer->movement, (kg_side_t)s)) {
                scorer->base[s] = 0.0;
            }
        }
        accept_start(scorer, knee);
        return start;
    }
    if (!any) {
        return -1;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        if (!isnan(knee[s])) {
            off = fmax(off, angle_from(knee[s], scorer->movement.rest_deg[s]));
        }
    }
    if (off > ZERO_LIMIT_DEG) {
        scorer->live.advice = (kg_advice_t){ KG_ADVICE_GO_TO_START, off };
        return -1;
    }
    accept_start(scorer, knee);
    return start;
}

/** A knee that was not seen at the start: take its angle at the next still moment. */
static void find_late_knee(kg_scorer_t *scorer, long g)
{
    if (g < STEPS(0.4) || scorer->movement.kind == KG_MOVEMENT_HOLD) {
        return;
    }
    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        double knee[2] = { NAN, NAN };

        if (kg_movement_measures(&scorer->movement, (kg_side_t)s) && isnan(scorer->base[s])) {
            knee[s] = still_angle(scorer, s, g, STEPS(0.4));
            if (angle_from(knee[s], scorer->movement.rest_deg[s]) <= ZERO_LIMIT_DEG) {
                accept_start(scorer, knee);
            }
        }
    }
}

/* --------------------------------------------------------------------- steps */

static unsigned moving_step(kg_scorer_t *scorer, long g)
{
    double level;

    if (scorer->live.phase == KG_SCORER_DONE) {
        return 0;
    }
    level = level_of(scorer, look(scorer, g)->knee);
    if (isnan(level)) {
        if (++scorer->unknown <= STEPS(KG_MAX_GAP_S)) {
            return 0;
        }
        scorer->live.advice = (kg_advice_t){ KG_ADVICE_NO_DATA, 0.0 };
        if (scorer->movement.kind == KG_MOVEMENT_HOLD) {
            return scorer->live.phase == KG_SCORER_MOVING ? step_hold(scorer, g) : 0;
        }
        scorer->armed = false;
        return scorer->live.phase == KG_SCORER_MOVING ? drop(scorer, KG_ADVICE_NO_DATA, 0.0) : 0;
    }
    if (scorer->unknown > 0) {
        if (scorer->live.advice.kind == KG_ADVICE_NO_DATA && scorer->unknown > STEPS(KG_MAX_GAP_S)
            && scorer->live.phase != KG_SCORER_MOVING) {
            scorer->live.advice = (kg_advice_t){ KG_ADVICE_GOOD, 0.0 };
        }
        scorer->smooth = level;
        scorer->unknown = 0;
    }
    if (scorer->movement.kind == KG_MOVEMENT_HOLD) {
        return step_hold(scorer, g);
    }
    if (scorer->live.phase == KG_SCORER_READY) {
        find_late_knee(scorer, g);
    }
    scorer->smooth += (level - scorer->smooth) * (1.0 - exp(-KG_STEP_S / SMOOTH_S));
    level = scorer->smooth / scorer->range;
    if (scorer->live.phase == KG_SCORER_MOVING
        && (g - scorer->entered) * KG_STEP_S > KG_MAX_REPETITION_S) {
        scorer->armed = false;
        return drop(scorer, KG_ADVICE_FASTER,
                    KG_MAX_REPETITION_S - scorer->movement.duration_s);
    }
    return scorer->movement.kind == KG_MOVEMENT_SINGLE ? step_single(scorer, g, level)
                                                       : step_cyclic(scorer, g, level);
}

static unsigned step(kg_scorer_t *scorer, long g)
{
    unsigned events = KG_EVENT_READY;
    long start;

    if (scorer->live.phase != KG_SCORER_WAITING) {
        return moving_step(scorer, g);
    }
    start = find_start(scorer, g);
    if (start < 0) {
        return 0;
    }
    scorer->live.phase = KG_SCORER_READY;
    scorer->live.advice = (kg_advice_t){ KG_ADVICE_GOOD, 0.0 };
    scorer->unknown = 0;
    scorer->begin = start;
    scorer->armed = true;
    if (scorer->movement.kind != KG_MOVEMENT_HOLD) {
        take_body_base(scorer, start + STEPS(0.1) < g ? start + STEPS(0.1) : g);
    }
    scorer->smooth = level_of(scorer, look(scorer, start)->knee);
    if (isnan(scorer->smooth)) {
        scorer->smooth = 0.0;
    }
    for (long i = start + 1; i <= g; i++) {
        events |= moving_step(scorer, i);
    }
    return events;
}

static void update_live(kg_scorer_t *scorer, const kg_movement_sample_t *sample)
{
    kg_scorer_live_t *live = &scorer->live;

    for (int s = KG_LEFT; s <= KG_RIGHT; s++) {
        live->knee_deg[s] = isfinite(sample->knee_deg[s]) ? sample->knee_deg[s] - live->zero_deg[s]
                                                          : NAN;
    }
    if (live->phase == KG_SCORER_MOVING) {
        const double entered = scorer->origin + scorer->entered * KG_STEP_S;
        const double offset = scorer->movement.kind == KG_MOVEMENT_HOLD
                                  ? 0.0
                                  : template_crossing(scorer->curve, KG_ENTER * scorer->range,
                                                      false)
                                        / (KG_POINTS - 1) * scorer->movement.duration_s;

        live->elapsed_s = offset + sample->t - entered;
    }
}

unsigned kg_scorer_push(kg_scorer_t *scorer, const kg_movement_sample_t *sample)
{
    unsigned events = 0;
    bool bridged;
    long steps;
    long first = scorer->steps;

    if (scorer->live.phase == KG_SCORER_DONE || !isfinite(sample->t)
        || (scorer->steps > 0 && !(sample->t > scorer->last_t))) {
        return 0;
    }
    if (scorer->steps == 0) {
        scorer->origin = sample->t;
    } else if (sample->t - scorer->last_t > 1.0) {
        /* a long pause of the data counts as a hole of one second */
        for (int i = 0; i < STEPS(1.0); i++) {
            clear_step(step_at(scorer, scorer->steps));
            scorer->steps++;
        }
        scorer->origin = sample->t - scorer->steps * KG_STEP_S;
    }
    /* a longer gap is not filled by fill_body(): nobody was seen in it */
    bridged = scorer->steps > 0 && sample->t - scorer->last_t <= MAX_BODY_GAP_S;
    scorer->last_t = sample->t;
    steps = (long)floor((sample->t - scorer->origin) / KG_STEP_S + 1e-6) + 1;
    for (; scorer->steps < steps; scorer->steps++) {
        kg_scorer_step_t *next = step_at(scorer, scorer->steps);

        clear_step(next);
        next->body_seen = (bridged || scorer->steps == steps - 1) && sample->pose_from_camera
                          && kg_pose_is_finite(&sample->pose);
    }
    fill_knee(scorer, KG_LEFT, sample);
    fill_knee(scorer, KG_RIGHT, sample);
    fill_body(scorer, sample);
    for (long g = first; g < scorer->steps; g++) {
        events |= step(scorer, g);
    }
    update_live(scorer, sample);
    return events;
}

unsigned kg_scorer_finish(kg_scorer_t *scorer)
{
    if (scorer->live.phase != KG_SCORER_MOVING) {
        return 0;
    }
    if (scorer->movement.kind == KG_MOVEMENT_HOLD) {
        if (scorer->outside == 0) { /* stopped in the pose: the last half second counts */
            add_hold_steps(scorer, scorer->steps - 1);
        }
        return end_hold(scorer);
    }
    if (scorer->movement.kind == KG_MOVEMENT_SINGLE && scorer->reached_at >= 0) {
        return end_repetition(scorer, scorer->steps - 1);
    }
    scorer->live.phase = KG_SCORER_READY;
    scorer->live.progress = 0.0;
    scorer->live.elapsed_s = NAN;
    return 0;
}
