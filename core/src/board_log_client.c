/**
 * @file board_log_client.c
 * @brief The host's side of the transfer (see kg/board_log.h).
 *
 * The link itself loses nothing, but it can break at any byte, the board drops
 * what the radio does not take, and a phone can be slow. So every request can
 * be repeated without harm, and sectors are taken strictly in order: whatever
 * is wrong, the client asks again from the first sector it does not have.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <string.h>

#include "board_log_internal.h"

void kg_log_client_init(kg_log_client_t *client)
{
    memset(client, 0, sizeof(*client));
}

/* ----------------------------------------------------------------- requests */

static bool request(kg_log_client_t *client, char letter, const uint64_t *numbers, int count)
{
    if (client->letter != 0 || client->line_waiting) {
        return false;
    }
    kg_log_command_write(letter, numbers, count, client->line);
    client->letter = letter;
    client->line_waiting = true;
    client->attempts = 0;
    client->list_open = false;
    return true;
}

bool kg_log_client_list(kg_log_client_t *client)
{
    return request(client, 'L', NULL, 0);
}

bool kg_log_client_start(kg_log_client_t *client)
{
    return request(client, 'B', NULL, 0);
}

bool kg_log_client_stop(kg_log_client_t *client)
{
    return request(client, 'E', NULL, 0);
}

bool kg_log_client_set_time(kg_log_client_t *client, uint64_t unix_ms)
{
    return request(client, 'T', &unix_ms, 1);
}

bool kg_log_client_delete(kg_log_client_t *client, uint32_t id, uint32_t checksum)
{
    const uint64_t numbers[2] = { id, checksum };

    if (!request(client, 'X', numbers, 2)) {
        return false;
    }
    client->id = id;
    return true;
}

static void write_fetch(kg_log_client_t *client)
{
    const uint64_t numbers[3] = { client->id, client->want, client->total - client->want };

    kg_log_command_write('Q', numbers, 3, client->line);
}

bool kg_log_client_fetch(kg_log_client_t *client, uint32_t id, uint32_t nonce, uint32_t first,
                         uint32_t total)
{
    if (first > total || total > UINT16_MAX + 1u || !request(client, 'Q', NULL, 0)) {
        return false;
    }
    client->id = id;
    client->nonce = nonce;
    client->want = first;
    client->total = total;
    client->resync = true;
    client->sector_open = false;
    client->line_waiting = first < total;
    write_fetch(client);
    return true;
}

void kg_log_client_cancel(kg_log_client_t *client)
{
    if (client->letter == 'Q') {
        const uint64_t numbers[3] = { client->id, 0, 0 };

        kg_log_command_write('Q', numbers, 3, client->line);
        client->letter = 0;
        client->line_waiting = true;
    }
}

static void ask_again(kg_log_client_t *client)
{
    if (client->letter == 'Q') {
        client->sector_open = false;
        client->resync = true;
        write_fetch(client);
    }
    client->list_open = false;
    client->line_waiting = true;
}

/* ------------------------------------------------------------------- events */

static void fail(kg_log_client_t *client, kg_log_event_t *event, kg_log_result_t result)
{
    event->kind = KG_LOG_EVENT_FAILED;
    event->letter = client->letter;
    event->result = result;
    event->id = client->id;
    event->silent = !client->heard;
    client->letter = 0;
    client->line_waiting = false;
}

bool kg_log_client_poll(kg_log_client_t *client, double now_ms, char line[KG_LOG_COMMAND_MAX],
                        kg_log_event_t *event)
{
    memset(event, 0, sizeof(*event));
    if (client->letter == 0 && !client->line_waiting) {
        return false;
    }
    if (client->letter == 'Q' && client->want >= client->total) {
        event->kind = KG_LOG_EVENT_FETCH_END;
        event->letter = 'Q';
        event->id = client->id;
        client->letter = 0;
        return false;
    }
    if (!client->line_waiting) {
        if (now_ms - client->asked_ms < KG_LOG_CLIENT_TIMEOUT_MS) {
            return false;
        }
        ask_again(client);
    }
    if (client->letter != 0 && client->attempts >= KG_LOG_CLIENT_ATTEMPTS) {
        fail(client, event, KG_LOG_ERR_TIMEOUT);
        return false;
    }
    memcpy(line, client->line, KG_LOG_COMMAND_MAX);
    client->line_waiting = false;
    client->asked_ms = now_ms;
    client->attempts++;
    return true;
}

/* ------------------------------------------------------------------- frames */

static void take_status(const uint8_t *in, kg_log_status_t *out)
{
    out->version = get_u16(in);
    out->flags = get_u16(in + 2);
    out->boot = get_u32(in + 4);
    out->uptime_ms = get_u32(in + 8);
    out->unix_ms = get_u64(in + 12);
    out->active_id = get_u32(in + 20);
    out->space.total = get_u32(in + 24);
    out->space.free = get_u32(in + 28);
    out->space.clean = get_u32(in + 32);
    out->space.damaged = get_u32(in + 36);
}

