/**
 * @file test_board_log_transfer.c
 * @brief Transfer of board recordings: frames next to live packets, a link that
 * loses, repeats and damages frames or breaks, two phones, deletion, fuzzing.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/protocol.h"
#include "kg/telemetry_packet.h"
#include "test_board_log_sim.h"

#define SECTORS 24

/* ------------------------------------------------------ a board and its link */

typedef struct {
    int lose;    /* frames per thousand that vanish */
    int repeat;  /* ... arrive twice                */
    int damage;  /* ... with one wrong byte         */
    int cut;     /* ... in which the link breaks    */
    int forge;   /* ... with wrong data and a CRC that fits */
    int live;    /* live packets per step           */
    bool deaf;   /* firmware without these commands */
} link_t;

static struct {
    sim_flash_t flash;
    kg_board_log_t log;
    kg_log_sector_t table[SIM_SECTORS_MAX];
    kg_board_service_t service;
    uint32_t uptime;
    uint32_t random;
    uint32_t sequence;
    link_t link;
    kg_stream_decoder_t old_parser; /* what every existing host has */
    uint64_t frame_bytes;
    long frames;
} board;

/** The phone: what it has stored. */
typedef struct {
    kg_log_client_t client;
    double now;
    kg_log_status_t status;
    kg_log_recording_t list[32];
    int listed;
    uint32_t stored;                   /* sectors */
    uint32_t length[SECTORS];
    uint8_t image[SECTORS][KG_LOG_IMAGE_MAX];
    long sectors_received;
    kg_log_event_t last;
} phone_t;

static phone_t phone;
static phone_t other_phone;

static bool happens(int per_thousand)
{
    return (int)(sim_random(&board.random) % 1000) < per_thousand;
}

static void board_power_on(void)
{
    CHECK(sim_open(&board.flash, &board.log, board.table) == KG_LOG_OK);
    kg_board_service_init(&board.service, &board.log);
    board.uptime = 1000;
}

static void board_new(void)
{
    memset(&board, 0, sizeof(board));
    sim_init(&board.flash, SECTORS);
    board.random = 4711;
    board_power_on();
}

static uint32_t board_record(uint32_t recording, uint32_t samples)
{
    uint32_t id;

    CHECK(kg_board_log_start(&board.log, 1000 + recording, board.uptime, 0, &SIM_SETTINGS)
          == KG_LOG_OK);
    id = board.log.header.id;
    CHECK(sim_append(&board.log, recording, 0, samples) == KG_LOG_OK);
    CHECK(kg_board_log_stop(&board.log) == KG_LOG_OK);
    return id;
}

/** What main.c does with a line. */
static void board_line(const char *line)
{
    if (board.link.deaf) {
        return;
    }
    switch (kg_board_service_command(&board.service, line, board.uptime)) {
        case KG_BOARD_START:
            kg_board_service_answer(&board.service, 'B',
                                    kg_board_log_start(&board.log, 5, board.uptime,
                                                       kg_board_service_unix(&board.service,
                                                                             board.uptime),
                                                       &SIM_SETTINGS),
                                    board.log.header.id);
            break;
        case KG_BOARD_STOP:
            kg_board_service_answer(&board.service, 'E', kg_board_log_stop(&board.log),
                                    board.log.header.id);
            break;
        default:
            break;
    }
}

/** Changes a data byte so that only the checksum of the sector can tell. */
static size_t forge(uint8_t *frame, size_t length)
{
    static kg_log_frame_reader_t reader;
    size_t size = 0;

    kg_log_frame_reader_init(&reader);
    for (size_t i = 0; i < length; i++) {
        kg_log_frame_reader_push(&reader, frame[i], &size);
    }
    if (reader.data[0] != 'D' || size < 21) {
        return length;
    }
    reader.data[3 + size - 1] ^= 1;
    return kg_log_frame_write('D', reader.data + 3, size, frame, KG_LOG_FRAME_MAX);
}

static void phone_event(phone_t *p, const kg_log_event_t *event)
{
    if (event->kind != KG_LOG_EVENT_NONE) {
        p->last = *event;
    }
    switch (event->kind) {
        case KG_LOG_EVENT_STATUS:
            p->status = event->status;
            p->listed = 0;
            break;
        case KG_LOG_EVENT_RECORDING:
            if (CHECK(p->listed < 32)) {
                p->list[p->listed++] = event->recording;
            }
            break;
        case KG_LOG_EVENT_SECTOR:
            CHECK(event->sector == p->stored);
            memcpy(p->image[p->stored], event->image, event->length);
            p->length[p->stored++] = (uint32_t)event->length;
            p->sectors_received++;
            break;
        default:
            break;
    }
}

