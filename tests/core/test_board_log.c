/**
 * @file test_board_log.c
 * @brief Storage of the board recordings on a simulated flash: power cuts at
 * every byte, full memory, wear, damaged sectors, deletion.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "test_board_log_sim.h"

static sim_flash_t flash;
static kg_board_log_t board;
static kg_log_sector_t table[SIM_SECTORS_MAX];

/** Number of stored recordings. */
static int count_recordings(kg_board_log_t *log)
{
    kg_log_recording_t info = { 0 };
    int count = 0;

    while (kg_board_log_next(log, info.id, &info)) {
        count++;
    }
    return count;
}

/** Records @p samples and returns the id. */
static uint32_t record(uint32_t recording, uint32_t samples)
{
    uint32_t id;

    CHECK(kg_board_log_start(&board, 77 + recording, 5000, 0, &SIM_SETTINGS) == KG_LOG_OK);
    id = board.header.id;
    CHECK(sim_append(&board, recording, 0, samples) == KG_LOG_OK);
    CHECK(kg_board_log_stop(&board) == KG_LOG_OK);
    return id;
}

/* ------------------------------------------------------------------ format */

static void test_crc_reference(void)
{
    CHECK(kg_log_crc32(0, "123456789", 9) == 0xCBF43926u);
    CHECK(kg_log_crc32(kg_log_crc32(0, "1234", 4), "56789", 5) == 0xCBF43926u);
}

static void test_round_trip(void)
{
    kg_log_recording_t info;
    uint32_t checksum;
    uint32_t id;

    sim_init(&flash, 16);
    CHECK(sim_open(&flash, &board, table) == KG_LOG_OK);
    CHECK(count_recordings(&board) == 0);
    id = record(1, 5000);
    CHECK(sim_verify(&board, id, 1, &checksum) == 5000);

    /* The same after a start */
    CHECK(sim_open(&flash, &board, table) == KG_LOG_OK);
    CHECK(sim_verify(&board, id, 1, &checksum) == 5000);
    CHECK(kg_board_log_next(&board, 0, &info));
    CHECK(info.id == id && info.nonce == 78 && info.missing == 0 && info.active == 0);
    CHECK(info.samples == 5000 && info.duration_ms == 4999 * 20 && info.period_ms == 20);
    CHECK(info.end == KG_LOG_END_USER && info.start_uptime_ms == 5000 && info.start_unix_ms == 0);
    CHECK(info.boot + 1 == board.boot);
    CHECK(flash.lost_bits == 0);
    printf("board_log: %.2f bytes per sample\n", info.sectors * 4096.0 / info.samples);
}

static void test_angles_follow_the_settings(void)
{
    kg_log_settings_t changed = SIM_SETTINGS;
    kg_log_reader_t reader;
    kg_log_sample_t sample;
    uint32_t address;
    size_t length;
    int seen = 0;

    changed.left_offset = 600;
    changed.knee_per_encoder = 1.0f;
    changed.clamp = true;
    sim_init(&flash, 4);
    sim_open(&flash, &board, table);
    CHECK(kg_board_log_settings(&board, &changed) == KG_LOG_ERR_ARGUMENT);
    kg_board_log_start(&board, 1, 0, 0, &SIM_SETTINGS);
    kg_board_log_append(&board, 0, 1100, 0);
    CHECK(kg_board_log_settings(&board, &SIM_SETTINGS) == KG_LOG_OK); /* no change, no block */
    kg_board_log_append(&board, 20, 1100, 0);
    CHECK(kg_board_log_settings(&board, &changed) == KG_LOG_OK);
    kg_board_log_append(&board, 40, 1100, 0);
    kg_board_log_append(&board, 60, 100, 0);
    kg_board_log_stop(&board);
    CHECK(kg_board_log_image(&board, 1, 0, &address, &length) == KG_LOG_OK);
    CHECK(kg_log_reader_open(&reader, board.work, length));
    while (kg_log_reader_next(&reader, &sample)) {
        const kg_log_settings_t *s = sample.index < 2 ? &SIM_SETTINGS : &changed;

        CHECK(sample.index == (uint32_t)seen);
        CHECK(sample.left_angle == calculate_angle_from_counts(sample.left_count, s->left_offset,
                                                               s->left_direction,
                                                               s->knee_per_encoder, s->clamp));
        CHECK(sample.right_angle == calculate_angle_from_counts(0, s->right_offset,
                                                                s->right_direction,
                                                                s->knee_per_encoder, s->clamp));
        seen++;
    }
    CHECK(seen == 4 && sample.left_angle == 0.0f); /* clamped */
    CHECK(reader.end == KG_LOG_END_USER);
}

