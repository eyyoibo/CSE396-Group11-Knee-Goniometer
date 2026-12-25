/**
 * @file board_log.h
 * @brief Recordings the ESP32 keeps in its own flash, and their transfer.
 *
 * One file for both ends, in four layers (docs/board_recording.md):
 *
 *   format    how a recording lies in 4 KB flash sectors; reading a sector back
 *   storage   kg_board_log_t: writes, finds and deletes recordings     (board)
 *   service   kg_board_service_t: text commands in, frames out         (board)
 *   client    kg_log_client_t: bytes in, commands and events out       (host)
 *
 * No layer allocates memory, reads a clock or knows ESP-IDF. The firmware, the
 * tests (on a simulated flash) and the simulated board of the phone app run the
 * same code.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_BOARD_LOG_H
#define KG_BOARD_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================== format */

/** Bytes that are erased together. */
#define KG_LOG_SECTOR_SIZE 4096
/** The marker word in front of a sector. It is not part of the image. */
#define KG_LOG_MARKER_SIZE 4
/** Longest sector image: what is transferred, checked and stored by the host. */
#define KG_LOG_IMAGE_MAX (KG_LOG_SECTOR_SIZE - KG_LOG_MARKER_SIZE)
#define KG_LOG_HEADER_SIZE 64
/** Payload of one block; every block is programmed at once. */
#define KG_LOG_BLOCK_MAX 240
/** A sample needs at least 3 bytes, so no sector holds more of them. */
#define KG_LOG_SECTOR_SAMPLES 1360
/** Samples are written at the latest after this time; so much a power cut can cost. */
#define KG_LOG_FLUSH_MS 1000

/** What turns raw counts into angles, as the firmware does it. */
typedef struct {
    int32_t left_offset;     /**< Count at zero degrees                     */
    int32_t right_offset;
    float knee_per_encoder;  /**< Brace ratio                               */
    int8_t left_direction;   /**< +1 or -1                                  */
    int8_t right_direction;
    bool clamp;              /**< Angles limited to 0-180 degrees           */
    uint16_t period_ms;      /**< Intended time between two samples         */
} kg_log_settings_t;

/** Why a recording ended. */
typedef enum {
    KG_LOG_END_NONE = 0,     /**< No end was written: the power was lost    */
    KG_LOG_END_USER = 1,     /**< Button or command                         */
    KG_LOG_END_FULL = 2,     /**< No free sector left                       */
    KG_LOG_END_ERROR = 3     /**< The flash refused to store more           */
} kg_log_end_t;

/** One sample; the time counts from the start of the recording. */
typedef struct {
    uint32_t index;          /**< Number of the sample in the recording     */
    uint32_t time_ms;
    int32_t left_count;      /**< Raw counts, like the live packets         */
    int32_t right_count;
    float left_angle;        /**< Degrees, with the settings of that moment */
    float right_angle;
} kg_log_sample_t;

/** Every sector repeats what is needed to read it alone. */
typedef struct {
    uint32_t id;             /**< Recording                                 */
    uint32_t nonce;          /**< Random, so that an id used again is noticed */
    uint32_t index;          /**< Sector number in the recording            */
    uint32_t write_seq;      /**< Counts every sector ever written          */
    uint32_t boot;           /**< Power-on number                           */
    uint32_t start_uptime_ms;
    uint64_t start_unix_ms;  /**< 0: not known when the sector was written  */
    kg_log_settings_t settings;
    uint32_t samples_before; /**< Samples in the sectors before             */
} kg_log_header_t;

/** Reads the samples of one sector image. */
typedef struct {
    kg_log_header_t header;
    kg_log_settings_t settings; /**< In force at the current position        */
    kg_log_end_t end;           /**< Set once the end block has been reached  */
    uint64_t end_unix_ms;       /**< Start time stored with the end, 0 unknown */
    const uint8_t *image;
    size_t length;
    size_t at;                  /**< First byte that is not read yet          */
    size_t block_end;           /**< End of the payload being read, 0 if none */
    kg_log_sample_t sample;
    bool absolute;              /**< The next sample is a complete one        */
} kg_log_reader_t;

/** @brief Starts reading; false if the image has no valid header. */
bool kg_log_reader_open(kg_log_reader_t *reader, const uint8_t *image, size_t length);

