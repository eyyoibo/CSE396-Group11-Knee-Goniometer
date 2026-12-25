/**
 * @file test_board_log_sim.h
 * @brief Simulated NOR flash and made-up recordings for the board_log tests.
 *
 * The flash behaves like the chip on the board: programming only clears bits,
 * erasing sets a whole sector. The power can be cut after any programmed byte
 * and at four moments of an erase; the byte or sector is then left half done.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef TEST_BOARD_LOG_SIM_H
#define TEST_BOARD_LOG_SIM_H

#include <setjmp.h>

#include "kg/board_log.h"
#include "kg/packet_core.h"
#include "kg_test.h"

#define SIM_SECTORS_MAX 64
#define SIM_NO_CUT (-1L)

typedef struct {
    uint32_t sectors;
    long fuse;          /* steps until the power is cut, SIM_NO_CUT = never */
    long steps;
    uint32_t random;
    long lost_bits;     /* programs that wanted to turn a 0 into a 1 */
    int broken_program; /* sector whose data area stays wrong, -1 = none */
    int broken_erase;   /* sector that cannot be erased, -1 = none */
    uint32_t erases[SIM_SECTORS_MAX];
    uint8_t bytes[SIM_SECTORS_MAX * KG_LOG_SECTOR_SIZE];
} sim_flash_t;

static jmp_buf sim_power_cut;