static void test_extreme_numbers(void)
{
    static const int32_t counts[] = { 0, INT32_MAX / 2, INT32_MIN / 2, -1, 1, 0 };
    static const uint32_t times[] = { 0, 1, 200000, 200001, 4000000000u, 4000000000u };
    const kg_log_settings_t plain = { .knee_per_encoder = 1.0f, .left_direction = 1,
                                      .right_direction = 1, .period_ms = 5 };
    kg_log_reader_t reader;
    kg_log_sample_t sample;
    uint32_t address;
    size_t length;

    sim_init(&flash, 4);
    sim_open(&flash, &board, table);
    /* The uptime of the board wraps after 49 days. */
    kg_board_log_start(&board, 1, UINT32_MAX - 3, 0, &plain);
    for (int i = 0; i < 6; i++) {
        CHECK(kg_board_log_append(&board, UINT32_MAX - 3 + times[i], counts[i], counts[5 - i])
              == KG_LOG_OK);
    }
    kg_board_log_stop(&board);
    CHECK(kg_board_log_image(&board, 1, 0, &address, &length) == KG_LOG_OK);
    CHECK(kg_log_reader_open(&reader, board.work, length));
    for (int i = 0; i < 6; i++) {
        CHECK(kg_log_reader_next(&reader, &sample));
        CHECK(sample.time_ms == times[i] && sample.left_count == counts[i]
              && sample.right_count == counts[5 - i]);
    }
    CHECK(!kg_log_reader_next(&reader, &sample));
}

/* -------------------------------------------------------------- power cuts */

#define CUT_SECTORS 6

/* What a user did and may rely on. */
typedef struct {
    uint32_t id;
    uint32_t samples;  /* given to the board */
    uint32_t certain;  /* programmed when the last call returned */
    bool started;
    bool stopping;
    bool stopped;
    bool deleting;
    bool deleted;
} fact_t;

#define FACTS 5

typedef struct {
    sim_flash_t flash;
    kg_board_log_t board;
    kg_log_sector_t table[SIM_SECTORS_MAX];
    fact_t fact[FACTS];
} world_t;

static world_t world;
static world_t saved;

static void world_open(world_t *w)
{
    CHECK(sim_open(&w->flash, &w->board, w->table) == KG_LOG_OK);
}

typedef enum { DO_START, DO_APPEND, DO_CHANGE, DO_STOP, DO_DELETE, DO_ERASE } action_t;

typedef struct {
    action_t action;
    int recording;
    uint32_t samples;
} step_t;

static const step_t STORY[] = {
    { DO_ERASE, 0, 0 }, { DO_ERASE, 0, 0 }, { DO_ERASE, 0, 0 },
    { DO_START, 0, 0 }, { DO_APPEND, 0, 1500 }, { DO_STOP, 0, 0 },
    { DO_START, 1, 0 }, { DO_APPEND, 1, 60 }, { DO_CHANGE, 1, 0 }, { DO_APPEND, 1, 70 },
    { DO_STOP, 1, 0 },
    { DO_DELETE, 0, 0 }, { DO_ERASE, 0, 0 }, { DO_ERASE, 0, 0 }, { DO_ERASE, 0, 0 },
    { DO_START, 2, 0 }, { DO_APPEND, 2, 1400 }, { DO_STOP, 2, 0 },
    { DO_DELETE, 1, 0 },
    { DO_START, 3, 0 }, { DO_APPEND, 3, 500 }, { DO_STOP, 3, 0 },
};