/** @brief Next sample; false at the end of the valid data. */
bool kg_log_reader_next(kg_log_reader_t *reader, kg_log_sample_t *out);

/** @brief Bytes of the image up to the last intact block, 0 without a valid header. */
size_t kg_log_image_length(const uint8_t *image, size_t capacity);

/** @brief CRC-32 (zlib); start with @p crc = 0, continue with the last result. */
uint32_t kg_log_crc32(uint32_t crc, const void *data, size_t length);

/**
 * @brief Checksum of a recording: call once per sector, in order, starting with 0.
 *
 * A sector the board cannot read counts with length 0 and CRC 0.
 */
uint32_t kg_log_checksum_add(uint32_t checksum, uint32_t index, uint32_t length, uint32_t crc);

/* ================================================================= storage */

/** Results of the board; they are also sent as answers. */
typedef enum {
    KG_LOG_OK = 0,
    KG_LOG_ERR_ARGUMENT = 1,
    KG_LOG_ERR_BUSY = 2,      /**< Not while this recording is running       */
    KG_LOG_ERR_FULL = 3,      /**< No free sector; nothing is overwritten    */
    KG_LOG_ERR_NOT_FOUND = 4,
    KG_LOG_ERR_CHECKSUM = 5,  /**< The host does not have what the board has */
    KG_LOG_ERR_FLASH = 6,
    KG_LOG_ERR_TIMEOUT = 7    /**< Only from the client: no or no intact answer */
} kg_log_result_t;

/** The flash of the recordings, addressed from 0. Every function returns false on failure. */
typedef struct {
    void *context;
    bool (*read)(void *context, uint32_t address, void *data, size_t length);
    /** Can only turn bits from 1 to 0. */
    bool (*program)(void *context, uint32_t address, const void *data, size_t length);
    /** Sets the sector at @p address to 0xFF. */
    bool (*erase)(void *context, uint32_t address);
    uint32_t sector_count;
} kg_log_flash_t;

typedef enum {
    KG_LOG_SECTOR_DIRTY = 0, /**< Free, but has to be erased first           */
    KG_LOG_SECTOR_CLEAN,     /**< Erased                                     */
    KG_LOG_SECTOR_USED,      /**< Belongs to a recording                     */
    KG_LOG_SECTOR_DAMAGED,   /**< Data behind an unreadable header; kept     */
    KG_LOG_SECTOR_BAD        /**< Could not be erased since the last start   */
} kg_log_sector_state_t;

/** What the board remembers of a sector. */
typedef struct {
    uint32_t id;
    uint16_t index;
    uint8_t state; /**< kg_log_sector_state_t */
} kg_log_sector_t;

#define KG_LOG_NO_SECTOR UINT32_MAX

/** All functions of one log must be called from one task. */
typedef struct {
    kg_log_flash_t flash;
    kg_log_sector_t *table;   /**< One entry per sector, memory of the caller */
    uint32_t boot;            /**< Larger than that of every stored recording */
    uint32_t head;            /**< Sector written last, KG_LOG_NO_SECTOR      */
    uint32_t next_seq;
    uint32_t next_id;

    /* The running recording */
    bool recording;
    kg_log_end_t last_end;    /**< Why the last recording of this start ended */
    kg_log_header_t header;   /**< Of the current sector                      */
    kg_log_settings_t settings;
    uint32_t sector;
    uint32_t used;            /**< Next free byte of the sector               */
    uint32_t samples;         /**< Programmed samples                         */
    uint32_t last_ms;         /**< Time of the last sample                    */
    kg_log_sample_t previous;
    uint32_t block_ms;        /**< Time of the first sample of the block      */
    uint32_t block_samples;
    uint32_t block_length;
    uint32_t block_limit;     /**< Payload that still fits into the sector    */
    uint8_t block[KG_LOG_BLOCK_MAX + 6];

    uint8_t work[KG_LOG_IMAGE_MAX];
} kg_board_log_t;

/** A stored recording. */
typedef struct {
    uint32_t id;
    uint32_t nonce;
    uint32_t sectors;         /**< Number of sectors, unreadable ones included */
    uint32_t missing;         /**< Unreadable sectors                          */
    uint32_t samples;
    uint32_t duration_ms;
    uint32_t boot;
    uint32_t start_uptime_ms;
    uint64_t start_unix_ms;   /**< 0: unknown                                  */
    uint16_t period_ms;
    uint8_t end;              /**< kg_log_end_t; NONE = interrupted            */
    uint8_t active;           /**< 1: being recorded now                       */
} kg_log_recording_t;