static inline uint32_t sim_random(uint32_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static bool sim_read(void *context, uint32_t address, void *data, size_t length)
{
    sim_flash_t *flash = context;

    if (address + length > (size_t)flash->sectors * KG_LOG_SECTOR_SIZE) {
        CHECK(!"read outside of the flash");
        return false;
    }
    memcpy(data, flash->bytes + address, length);
    return true;
}

static bool sim_blown(sim_flash_t *flash)
{
    flash->steps++;
    return flash->fuse != SIM_NO_CUT && flash->fuse-- == 0;
}

static bool sim_program(void *context, uint32_t address, const void *data, size_t length)
{
    sim_flash_t *flash = context;
    const uint8_t *in = data;

    if (address + length > (size_t)flash->sectors * KG_LOG_SECTOR_SIZE) {
        CHECK(!"program outside of the flash");
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        uint8_t *cell = &flash->bytes[address + i];

        if (sim_blown(flash)) {
            *cell &= (uint8_t)(in[i] | sim_random(&flash->random));
            longjmp(sim_power_cut, 1);
        }
        flash->lost_bits += (*cell & in[i]) != in[i];
        *cell &= in[i];
        if ((int)(address / KG_LOG_SECTOR_SIZE) == flash->broken_program
            && (address + i) % KG_LOG_SECTOR_SIZE >= 1000) {
            *cell = 0;
        }
    }
    return true;
}

static bool sim_erase(void *context, uint32_t address)
{
    sim_flash_t *flash = context;
    uint8_t *sector = flash->bytes + address;

    CHECK(address % KG_LOG_SECTOR_SIZE == 0);
    if ((int)(address / KG_LOG_SECTOR_SIZE) == flash->broken_erase) {
        return false;
    }
    if (sim_blown(flash)) {
        longjmp(sim_power_cut, 1); /* before anything happened */
    }
    if (sim_blown(flash)) { /* the chip clears all bits first */
        memset(sector, 0, sim_random(&flash->random) % KG_LOG_SECTOR_SIZE);
        longjmp(sim_power_cut, 1);
    }
    if (sim_blown(flash)) { /* then every bit rises at its own speed */
        for (size_t i = 0; i < KG_LOG_SECTOR_SIZE; i++) {
            sector[i] = (uint8_t)sim_random(&flash->random);
        }
        longjmp(sim_power_cut, 1);
    }
    memset(sector, 0xFF, KG_LOG_SECTOR_SIZE);
    flash->erases[address / KG_LOG_SECTOR_SIZE]++;
    if (sim_blown(flash)) { /* looks erased, but nobody knows */
        longjmp(sim_power_cut, 1);
    }
    return true;
}

/** A new chip: any content, as after another program was on it. */
static inline void sim_init(sim_flash_t *flash, uint32_t sectors)
{
    memset(flash, 0, sizeof(*flash));
    flash->sectors = sectors;
    flash->fuse = SIM_NO_CUT;
    flash->random = 0x2545F491;
    flash->broken_program = -1;
    flash->broken_erase = -1;
    for (size_t i = 0; i < sizeof(flash->bytes); i++) {
        flash->bytes[i] = (uint8_t)sim_random(&flash->random);
    }
}

static inline kg_log_result_t sim_open(sim_flash_t *flash, kg_board_log_t *log,
                                       kg_log_sector_t *table)
{
    const kg_log_flash_t access = { flash, sim_read, sim_program, sim_erase, flash->sectors };

    return kg_board_log_open(log, &access, table);
}

/* ------------------------------------------------------------ made-up knees */

static const kg_log_settings_t SIM_SETTINGS = {
    .left_offset = 100, .right_offset = -250, .knee_per_encoder = 2.0f,
    .left_direction = 1, .right_direction = -1, .period_ms = 20
};

/** Raw counts of sample @p i of a recording: slow, fast, still, and big jumps. */
static inline void sim_counts(uint32_t recording, uint32_t i, int32_t *left, int32_t *right)
{
    double t = i * 0.02;

    *left = (int32_t)lround(2500.0 * (1.0 - cos(t * (1.0 + recording % 3)))) + (int32_t)recording;
    *right = i % 97 == 50 ? -1000000 : -(int32_t)(i / 200) * 7;
}

/** Appends samples @p first to @p end - 1, 20 ms apart. */
static inline kg_log_result_t sim_append(kg_board_log_t *log, uint32_t recording, uint32_t first,
                                         uint32_t end)
{
    kg_log_result_t result = KG_LOG_OK;

    for (uint32_t i = first; i < end && result == KG_LOG_OK; i++) {
        int32_t left;
        int32_t right;

        sim_counts(recording, i, &left, &right);
        result = kg_board_log_append(log, log->header.start_uptime_ms + i * 20, left, right);
    }
    return result;
}

/** Reads a recording back; checks every sample it finds and returns their number. */
static inline uint32_t sim_verify(kg_board_log_t *log, uint32_t id, uint32_t recording,
                                  uint32_t *checksum)
{
    static uint8_t image[KG_LOG_IMAGE_MAX];
    kg_log_recording_t info;
    uint32_t found = 0;
    uint32_t wrong = 0;

    *checksum = 0;
    if (!kg_board_log_next(log, id - 1, &info) || info.id != id) {
        return 0;
    }
    for (uint32_t index = 0; index < info.sectors; index++) {
        kg_log_reader_t reader;
        kg_log_sample_t sample;
        uint32_t address;
        size_t length = 0;

        if (kg_board_log_image(log, id, index, &address, &length) != KG_LOG_OK) {
            *checksum = kg_log_checksum_add(*checksum, index, 0, 0);
            continue;
        }
        memcpy(image, log->work, length);
        *checksum = kg_log_checksum_add(*checksum, index, (uint32_t)length,
                                        kg_log_crc32(0, image, length));
        CHECK(kg_log_reader_open(&reader, image, length));
        while (kg_log_reader_next(&reader, &sample)) {
            int32_t left;
            int32_t right;

            sim_counts(recording, sample.index, &left, &right);
            wrong += sample.left_count != left || sample.right_count != right
                     || sample.time_ms != sample.index * 20;
            found++;
        }
        CHECK(reader.at == length);
    }
    CHECK(wrong == 0);
    CHECK(info.samples >= found);
    return found;
}

#endif /* TEST_BOARD_LOG_SIM_H */