static void act(world_t *w, const step_t *step)
{
    fact_t *fact = &w->fact[step->recording];
    kg_log_settings_t changed = SIM_SETTINGS;
    uint32_t checksum;

    switch (step->action) {
        case DO_START:
            fact->id = w->board.next_id;
            fact->started = true;
            CHECK(kg_board_log_start(&w->board, 9, 100, 0, &SIM_SETTINGS) == KG_LOG_OK);
            break;
        case DO_APPEND:
            for (uint32_t end = fact->samples + step->samples; fact->samples < end;) {
                fact->samples++;
                CHECK(sim_append(&w->board, (uint32_t)step->recording, fact->samples - 1,
                                 fact->samples) == KG_LOG_OK);
                fact->certain = w->board.samples;
            }
            break;
        case DO_CHANGE:
            changed.left_offset = 5;
            CHECK(kg_board_log_settings(&w->board, &changed) == KG_LOG_OK);
            break;
        case DO_STOP:
            fact->stopping = true;
            CHECK(kg_board_log_stop(&w->board) == KG_LOG_OK);
            fact->certain = fact->samples;
            fact->stopped = true;
            break;
        case DO_DELETE:
            sim_verify(&w->board, fact->id, (uint32_t)step->recording, &checksum);
            fact->deleting = true;
            CHECK(kg_board_log_delete(&w->board, fact->id, checksum) == KG_LOG_OK);
            fact->deleted = true;
            break;
        case DO_ERASE:
            kg_board_log_erase_ahead(&w->board);
            break;
    }
}

/** After a cut and a start: nothing that was finished is missing or changed. */
static void check_facts(world_t *w)
{
    for (int i = 0; i < FACTS; i++) {
        fact_t *fact = &w->fact[i];
        kg_log_recording_t info = { 0 };
        uint32_t checksum;
        uint32_t found;
        bool exists;

        if (!fact->started) {
            continue;
        }
        exists = kg_board_log_next(&w->board, fact->id - 1, &info) && info.id == fact->id;
        if (fact->deleted) {
            CHECK(!exists);
            continue;
        }
        if (!exists) {
            /* Only a deletion under way or a start that wrote no header. */
            CHECK(fact->deleting || fact->certain == 0);
            fact->started = false; /* its id may be used again */
            continue;
        }
        found = sim_verify(&w->board, fact->id, (uint32_t)i, &checksum);
        CHECK(info.missing == 0 && info.samples == found && info.active == 0);
        CHECK(found >= fact->certain && found <= fact->samples);
        if (fact->stopped) {
            CHECK(info.end == KG_LOG_END_USER && found == fact->samples);
        } else if (!fact->stopping) {
            CHECK(info.end == KG_LOG_END_NONE);
        }
    }
}

/** The board goes on working: one more recording, and the old ones stay. */
static void check_life_goes_on(world_t *w)
{
    fact_t *fact = &w->fact[FACTS - 1];

    /* At most 4 of the 6 sectors are in use. */
    fact->started = true;
    fact->samples = 0;
    act(w, &(step_t){ DO_START, FACTS - 1, 0 });
    act(w, &(step_t){ DO_APPEND, FACTS - 1, 60 });
    act(w, &(step_t){ DO_STOP, FACTS - 1, 0 });
    check_facts(w);
}