/** Number of sectors in each state. */
typedef struct {
    uint32_t total;
    uint32_t free;            /**< Clean and dirty ones */
    uint32_t clean;
    uint32_t damaged;         /**< Damaged and bad ones */
} kg_log_space_t;

/**
 * @brief Finds the recordings after a start. Finishes a deletion the power cut
 * interrupted; writes nothing else.
 *
 * @param table Memory for flash->sector_count entries that stays valid.
 */
kg_log_result_t kg_board_log_open(kg_board_log_t *log, const kg_log_flash_t *flash,
                                  kg_log_sector_t *table);

/**
 * @brief Starts a recording. KG_LOG_ERR_BUSY if one is running.
 * @param nonce   Any random number.
 * @param unix_ms Time of day, 0 if the board does not know it.
 */
kg_log_result_t kg_board_log_start(kg_board_log_t *log, uint32_t nonce, uint32_t uptime_ms,
                                   uint64_t unix_ms, const kg_log_settings_t *settings);

/**
 * @brief Adds a sample. When the memory is full or fails, the recording is
 * ended and the reason returned; everything before is kept.
 */
kg_log_result_t kg_board_log_append(kg_board_log_t *log, uint32_t uptime_ms, int32_t left_count,
                                    int32_t right_count);

/** @brief New zero, ratio, direction or clamp for the samples that follow. */
kg_log_result_t kg_board_log_settings(kg_board_log_t *log, const kg_log_settings_t *settings);

/** @brief Start time of the running recording, if it became known only now. */
void kg_board_log_set_start(kg_board_log_t *log, uint64_t unix_ms);

/** @brief Ends the recording. KG_LOG_ERR_ARGUMENT if none is running. */
kg_log_result_t kg_board_log_stop(kg_board_log_t *log);

/**
 * @brief Erases one free sector ahead of time. Takes tens of milliseconds.
 * @return true if one was erased: call again when there is time.
 */
bool kg_board_log_erase_ahead(kg_board_log_t *log);

void kg_board_log_space(const kg_board_log_t *log, kg_log_space_t *out);

/** @brief The recording with the smallest id above @p after; false if there is none. */
bool kg_board_log_next(kg_board_log_t *log, uint32_t after, kg_log_recording_t *out);

/**
 * @brief Address and length of the image of a sector; it is then also in log->work.
 * @return KG_LOG_ERR_NOT_FOUND if the recording has no such readable sector.
 */
kg_log_result_t kg_board_log_image(kg_board_log_t *log, uint32_t id, uint32_t index,
                                   uint32_t *address, size_t *length);

/** @brief Deletes a recording if @p checksum is that of its content. */
kg_log_result_t kg_board_log_delete(kg_board_log_t *log, uint32_t id, uint32_t checksum);

/* ================================================================== frames */

/*
 * An answer of the board on the Bluetooth link:
 *
 *   0x7E | type | length (2) | payload | CRC-32 of type, length and payload
 *
 * Behind the 0x7E, the bytes 0x7E, 0x7D and 0xAA are sent as 0x7D and the byte
 * XOR 0x20. So a frame never contains 0xAA, the first byte of a live packet: the
 * packet parser of every existing host skips frames without seeing a header.
 */
#define KG_LOG_FRAME_START 0x7E
#define KG_LOG_CHUNK_SIZE 256
#define KG_LOG_PAYLOAD_MAX (KG_LOG_CHUNK_SIZE + 16)
/** Longest frame, if every byte had to be escaped. */
#define KG_LOG_FRAME_MAX (1 + 2 * (3 + KG_LOG_PAYLOAD_MAX + 4))

typedef enum {
    KG_LOG_FRAME_STATUS = 'I',     /**< Board and memory; opens a list         */
    KG_LOG_FRAME_RECORDING = 'R',  /**< One entry of the list                  */
    KG_LOG_FRAME_LIST_END = 'N',   /**< Number of entries                      */
    KG_LOG_FRAME_CHUNK = 'D',      /**< Piece of a sector image                */
    KG_LOG_FRAME_SECTOR_END = 'C', /**< Length and CRC-32 of the sector image  */
    KG_LOG_FRAME_ANSWER = 'A'      /**< Result of a command                    */
} kg_log_frame_type_t;