static void phone_receive(phone_t *p, const uint8_t *data, size_t length)
{
    kg_packet_t packet[64];
    size_t consumed;

    kg_stream_decoder_feed(&board.old_parser, data, length, packet, 64, &consumed);
    CHECK(consumed == length);
    while (length > 0) {
        size_t chunk = 1 + sim_random(&board.random) % 200;
        kg_log_event_t event;
        size_t used;

        chunk = chunk < length ? chunk : length;
        for (size_t at = 0; at < chunk; at += used) {
            used = kg_log_client_feed(&p->client, data + at, chunk - at, p->now, &event);
            CHECK(used > 0);
            phone_event(p, &event);
        }
        data += chunk;
        length -= chunk;
    }
}

static void send_live_packet(phone_t *p)
{
    uint8_t bytes[PACKET_SIZE];
    /* Counts whose bytes look like the start of a frame. */
    const kg_packet_t packet = { board.sequence++, board.uptime, 0x7E7E527E, 0x0004447E, 1, 2 };

    kg_packet_encode(&packet, bytes);
    phone_receive(p, bytes, sizeof(bytes));
}

static void reconnect(phone_t *p)
{
    kg_board_service_disconnect(&board.service);
    kg_log_client_init(&p->client);
}

/** 10 ms of both sides. Returns false if the link broke. */
static bool step(phone_t *p)
{
    char line[KG_LOG_COMMAND_MAX];
    uint8_t frame[KG_LOG_FRAME_MAX];
    kg_log_event_t event;
    size_t length;

    board.uptime += 10;
    p->now += 10;
    if (kg_log_client_poll(&p->client, p->now, line, &event)) {
        CHECK(strpbrk(line, "ZSP") == NULL && strlen(line) < CONFIG_LINE_MAX);
        board_line(line);
    }
    phone_event(p, &event);
    for (int i = 0; i < board.link.live; i++) {
        send_live_packet(p);
    }
    for (int i = 0; i < 3; i++) {
        length = kg_board_service_poll(&board.service, board.uptime, frame);
        if (length == 0) {
            break;
        }
        board.frames++;
        if (happens(board.link.lose)) {
            continue;
        }
        if (happens(board.link.cut)) {
            phone_receive(p, frame, sim_random(&board.random) % length);
            reconnect(p);
            return false;
        }
        if (happens(board.link.damage)) {
            size_t at = sim_random(&board.random) % length;

            frame[at] ^= (uint8_t)(1 + sim_random(&board.random) % 255);
        }
        if (happens(board.link.forge)) {
            length = forge(frame, length);
        }
        board.frame_bytes += length;
        phone_receive(p, frame, length);
        if (happens(board.link.repeat)) {
            board.frame_bytes += length;
            phone_receive(p, frame, length);
        }
        if (i == 0 && board.link.live > 0) {
            send_live_packet(p);
        }
    }
    return true;
}

/** Runs until the request is over; false if the link broke or it was given up. */
static bool finish(phone_t *p)
{
    for (int i = 0; i < 100000; i++) {
        if (p->client.letter == 0 && !p->client.line_waiting) {
            return p->last.kind != KG_LOG_EVENT_FAILED;
        }
        if (!step(p)) {
            return false;
        }
    }
    CHECK(!"the request never ends");
    return false;
}

static bool phone_list(phone_t *p)
{
    CHECK(kg_log_client_list(&p->client));
    return finish(p);
}

static bool phone_fetch(phone_t *p, const kg_log_recording_t *recording)
{
    CHECK(kg_log_client_fetch(&p->client, recording->id, recording->nonce, p->stored,
                              recording->sectors));
    return finish(p);
}

/** Checksum of what the phone has stored. */
static uint32_t phone_checksum(const phone_t *p)
{
    uint32_t checksum = 0;

    for (uint32_t i = 0; i < p->stored; i++) {
        checksum = kg_log_checksum_add(checksum, i, p->length[i],
                                       p->length[i] > 0
                                           ? kg_log_crc32(0, p->image[i], p->length[i]) : 0);
    }
    return checksum;
}