static void test_power_cut_at_every_byte(void)
{
    volatile long cuts = 0;
    volatile size_t next = 0;

    memset(&world, 0, sizeof(world));
    sim_init(&world.flash, CUT_SECTORS);
    world_open(&world);
    while (next < sizeof(STORY) / sizeof(STORY[0]) && kg_failures == 0) {
        volatile long fuse = 0;

        saved = world;
        for (;;) {
            world = saved;
            world.flash.fuse = fuse;
            world.flash.random += (uint32_t)fuse * 2654435761u | 1u;
            if (setjmp(sim_power_cut) == 0) {
                act(&world, &STORY[next]);
                break; /* the step needs no more bytes */
            }
            cuts++;
            world.flash.fuse = SIM_NO_CUT;
            world_open(&world);
            check_facts(&world);
            if (fuse % 7 == 0) {
                check_life_goes_on(&world);
                world_open(&world);
                check_facts(&world);
            }
            if (!CHECK(kg_failures == 0)) {
                printf("        step %d, power cut after %ld bytes\n", (int)next, fuse);
                return;
            }
            fuse++;
        }
        world = saved;
        act(&world, &STORY[next]);
        next++;
    }
    CHECK(world.flash.lost_bits == 0);
    CHECK(cuts > 8000);
    printf("board_log: %ld power cuts\n", cuts);
}

/** Cuts during the start after a cut, many times in a row, at random places. */
static void test_repeated_power_cuts(void)
{
    volatile uint32_t random = 12345;
    volatile int cuts = 0;

    memset(&world, 0, sizeof(world));
    sim_init(&world.flash, CUT_SECTORS);
    for (volatile int round = 0; round < 3000 && kg_failures == 0; round++) {
        uint32_t state = random;
        volatile bool settled = false;

        world.flash.fuse = (long)(sim_random(&state) % 1500);
        random = state;
        if (setjmp(sim_power_cut) != 0) {
            cuts++;
            world.flash.fuse = SIM_NO_CUT;
            world_open(&world);
            check_facts(&world);
            continue;
        }
        if (!settled) {
            settled = true;
            world_open(&world);
        }
        for (int i = 0; i < FACTS; i++) {
            fact_t *fact = &world.fact[i];

            if (fact->started && !fact->deleted) {
                kg_log_recording_t info;

                if (kg_board_log_next(&world.board, fact->id - 1, &info)
                    && info.id == fact->id) {
                    fact->samples = info.samples;
                    act(&world, &(step_t){ DO_DELETE, i, 0 });
                }
            }
            memset(fact, 0, sizeof(*fact));
            act(&world, &(step_t){ DO_START, i, 0 });
            act(&world, &(step_t){ DO_APPEND, i, 40 + (uint32_t)i * 20 });
            act(&world, &(step_t){ DO_STOP, i, 0 });
            act(&world, &(step_t){ DO_ERASE, 0, 0 });
        }
    }
    printf("board_log: %d power cuts in a row of starts\n", cuts);
    CHECK(cuts > 1000);
    CHECK(world.flash.lost_bits == 0);
}

/* --------------------------------------------------------------- full memory */

static void test_full_memory_keeps_everything(void)
{
    kg_log_recording_t info;
    kg_log_space_t space;
    uint32_t checksum;
    uint32_t given;
    uint32_t first;
    kg_log_result_t result = KG_LOG_OK;

    sim_init(&flash, 5);
    sim_open(&flash, &board, table);
    first = record(1, 900);
    CHECK(kg_board_log_start(&board, 5, 0, 0, &SIM_SETTINGS) == KG_LOG_OK);
    for (given = 0; result == KG_LOG_OK && given < 100000; given++) {
        result = sim_append(&board, 2, given, given + 1);
    }
    CHECK(result == KG_LOG_ERR_FULL && !board.recording && board.last_end == KG_LOG_END_FULL);
    CHECK(kg_board_log_append(&board, 0, 0, 0) == KG_LOG_ERR_ARGUMENT);
    CHECK(kg_board_log_start(&board, 5, 0, 0, &SIM_SETTINGS) == KG_LOG_ERR_FULL);
    CHECK(!kg_board_log_erase_ahead(&board));
    kg_board_log_space(&board, &space);
    CHECK(space.total == 5 && space.free == 0);

    for (int start = 0; start < 2; start++) {
        CHECK(sim_verify(&board, first, 1, &checksum) == 900);
        /* All but the refused one */
        CHECK(sim_verify(&board, first + 1, 2, &checksum) == given - 1);
        CHECK(kg_board_log_next(&board, first, &info));
        CHECK(info.end == KG_LOG_END_FULL && info.samples == given - 1);
        sim_open(&flash, &board, table);
    }

    /* Deleting makes room again; the other recording stays. */
    CHECK(kg_board_log_delete(&board, first + 1, checksum) == KG_LOG_OK);
    record(3, 300);
    CHECK(sim_verify(&board, first, 1, &checksum) == 900);
}

