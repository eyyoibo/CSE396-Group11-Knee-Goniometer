/**
 * @file kg_mobile_movement.c
 * @brief Movements and scores, as the phone app calls them (see kg_mobile.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_mobile.h"

#include <string.h>

static void read_sample(const double *in, double t, kg_movement_sample_t *out)
{
    memset(out, 0, sizeof(*out));
    out->t = t;
    for (int side = 0; side < 2; side++) {
        out->knee_deg[side] = in[KG_MOBILE_SAMPLE_LEFT_KNEE + side];
        out->knee_source[side] = (kg_knee_source_t)in[KG_MOBILE_SAMPLE_LEFT_SOURCE + side];
        out->leg_seen[side] = in[KG_MOBILE_SAMPLE_LEFT_SEEN + side] != 0.0;
    }
    out->pose_from_camera = in[KG_MOBILE_SAMPLE_FROM_CAMERA] != 0.0;
    memcpy(&out->pose, in + KG_MOBILE_SAMPLE_ANGLES, sizeof(out->pose));
}

/** The next of several texts that end with a NUL each; NULL if there is none. */
static const char *next_text(const uint8_t **at, const uint8_t *end)
{
    const uint8_t *text = *at;
    const uint8_t *stop = text < end ? memchr(text, 0, (size_t)(end - text)) : NULL;

    if (stop == NULL) {
        return NULL;
    }
    *at = stop + 1;
    return (const char *)text;
}

/* ----------------------------------------------------------------- template */

void kg_mobile_movement_example(kg_mobile_movement_t *movement)
{
    kg_movement_example(&movement->movement);
}

int kg_mobile_movement_read(kg_mobile_movement_t *movement, const uint8_t *text, int length)
{
    return length > 0 ? kg_movement_read((const char *)text, (size_t)length, &movement->movement)
                      : KG_ERR_FORMAT;
}

int kg_mobile_movement_write(const kg_mobile_movement_t *movement, uint8_t *out, int capacity)
{
    size_t length = 0;
    const kg_status_t status = kg_movement_write(&movement->movement, (char *)out,
                                                 capacity > 0 ? (size_t)capacity : 0, &length);

    return status == KG_OK ? (int)length : status;
}

void kg_mobile_movement_info(const kg_mobile_movement_t *movement, double *out)
{
    const kg_movement_t *m = &movement->movement;

    out[KG_MOBILE_INFO_KIND] = m->kind;
    out[KG_MOBILE_INFO_LEGS] = m->legs;
    out[KG_MOBILE_INFO_KNEE_SOURCE] = m->knee_source;
    out[KG_MOBILE_INFO_FROM_CAMERA] = m->pose_from_camera ? 1.0 : 0.0;
    out[KG_MOBILE_INFO_VERSION] = m->version;
    out[KG_MOBILE_INFO_CREATED_S] = (double)m->created_s;
    out[KG_MOBILE_INFO_TARGET] = m->target_repetitions;
    out[KG_MOBILE_INFO_RECORDED] = m->recorded_repetitions;
    out[KG_MOBILE_INFO_DURATION_S] = m->duration_s;
    out[KG_MOBILE_INFO_HOLD_S] = m->target_hold_s;
    for (int side = 0; side < 2; side++) {
        const kg_movement_range_t range = kg_movement_range(m, (kg_side_t)side);

        out[KG_MOBILE_INFO_LEFT_SEEN + side] = m->leg_seen[side] ? 1.0 : 0.0;
        out[KG_MOBILE_INFO_LEFT_MEASURED + side] =
            kg_movement_measures(m, (kg_side_t)side) ? 1.0 : 0.0;
        out[KG_MOBILE_INFO_LEFT_LOW + 2 * side] = range.low;
        out[KG_MOBILE_INFO_LEFT_HIGH + 2 * side] = range.high;
    }
}