static uint32_t phone_samples(const phone_t *p, uint32_t recording)
{
    uint32_t count = 0;

    for (uint32_t i = 0; i < p->stored; i++) {
        kg_log_reader_t reader;
        kg_log_sample_t sample;

        CHECK(p->length[i] == 0 || kg_log_reader_open(&reader, p->image[i], p->length[i]));
        while (p->length[i] > 0 && kg_log_reader_next(&reader, &sample)) {
            int32_t left;
            int32_t right;

            sim_counts(recording, count, &left, &right);
            CHECK(sample.index == count && sample.left_count == left
                  && sample.right_count == right);
            count++;
        }
    }
    return count;
}

static void phone_new(phone_t *p)
{
    memset(p, 0, sizeof(*p));
    kg_log_client_init(&p->client);
}

/* ------------------------------------------------------------------- frames */

static void test_frames_never_look_like_packets(void)
{
    uint8_t payload[KG_LOG_PAYLOAD_MAX];
    uint8_t frame[KG_LOG_FRAME_MAX];
    kg_log_frame_reader_t reader;
    uint32_t random = 3;

    kg_log_frame_reader_init(&reader);
    for (int round = 0; round < 3000; round++) {
        size_t size = sim_random(&random) % (sizeof(payload) + 1);
        size_t received = 0;
        size_t length;
        int complete = 0;

        for (size_t i = 0; i < size; i++) {
            static const uint8_t nasty[] = { 0xAA, 0x55, 0x7E, 0x7D, 0x8A, 0x5E, 0x5D };

            payload[i] = round % 2 == 0 ? nasty[sim_random(&random) % sizeof(nasty)]
                                        : (uint8_t)sim_random(&random);
        }
        length = kg_log_frame_write('D', payload, size, frame, sizeof(frame));
        CHECK(length > 0 && memchr(frame, PACKET_HEADER_0, length) == NULL);
        CHECK(memchr(frame + 1, KG_LOG_FRAME_START, length - 1) == NULL);
        for (size_t i = 0; i < length; i++) {
            complete += kg_log_frame_reader_push(&reader, frame[i], &received);
        }
        CHECK(complete == 1 && received == size && reader.data[0] == 'D');
        CHECK(memcmp(reader.data + 3, payload, size) == 0);
        CHECK(kg_log_frame_write('D', payload, size, frame, length - 1) == 0);
    }
    memset(payload, 0xAA, sizeof(payload)); /* the longest one fits */
    CHECK(kg_log_frame_write(0xAA, payload, sizeof(payload), frame, sizeof(frame)) > 540);
    CHECK(kg_log_frame_write('D', payload, sizeof(payload) + 1, frame, sizeof(frame)) == 0);
    CHECK(reader.damaged == 0);
}

static void test_existing_hosts_skip_the_frames(void)
{
    long frames[2];

    for (int live = 0; live < 2; live++) {
        board_new();
        phone_new(&phone);
        board.link.live = live * 3;
        board_record(1, 12000);
        CHECK(phone_list(&phone) && phone.listed == 1);
        CHECK(phone_fetch(&phone, &phone.list[0]));
        CHECK(phone_samples(&phone, 1) == 12000);
        CHECK(board.old_parser.packets == board.sequence); /* no live packet is lost ... */
        CHECK(board.old_parser.crc_errors == 0);           /* ... and none is made up    */
        CHECK(board.old_parser.bytes_discarded + board.old_parser.length == board.frame_bytes);
        frames[live] = board.frames;
    }
    CHECK(board.sequence > 200);
    CHECK(frames[0] == frames[1]); /* no frame was lost to a live packet and asked for again */
}

/* ----------------------------------------------------------------- transfer */