/* --------------------------------------------------------------------- wear */

static void test_wear_is_spread(void)
{
    uint32_t random = 99;
    uint32_t least = UINT32_MAX;
    uint32_t most = 0;
    uint32_t checksum;
    uint32_t kept;

    sim_init(&flash, 20);
    sim_open(&flash, &board, table);
    kept = record(0, 600); /* never fetched */
    for (uint32_t round = 1; round <= 1500; round++) {
        uint32_t samples = 20 + sim_random(&random) % 900;
        uint32_t id = record(round, samples);

        CHECK(sim_verify(&board, id, round, &checksum) == samples);
        CHECK(kg_board_log_delete(&board, id, checksum) == KG_LOG_OK);
        if (sim_random(&random) % 3 == 0) {
            while (kg_board_log_erase_ahead(&board)) {
            }
        }
        if (sim_random(&random) % 2 == 0) {
            sim_open(&flash, &board, table);
        }
    }
    CHECK(sim_verify(&board, kept, 0, &checksum) == 600);
    for (uint32_t s = 0; s < flash.sectors; s++) {
        if (table[s].state != KG_LOG_SECTOR_USED) {
            least = flash.erases[s] < least ? flash.erases[s] : least;
            most = flash.erases[s] > most ? flash.erases[s] : most;
        }
    }
    printf("board_log: sectors erased %u to %u times\n", (unsigned)least, (unsigned)most);
    CHECK(least > 50 && most <= least + 3);
}

/* ------------------------------------------------------------------- damage */

static uint32_t sector_of(uint32_t id, uint32_t index)
{
    for (uint32_t s = 0; s < flash.sectors; s++) {
        if (table[s].state == KG_LOG_SECTOR_USED && table[s].id == id && table[s].index == index) {
            return s;
        }
    }
    CHECK(!"no such sector");
    return 0;
}

static void test_damaged_sectors(void)
{
    kg_log_recording_t info;
    kg_log_space_t space;
    uint32_t checksum;
    uint32_t id;
    uint32_t other;
    uint32_t whole;
    uint32_t found;

    sim_init(&flash, 16);
    sim_open(&flash, &board, table);
    id = record(1, 4000);
    other = record(2, 200);
    kg_board_log_next(&board, 0, &info);
    CHECK(info.sectors >= 4);

    /* A flipped bit in the data costs the rest of that sector only. */
    flash.bytes[sector_of(id, 1) * KG_LOG_SECTOR_SIZE + 2000] ^= 4;
    found = sim_verify(&board, id, 1, &checksum);
    CHECK(found < 4000 && found > 4000 - KG_LOG_SECTOR_SAMPLES);
    /* One in the header costs the sector; it is kept and not used again. */
    flash.bytes[sector_of(id, 2) * KG_LOG_SECTOR_SIZE + 20] ^= 1;
    sim_open(&flash, &board, table);
    kg_board_log_next(&board, 0, &info);
    CHECK(info.missing == 1 && info.samples == 4000 && info.end == KG_LOG_END_USER);
    CHECK(sim_verify(&board, id, 1, &checksum) < found);
    kg_board_log_space(&board, &space);
    CHECK(space.damaged == 1);

    /* What is left can be deleted with its own checksum. */
    CHECK(kg_board_log_delete(&board, id, checksum) == KG_LOG_OK);
    kg_board_log_space(&board, &space);
    CHECK(space.damaged == 1); /* another recording is there: it could belong to it */
    whole = sim_verify(&board, other, 2, &checksum);
    CHECK(whole == 200);
    CHECK(kg_board_log_delete(&board, other, checksum) == KG_LOG_OK);
    kg_board_log_space(&board, &space);
    CHECK(space.damaged == 0 && space.free == 16);
}

