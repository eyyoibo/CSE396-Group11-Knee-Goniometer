/**
 * @file pipeline_options.c
 * @brief Command line of the live pipeline, see pipeline_options.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "pipeline_options.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#include "kg/landmark_filter.h"
#include "tool_util.h"

#define PROGRAM "live_pipeline"

static const char usage[] =
    "usage: " PROGRAM " [-h] [--camera INDEX | --video FILE] [--side {auto,left,right}]\n"
    "                     [--csv FILE] [--record FILE] [--duration S] [--note TEXT] ...\n";

static const char help[] =
    "\n"
    "Live MediaPipe knee angle pipeline (Module 3)\n"
    "\n"
    "Source:\n"
    "  --camera INDEX          camera index (default 0)\n"
    "  --video FILE            analyse a recorded video file instead\n"
    "  --timestamps FILE       with --video: use the frame times of this run CSV (the\n"
    "                          CSV written together with a --record video)\n"
    "  --width N, --height N, --fps N\n"
    "                          requested camera mode (default 640, 480, 30)\n"
    "  --backend NAME          auto (default), msmf (Media Foundation) or dshow\n"
    "                          (DirectShow)\n"
    "  --exposure VALUE        lock (default: settle, then hold), auto or a driver\n"
    "                          value (e.g. -6)\n"
    "  --white-balance VALUE   lock (default), auto or a temperature in kelvin\n"
    "  --focus VALUE           lock (default: autofocus off), auto or a driver value\n"
    "  --rotate DEGREES        0, 90, 180 or 270: rotate every frame clockwise, for a\n"
    "                          camera that delivers its image upside down or sideways\n"
    "  --no-capture-thread     read the camera in the processing loop instead of a\n"
    "                          background thread that keeps the newest frame\n"
    "\n"
    "Measurement:\n"
    "  --side SIDE             leg to measure: auto (default) picks the camera-facing\n"
    "                          leg, left or right\n"
    "  --model FILE            path to pose_landmarker_*.task\n"
    "  --visibility X          min landmark visibility (default 0.6)\n"
    "  --min-detection X       pose detection confidence (default 0.5)\n"
    "  --min-tracking X        pose tracking confidence (default 0.5)\n"
    "\n"
    "Smoothing of the displayed angle:\n"
    "  --landmark-min-cutoff HZ  One Euro cutoff of a still landmark (default 1);\n"
    "                          lower = smoother\n"
    "  --landmark-beta X       One Euro speed coefficient (default 2); higher = less\n"
    "                          lag in fast movement\n"
    "  --no-landmark-smoothing compute the displayed angle from the raw landmarks\n"
    "  --angle-min-cutoff HZ   adaptive angle filter: cutoff while the knee is still\n"
    "                          (default 0.2, 0 = off; lower = calmer)\n"
    "  --angle-beta X          adaptive angle filter: speed coefficient (default 0.05)\n"
    "  --cutoff HZ             display low-pass cutoff (default 0 = off)\n"
    "  --median N              display median window in frames (default 1 = off)\n"
    "\n"
    "Output:\n"
    "  --csv FILE              write per-frame results to this CSV file\n"
    "  --record FILE           also save the raw camera frames (.mp4, .avi or .mkv)\n"
    "  --duration S            stop after this many seconds of video\n"
    "  --note TEXT             saved in the run info: room, light, camera distance\n"
    "  --no-display            run without a window\n"
    "  --no-panel              hide the side panel (leg gauge, plot, Min/Max/ROM)\n"
    "  -h, --help              show this text\n"
    "\n"
    "Keys in the window: q or ESC stops, c resets Min / Max.\n";

void kg_pipeline_options_default(kg_pipeline_options_t *o)
{
    memset(o, 0, sizeof *o);
    o->side = KG_SIDE_NONE;
    /* 640x480: MediaPipe takes the same time at 1280x720 (it scales the image
     * down itself), but drawing costs more and camera 0 only delivers 10
     * instead of 15 FPS at 720p. */
    o->width = 640;
    o->height = 480;
    o->fps = 30;
    o->visibility = KG_VISIBILITY_ENTER;
    o->min_detection = o->min_tracking = 0.5;
    /* From the baseline recordings (Module 3 README): the landmark filter
     * halves the jitter of the raw angle, the adaptive angle filter the slow
     * wander that is left while the leg is still. A low-pass or a median on
     * top only adds lag. */
    o->landmark_min_cutoff = KG_LANDMARK_MIN_CUTOFF_HZ;
    o->landmark_beta = KG_LANDMARK_BETA;
    o->angle_min_cutoff = KG_ANGLE_MIN_CUTOFF_HZ;
    o->angle_beta = KG_ANGLE_BETA;
    o->median = 1;
    o->backend = "auto";
    o->note = "";
}

kg_smoothing_t kg_pipeline_smoothing(const kg_pipeline_options_t *o)
{
    const kg_smoothing_t smoothing = { o->cutoff, o->median > 1 ? (size_t)o->median : 1,
                                       o->angle_min_cutoff, o->angle_beta };
    return smoothing;
}

/* ---------------------------------------------------------------- parsing */

typedef enum { FLAG, TEXT, INTEGER, NUMBER, SIDE, BACKEND, ROTATION, SETTING } kind_t;

typedef struct {
    const char *name;
    kind_t kind;
    void *value;
} option_t;

static bool parse_integer(const char *text, int *out)
{
    double value;
    if (strpbrk(text, ".eEnN") != NULL || !tool_parse_number(text, &value)
        || fabs(value) > INT_MAX) {
        return false;
    }
    *out = (int)value;
    return true;
}