int kg_mobile_movement_text(const kg_mobile_movement_t *movement, int which, uint8_t *out,
                            int capacity)
{
    const kg_movement_t *m = &movement->movement;
    const char *text = which == KG_MOBILE_TEXT_ID     ? m->id
                       : which == KG_MOBILE_TEXT_NAME ? m->name
                                                      : m->description;
    const size_t length = strlen(text);

    if (capacity < 0 || length > (size_t)capacity) {
        return KG_ERR_SIZE;
    }
    memcpy(out, text, length);
    return (int)length;
}

int kg_mobile_movement_set_text(kg_mobile_movement_t *movement, const uint8_t *text, int length)
{
    const uint8_t *end = text + (length > 0 ? length : 0);
    const char *name = next_text(&text, end);
    const char *description = name != NULL ? next_text(&text, end) : NULL;

    return description != NULL && text == end
               ? kg_movement_set_text(&movement->movement, name, description)
               : KG_ERR_FORMAT;
}

void kg_mobile_movement_set_version(kg_mobile_movement_t *movement, int version)
{
    movement->movement.version = version > 0 ? (uint32_t)version : 1;
}

void kg_mobile_movement_pose(const kg_mobile_movement_t *movement, double fraction, double *out)
{
    const kg_side_angles_t pose = kg_movement_pose_at(&movement->movement, fraction);

    memcpy(out, &pose, sizeof(pose));
}

void kg_mobile_movement_curve(const kg_mobile_movement_t *movement, double *out)
{
    const kg_movement_t *m = &movement->movement;

    for (int i = 0; i < KG_MOVEMENT_POINTS; i++) {
        *out++ = m->pose[i].knee[KG_LEFT];
        *out++ = m->pose[i].knee[KG_RIGHT];
        *out++ = m->tolerance_deg[KG_LEFT][i];
        *out++ = m->tolerance_deg[KG_RIGHT][i];
    }
}

double kg_mobile_movement_work_size(int count)
{
    return (double)sizeof(kg_movement_work_t)
           + (count > 0 ? count : 0) * (double)sizeof(kg_movement_sample_t);
}

int kg_mobile_movement_build(kg_mobile_movement_t *movement, uint8_t *work, const double *samples,
                             int count, const double *options, const uint8_t *text,
                             int text_length, double *out)
{
    kg_movement_work_t *space = (kg_movement_work_t *)(void *)work;
    kg_movement_sample_t *sample = (kg_movement_sample_t *)(void *)(work + sizeof(*space));
    const uint8_t *end = text + (text_length > 0 ? text_length : 0);
    kg_movement_options_t wanted = {
        .created_s = (int64_t)options[KG_MOBILE_BUILD_CREATED_S],
        .kind = (kg_movement_kind_t)options[KG_MOBILE_BUILD_KIND],
        .legs = (kg_movement_legs_t)options[KG_MOBILE_BUILD_LEGS],
        .target_repetitions = (int)options[KG_MOBILE_BUILD_TARGET],
        .target_hold_s = options[KG_MOBILE_BUILD_HOLD_S],
    };
    kg_build_report_t report = { .missing = KG_SIDE_NONE };
    kg_build_result_t result = KG_BUILD_ARGUMENT;

    wanted.id = next_text(&text, end);
    wanted.name = next_text(&text, end);
    wanted.description = next_text(&text, end);
    if (wanted.id != NULL && wanted.name != NULL && wanted.description != NULL && count > 0) {
        const double first_ms = samples[KG_MOBILE_SAMPLE_T_MS];

        for (int i = 0; i < count; i++, samples += KG_MOBILE_SAMPLE_VALUES) {
            read_sample(samples, (samples[KG_MOBILE_SAMPLE_T_MS] - first_ms) / 1000.0,
                        &sample[i]);
        }
        result = kg_movement_build(space, sample, (size_t)count, &wanted, &movement->movement,
                                   &report);
    }
    out[KG_MOBILE_BUILT_FOUND] = report.found;
    out[KG_MOBILE_BUILT_LEFT_OUT] = report.left_out;
    out[KG_MOBILE_BUILT_ZERO_DOUBTFUL] = report.zero_doubtful ? 1.0 : 0.0;
    out[KG_MOBILE_BUILT_MISSING] = report.missing;
    return result;
}