static void test_flash_that_refuses(void)
{
    uint32_t checksum;
    uint32_t id;

    /* A sector that stores rubbish: the block goes into the next one. */
    sim_init(&flash, 8);
    sim_open(&flash, &board, table);
    while (kg_board_log_erase_ahead(&board)) {
    }
    flash.broken_program = 1;
    id = record(1, 2500);
    CHECK(sim_verify(&board, id, 1, &checksum) == 2500);
    sim_open(&flash, &board, table);
    CHECK(sim_verify(&board, id, 1, &checksum) == 2500);

    /* A sector that cannot be erased is left out. */
    sim_init(&flash, 8);
    flash.broken_erase = 2;
    sim_open(&flash, &board, table);
    id = record(1, 2500);
    CHECK(sim_verify(&board, id, 1, &checksum) == 2500);
    CHECK(table[2].state == KG_LOG_SECTOR_BAD);
}

/* ----------------------------------------------------------------- deletion */

static void test_delete_needs_the_checksum(void)
{
    uint32_t checksum;
    uint32_t id;

    sim_init(&flash, 8);
    sim_open(&flash, &board, table);
    id = record(1, 1500);
    sim_verify(&board, id, 1, &checksum);
    for (int bit = 0; bit < 32; bit++) {
        CHECK(kg_board_log_delete(&board, id, checksum ^ 1u << bit) == KG_LOG_ERR_CHECKSUM);
    }
    CHECK(kg_board_log_delete(&board, id + 1, checksum) == KG_LOG_ERR_NOT_FOUND);
    CHECK(sim_verify(&board, id, 1, &checksum) == 1500);
    CHECK(kg_board_log_start(&board, 1, 0, 0, &SIM_SETTINGS) == KG_LOG_OK);
    CHECK(kg_board_log_delete(&board, board.header.id, 0) == KG_LOG_ERR_BUSY);
    CHECK(kg_board_log_delete(&board, id, checksum) == KG_LOG_OK); /* while another one runs */
    kg_board_log_stop(&board);
    CHECK(kg_board_log_delete(&board, id, checksum) == KG_LOG_ERR_NOT_FOUND);
}

static void test_arguments(void)
{
    const kg_log_flash_t small = { &flash, sim_read, sim_program, sim_erase, 1 };

    CHECK(kg_board_log_open(&board, NULL, table) == KG_LOG_ERR_ARGUMENT);
    CHECK(kg_board_log_open(&board, &small, table) == KG_LOG_ERR_ARGUMENT);
    sim_init(&flash, 4);
    sim_open(&flash, &board, table);
    CHECK(kg_board_log_stop(&board) == KG_LOG_ERR_ARGUMENT);
    CHECK(kg_board_log_start(&board, 1, 0, 0, &SIM_SETTINGS) == KG_LOG_OK);
    CHECK(kg_board_log_start(&board, 1, 0, 0, &SIM_SETTINGS) == KG_LOG_ERR_BUSY);
}

int main(void)
{
    test_crc_reference();
    test_round_trip();
    test_angles_follow_the_settings();
    test_extreme_numbers();
    test_power_cut_at_every_byte();
    test_repeated_power_cuts();
    test_full_memory_keeps_everything();
    test_wear_is_spread();
    test_damaged_sectors();
    test_flash_that_refuses();
    test_delete_needs_the_checksum();
    test_arguments();
    return kg_test_result("board_log");
}