static void test_fetch_check_delete(void)
{
    uint32_t id;

    board_new();
    phone_new(&phone);
    board_record(1, 300);
    id = board_record(2, 5000);
    CHECK(phone_list(&phone) && phone.listed == 2);
    CHECK(phone.status.version == KG_LOG_PROTOCOL_VERSION && phone.status.space.total == SECTORS);
    CHECK(phone.list[1].id == id && phone.list[1].samples == 5000);
    CHECK(phone.list[1].duration_ms == 4999 * 20 && phone.list[1].end == KG_LOG_END_USER);
    CHECK(phone_fetch(&phone, &phone.list[1]));
    CHECK(phone.last.kind == KG_LOG_EVENT_FETCH_END && phone.stored == phone.list[1].sectors);
    CHECK(phone_samples(&phone, 2) == 5000);

    /* One wrong bit in the copy: nothing is deleted. */
    phone.image[1][500] ^= 1;
    CHECK(kg_log_client_delete(&phone.client, id, phone_checksum(&phone)));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_ERR_CHECKSUM);
    CHECK(phone_list(&phone) && phone.listed == 2);
    phone.image[1][500] ^= 1;
    CHECK(kg_log_client_delete(&phone.client, id, phone_checksum(&phone)));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_OK);
    CHECK(phone_list(&phone) && phone.listed == 1 && phone.list[0].samples == 300);
}

static void test_bad_link(void)
{
    static const link_t LINKS[] = {
        { .lose = 30 }, { .repeat = 200 }, { .damage = 30 },
        { .lose = 15, .repeat = 50, .damage = 15, .cut = 8, .live = 1 },
        { .cut = 40 }, { .forge = 20 },
    };

    for (size_t n = 0; n < sizeof(LINKS) / sizeof(LINKS[0]); n++) {
        uint32_t id;
        int breaks = 0;
        long sectors;

        board_new();
        phone_new(&phone);
        id = board_record(4, 12000);
        board.link = LINKS[n];
        while (!phone_list(&phone)) {
            reconnect(&phone);
        }
        CHECK(phone.listed == 1);
        sectors = phone.list[0].sectors;
        while (!phone_fetch(&phone, &phone.list[0]) && breaks < 3000) {
            breaks++;
            reconnect(&phone);
        }
        CHECK(phone_samples(&phone, 4) == 12000);
        CHECK(phone.sectors_received == sectors); /* nothing was fetched twice */
        do {
            CHECK(kg_log_client_delete(&phone.client, id, phone_checksum(&phone)));
            if (finish(&phone)) {
                break;
            }
            reconnect(&phone);
        } while (true);
        CHECK(phone.last.result == KG_LOG_OK || phone.last.result == KG_LOG_ERR_NOT_FOUND);
        CHECK(!kg_board_log_next(&board.log, 0, &phone.list[0]));
        printf("board_log_transfer: link %d: %ld frames for %ld sectors, %d connections lost\n",
               (int)n, board.frames, sectors, breaks);
    }
}

/** A list with a hole must not look like a complete one. */
static void test_list_on_a_bad_link(void)
{
    board_new();
    phone_new(&phone);
    for (uint32_t i = 0; i < 12; i++) {
        board_record(i, 50 + i);
    }
    board.link = (link_t){ .lose = 60, .repeat = 60, .damage = 30 };
    for (int round = 0; round < 200; round++) {
        if (!phone_list(&phone)) {
            continue; /* given up, and said so */
        }
        CHECK(phone.listed == 12);
        for (int i = 0; i < phone.listed && i < 12; i++) {
            CHECK(phone.list[i].samples == 50u + (uint32_t)i);
        }
    }
}

static void test_power_loss_during_a_fetch(void)
{
    board_new();
    phone_new(&phone);
    board_record(1, 8000);
    phone_list(&phone);
    kg_log_client_fetch(&phone.client, phone.list[0].id, phone.list[0].nonce, 0,
                        phone.list[0].sectors);
    while (phone.stored < 3) {
        step(&phone);
    }
    board_power_on();
    reconnect(&phone);
    CHECK(phone_list(&phone) && phone.listed == 1);
    CHECK(phone_fetch(&phone, &phone.list[0]) && phone_samples(&phone, 1) == 8000);
    CHECK(phone.sectors_received == (long)phone.list[0].sectors);
}

static void test_unreadable_sector_is_reported(void)
{
    uint32_t samples;

    board_new();
    phone_new(&phone);
    board_record(1, 6000);
    for (uint32_t s = 0; s < SECTORS; s++) {
        if (board.table[s].state == KG_LOG_SECTOR_USED && board.table[s].index == 2) {
            board.flash.bytes[s * KG_LOG_SECTOR_SIZE + 10] ^= 1;
        }
    }
    CHECK(phone_list(&phone));
    CHECK(phone_fetch(&phone, &phone.list[0]));
    CHECK(phone.stored == phone.list[0].sectors && phone.length[2] == 0 && phone.length[3] > 0);
    samples = 0;
    for (uint32_t i = 0; i < phone.stored; i++) {
        kg_log_reader_t reader;
        kg_log_sample_t sample;

        if (phone.length[i] > 0 && kg_log_reader_open(&reader, phone.image[i], phone.length[i])) {
            while (kg_log_reader_next(&reader, &sample)) {
                samples++;
            }
        }
    }
    CHECK(samples < 6000 && samples > 4000);
    CHECK(kg_log_client_delete(&phone.client, phone.list[0].id, phone_checksum(&phone)));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_OK);
}