static void take_recording(const uint8_t *in, kg_log_recording_t *out)
{
    out->id = get_u32(in);
    out->nonce = get_u32(in + 4);
    out->sectors = get_u32(in + 8);
    out->missing = get_u32(in + 12);
    out->samples = get_u32(in + 16);
    out->duration_ms = get_u32(in + 20);
    out->boot = get_u32(in + 24);
    out->start_uptime_ms = get_u32(in + 28);
    out->start_unix_ms = get_u64(in + 32);
    out->period_ms = (uint16_t)get_u16(in + 40);
    out->end = in[42];
    out->active = in[43];
}

/** The three kinds of frames of a list. */
static void take_list(kg_log_client_t *client, uint8_t type, const uint8_t *in, size_t length,
                      kg_log_event_t *event)
{
    if (type == KG_LOG_FRAME_STATUS && length >= 40) {
        client->list_open = true;
        client->list_last = 0;
        client->list_count = 0;
        event->kind = KG_LOG_EVENT_STATUS;
        take_status(in, &event->status);
    } else if (!client->list_open) {
        return; /* rest of a list that was asked for again */
    } else if (type == KG_LOG_FRAME_RECORDING && length >= 44) {
        take_recording(in, &event->recording);
        if (event->recording.id > client->list_last) {
            client->list_last = event->recording.id;
            client->list_count++;
            event->kind = KG_LOG_EVENT_RECORDING;
        }
    } else if (type == KG_LOG_FRAME_LIST_END && length >= 4) {
        if (get_u32(in) != client->list_count) {
            ask_again(client);
            return;
        }
        event->kind = KG_LOG_EVENT_LIST_END;
        client->letter = 0;
        client->line_waiting = false;
    }
}

static bool is_expected(const kg_log_client_t *client, const uint8_t *in)
{
    return get_u32(in) == client->id && get_u32(in + 4) == client->nonce;
}

static void take_chunk(kg_log_client_t *client, const uint8_t *in, size_t length)
{
    uint32_t index = get_u32(in + 8);
    size_t offset = get_u16(in + 12);
    size_t part = length - 14;

    if (index == client->want && offset == 0) {
        client->sector_open = true;
        client->resync = false;
        client->image_length = 0;
    }
    if (client->resync || index < client->want) {
        return;
    }
    if (index > client->want || !client->sector_open || offset > client->image_length
        || offset + part > sizeof(client->image)) {
        ask_again(client);
        return;
    }
    if (offset == client->image_length) { /* otherwise the chunk came twice */
        memcpy(client->image + offset, in + 14, part);
        client->image_length += part;
    }
}

static void take_sector_end(kg_log_client_t *client, const uint8_t *in, kg_log_event_t *event)
{
    uint32_t index = get_u32(in + 8);
    uint32_t length = get_u32(in + 12);

    if (index < client->want || (client->resync && !(index == client->want && length == 0))) {
        return;
    }
    if (index > client->want
        || (length > 0
            && (!client->sector_open || length != client->image_length
                || get_u32(in + 16) != kg_log_crc32(0, client->image, length)))) {
        ask_again(client);
        return;
    }
    event->kind = KG_LOG_EVENT_SECTOR;
    event->sector = index;
    event->image = client->image;
    event->length = length;
    client->want++;
    client->attempts = 0;
    client->sector_open = false;
    client->resync = false;
    client->line_waiting = false;
}

static void take_answer(kg_log_client_t *client, const uint8_t *in, kg_log_event_t *event)
{
    char letter = (char)in[0];
    kg_log_result_t result = (kg_log_result_t)in[1];
    uint32_t id = get_u32(in + 2);

    if (letter != client->letter || ((letter == 'X' || letter == 'Q') && id != client->id)) {
        return;
    }
    if (letter == 'Q') {
        fail(client, event, result);
        return;
    }
    if (letter == 'X' && result == KG_LOG_ERR_NOT_FOUND && client->attempts > 1) {
        result = KG_LOG_OK; /* the answer to the first question was lost */
    }
    event->kind = KG_LOG_EVENT_ANSWER;
    event->result = result;
    event->id = id;
    client->letter = 0;
    client->line_waiting = false;
}

static void take_frame(kg_log_client_t *client, size_t length, double now_ms,
                       kg_log_event_t *event)
{
    uint8_t type = client->reader.data[0];
    const uint8_t *in = client->reader.data + 3;

    client->heard = true;
    event->letter = client->letter;
    if (client->letter == 0) {
        return;
    }
    client->asked_ms = now_ms; /* the board is alive */
    if (type == KG_LOG_FRAME_ANSWER && length >= 6) {
        take_answer(client, in, event);
    } else if (client->letter == 'L') {
        take_list(client, type, in, length, event);
    } else if (client->letter == 'Q' && client->want < client->total) {
        if (type == KG_LOG_FRAME_CHUNK && length > 14 && is_expected(client, in)) {
            take_chunk(client, in, length);
        } else if (type == KG_LOG_FRAME_SECTOR_END && length >= 20 && is_expected(client, in)) {
            take_sector_end(client, in, event);
            event->id = client->id;
        }
    }
}

size_t kg_log_client_feed(kg_log_client_t *client, const uint8_t *data, size_t length,
                          double now_ms, kg_log_event_t *event)
{
    size_t used = 0;

    memset(event, 0, sizeof(*event));
    while (used < length && event->kind == KG_LOG_EVENT_NONE) {
        size_t payload;

        if (kg_log_frame_reader_push(&client->reader, data[used++], &payload)) {
            take_frame(client, payload, now_ms, event);
        }
    }
    return used;
}
