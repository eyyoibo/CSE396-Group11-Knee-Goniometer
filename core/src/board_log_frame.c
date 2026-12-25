/**
 * @file board_log_frame.c
 * @brief Frames and command lines of the board recordings (see kg/board_log.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <string.h>

#include "board_log_internal.h"

#define ESCAPE 0x7D
#define ESCAPE_XOR 0x20
#define PACKET_START 0xAA /* first byte of a live packet */
#define FRAME_HEAD 3      /* type, length */
#define FRAME_CRC 4

/* ------------------------------------------------------------------- writing */

typedef struct {
    uint8_t *out;
    size_t capacity;
    size_t length;
    uint32_t crc;
} frame_writer_t;

static void put_escaped(frame_writer_t *writer, const uint8_t *data, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        uint8_t byte = data[i];

        if (writer->length + 2 > writer->capacity) {
            writer->length = writer->capacity + 1; /* stays too long */
            return;
        }
        if (byte == KG_LOG_FRAME_START || byte == ESCAPE || byte == PACKET_START) {
            writer->out[writer->length++] = ESCAPE;
            byte ^= ESCAPE_XOR;
        }
        writer->out[writer->length++] = byte;
    }
    writer->crc = kg_log_crc32(writer->crc, data, length);
}

size_t kg_log_frame_write(uint8_t type, const uint8_t *payload, size_t length, uint8_t *out,
                          size_t capacity)
{
    frame_writer_t writer = { out, capacity, 1, 0 };
    uint8_t head[FRAME_HEAD];
    uint8_t crc[FRAME_CRC];

    if (length > KG_LOG_PAYLOAD_MAX || capacity == 0) {
        return 0;
    }
    out[0] = KG_LOG_FRAME_START;
    head[0] = type;
    put_u16(head + 1, (uint32_t)length);
    put_escaped(&writer, head, sizeof(head));
    put_escaped(&writer, payload, length);
    put_u32(crc, writer.crc);
    put_escaped(&writer, crc, sizeof(crc));
    return writer.length <= capacity ? writer.length : 0;
}

/* ------------------------------------------------------------------- reading */

void kg_log_frame_reader_init(kg_log_frame_reader_t *reader)
{
    memset(reader, 0, sizeof(*reader));
}

bool kg_log_frame_reader_push(kg_log_frame_reader_t *reader, uint8_t byte, size_t *payload_length)
{
    size_t payload;

    if (byte == KG_LOG_FRAME_START) {
        reader->active = true;
        reader->escaped = false;
        reader->length = 0;
        return false;
    }
    if (!reader->active) {
        return false;
    }
    if (byte == PACKET_START) {
        reader->active = false; /* a live packet: the 0x7E belonged to another one */
        return false;
    }
    if (byte == ESCAPE) {
        reader->active = !reader->escaped;
        reader->escaped = true;
        return false;
    }
    if (reader->escaped) {
        byte ^= ESCAPE_XOR;
        reader->escaped = false;
    }
    reader->data[reader->length++] = byte;
    if (reader->length < FRAME_HEAD) {
        return false;
    }
    payload = get_u16(reader->data + 1);
    if (payload > KG_LOG_PAYLOAD_MAX) {
        reader->active = false;
        return false;
    }
    if (reader->length < FRAME_HEAD + payload + FRAME_CRC) {
        return false;
    }
    reader->active = false;
    if (get_u32(reader->data + FRAME_HEAD + payload)
        != kg_log_crc32(0, reader->data, FRAME_HEAD + payload)) {
        reader->damaged++;
        return false;
    }
    *payload_length = payload;
    return true;
}

/* ------------------------------------------------------------- command lines */

/** Numbers of each command: "" none, d decimal, x hexadecimal. */
static const char *numbers_of(char letter)
{
    switch (letter) {
        case 'L':
        case 'B':
        case 'E':
            return "";
        case 'T':
            return "d";
        case 'X':
            return "dx";
        case 'Q':
            return "ddd";
        default:
            return NULL;
    }
}

/** Reads one number and moves on; false without digits or on overflow. */
static bool read_number(const char **text, unsigned base, uint64_t *out)
{
    const char *start = *text;

    *out = 0;
    for (;; (*text)++) {
        char c = **text;
        unsigned digit = 16;

        if (c >= '0' && c <= '9') {
            digit = (unsigned)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (unsigned)(c - 'a') + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = (unsigned)(c - 'A') + 10;
        }
        if (digit >= base) {
            return *text != start;
        }
        if (*out > (UINT64_MAX - digit) / base) {
            return false;
        }
        *out = *out * base + digit;
    }
}

kg_log_command_t kg_log_command_read(const char *line)
{
    static const kg_log_command_t none;
    kg_log_command_t command = { .letter = line[0] };
    const char *kinds = numbers_of(line[0]);

    if (kinds == NULL) {
        return none;
    }
    line++;
    for (; kinds[command.count] != '\0'; command.count++) {
        if ((command.count > 0 && *line++ != ',')
            || !read_number(&line, kinds[command.count] == 'x' ? 16 : 10,
                            &command.number[command.count])) {
            return none;
        }
    }
    return *line == '\0' ? command : none;
}

void kg_log_command_write(char letter, const uint64_t *numbers, int count,
                          char out[KG_LOG_COMMAND_MAX])
{
    const char *kinds = numbers_of(letter);
    size_t length = 0;

    out[length++] = letter;
    for (int i = 0; i < count; i++) {
        uint64_t value = numbers[i];
        unsigned base = kinds[i] == 'x' ? 16 : 10;
        char digits[20];
        size_t n = 0;

        do {
            digits[n++] = "0123456789abcdef"[value % base];
            value /= base;
        } while (value > 0);
        while (base == 16 && n < 8) {
            digits[n++] = '0';
        }
        if (i > 0 && length < KG_LOG_COMMAND_MAX - 1) {
            out[length++] = ',';
        }
        while (n > 0 && length < KG_LOG_COMMAND_MAX - 1) {
            out[length++] = digits[--n];
        }
    }
    out[length] = '\0';
}
