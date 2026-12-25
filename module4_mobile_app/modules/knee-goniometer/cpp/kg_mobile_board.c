/**
 * @file kg_mobile_board.c
 * @brief Recordings on the board, as the phone app calls them (see kg_mobile.h).
 *
 * The log client is what the app uses with a real board. The simulated board
 * runs the firmware's own storage and answers on memory instead of a flash.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg_mobile.h"

#include <string.h>

/* ------------------------------------------------------------------- client */

void kg_mobile_log_init(kg_mobile_log_t *log)
{
    kg_log_client_init(&log->client);
}

int kg_mobile_log_request(kg_mobile_log_t *log, int letter, double a, double b, int first,
                          int total)
{
    kg_log_client_t *client = &log->client;

    switch (letter) {
        case 'L': return kg_log_client_list(client);
        case 'B': return kg_log_client_start(client);
        case 'E': return kg_log_client_stop(client);
        case 'T': return kg_log_client_set_time(client, (uint64_t)a);
        case 'Q': return kg_log_client_fetch(client, (uint32_t)a, (uint32_t)b, (uint32_t)first,
                                             (uint32_t)total);
        case 'X': return kg_log_client_delete(client, (uint32_t)a, (uint32_t)b);
        case 0: kg_log_client_cancel(client); return 1;
        default: return 0;
    }
}

static void write_event(const kg_log_event_t *event, double *out)
{
    double *value = out + KG_MOBILE_EVENT_DATA;

    memset(out, 0, KG_MOBILE_EVENT_VALUES * sizeof(*out));
    out[KG_MOBILE_EVENT_KIND] = event->kind;
    out[KG_MOBILE_EVENT_LETTER] = event->letter;
    out[KG_MOBILE_EVENT_RESULT] = event->result;
    out[KG_MOBILE_EVENT_SILENT] = event->silent ? 1.0 : 0.0;
    out[KG_MOBILE_EVENT_ID] = event->id;
    if (event->kind == KG_LOG_EVENT_STATUS) {
        const kg_log_status_t *s = &event->status;

        value[KG_MOBILE_STATUS_VERSION] = s->version;
        value[KG_MOBILE_STATUS_FLAGS] = s->flags;
        value[KG_MOBILE_STATUS_BOOT] = s->boot;
        value[KG_MOBILE_STATUS_UPTIME_MS] = s->uptime_ms;
        value[KG_MOBILE_STATUS_UNIX_MS] = (double)s->unix_ms;
        value[KG_MOBILE_STATUS_ACTIVE_ID] = s->active_id;
        value[KG_MOBILE_STATUS_SECTORS] = s->space.total;
        value[KG_MOBILE_STATUS_FREE] = s->space.free;
        value[KG_MOBILE_STATUS_DAMAGED] = s->space.damaged;
    } else if (event->kind == KG_LOG_EVENT_RECORDING) {
        const kg_log_recording_t *r = &event->recording;

        value[KG_MOBILE_RECORDING_ID] = r->id;
        value[KG_MOBILE_RECORDING_NONCE] = r->nonce;
        value[KG_MOBILE_RECORDING_SECTORS] = r->sectors;
        value[KG_MOBILE_RECORDING_MISSING] = r->missing;
        value[KG_MOBILE_RECORDING_SAMPLES] = r->samples;
        value[KG_MOBILE_RECORDING_DURATION_MS] = r->duration_ms;
        value[KG_MOBILE_RECORDING_START_UNIX_MS] = (double)r->start_unix_ms;
        value[KG_MOBILE_RECORDING_PERIOD_MS] = r->period_ms;
        value[KG_MOBILE_RECORDING_END] = r->end;
        value[KG_MOBILE_RECORDING_ACTIVE] = r->active;
    } else if (event->kind == KG_LOG_EVENT_SECTOR) {
        value[KG_MOBILE_SECTOR_INDEX] = event->sector;
        value[KG_MOBILE_SECTOR_LENGTH] = (double)event->length;
    }
}

int kg_mobile_log_poll(kg_mobile_log_t *log, double now_ms, uint8_t *line, int capacity,
                       double *event)
{
    char text[KG_LOG_COMMAND_MAX];
    kg_log_event_t found;
    size_t length = 0;

    if (kg_log_client_poll(&log->client, now_ms, text, &found)) {
        length = strlen(text);
        if (capacity < (int)length + 1) {
            length = 0;
        } else {
            memcpy(line, text, length);
            line[length++] = '\n';
        }
    }
    write_event(&found, event);
    return (int)length;
}

int kg_mobile_log_feed(kg_mobile_log_t *log, const uint8_t *data, int from, int length,
                       double now_ms, double *event, uint8_t *image)
{
    kg_log_event_t found;
    size_t used;

    if (from < 0 || from >= length) {
        return 0;
    }
    used = kg_log_client_feed(&log->client, data + from, (size_t)(length - from), now_ms, &found);
    write_event(&found, event);
    if (found.kind == KG_LOG_EVENT_SECTOR && found.length > 0) {
        memcpy(image, found.image, found.length);
    }
    return (int)used;
}

double kg_mobile_log_crc(const uint8_t *data, int length)
{
    return kg_log_crc32(0, data, length > 0 ? (size_t)length : 0);
}