static void test_two_phones(void)
{
    kg_log_recording_t recording;

    board_new();
    phone_new(&phone);
    phone_new(&other_phone);
    board_record(1, 6000);

    /* The first one gets half of it and goes away. */
    CHECK(phone_list(&phone));
    recording = phone.list[0];
    kg_log_client_fetch(&phone.client, recording.id, recording.nonce, 0, recording.sectors);
    while (phone.stored < recording.sectors / 2) {
        step(&phone);
    }
    reconnect(&phone);

    /* The second one fetches and deletes it; then the id belongs to another recording. */
    CHECK(phone_list(&other_phone) && phone_fetch(&other_phone, &other_phone.list[0]));
    CHECK(kg_log_client_delete(&other_phone.client, recording.id, phone_checksum(&other_phone)));
    CHECK(finish(&other_phone) && other_phone.last.result == KG_LOG_OK);
    while (kg_board_log_erase_ahead(&board.log)) {
    }
    memset(board.flash.bytes, 0xFF, sizeof(board.flash.bytes)); /* worst case: all is forgotten */
    board_power_on();
    CHECK(board_record(3, 6100) == recording.id);

    /* The first one must neither mix the two nor delete the new one. */
    reconnect(&phone);
    CHECK(!phone_fetch(&phone, &recording));
    CHECK(phone.last.kind == KG_LOG_EVENT_FAILED && phone.stored == recording.sectors / 2);
    CHECK(kg_log_client_delete(&phone.client, recording.id, phone_checksum(&other_phone)));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_ERR_CHECKSUM);
    CHECK(phone_list(&phone) && phone.listed == 1 && phone.list[0].nonce != recording.nonce);
}

/* ------------------------------------------------------------ other commands */

static void test_start_and_stop(void)
{
    board_new();
    phone_new(&phone);
    CHECK(kg_log_client_start(&phone.client));
    CHECK(!kg_log_client_list(&phone.client)); /* one request at a time */
    CHECK(finish(&phone) && phone.last.letter == 'B' && phone.last.result == KG_LOG_OK);
    CHECK(board.log.recording);
    sim_append(&board.log, 1, 0, 500);
    CHECK(kg_log_client_start(&phone.client)); /* asked twice: still one recording */
    CHECK(finish(&phone) && phone.last.result == KG_LOG_OK && phone.last.id == 1);
    CHECK(phone_list(&phone) && phone.listed == 1 && phone.list[0].active == 1);
    CHECK(phone.status.flags == KG_LOG_FLAG_RECORDING && phone.status.active_id == 1);
    CHECK(!phone_fetch(&phone, &phone.list[0]) && phone.last.result == KG_LOG_ERR_BUSY);

    /* The recording does not care about the phone. */
    reconnect(&phone);
    sim_append(&board.log, 1, 500, 900);
    CHECK(kg_log_client_stop(&phone.client));
    CHECK(finish(&phone) && phone.last.letter == 'E' && phone.last.result == KG_LOG_OK);
    CHECK(kg_log_client_stop(&phone.client));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_OK);
    CHECK(phone_list(&phone) && phone.list[0].samples == 900 && phone.list[0].active == 0);
}

static void test_full_memory_is_reported(void)
{
    board_new();
    phone_new(&phone);
    kg_board_log_start(&board.log, 1, 0, 0, &SIM_SETTINGS);
    CHECK(sim_append(&board.log, 1, 0, 1000000) == KG_LOG_ERR_FULL);
    CHECK(phone_list(&phone));
    CHECK((phone.status.flags & KG_LOG_FLAG_FULL) != 0 && phone.status.space.free == 0);
    CHECK(phone.list[0].end == KG_LOG_END_FULL);
    CHECK(kg_log_client_start(&phone.client));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_ERR_FULL);
}