/** Finds frames in the received bytes; live packets in between are skipped. */
typedef struct {
    bool active;
    bool escaped;
    size_t length;
    uint64_t damaged; /**< Wrong CRC; also live packets that began like a frame */
    uint8_t data[3 + KG_LOG_PAYLOAD_MAX + 4];
} kg_log_frame_reader_t;

/** @brief Writes a frame. Returns its length, 0 if it does not fit. */
size_t kg_log_frame_write(uint8_t type, const uint8_t *payload, size_t length, uint8_t *out,
                          size_t capacity);

void kg_log_frame_reader_init(kg_log_frame_reader_t *reader);

/** @brief Takes one byte; true if it completed a frame (type data[0], payload data + 3). */
bool kg_log_frame_reader_push(kg_log_frame_reader_t *reader, uint8_t byte, size_t *payload_length);

/* ================================================================= service */

/*
 * Commands of the host, text lines like the settings (kg/commands.h). No line
 * contains Z, S or P, which the firmware acts on at once, and none is longer
 * than its line buffer. Older firmware ignores them.
 *
 *   L                      status and list
 *   B                      begin a recording
 *   E                      end it
 *   Q<id>,<first>,<count>  send sectors; a new Q replaces the old, count 0 stops
 *   X<id>,<checksum>       delete; checksum as 8 hexadecimal digits
 *   T<ms>                  time of day, milliseconds since 1970
 */
#define KG_LOG_COMMAND_MAX 32

#define KG_LOG_FLAG_RECORDING 1u
#define KG_LOG_FLAG_FULL 2u        /**< The memory is full                     */
#define KG_LOG_FLAG_TIME_KNOWN 4u

typedef struct {
    uint32_t version;              /**< Of the frames, KG_LOG_PROTOCOL_VERSION */
    uint32_t flags;
    uint32_t boot;
    uint32_t uptime_ms;
    uint64_t unix_ms;              /**< 0: the board does not know the time    */
    uint32_t active_id;            /**< Running recording, 0 if none           */
    kg_log_space_t space;
} kg_log_status_t;

#define KG_LOG_PROTOCOL_VERSION 1

/** Things a command asks the firmware to do, because they need its clock and settings. */
typedef enum { KG_BOARD_NOTHING = 0, KG_BOARD_START, KG_BOARD_STOP } kg_board_request_t;

typedef struct {
    kg_board_log_t *log;
    uint64_t unix_at_boot_ms;      /**< Time of day at uptime 0, 0 if unknown  */

    bool listing;
    bool list_open;                /**< The status of the list has been sent   */
    uint32_t list_after;
    uint32_t list_count;

    uint32_t fetch_left;           /**< Sectors still to send                  */
    uint32_t fetch_id;
    uint32_t fetch_index;
    bool sector_open;
    uint32_t sector_nonce;
    uint32_t sector_address;
    uint32_t sector_length;
    uint32_t sector_at;
    uint32_t sector_crc;

    uint8_t answers;               /**< Waiting answers                        */
    struct {
        uint8_t letter;
        uint8_t result;
        uint32_t id;
    } answer[4];
} kg_board_service_t;

void kg_board_service_init(kg_board_service_t *service, kg_board_log_t *log);

/** @brief The host is gone: nothing more to send. A running recording goes on. */
void kg_board_service_disconnect(kg_board_service_t *service);

/** @brief True if the line starts with one of the letters above. */
bool kg_board_service_knows(const char *line);

/**
 * @brief Acts on a line (without line end).
 * @return What the firmware has to do; it reports the result with
 *         kg_board_service_answer().
 */
kg_board_request_t kg_board_service_command(kg_board_service_t *service, const char *line,
                                            uint32_t uptime_ms);

void kg_board_service_answer(kg_board_service_t *service, char letter, kg_log_result_t result,
                             uint32_t id);

/** @brief Time of day at an uptime of this start, 0 if unknown. */
uint64_t kg_board_service_unix(const kg_board_service_t *service, uint32_t uptime_ms);

