/**
 * @file board_log_service.c
 * @brief The board's side of the transfer (see kg/board_log.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <string.h>

#include "board_log_internal.h"

/* A clock that was never set must not become a start time (September 2020). */
#define EARLIEST_UNIX_MS 1600000000000ull

void kg_board_service_init(kg_board_service_t *service, kg_board_log_t *log)
{
    memset(service, 0, sizeof(*service));
    service->log = log;
}

void kg_board_service_disconnect(kg_board_service_t *service)
{
    service->listing = false;
    service->fetch_left = 0;
    service->answers = 0;
}

uint64_t kg_board_service_unix(const kg_board_service_t *service, uint32_t uptime_ms)
{
    return service->unix_at_boot_ms != 0 ? service->unix_at_boot_ms + uptime_ms : 0;
}

/* ----------------------------------------------------------------- commands */

bool kg_board_service_knows(const char *line)
{
    return line[0] != '\0' && strchr("LBEQXT", line[0]) != NULL;
}

void kg_board_service_answer(kg_board_service_t *service, char letter, kg_log_result_t result,
                             uint32_t id)
{
    size_t capacity = sizeof(service->answer) / sizeof(service->answer[0]);

    if (service->answers < capacity) { /* a lost answer is asked for again */
        service->answer[service->answers].letter = (uint8_t)letter;
        service->answer[service->answers].result = (uint8_t)result;
        service->answer[service->answers].id = id;
        service->answers++;
    }
}

static void begin_fetch(kg_board_service_t *service, uint64_t id, uint64_t first, uint64_t count)
{
    kg_log_recording_t recording;

    service->fetch_left = 0;
    service->sector_open = false;
    if (count == 0) {
        return;
    }
    if (id == 0 || id > UINT32_MAX
        || !kg_board_log_next(service->log, (uint32_t)id - 1, &recording) || recording.id != id
        || first >= recording.sectors) {
        kg_board_service_answer(service, 'Q', KG_LOG_ERR_NOT_FOUND, (uint32_t)id);
        return;
    }
    if (recording.active) {
        kg_board_service_answer(service, 'Q', KG_LOG_ERR_BUSY, (uint32_t)id);
        return;
    }
    service->fetch_id = recording.id;
    service->fetch_index = (uint32_t)first;
    service->fetch_left = recording.sectors - (uint32_t)first;
    if (count < service->fetch_left) {
        service->fetch_left = (uint32_t)count;
    }
    service->sector_nonce = recording.nonce;
}

static void remove_recording(kg_board_service_t *service, uint64_t id, uint64_t checksum)
{
    kg_log_result_t result = KG_LOG_ERR_NOT_FOUND;

    if (id > 0 && id <= UINT32_MAX) {
        if (id == service->fetch_id) {
            service->fetch_left = 0;
        }
        result = checksum <= UINT32_MAX
                     ? kg_board_log_delete(service->log, (uint32_t)id, (uint32_t)checksum)
                     : KG_LOG_ERR_CHECKSUM;
    }
    kg_board_service_answer(service, 'X', result, (uint32_t)id);
}

static void set_time(kg_board_service_t *service, uint64_t unix_ms, uint32_t uptime_ms)
{
    if (unix_ms < EARLIEST_UNIX_MS || unix_ms > INT64_MAX) {
        kg_board_service_answer(service, 'T', KG_LOG_ERR_ARGUMENT, 0);
        return;
    }
    service->unix_at_boot_ms = unix_ms - uptime_ms;
    if (service->log->header.start_uptime_ms <= uptime_ms) {
        kg_board_log_set_start(service->log, kg_board_service_unix(
                                                 service, service->log->header.start_uptime_ms));
    }
    kg_board_service_answer(service, 'T', KG_LOG_OK, 0);
}

kg_board_request_t kg_board_service_command(kg_board_service_t *service, const char *line,
                                            uint32_t uptime_ms)
{
    kg_log_command_t command = kg_log_command_read(line);
    const kg_board_log_t *log = service->log;

    switch (command.letter) {
        case 'L':
            service->listing = true;
            service->list_open = false;
            break;
        case 'B':
            if (!log->recording) {
                return KG_BOARD_START;
            }
            kg_board_service_answer(service, 'B', KG_LOG_OK, log->header.id);
            break;
        case 'E':
            if (log->recording) {
                return KG_BOARD_STOP;
            }
            kg_board_service_answer(service, 'E', KG_LOG_OK, 0);
            break;
        case 'Q':
            begin_fetch(service, command.number[0], command.number[1], command.number[2]);
            break;
        case 'X':
            remove_recording(service, command.number[0], command.number[1]);
            break;
        case 'T':
            set_time(service, command.number[0], uptime_ms);
            break;
        default:
            if (kg_board_service_knows(line)) {
                kg_board_service_answer(service, line[0], KG_LOG_ERR_ARGUMENT, 0);
            }
            break;
    }
    return KG_BOARD_NOTHING;
}

/* ------------------------------------------------------------------- frames */

static size_t write_frame(uint8_t type, const uint8_t *payload, size_t length, uint8_t *out)
{
    return kg_log_frame_write(type, payload, length, out, KG_LOG_FRAME_MAX);
}