double kg_mobile_log_checksum(double checksum, int index, int length, double crc)
{
    return kg_log_checksum_add((uint32_t)checksum, (uint32_t)index, (uint32_t)length,
                               (uint32_t)crc);
}

int kg_mobile_log_decode(const uint8_t *image, int length, double *out)
{
    kg_log_reader_t reader;
    kg_log_sample_t sample;
    int count = 0;

    if (length <= 0 || !kg_log_reader_open(&reader, image, (size_t)length)) {
        return 0;
    }
    while (count < KG_LOG_SECTOR_SAMPLES && kg_log_reader_next(&reader, &sample)) {
        out[KG_MOBILE_PACKET_SEQ] = sample.index;
        out[KG_MOBILE_PACKET_TIMESTAMP_MS] = sample.time_ms;
        out[KG_MOBILE_PACKET_LEFT_COUNT] = sample.left_count;
        out[KG_MOBILE_PACKET_RIGHT_COUNT] = sample.right_count;
        out[KG_MOBILE_PACKET_LEFT_ANGLE] = sample.left_angle;
        out[KG_MOBILE_PACKET_RIGHT_ANGLE] = sample.right_angle;
        out += KG_MOBILE_PACKET_VALUES;
        count++;
    }
    return count;
}

/* --------------------------------------------------------- simulated board */

static bool memory_read(void *context, uint32_t address, void *data, size_t length)
{
    memcpy(data, (const uint8_t *)context + address, length);
    return true;
}

static bool memory_program(void *context, uint32_t address, const void *data, size_t length)
{
    uint8_t *cell = (uint8_t *)context + address;

    for (size_t i = 0; i < length; i++) {
        cell[i] &= ((const uint8_t *)data)[i];
    }
    return true;
}

static bool memory_erase(void *context, uint32_t address)
{
    memset((uint8_t *)context + address, 0xFF, KG_LOG_SECTOR_SIZE);
    return true;
}

/** The state may have moved since the last call. */
static void find_memory(kg_mobile_board_t *board)
{
    board->log.flash.context = board->flash;
    board->log.flash.read = memory_read;
    board->log.flash.program = memory_program;
    board->log.flash.erase = memory_erase;
    board->log.table = board->table;
    board->service.log = &board->log;
}

void kg_mobile_board_init(kg_mobile_board_t *board, int keep)
{
    if (keep == 0) {
        memset(board, 0, sizeof(*board));
        memset(board->flash, 0xFF, sizeof(board->flash));
    }
    find_memory(board);
    board->log.flash.sector_count = KG_MOBILE_BOARD_SECTORS;
    {
        const kg_log_flash_t flash = board->log.flash;

        kg_board_log_open(&board->log, &flash, board->table);
    }
    kg_board_service_init(&board->service, &board->log);
}

void kg_mobile_board_settings(kg_mobile_board_t *board, int left_offset, int right_offset,
                              int left_direction, int right_direction, double ratio, int clamp)
{
    find_memory(board);
    board->settings = (kg_log_settings_t){
        .left_offset = left_offset,
        .right_offset = right_offset,
        .knee_per_encoder = (float)ratio,
        .left_direction = (int8_t)left_direction,
        .right_direction = (int8_t)right_direction,
        .clamp = clamp != 0,
        .period_ms = 20,
    };
    if (board->log.recording) {
        kg_board_log_settings(&board->log, &board->settings);
    }
}

int kg_mobile_board_command(kg_mobile_board_t *board, const uint8_t *line, int length,
                            double uptime_ms, double random)
{
    char text[KG_LOG_COMMAND_MAX] = { 0 };
    uint32_t now = (uint32_t)uptime_ms;
    kg_log_result_t result;
    uint32_t id;

    if (length <= 0 || length >= (int)sizeof(text)) {
        return 0;
    }
    memcpy(text, line, (size_t)length);
    if (!kg_board_service_knows(text)) {
        return 0;
    }
    find_memory(board);
    switch (kg_board_service_command(&board->service, text, now)) {
        case KG_BOARD_START:
            result = kg_board_log_start(&board->log, (uint32_t)random, now,
                                        kg_board_service_unix(&board->service, now),
                                        &board->settings);
            kg_board_service_answer(&board->service, 'B', result, board->log.header.id);
            break;
        case KG_BOARD_STOP:
            id = board->log.header.id;
            result = kg_board_log_stop(&board->log);
            kg_board_service_answer(&board->service, 'E', result, id);
            break;
        default:
            break;
    }
    return 1;
}

int kg_mobile_board_sample(kg_mobile_board_t *board, double uptime_ms, int left_count,
                           int right_count)
{
    find_memory(board);
    if (board->log.recording) {
        kg_board_log_append(&board->log, (uint32_t)uptime_ms, left_count, right_count);
    }
    return board->log.recording ? 1 : 0;
}

int kg_mobile_board_poll(kg_mobile_board_t *board, double uptime_ms, uint8_t *frame)
{
    find_memory(board);
    return (int)kg_board_service_poll(&board->service, (uint32_t)uptime_ms, frame);
}

void kg_mobile_board_disconnect(kg_mobile_board_t *board)
{
    find_memory(board);
    kg_board_service_disconnect(&board->service);
}
