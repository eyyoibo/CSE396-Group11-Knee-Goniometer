/**
 * @file board_log.c
 * @brief The recordings in the flash of the board (see kg/board_log.h).
 *
 * A sector starts with a marker word that is only ever changed in one direction:
 *
 *   0xFFFFFFFF   erased, or the erasing was interrupted: not usable yet
 *   MARKER       the erasing was finished; free, or in use if a header follows
 *   0            deleted
 *
 * A recording has no "finished" flag that a power cut could prevent: one
 * without an end block was interrupted. New data never goes into a sector that
 * was in use before the start, so nothing old can be damaged.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <string.h>

#include "board_log_internal.h"

#define MARKER 0x534C474Bu /* "KGLS" */
#define FIRST_BLOCK (KG_LOG_MARKER_SIZE + KG_LOG_HEADER_SIZE)
#define END_BLOCK (END_PAYLOAD + BLOCK_OVERHEAD)
#define SMALLEST_BLOCK 64u /* no new block of samples in less room */
#define SECTOR_ATTEMPTS 4  /* sectors tried before the flash counts as broken */

static uint32_t address_of(uint32_t sector)
{
    return sector * KG_LOG_SECTOR_SIZE;
}

/* ---------------------------------------------------------- flash with checks */

static bool is_blank(const uint8_t *data, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        if (data[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

/** Programs and reads back. */
static bool program(kg_board_log_t *log, uint32_t address, const uint8_t *data, size_t length)
{
    const kg_log_flash_t *flash = &log->flash;
    uint8_t check[32];

    if (!flash->program(flash->context, address, data, length)) {
        return false;
    }
    for (size_t at = 0; at < length; at += sizeof(check)) {
        size_t part = length - at < sizeof(check) ? length - at : sizeof(check);

        if (!flash->read(flash->context, address + (uint32_t)at, check, part)
            || memcmp(check, data + at, part) != 0) {
            return false;
        }
    }
    return true;
}

static bool write_marker(kg_board_log_t *log, uint32_t sector, uint32_t value)
{
    uint8_t marker[KG_LOG_MARKER_SIZE];

    put_u32(marker, value);
    return program(log, address_of(sector), marker, sizeof(marker));
}

/** Reads the image of a sector into log->work. */
static bool read_image(kg_board_log_t *log, uint32_t sector)
{
    return log->flash.read(log->flash.context, address_of(sector) + KG_LOG_MARKER_SIZE, log->work,
                           KG_LOG_IMAGE_MAX);
}

static bool erase(kg_board_log_t *log, uint32_t sector)
{
    kg_log_sector_t *entry = &log->table[sector];

    entry->id = 0;
    entry->state = KG_LOG_SECTOR_BAD;
    if (!log->flash.erase(log->flash.context, address_of(sector)) || !read_image(log, sector)
        || !is_blank(log->work, KG_LOG_IMAGE_MAX) || !write_marker(log, sector, MARKER)) {
        return false;
    }
    entry->state = KG_LOG_SECTOR_CLEAN;
    return true;
}

static void release(kg_board_log_t *log, uint32_t sector)
{
    write_marker(log, sector, 0);
    log->table[sector].id = 0;
    log->table[sector].state = KG_LOG_SECTOR_DIRTY;
}

/* --------------------------------------------------------------------- start */

/** Enters a sector into the table; true if it has a valid header. */
static bool classify(kg_board_log_t *log, uint32_t sector, kg_log_header_t *header)
{
    kg_log_sector_t *entry = &log->table[sector];
    uint8_t start[FIRST_BLOCK];
    uint32_t marker;

    entry->id = 0;
    entry->index = 0;
    entry->state = KG_LOG_SECTOR_DIRTY;
    if (!log->flash.read(log->flash.context, address_of(sector), start, sizeof(start))) {
        entry->state = KG_LOG_SECTOR_BAD;
        return false;
    }
    marker = get_u32(start);
    if (kg_log_header_read(start + KG_LOG_MARKER_SIZE, header)) {
        entry->id = header->id;
        entry->index = (uint16_t)header->index;
        if (marker != 0) { /* also a deletion that did not get through */
            entry->state = KG_LOG_SECTOR_USED;
        }
        return true;
    }
    if (marker == MARKER) {
        if (is_blank(start + KG_LOG_MARKER_SIZE, KG_LOG_HEADER_SIZE)) {
            entry->state = KG_LOG_SECTOR_CLEAN;
        } else if (!read_image(log, sector)
                   || !is_blank(log->work + KG_LOG_HEADER_SIZE,
                                KG_LOG_IMAGE_MAX - KG_LOG_HEADER_SIZE)) {
            entry->state = KG_LOG_SECTOR_DAMAGED; /* not just an interrupted header */
        }
    }
    return false;
}

/** A recording with one deleted sector is a deleted recording. */
static void finish_deletions(kg_board_log_t *log)
{
    for (uint32_t s = 0; s < log->flash.sector_count; s++) {
        uint32_t id = log->table[s].id;

        if (id == 0 || log->table[s].state != KG_LOG_SECTOR_DIRTY) {
            continue;
        }
        for (uint32_t other = 0; other < log->flash.sector_count; other++) {
            if (log->table[other].id == id && log->table[other].state == KG_LOG_SECTOR_USED) {
                release(log, other);
            }
        }
        log->table[s].id = 0;
    }
}

kg_log_result_t kg_board_log_open(kg_board_log_t *log, const kg_log_flash_t *flash,
                                  kg_log_sector_t *table)
{
    if (log == NULL || flash == NULL || table == NULL || flash->sector_count < 2
        || flash->sector_count > UINT16_MAX) {
        return KG_LOG_ERR_ARGUMENT;
    }
    memset(log, 0, sizeof(*log));
    log->flash = *flash;
    log->table = table;
    log->head = KG_LOG_NO_SECTOR;
    log->next_id = 1;
    log->boot = 1;
    for (uint32_t s = 0; s < flash->sector_count; s++) {
        kg_log_header_t header;

        if (!classify(log, s, &header)) {
            continue;
        }
        if (log->head == KG_LOG_NO_SECTOR || header.write_seq >= log->next_seq) {
            log->head = s;
            log->next_seq = header.write_seq + 1;
        }
        if (header.id >= log->next_id) {
            log->next_id = header.id + 1;
        }
        if (header.boot >= log->boot) {
            log->boot = header.boot + 1;
        }
    }
    finish_deletions(log);
    return KG_LOG_OK;
}

/* -------------------------------------------------------------- free sectors */

/** Next sector in the state after the head, which itself comes last. */
static uint32_t find_free(const kg_board_log_t *log, kg_log_sector_state_t state)
{
    uint32_t count = log->flash.sector_count;
    uint32_t head = log->head == KG_LOG_NO_SECTOR ? count - 1 : log->head;

    for (uint32_t i = 1; i <= count; i++) {
        uint32_t sector = (head + i) % count;

        if (log->table[sector].state == (uint8_t)state) {
            return sector;
        }
    }
    return KG_LOG_NO_SECTOR;
}

static uint32_t take_free(kg_board_log_t *log)
{
    uint32_t sector = find_free(log, KG_LOG_SECTOR_CLEAN);

    while (sector == KG_LOG_NO_SECTOR) {
        uint32_t dirty = find_free(log, KG_LOG_SECTOR_DIRTY);

        if (dirty == KG_LOG_NO_SECTOR) {
            return KG_LOG_NO_SECTOR;
        }
        if (erase(log, dirty)) { /* otherwise it is marked as bad */
            sector = dirty;
        }
    }
    return sector;
}

bool kg_board_log_erase_ahead(kg_board_log_t *log)
{
    uint32_t sector = find_free(log, KG_LOG_SECTOR_DIRTY);

    /* The newest sector shows where to go on after a start, so it stays until
     * a newer one exists or nothing else is free. */
    if (sector == KG_LOG_NO_SECTOR
        || (sector == log->head && find_free(log, KG_LOG_SECTOR_CLEAN) != KG_LOG_NO_SECTOR)) {
        return false;
    }
    erase(log, sector);
    return true;
}

void kg_board_log_space(const kg_board_log_t *log, kg_log_space_t *out)
{
    memset(out, 0, sizeof(*out));
    out->total = log->flash.sector_count;
    for (uint32_t s = 0; s < out->total; s++) {
        switch (log->table[s].state) {
            case KG_LOG_SECTOR_CLEAN:
                out->clean++;
                out->free++;
                break;
            case KG_LOG_SECTOR_DIRTY:
                out->free++;
                break;
            case KG_LOG_SECTOR_DAMAGED:
            case KG_LOG_SECTOR_BAD:
                out->damaged++;
                break;
            default:
                break;
        }
    }
}

/* ----------------------------------------------------------------- recording */

/** Room for the payload of a block; that of the end block is not given away. */
static uint32_t room(const kg_board_log_t *log)
{
    uint32_t taken = log->used + BLOCK_OVERHEAD + END_BLOCK;

    return taken < KG_LOG_SECTOR_SIZE ? KG_LOG_SECTOR_SIZE - taken : 0;
}

/**
 * Destroys a header that was not stored correctly. It must not look right after
 * the next start: with a cleared marker it would mean "recording deleted".
 */
static bool void_header(kg_board_log_t *log, uint32_t sector)
{
    static const uint8_t zeros[KG_LOG_HEADER_SIZE];
    kg_log_header_t header;

    log->table[sector].state = KG_LOG_SECTOR_BAD;
    log->flash.program(log->flash.context, address_of(sector) + KG_LOG_MARKER_SIZE, zeros,
                       sizeof(zeros));
    return read_image(log, sector) && !kg_log_header_read(log->work, &header);
}

/** Continues in a new sector, whose header has the current settings. */
static kg_log_result_t open_sector(kg_board_log_t *log, uint32_t index)
{
    uint8_t header[KG_LOG_HEADER_SIZE];

    for (int attempt = 0; attempt < SECTOR_ATTEMPTS; attempt++) {
        uint32_t sector = take_free(log);

        if (sector == KG_LOG_NO_SECTOR || index > UINT16_MAX) {
            return KG_LOG_ERR_FULL;
        }
        log->header.index = index;
        log->header.write_seq = log->next_seq++;
        log->header.settings = log->settings;
        log->header.samples_before = log->samples;
        kg_log_header_write(&log->header, header);
        if (program(log, address_of(sector) + KG_LOG_MARKER_SIZE, header, sizeof(header))) {
            log->table[sector].id = log->header.id;
            log->table[sector].index = (uint16_t)index;
            log->table[sector].state = KG_LOG_SECTOR_USED;
            log->head = sector;
            log->sector = sector;
            log->used = FIRST_BLOCK;
            return KG_LOG_OK;
        }
        if (!void_header(log, sector)) {
            index++; /* the broken sector keeps this number */
        }
    }
    return KG_LOG_ERR_FLASH;
}

/** Programs log->block. If the sector refuses it, it goes into the next one. */
static kg_log_result_t write_block(kg_board_log_t *log, uint32_t type, uint32_t payload)
{
    uint32_t length = (uint32_t)kg_log_block_seal(log->block, type, payload);

    for (int attempt = 0; attempt < 2; attempt++) {
        kg_log_result_t result;

        if (program(log, address_of(log->sector) + log->used, log->block, length)) {
            log->used += length;
            return KG_LOG_OK;
        }
        result = open_sector(log, log->header.index + 1);
        if (result != KG_LOG_OK) {
            return result;
        }
    }
    return KG_LOG_ERR_FLASH;
}

static kg_log_result_t write_samples(kg_board_log_t *log)
{
    kg_log_result_t result = KG_LOG_OK;

    if (log->block_samples > 0) {
        result = write_block(log, BLOCK_SAMPLES, log->block_length);
        if (result == KG_LOG_OK) {
            log->samples += log->block_samples;
        }
        log->block_samples = 0;
    }
    return result;
}

/** Writes the end; its place was kept free. A failure looks like a power cut. */
static void finish(kg_board_log_t *log, kg_log_end_t end)
{
    uint8_t *payload = log->block + 2;
    size_t length;

    payload[0] = (uint8_t)end;
    put_u32(payload + 1, log->samples);
    put_u32(payload + 5, log->last_ms);
    put_u64(payload + 9, log->header.start_unix_ms);
    length = kg_log_block_seal(log->block, BLOCK_END, END_PAYLOAD);
    program(log, address_of(log->sector) + log->used, log->block, length);
    log->recording = false;
    log->last_end = end;
}

/** Ends the recording if @p result is a failure, and passes it on. */
static kg_log_result_t end_on_failure(kg_board_log_t *log, kg_log_result_t result)
{
    if (result != KG_LOG_OK) {
        finish(log, result == KG_LOG_ERR_FULL ? KG_LOG_END_FULL : KG_LOG_END_ERROR);
    }
    return result;
}

kg_log_result_t kg_board_log_start(kg_board_log_t *log, uint32_t nonce, uint32_t uptime_ms,
                                   uint64_t unix_ms, const kg_log_settings_t *settings)
{
    kg_log_result_t result;

    if (log->recording) {
        return KG_LOG_ERR_BUSY;
    }
    memset(&log->header, 0, sizeof(log->header));
    log->header.id = log->next_id;
    log->header.nonce = nonce;
    log->header.boot = log->boot;
    log->header.start_uptime_ms = uptime_ms;
    log->header.start_unix_ms = unix_ms;
    log->settings = *settings;
    log->samples = 0;
    log->last_ms = 0;
    log->block_samples = 0;
    result = open_sector(log, 0);
    if (result == KG_LOG_OK) {
        log->next_id++;
        log->recording = true;
        log->last_end = KG_LOG_END_NONE;
    }
    return result;
}

kg_log_result_t kg_board_log_append(kg_board_log_t *log, uint32_t uptime_ms, int32_t left_count,
                                    int32_t right_count)
{
    kg_log_sample_t sample = { .left_count = left_count, .right_count = right_count };
    kg_log_result_t result = KG_LOG_OK;

    if (!log->recording) {
        return KG_LOG_ERR_ARGUMENT;
    }
    sample.time_ms = uptime_ms - log->header.start_uptime_ms;
    if (log->block_samples > 0
        && (log->block_length + SAMPLE_DELTA_MAX > log->block_limit
            || sample.time_ms - log->block_ms >= KG_LOG_FLUSH_MS)) {
        result = write_samples(log);
    }
    if (result == KG_LOG_OK && log->block_samples == 0) {
        if (room(log) < SMALLEST_BLOCK) {
            result = open_sector(log, log->header.index + 1);
        }
        log->block_limit = room(log) < KG_LOG_BLOCK_MAX ? room(log) : KG_LOG_BLOCK_MAX;
        log->block_length = 0;
        log->block_ms = sample.time_ms;
    }
    if (result != KG_LOG_OK) {
        return end_on_failure(log, result);
    }
    log->block_length += (uint32_t)kg_log_sample_write(
        &sample, log->block_samples > 0 ? &log->previous : NULL,
        log->block + 2 + log->block_length);
    log->block_samples++;
    log->previous = sample;
    log->last_ms = sample.time_ms;
    return KG_LOG_OK;
}

static bool same_settings(const kg_log_settings_t *a, const kg_log_settings_t *b)
{
    uint8_t first[SETTINGS_PAYLOAD];
    uint8_t second[SETTINGS_PAYLOAD];

    kg_log_settings_write(a, first);
    kg_log_settings_write(b, second);
    return memcmp(first, second, sizeof(first)) == 0;
}

kg_log_result_t kg_board_log_settings(kg_board_log_t *log, const kg_log_settings_t *settings)
{
    kg_log_result_t result;

    if (!log->recording) {
        return KG_LOG_ERR_ARGUMENT;
    }
    if (same_settings(&log->settings, settings)) {
        return KG_LOG_OK;
    }
    result = write_samples(log);
    log->settings = *settings;
    if (result == KG_LOG_OK && room(log) < SETTINGS_PAYLOAD) {
        result = open_sector(log, log->header.index + 1);
    } else if (result == KG_LOG_OK) {
        kg_log_settings_write(settings, log->block + 2);
        result = write_block(log, BLOCK_SETTINGS, SETTINGS_PAYLOAD);
    }
    return end_on_failure(log, result);
}

void kg_board_log_set_start(kg_board_log_t *log, uint64_t unix_ms)
{
    if (log->recording && log->header.start_unix_ms == 0) {
        log->header.start_unix_ms = unix_ms;
    }
}

kg_log_result_t kg_board_log_stop(kg_board_log_t *log)
{
    kg_log_result_t result;

    if (!log->recording) {
        return KG_LOG_ERR_ARGUMENT;
    }
    result = write_samples(log);
    if (result != KG_LOG_OK) {
        return end_on_failure(log, result);
    }
    finish(log, KG_LOG_END_USER);
    return KG_LOG_OK;
}

/* ------------------------------------------------------------------- reading */

/** Sector of a recording that holds a part of it, KG_LOG_NO_SECTOR if none. */
static uint32_t find_part(const kg_board_log_t *log, uint32_t id, uint32_t index)
{
    for (uint32_t s = 0; s < log->flash.sector_count; s++) {
        if (log->table[s].state == KG_LOG_SECTOR_USED && log->table[s].id == id
            && log->table[s].index == index) {
            return s;
        }
    }
    return KG_LOG_NO_SECTOR;
}

/** Sectors from 0 to the last one that is there, 0 if the recording does not exist. */
static uint32_t count_parts(const kg_board_log_t *log, uint32_t id, uint32_t *present)
{
    uint32_t count = 0;

    *present = 0;
    for (uint32_t s = 0; s < log->flash.sector_count; s++) {
        if (log->table[s].state == KG_LOG_SECTOR_USED && log->table[s].id == id) {
            (*present)++;
            if (log->table[s].index + 1u > count) {
                count = log->table[s].index + 1u;
            }
        }
    }
    return count;
}

kg_log_result_t kg_board_log_image(kg_board_log_t *log, uint32_t id, uint32_t index,
                                   uint32_t *address, size_t *length)
{
    uint32_t sector = find_part(log, id, index);

    if (sector == KG_LOG_NO_SECTOR || !read_image(log, sector)) {
        return KG_LOG_ERR_NOT_FOUND;
    }
    *address = address_of(sector) + KG_LOG_MARKER_SIZE;
    *length = kg_log_image_length(log->work, KG_LOG_IMAGE_MAX);
    return *length > 0 ? KG_LOG_OK : KG_LOG_ERR_NOT_FOUND;
}

/** Reads the last sectors until one tells how long the recording is. */
static void read_extent(kg_board_log_t *log, kg_log_recording_t *out)
{
    bool newest = true;

    for (uint32_t index = out->sectors; index-- > 0;) {
        kg_log_reader_t reader;
        kg_log_sample_t sample;
        uint32_t address;
        size_t length;

        if (kg_board_log_image(log, out->id, index, &address, &length) != KG_LOG_OK
            || !kg_log_reader_open(&reader, log->work, length)) {
            continue;
        }
        sample.index = reader.header.samples_before - 1;
        sample.time_ms = 0;
        while (kg_log_reader_next(&reader, &sample)) {
        }
        if (newest) {
            out->nonce = reader.header.nonce;
            out->boot = reader.header.boot;
            out->start_uptime_ms = reader.header.start_uptime_ms;
            out->start_unix_ms = reader.end_unix_ms != 0 ? reader.end_unix_ms
                                                         : reader.header.start_unix_ms;
            out->period_ms = reader.settings.period_ms;
            out->end = (uint8_t)reader.end;
            out->samples = sample.index + 1;
            newest = false;
        }
        if (sample.index + 1 != reader.header.samples_before) {
            out->duration_ms = sample.time_ms;
            return;
        }
    }
}

bool kg_board_log_next(kg_board_log_t *log, uint32_t after, kg_log_recording_t *out)
{
    uint32_t present;

    memset(out, 0, sizeof(*out));
    for (uint32_t s = 0; s < log->flash.sector_count; s++) {
        uint32_t id = log->table[s].id;

        if (log->table[s].state == KG_LOG_SECTOR_USED && id > after
            && (out->id == 0 || id < out->id)) {
            out->id = id;
        }
    }
    if (out->id == 0) {
        return false;
    }
    out->sectors = count_parts(log, out->id, &present);
    out->missing = out->sectors - present;
    if (log->recording && out->id == log->header.id) {
        out->nonce = log->header.nonce;
        out->boot = log->header.boot;
        out->start_uptime_ms = log->header.start_uptime_ms;
        out->start_unix_ms = log->header.start_unix_ms;
        out->period_ms = log->settings.period_ms;
        out->samples = log->samples + log->block_samples;
        out->duration_ms = log->last_ms;
        out->active = 1;
        return true;
    }
    read_extent(log, out);
    return true;
}

/* ------------------------------------------------------------------ deleting */

kg_log_result_t kg_board_log_delete(kg_board_log_t *log, uint32_t id, uint32_t checksum)
{
    uint32_t present;
    uint32_t count = count_parts(log, id, &present);
    uint32_t actual = 0;
    bool deleted = false;
    bool others = false;

    if (log->recording && id == log->header.id) {
        return KG_LOG_ERR_BUSY;
    }
    if (count == 0) {
        return KG_LOG_ERR_NOT_FOUND;
    }
    for (uint32_t index = 0; index < count; index++) {
        uint32_t address;
        size_t length = 0;

        if (kg_board_log_image(log, id, index, &address, &length) != KG_LOG_OK) {
            length = 0;
        }
        actual = kg_log_checksum_add(actual, index, (uint32_t)length,
                                     length > 0 ? kg_log_crc32(0, log->work, length) : 0);
    }
    if (actual != checksum) {
        return KG_LOG_ERR_CHECKSUM;
    }

    /* From the first marker on, the recording is deleted: a start after a power
     * cut finishes the rest. */
    for (uint32_t s = 0; s < log->flash.sector_count; s++) {
        if (log->table[s].state != KG_LOG_SECTOR_USED) {
            continue;
        }
        if (log->table[s].id != id) {
            others = true;
        } else if (!deleted && !write_marker(log, s, 0)) {
            return KG_LOG_ERR_FLASH;
        } else {
            release(log, s);
            deleted = true;
        }
    }
    for (uint32_t s = 0; !others && s < log->flash.sector_count; s++) {
        if (log->table[s].state == KG_LOG_SECTOR_DAMAGED) {
            release(log, s); /* can only belong to something the host already has */
        }
    }
    return KG_LOG_OK;
}