static size_t send_answer(kg_board_service_t *service, uint8_t *out)
{
    uint8_t payload[6];

    payload[0] = service->answer[0].letter;
    payload[1] = service->answer[0].result;
    put_u32(payload + 2, service->answer[0].id);
    service->answers--;
    memmove(service->answer, service->answer + 1, service->answers * sizeof(service->answer[0]));
    return write_frame(KG_LOG_FRAME_ANSWER, payload, sizeof(payload), out);
}

static size_t send_status(const kg_board_service_t *service, uint32_t uptime_ms, uint8_t *out)
{
    const kg_board_log_t *log = service->log;
    kg_log_space_t space;
    uint32_t flags = 0;
    uint8_t payload[40];

    kg_board_log_space(log, &space);
    if (log->recording) {
        flags |= KG_LOG_FLAG_RECORDING;
    } else if (space.free == 0) {
        flags |= KG_LOG_FLAG_FULL;
    }
    if (service->unix_at_boot_ms != 0) {
        flags |= KG_LOG_FLAG_TIME_KNOWN;
    }
    put_u16(payload, KG_LOG_PROTOCOL_VERSION);
    put_u16(payload + 2, flags);
    put_u32(payload + 4, log->boot);
    put_u32(payload + 8, uptime_ms);
    put_u64(payload + 12, kg_board_service_unix(service, uptime_ms));
    put_u32(payload + 20, log->recording ? log->header.id : 0);
    put_u32(payload + 24, space.total);
    put_u32(payload + 28, space.free);
    put_u32(payload + 32, space.clean);
    put_u32(payload + 36, space.damaged);
    return write_frame(KG_LOG_FRAME_STATUS, payload, sizeof(payload), out);
}

/** Start time of a recording: stored, or derived if it was made since this start. */
static uint64_t start_time(const kg_board_service_t *service, const kg_log_recording_t *recording,
                           uint32_t uptime_ms)
{
    if (recording->start_unix_ms != 0) {
        return recording->start_unix_ms;
    }
    if (recording->boot != service->log->boot || recording->start_uptime_ms > uptime_ms) {
        return 0; /* before a restart nobody knows how long the power was off */
    }
    return kg_board_service_unix(service, recording->start_uptime_ms);
}

static size_t send_list(kg_board_service_t *service, uint32_t uptime_ms, uint8_t *out)
{
    kg_log_recording_t recording;
    uint8_t payload[44];

    if (!service->list_open) {
        service->list_open = true;
        service->list_after = 0;
        service->list_count = 0;
        return send_status(service, uptime_ms, out);
    }
    if (!kg_board_log_next(service->log, service->list_after, &recording)) {
        service->listing = false;
        put_u32(payload, service->list_count);
        return write_frame(KG_LOG_FRAME_LIST_END, payload, 4, out);
    }
    service->list_after = recording.id;
    service->list_count++;
    put_u32(payload, recording.id);
    put_u32(payload + 4, recording.nonce);
    put_u32(payload + 8, recording.sectors);
    put_u32(payload + 12, recording.missing);
    put_u32(payload + 16, recording.samples);
    put_u32(payload + 20, recording.duration_ms);
    put_u32(payload + 24, recording.boot);
    put_u32(payload + 28, recording.start_uptime_ms);
    put_u64(payload + 32, start_time(service, &recording, uptime_ms));
    put_u16(payload + 40, recording.period_ms);
    payload[42] = recording.end;
    payload[43] = recording.active;
    return write_frame(KG_LOG_FRAME_RECORDING, payload, sizeof(payload), out);
}

static size_t send_sector(kg_board_service_t *service, uint8_t *out)
{
    kg_board_log_t *log = service->log;
    uint8_t payload[KG_LOG_PAYLOAD_MAX];
    uint32_t part;

    if (!service->sector_open) {
        size_t length = 0;

        if (kg_board_log_image(log, service->fetch_id, service->fetch_index,
                               &service->sector_address, &length) != KG_LOG_OK) {
            length = 0;
        }
        service->sector_open = true;
        service->sector_length = (uint32_t)length;
        service->sector_crc = length > 0 ? kg_log_crc32(0, log->work, length) : 0;
        service->sector_at = 0;
    }
    put_u32(payload, service->fetch_id);
    put_u32(payload + 4, service->sector_nonce);
    put_u32(payload + 8, service->fetch_index);
    part = service->sector_length - service->sector_at;
    if (part == 0) {
        put_u32(payload + 12, service->sector_length);
        put_u32(payload + 16, service->sector_crc);
        service->sector_open = false;
        service->fetch_index++;
        service->fetch_left--;
        return write_frame(KG_LOG_FRAME_SECTOR_END, payload, 20, out);
    }
    if (part > KG_LOG_CHUNK_SIZE) {
        part = KG_LOG_CHUNK_SIZE;
    }
    put_u16(payload + 12, service->sector_at);
    if (!log->flash.read(log->flash.context, service->sector_address + service->sector_at,
                         payload + 14, part)) {
        service->fetch_left = 0; /* the host asks again */
        return 0;
    }
    service->sector_at += part;
    return write_frame(KG_LOG_FRAME_CHUNK, payload, 14 + part, out);
}

size_t kg_board_service_poll(kg_board_service_t *service, uint32_t uptime_ms, uint8_t *out)
{
    if (service->answers > 0) {
        return send_answer(service, out);
    }
    if (service->listing) {
        return send_list(service, uptime_ms, out);
    }
    return service->fetch_left > 0 ? send_sector(service, out) : 0;
}