static void test_start_time_is_never_invented(void)
{
    const uint64_t noon = 1798200000000ull;
    uint32_t started;

    board_new();
    phone_new(&phone);
    board_record(1, 100);
    board_power_on(); /* how long was it off? */
    started = board.uptime;
    board_record(2, 100);
    CHECK(phone_list(&phone));
    CHECK(phone.list[0].start_unix_ms == 0 && phone.list[1].start_unix_ms == 0);
    CHECK(kg_log_client_set_time(&phone.client, 1234)); /* a phone without a clock */
    CHECK(finish(&phone) && phone.last.result == KG_LOG_ERR_ARGUMENT);

    kg_board_log_start(&board.log, 1, board.uptime, 0, &SIM_SETTINGS); /* still running */
    CHECK(kg_log_client_set_time(&phone.client, noon));
    CHECK(finish(&phone) && phone.last.result == KG_LOG_OK);
    kg_board_log_append(&board.log, board.uptime, 0, 0);
    kg_board_log_stop(&board.log);
    CHECK(phone_list(&phone));
    CHECK((phone.status.flags & KG_LOG_FLAG_TIME_KNOWN) != 0);
    CHECK(phone.list[0].start_unix_ms == 0);
    CHECK(phone.list[1].start_unix_ms <= noon - (board.uptime - started) + 100
          && phone.list[1].start_unix_ms + 100 >= noon - (board.uptime - started));
    CHECK(phone.list[2].start_unix_ms <= noon && phone.list[2].start_unix_ms + 1000 > noon);

    /* After a restart only what was written down is known. */
    board_power_on();
    board.uptime = 100000;
    CHECK(phone_list(&phone));
    CHECK(phone.list[1].start_unix_ms == 0 && phone.list[2].start_unix_ms != 0);
}

static void test_old_firmware(void)
{
    board_new();
    phone_new(&phone);
    board.link.deaf = true;
    board.link.live = 1;
    CHECK(!phone_list(&phone));
    CHECK(phone.last.kind == KG_LOG_EVENT_FAILED && phone.last.silent);
    CHECK(phone.last.result == KG_LOG_ERR_TIMEOUT);
    CHECK(phone.now <= (KG_LOG_CLIENT_ATTEMPTS + 1) * KG_LOG_CLIENT_TIMEOUT_MS);
    board.link.deaf = false;
    CHECK(phone_list(&phone));
    board.link.deaf = true; /* silent, but known to understand the commands */
    CHECK(!phone_list(&phone) && !phone.last.silent);
}

static void test_cancel(void)
{
    board_new();
    phone_new(&phone);
    board_record(1, 6000);
    phone_list(&phone);
    kg_log_client_fetch(&phone.client, 1, phone.list[0].nonce, 0, phone.list[0].sectors);
    while (phone.stored < 2) {
        step(&phone);
    }
    kg_log_client_cancel(&phone.client);
    finish(&phone);
    CHECK(board.service.fetch_left == 0);
    CHECK(phone_fetch(&phone, &phone.list[0]) && phone_samples(&phone, 1) == 6000);
}

static void test_command_lines(void)
{
    static const char *const wrong[] = {
        "Q", "Q1", "Q1,2", "Q1,2,3,4", "Q1,2,3 ", "Q-1,0,1", "Q1,,3", "X1", "X1,xyz", "X,1", "T",
        "T1x", "L1", "BB", "Q99999999999999999999999,0,1", "X4294967297,00000000", "l"
    };
    kg_log_event_t event;
    char line[KG_LOG_COMMAND_MAX];

    board_new();
    board_record(1, 100);
    for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
        kg_board_service_disconnect(&board.service);
        CHECK(kg_board_service_command(&board.service, wrong[i], 0) == KG_BOARD_NOTHING);
        CHECK(board.service.fetch_left == 0 && !board.service.listing);
        CHECK(board.service.answers == (kg_board_service_knows(wrong[i]) ? 1 : 0));
        CHECK(board.service.answers == 0 || board.service.answer[0].result != KG_LOG_OK);
    }
    /* The settings of kg/commands.h stay what they were. */
    CHECK(!kg_board_service_knows("R50") && !kg_board_service_knows("F0")
          && !kg_board_service_knows("G1") && !kg_board_service_knows("D1,1")
          && !kg_board_service_knows("C1") && !kg_board_service_knows(""));

    phone_new(&phone);
    kg_log_client_delete(&phone.client, UINT32_MAX, 0xABC);
    CHECK(kg_log_client_poll(&phone.client, 0, line, &event));
    CHECK_TEXT(line, "X4294967295,00000abc");
}