static bool parse_side(const char *text, kg_side_t *out)
{
    const char *const names[] = { "auto", "left", "right" };
    const kg_side_t sides[] = { KG_SIDE_NONE, KG_SIDE_LEFT, KG_SIDE_RIGHT };
    for (int i = 0; i < 3; i++) {
        if (strcmp(text, names[i]) == 0) {
            *out = sides[i];
            return true;
        }
    }
    return false;
}

/* NULL if the value was accepted, otherwise what was expected. */
static const char *set_value(const option_t *option, const char *text)
{
    int rotation;
    switch (option->kind) {
    case FLAG:
        *(bool *)option->value = true;
        return NULL;
    case TEXT:
        *(const char **)option->value = text;
        return NULL;
    case INTEGER:
        return parse_integer(text, option->value) ? NULL : "a whole number";
    case NUMBER:
        return tool_parse_number(text, option->value) ? NULL : "a number";
    case SIDE:
        return parse_side(text, option->value) ? NULL : "auto, left or right";
    case BACKEND:
        if (strcmp(text, "auto") != 0 && strcmp(text, "msmf") != 0 && strcmp(text, "dshow") != 0) {
            return "auto, msmf or dshow";
        }
        *(const char **)option->value = text;
        return NULL;
    case ROTATION:
        if (!parse_integer(text, &rotation) || rotation < 0 || rotation > 270
            || rotation % 90 != 0) {
            return "0, 90, 180 or 270";
        }
        *(int *)option->value = rotation;
        return NULL;
    case SETTING:
        return kg_camera_setting_parse(text, option->value) == KG_OK ? NULL
                                                                     : "auto, lock or a number";
    }
    return "another value";
}

int kg_pipeline_options_parse(kg_pipeline_options_t *o, int argc, char **argv, FILE *out, FILE *err)
{
    const option_t table[] = {
        { "--camera", INTEGER, &o->camera },
        { "--video", TEXT, &o->video },
        { "--side", SIDE, &o->side },
        { "--csv", TEXT, &o->csv },
        { "--model", TEXT, &o->model },
        { "--width", INTEGER, &o->width },
        { "--height", INTEGER, &o->height },
        { "--fps", INTEGER, &o->fps },
        { "--visibility", NUMBER, &o->visibility },
        { "--min-detection", NUMBER, &o->min_detection },
        { "--min-tracking", NUMBER, &o->min_tracking },
        { "--landmark-min-cutoff", NUMBER, &o->landmark_min_cutoff },
        { "--landmark-beta", NUMBER, &o->landmark_beta },
        { "--no-landmark-smoothing", FLAG, &o->no_landmark_smoothing },
        { "--angle-min-cutoff", NUMBER, &o->angle_min_cutoff },
        { "--angle-beta", NUMBER, &o->angle_beta },
        { "--cutoff", NUMBER, &o->cutoff },
        { "--median", INTEGER, &o->median },
        { "--no-display", FLAG, &o->no_display },
        { "--no-panel", FLAG, &o->no_panel },
        { "--record", TEXT, &o->record },
        { "--backend", BACKEND, &o->backend },
        { "--exposure", SETTING, &o->exposure },
        { "--white-balance", SETTING, &o->white_balance },
        { "--focus", SETTING, &o->focus },
        { "--rotate", ROTATION, &o->rotate },
        { "--duration", NUMBER, &o->duration },
        { "--no-capture-thread", FLAG, &o->no_capture_thread },
        { "--timestamps", TEXT, &o->timestamps },
        { "--note", TEXT, &o->note },
    };
    bool camera_given = false;

    kg_pipeline_options_default(o);
    for (int i = 1; i < argc; i++) {
        const option_t *option = NULL;
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            (void)fprintf(out, "%s%s", usage, help);
            return 0;
        }
        for (size_t k = 0; k < sizeof table / sizeof table[0]; k++) {
            if (tool_is_option(argv[i], table[k].name)) {
                option = &table[k];
            }
        }
        if (option == NULL || (option->kind == FLAG && strchr(argv[i], '=') != NULL)) {
            (void)fprintf(err, "%s" PROGRAM ": error: unrecognized arguments: %s\n", usage,
                          argv[i]);
            return 2;
        }
        const char *text = "";
        if (option->kind != FLAG) {
            /* "--csv --no-display": the file name was forgotten */
            const bool forgotten = strchr(argv[i], '=') == NULL && i + 1 < argc
                                   && strncmp(argv[i + 1], "--", 2) == 0;
            text = forgotten ? NULL : tool_option_value(argc, argv, &i);
        }
        if (text == NULL) {
            (void)fprintf(err, "%s" PROGRAM ": error: argument %s: expected one argument\n",
                          usage, option->name);
            return 2;
        }
        const char *expected = set_value(option, text);
        if (expected != NULL) {
            (void)fprintf(err, "%s" PROGRAM ": error: argument %s: expected %s, got '%s'\n",
                          usage, option->name, expected, text);
            return 2;
        }
        camera_given = camera_given || option->value == (void *)&o->camera;
    }
    if (camera_given && o->video != NULL) {
        (void)fprintf(err, "%s" PROGRAM ": error: --camera and --video exclude each other\n",
                      usage);
        return 2;
    }
    if (o->timestamps != NULL && o->video == NULL) {
        (void)fputs("--timestamps needs --video (it replays a recorded run).\n", err);
        return 2;
    }
    return -1;
}
