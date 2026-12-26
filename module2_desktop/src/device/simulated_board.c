/**
 * @file simulated_board.c
 * @brief The simulated ESP32 (see simulated_board.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "device/simulated_board.h"

#include <math.h>

#include "kg/body.h"

static const double DEFAULT_RATE_HZ = 50.0;
static const double CATCH_UP_S = 0.1;
static const int32_t POWER_ON_COUNT[2] = { 1500, -800 };
static const double DEGREES_PER_COUNT = 360.0 / COUNTS_PER_REV; /* DEG_PER_COUNT is a float */

void kg_sim_board_init(kg_sim_board_t *board, double now)
{
    kg_synthetic_config_t config;

    *board = (kg_sim_board_t){ .start = now,
                               .motion_start = now,
                               .stand_from = INFINITY,
                               .next = now,
                               .period = 1.0 / DEFAULT_RATE_HZ,
                               .count = { POWER_ON_COUNT[0], POWER_ON_COUNT[1] },
                               .direction = { 1, 1 },
                               .ratio = 1.0,
                               .filter_ns = 1000 };
    kg_synthetic_defaults(&config);
    kg_synthetic_init(&board->generator, &config, 1);
}

static void take_sample(kg_sim_board_t *board, double now)
{
    double angle[2];

    if (board->manual) {
        board->count[KG_LEFT] = board->manual_count[KG_LEFT];
        board->count[KG_RIGHT] = board->manual_count[KG_RIGHT];
        return;
    }
    angle[KG_LEFT] = kg_synthetic_angle(&board->generator,
                                        fmin(now, board->stand_from) - board->motion_start);
    angle[KG_RIGHT] = angle[KG_LEFT] + board->generator.config.left_right_offset_deg;
    for (int side = KG_LEFT; side <= KG_RIGHT; side++) {
        board->count[side] = POWER_ON_COUNT[side] + kg_synthetic_counts(angle[side]);
    }
}

/** The firmware's calculate_angle_from_counts(). */
static double displayed_angle(const kg_sim_board_t *board, int side)
{
    const double counts = (double)board->count[side] - board->offset[side];
    const double angle = board->direction[side] * counts * DEGREES_PER_COUNT * board->ratio;

    return board->clamp ? fmin(fmax(angle, 0.0), 180.0) : angle;
}

size_t kg_sim_board_poll(kg_sim_board_t *board, double now, uint8_t out[PACKET_SIZE])
{
    kg_packet_t packet;
    double time = board->next;

    if (now < time) {
        return 0;
    }
    /* A real board keeps its rate while the computer is busy. After a long pause, for
     * example of a sleeping computer, it goes on from now instead of sending a flood. */
    if (now - time > CATCH_UP_S) {
        time = now;
    }
    board->next = time + board->period;
    take_sample(board, time);
    if (!board->streaming) {
        return 0;
    }
    packet = (kg_packet_t){ .seq = board->seq++,
                            .timestamp_ms = (uint32_t)(uint64_t)((time - board->start) * 1000.0),
                            .left_count = board->count[KG_LEFT],
                            .right_count = board->count[KG_RIGHT],
                            .left_angle = (float)displayed_angle(board, KG_LEFT),
                            .right_angle = (float)displayed_angle(board, KG_RIGHT) };
    return kg_packet_encode(&packet, out) == KG_OK ? PACKET_SIZE : 0;
}

/* ---------------------------------------------------------------- commands */

static void apply_line(kg_sim_board_t *board, double now)
{
    kg_command_t command;

    if (kg_command_parse(board->line, &command) != KG_OK) {
        return;
    }
    switch (command.letter) {
        case CFG_RATE:
            board->period = 1.0 / command.value;
            board->next = now;
            break;
        case CFG_FILTER:
            board->filter_ns = command.value;
            break;
        case CFG_RATIO:
            board->ratio = command.ratio;
            break;
        case CFG_DIRECTION:
            board->direction[KG_LEFT] = command.left;
            board->direction[KG_RIGHT] = command.right;
            break;
        case CFG_CLAMP:
            board->clamp = command.value != 0;
            break;
        default:
            break;
    }
}

/** The firmware's feed_command_byte(). */
static void receive_byte(kg_sim_board_t *board, double now, char byte)
{
    if (byte == '\n' || byte == '\r') {
        board->line[board->line_length] = '\0';
        if (board->line_length > 0 && !board->line_too_long) {
            apply_line(board, now);
        }
        board->line_length = 0;
        board->line_too_long = false;
    } else if (byte == CMD_START) {
        board->streaming = true;
    } else if (byte == CMD_PAUSE) {
        board->streaming = false;
    } else if (byte == CMD_ZERO) {
        board->offset[KG_LEFT] = board->count[KG_LEFT];
        board->offset[KG_RIGHT] = board->count[KG_RIGHT];
    } else if (byte >= 0x20 && byte <= 0x7E) {
        if (board->line_length + 1 < sizeof(board->line)) {
            board->line[board->line_length++] = byte;
        } else {
            board->line_too_long = true;
        }
    }
}

void kg_sim_board_write(kg_sim_board_t *board, double now, const char *data, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        receive_byte(board, now, data[i]);
    }
}

void kg_sim_board_set_standing(kg_sim_board_t *board, double now, bool standing)
{
    const double squat_s = 1.0 / board->generator.config.motion_hz;

    if (standing && isinf(board->stand_from)) {
        /* A squat that has hardly begun (3 degrees) is not finished first. */
        const double squats = ceil((now - board->motion_start) / squat_s - 0.05);
        board->stand_from = board->motion_start + squats * squat_s;
    } else if (!standing && !isinf(board->stand_from)) {
        board->motion_start += fmax(now - board->stand_from, 0.0);
        board->stand_from = INFINITY;
    }
}

/** The count that shows @p angle_deg with the present settings. */
static int32_t count_for(const kg_sim_board_t *board, int side, double angle_deg)
{
    return board->offset[side]
           + kg_synthetic_counts(angle_deg / (board->direction[side] * board->ratio));
}

void kg_sim_board_set_manual_knee(kg_sim_board_t *board, double angle_deg)
{
    board->manual = isfinite(angle_deg);
    if (board->manual) {
        const double right = angle_deg + board->generator.config.left_right_offset_deg;

        board->manual_count[KG_LEFT] = count_for(board, KG_LEFT, angle_deg);
        board->manual_count[KG_RIGHT] = count_for(board, KG_RIGHT, right);
    }
}