/* --------------------------------------------------------------------- fuzz */

static void test_fuzz(void)
{
    static uint8_t image[KG_LOG_IMAGE_MAX];
    uint32_t random = 20261225;
    uint32_t id;
    uint32_t checksum;
    size_t length;
    uint32_t address;

    board_new();
    phone_new(&phone);
    id = board_record(1, 3000);

    /* Any bytes for the phone, half of them in intact frames of any content. */
    for (int round = 0; round < 40000; round++) {
        uint8_t payload[64];
        uint8_t frame[KG_LOG_FRAME_MAX];
        kg_log_event_t event;
        size_t size = sim_random(&random) % sizeof(payload);

        if (round % 50 == 0) {
            kg_log_client_init(&phone.client);
            switch (sim_random(&random) % 3) {
                case 0: kg_log_client_list(&phone.client); break;
                case 1: kg_log_client_fetch(&phone.client, 1, 1, 0, 2); break;
                default: kg_log_client_delete(&phone.client, 1, 0); break;
            }
        }
        for (size_t i = 0; i < size; i++) {
            payload[i] = (uint8_t)sim_random(&random);
        }
        if (size > 16) { /* id, nonce and index that fit */
            memset(payload, 0, 16);
            payload[0] = payload[4] = 1;
            payload[8] = (uint8_t)(sim_random(&random) % 3);
            payload[13] = (uint8_t)(sim_random(&random) % 20);
        }
        if (round % 2 == 0) {
            length = kg_log_frame_write((uint8_t)"IRNDCA"[sim_random(&random) % 6], payload, size,
                                        frame, sizeof(frame));
        } else {
            memcpy(frame, payload, size);
            length = size;
        }
        for (size_t at = 0; at < length;) {
            at += kg_log_client_feed(&phone.client, frame + at, length - at, round, &event);
            CHECK(event.length <= KG_LOG_IMAGE_MAX);
        }
    }

    /* Any lines for the board: nothing is deleted. */
    for (int round = 0; round < 40000; round++) {
        static const char LETTERS[] = "LBEQXT0123456789,abcdef";
        char line[KG_LOG_COMMAND_MAX] = { 0 };
        uint8_t frame[KG_LOG_FRAME_MAX];
        size_t size = sim_random(&random) % 12;

        for (size_t i = 0; i < size; i++) {
            line[i] = LETTERS[sim_random(&random) % (i == 0 ? 6 : sizeof(LETTERS) - 1)];
        }
        kg_board_service_command(&board.service, line, (uint32_t)round);
        for (int i = 0; i < 3; i++) {
            CHECK(kg_board_service_poll(&board.service, (uint32_t)round, frame) <= sizeof(frame));
        }
    }
    CHECK(sim_verify(&board.log, id, 1, &checksum) == 3000);

    /* Any damage in a sector image: the reader ends, and never outside of it. */
    CHECK(kg_board_log_image(&board.log, id, 0, &address, &length) == KG_LOG_OK);
    for (int round = 0; round < 3000; round++) {
        kg_log_reader_t reader;
        kg_log_sample_t sample;
        size_t cut = sim_random(&random) % (length + 1);
        int samples = 0;

        memcpy(image, board.log.work, length);
        for (int i = 0; i < round % 4; i++) {
            image[64 + sim_random(&random) % (length - 64)] = (uint8_t)sim_random(&random);
        }
        CHECK(kg_log_image_length(image, cut) <= cut);
        if (kg_log_reader_open(&reader, image, cut)) {
            while (kg_log_reader_next(&reader, &sample)) {
                samples++;
            }
            CHECK(reader.at <= cut && samples <= KG_LOG_SECTOR_SAMPLES);
        }
    }
}

int main(void)
{
    test_frames_never_look_like_packets();
    test_existing_hosts_skip_the_frames();
    test_fetch_check_delete();
    test_bad_link();
    test_list_on_a_bad_link();
    test_power_loss_during_a_fetch();
    test_unreadable_sector_is_reported();
    test_two_phones();
    test_start_and_stop();
    test_full_memory_is_reported();
    test_start_time_is_never_invented();
    test_old_firmware();
    test_cancel();
    test_command_lines();
    test_fuzz();
    return kg_test_result("board_log_transfer");
}