/* -------------------------------------------------------------------- score */

static void write_live(const kg_scorer_t *scorer, double *out)
{
    const kg_scorer_live_t *live = &scorer->live;

    out[KG_MOBILE_LIVE_PHASE] = live->phase;
    out[KG_MOBILE_LIVE_PROGRESS] = live->progress;
    out[KG_MOBILE_LIVE_ELAPSED_S] = live->elapsed_s;
    out[KG_MOBILE_LIVE_HOLD_S] = live->hold_s;
    out[KG_MOBILE_LIVE_LEFT_KNEE] = live->knee_deg[KG_LEFT];
    out[KG_MOBILE_LIVE_RIGHT_KNEE] = live->knee_deg[KG_RIGHT];
    out[KG_MOBILE_LIVE_LEFT_ZERO] = live->zero_deg[KG_LEFT];
    out[KG_MOBILE_LIVE_RIGHT_ZERO] = live->zero_deg[KG_RIGHT];
    out[KG_MOBILE_LIVE_ZERO_DOUBTFUL] = live->zero_doubtful ? 1.0 : 0.0;
    out[KG_MOBILE_LIVE_ADVICE] = live->advice.kind;
    out[KG_MOBILE_LIVE_ADVICE_VALUE] = live->advice.value;
    out[KG_MOBILE_LIVE_REPETITIONS] = scorer->repetitions;
}

int kg_mobile_scorer_init(kg_mobile_scorer_t *scorer, const kg_mobile_movement_t *movement)
{
    memset(scorer, 0, sizeof(*scorer));
    return kg_scorer_init(&scorer->scorer, &movement->movement);
}

int kg_mobile_scorer_push(kg_mobile_scorer_t *scorer, const double *sample, double *live)
{
    kg_movement_sample_t moment;
    unsigned events;

    read_sample(sample, kg_clock_seconds(&scorer->clock, sample[KG_MOBILE_SAMPLE_T_MS]),
                &moment);
    events = kg_scorer_push(&scorer->scorer, &moment);
    write_live(&scorer->scorer, live);
    return (int)events;
}

int kg_mobile_scorer_finish(kg_mobile_scorer_t *scorer, double *live)
{
    const unsigned events = kg_scorer_finish(&scorer->scorer);

    write_live(&scorer->scorer, live);
    return (int)events;
}

void kg_mobile_scorer_result(const kg_mobile_scorer_t *scorer, int total, double *out)
{
    const kg_scorer_t *s = &scorer->scorer;
    const kg_total_t all = kg_scorer_total(s);
    const kg_repetition_t *last = &s->last;
    const kg_advice_t advice = total != 0 ? all.advice : last->advice;

    out[KG_MOBILE_SCORE_SCORE] = total != 0 ? all.score : last->score;
    for (int part = 0; part < KG_PART_COUNT; part++) {
        out[KG_MOBILE_SCORE_POINTS + part] = total != 0 ? all.points[part] : last->points[part];
        out[KG_MOBILE_SCORE_POSSIBLE + part] =
            total != 0 ? all.possible[part] : last->possible[part];
    }
    out[KG_MOBILE_SCORE_MATCH] = total != 0 ? all.match : last->match.result;
    out[KG_MOBILE_SCORE_ADVICE] = advice.kind;
    out[KG_MOBILE_SCORE_ADVICE_VALUE] = advice.value;
    out[KG_MOBILE_SCORE_REPETITIONS] = all.repetitions;
    out[KG_MOBILE_SCORE_TARGET] = all.target;
}