/**
 * @brief Next frame for the host; call again when it has been sent.
 * @param out KG_LOG_FRAME_MAX bytes.
 * @return Its length, 0 if there is nothing to send.
 */
size_t kg_board_service_poll(kg_board_service_t *service, uint32_t uptime_ms, uint8_t *out);

/* ================================================================== client */

/** Without an answer for this time the client asks again ... */
#define KG_LOG_CLIENT_TIMEOUT_MS 1500
/** ... and gives up after so many questions without any progress. */
#define KG_LOG_CLIENT_ATTEMPTS 4

typedef enum {
    KG_LOG_EVENT_NONE = 0,
    KG_LOG_EVENT_STATUS,      /**< A list begins: forget the entries of the last one */
    KG_LOG_EVENT_RECORDING,   /**< One entry                                         */
    KG_LOG_EVENT_LIST_END,    /**< The list is complete                              */
    KG_LOG_EVENT_SECTOR,      /**< Next sector, checked; length 0 = unreadable       */
    KG_LOG_EVENT_FETCH_END,   /**< All sectors were delivered                        */
    KG_LOG_EVENT_ANSWER,      /**< Result of B, E, X or T                            */
    KG_LOG_EVENT_FAILED       /**< The request was given up, see result and silent   */
} kg_log_event_kind_t;

typedef struct {
    kg_log_event_kind_t kind;
    char letter;                  /**< Command the event belongs to              */
    kg_log_result_t result;
    bool silent;                  /**< FAILED: the board never answered; with a
                                       fresh connection its firmware is too old  */
    uint32_t id;
    kg_log_status_t status;
    kg_log_recording_t recording;
    uint32_t sector;              /**< SECTOR: its index                         */
    const uint8_t *image;         /**< SECTOR: valid until the next call         */
    size_t length;
} kg_log_event_t;

/** One request at a time. The caller gives the time; only differences matter. */
typedef struct {
    kg_log_frame_reader_t reader;
    char letter;                  /**< Running request, 0 if none                */
    char line[KG_LOG_COMMAND_MAX];
    bool line_waiting;            /**< @c line has to be sent                    */
    int attempts;                 /**< Questions since the last progress         */
    double asked_ms;
    bool heard;                   /**< The board answered since the connection   */
    bool resync;                  /**< Asked again: skip frames until it begins  */

    uint32_t id;
    uint32_t nonce;
    uint32_t want;                /**< Next sector                               */
    uint32_t total;

    bool list_open;
    uint32_t list_last;           /**< Highest id received                       */
    uint32_t list_count;

    bool sector_open;             /**< Chunks from 0 to image_length are there   */
    size_t image_length;
    uint8_t image[KG_LOG_IMAGE_MAX];
} kg_log_client_t;

/** @brief Also after every new connection: forgets the running request. */
void kg_log_client_init(kg_log_client_t *client);

/** Requests. False if another one is running. */
bool kg_log_client_list(kg_log_client_t *client);
bool kg_log_client_start(kg_log_client_t *client);
bool kg_log_client_stop(kg_log_client_t *client);
bool kg_log_client_set_time(kg_log_client_t *client, uint64_t unix_ms);
/** Sectors from @p first (what the host already has) to @p total. */
bool kg_log_client_fetch(kg_log_client_t *client, uint32_t id, uint32_t nonce, uint32_t first,
                         uint32_t total);
/** Only after the stored copy has been read back; @p checksum is that of the copy. */
bool kg_log_client_delete(kg_log_client_t *client, uint32_t id, uint32_t checksum);
/** Stops a fetch; the sectors delivered so far stay valid. */
void kg_log_client_cancel(kg_log_client_t *client);

/**
 * @brief Call about ten times a second: gives the next line to send and
 * notices a silent board.
 * @return true if @p line has to be sent (with its line end).
 */
bool kg_log_client_poll(kg_log_client_t *client, double now_ms, char line[KG_LOG_COMMAND_MAX],
                        kg_log_event_t *event);

/**
 * @brief Takes received bytes up to the first event.
 * @return Number of bytes used; call again with the rest.
 */
size_t kg_log_client_feed(kg_log_client_t *client, const uint8_t *data, size_t length,
                          double now_ms, kg_log_event_t *event);

#ifdef __cplusplus
}
#endif

#endif /* KG_BOARD_LOG_H */
