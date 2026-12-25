/**
 * @file recorder.c
 * @brief Recordings on the board itself (see recorder.h).
 *
 * While the flash erases (45 ms, at worst 400 ms) or programs (about 1 ms) a
 * piece, both processors can only run code from RAM: every task stands still.
 * Therefore:
 *
 *  - Samples are taken by a hardware timer interrupt that lies in RAM together
 *    with the counter driver (sdkconfig.defaults), and wait in a ring in RAM.
 *    Neither the flash nor Bluetooth can delay or drop one of them.
 *  - Free sectors are erased ahead of time, when nothing is recorded or
 *    streamed. A recording then only programs about 250 bytes once a second.
 *  - Only if no erased sector is left, one is erased during the recording. The
 *    live stream then pauses for that time; the recording does not.
 *
 * One task owns the log. The Bluetooth callback only puts lines into a queue.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "recorder.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_timer.h"

#include "config.h"
#include "kg/telemetry_packet.h" /* CONFIG_LINE_MAX */

static const char *TAG = "RECORDER";

#define TIMER_HZ 1000000
#define RING_SIZE 256 /* a power of two; 5 s at 50 Hz */
#define SECTORS_MAX 640
#define TASK_WAIT_MS 10

_Static_assert((RING_SIZE & (RING_SIZE - 1)) == 0, "RING_SIZE must be a power of two");
_Static_assert(TIMER_HZ % LOG_RATE_HZ == 0 && LOG_RATE_HZ <= 200, "unusable LOG_RATE_HZ");

/* ------------------------------------------------------------------- sampling */

typedef struct {
    int64_t time_us;
    int32_t left;
    int32_t right;
} raw_sample_t;

static recorder_config_t s_config;
static gptimer_handle_t s_timer;

/* One writer (the interrupt) and one reader (the task). The numbers only grow. */
static DRAM_ATTR raw_sample_t s_ring[RING_SIZE];
static DRAM_ATTR atomic_uint s_ring_written;
static DRAM_ATTR atomic_uint s_ring_read;
static DRAM_ATTR atomic_uint s_ring_lost;

/** Runs while the flash is busy: only RAM code and data, no 64-bit division. */
static bool IRAM_ATTR on_sample_timer(gptimer_handle_t timer,
                                      const gptimer_alarm_event_data_t *event, void *context)
{
    unsigned written = atomic_load_explicit(&s_ring_written, memory_order_relaxed);
    raw_sample_t *slot = &s_ring[written & (RING_SIZE - 1)];
    int left = 0;
    int right = 0;

    (void)timer;
    (void)event;
    (void)context;
    if (written - atomic_load_explicit(&s_ring_read, memory_order_acquire) >= RING_SIZE) {
        atomic_fetch_add_explicit(&s_ring_lost, 1, memory_order_relaxed);
        return false;
    }
    pcnt_unit_get_count(s_config.left, &left);
    pcnt_unit_get_count(s_config.right, &right);
    slot->time_us = esp_timer_get_time();
    slot->left = left;
    slot->right = right;
    atomic_store_explicit(&s_ring_written, written + 1, memory_order_release);
    return false;
}

static void sampling_init(void)
{
    const gptimer_config_t config = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = TIMER_HZ,
    };
    const gptimer_event_callbacks_t callbacks = { .on_alarm = on_sample_timer };
    const gptimer_alarm_config_t alarm = {
        .alarm_count = TIMER_HZ / LOG_RATE_HZ,
        .reload_count = 0,
        .flags.auto_reload_on_alarm = true,
    };

    ESP_ERROR_CHECK(gptimer_new_timer(&config, &s_timer));
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(s_timer, &callbacks, NULL));
    ESP_ERROR_CHECK(gptimer_enable(s_timer));
    ESP_ERROR_CHECK(gptimer_set_alarm_action(s_timer, &alarm));
}

/* ------------------------------------------------------------------ the flash */

static const esp_partition_t *s_partition;

static bool flash_read(void *context, uint32_t address, void *data, size_t length)
{
    (void)context;
    return esp_partition_read(s_partition, address, data, length) == ESP_OK;
}

static bool flash_program(void *context, uint32_t address, const void *data, size_t length)
{
    (void)context;
    return esp_partition_write(s_partition, address, data, length) == ESP_OK;
}

static bool flash_erase(void *context, uint32_t address)
{
    (void)context;
    return esp_partition_erase_range(s_partition, address, KG_LOG_SECTOR_SIZE) == ESP_OK;
}

/* ------------------------------------------------------------------ the state */

static kg_board_log_t s_log;
static kg_log_sector_t s_table[SECTORS_MAX];
static kg_board_service_t s_service;
static bool s_ready; /* the partition was found */

static TaskHandle_t s_task;
static QueueHandle_t s_lines;
static atomic_bool s_link_changed;

/* The last change of the settings: samples before it keep the old ones. */
static portMUX_TYPE s_change_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_change_waiting;
static int64_t s_change_us;

static uint32_t to_ms(int64_t us)
{
    return (uint32_t)(us / 1000);
}

static uint32_t uptime_ms(void)
{
    return to_ms(esp_timer_get_time());
}

static void read_settings(kg_log_settings_t *out)
{
    s_config.read_settings(out);
    out->period_ms = 1000 / LOG_RATE_HZ;
}

/* ------------------------------------------------------------------ recording */

static kg_log_result_t start_recording(void)
{
    kg_log_settings_t settings;
    uint32_t now = uptime_ms();
    kg_log_result_t result;

    if (!s_ready) {
        return KG_LOG_ERR_FLASH;
    }
    taskENTER_CRITICAL(&s_change_lock);
    s_change_waiting = false;
    taskEXIT_CRITICAL(&s_change_lock);
    read_settings(&settings);
    result = kg_board_log_start(&s_log, esp_random(), now,
                                kg_board_service_unix(&s_service, now), &settings);
    if (result != KG_LOG_OK) {
        ESP_LOGW(TAG, "Cannot record: %s",
                 result == KG_LOG_ERR_FULL ? "memory full" : "flash error");
        return result;
    }
    atomic_store(&s_ring_lost, 0);
    atomic_store(&s_ring_read, atomic_load(&s_ring_written));
    gptimer_set_raw_count(s_timer, 0);
    gptimer_start(s_timer);
    ESP_LOGI(TAG, "Recording %" PRIu32 " started", s_log.header.id);
    return KG_LOG_OK;
}

static void log_end(void)
{
    ESP_LOGI(TAG, "Recording %" PRIu32 " ended (%s): %" PRIu32 " samples, %u lost",
             s_log.header.id,
             s_log.last_end == KG_LOG_END_USER   ? "stopped"
             : s_log.last_end == KG_LOG_END_FULL ? "memory full"
                                                 : "flash error",
             s_log.samples, atomic_load(&s_ring_lost));
}

/** Moves the samples from the ring into the log. */
static void store_samples(void)
{
    unsigned read = atomic_load_explicit(&s_ring_read, memory_order_relaxed);
    unsigned written = atomic_load_explicit(&s_ring_written, memory_order_acquire);

    while (read != written && s_log.recording) {
        raw_sample_t sample = s_ring[read & (RING_SIZE - 1)];
        kg_log_result_t result = KG_LOG_OK;
        bool changed;

        atomic_store_explicit(&s_ring_read, ++read, memory_order_release);
        taskENTER_CRITICAL(&s_change_lock);
        changed = s_change_waiting && sample.time_us >= s_change_us;
        if (changed) {
            s_change_waiting = false;
        }
        taskEXIT_CRITICAL(&s_change_lock);
        if (changed) {
            kg_log_settings_t settings;

            read_settings(&settings);
            result = kg_board_log_settings(&s_log, &settings);
        }
        if (result == KG_LOG_OK) {
            result = kg_board_log_append(&s_log, to_ms(sample.time_us), sample.left, sample.right);
        }
        if (result != KG_LOG_OK) { /* the log has ended the recording */
            gptimer_stop(s_timer);
            log_end();
        }
    }
}

static kg_log_result_t stop_recording(void)
{
    kg_log_result_t result;

    if (!s_ready || !s_log.recording) {
        return KG_LOG_OK;
    }
    gptimer_stop(s_timer);
    store_samples();
    if (!s_log.recording) {
        return KG_LOG_OK; /* ended by itself with the last samples */
    }
    result = kg_board_log_stop(&s_log);
    log_end();
    return result;
}

/* ------------------------------------------------------------- button and LED */

#if LOG_BUTTON_GPIO >= 0
/** True once for every short press, when the button is released. */
static bool button_pressed(uint32_t now)
{
    static bool last_level = true; /* up */
    static bool down = false;
    static uint32_t since = 0;     /* last change of the level   */
    static uint32_t down_since = 0;
    bool level = gpio_get_level(LOG_BUTTON_GPIO) != 0;

    if (level != last_level) {
        last_level = level;
        since = now;
        return false;
    }
    if (now - since < LOG_BUTTON_DEBOUNCE_MS || down == !level) {
        return false; /* still bouncing, or nothing new */
    }
    down = !level;
    if (down) {
        down_since = now;
        return false;
    }
    return now - down_since <= LOG_BUTTON_SHORT_MS;
}
#endif

/** One flash per second: recording. Two short ones every 2 s: memory full or broken. */
static void show_led(uint32_t now)
{
#if LOG_LED_GPIO >= 0
    kg_log_space_t space = { 0 };
    uint32_t phase = now % 2000;
    bool on = false;

    if (s_ready && s_log.recording) {
        on = phase % 1000 < 100;
    } else {
        static bool alarm = false;
        static uint32_t checked = 0;

        if (now - checked >= 1000) {
            checked = now;
            if (s_ready) {
                kg_board_log_space(&s_log, &space);
            }
            alarm = !s_ready || space.free == 0;
        }
        on = alarm && (phase < 100 || (phase >= 250 && phase < 350));
    }
    gpio_set_level(LOG_LED_GPIO, on);
#else
    (void)now;
#endif
}

static void pins_init(void)
{
#if LOG_BUTTON_GPIO >= 0
    const gpio_config_t button = {
        .pin_bit_mask = 1ULL << LOG_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&button));
#endif
#if LOG_LED_GPIO >= 0
    const gpio_config_t led = {
        .pin_bit_mask = 1ULL << LOG_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&led));
#endif
}

/* ------------------------------------------------------------------- the task */

static void handle_line(const char *line)
{
    if (!s_ready) {
        kg_board_service_answer(&s_service, line[0], KG_LOG_ERR_FLASH, 0);
        return;
    }
    switch (kg_board_service_command(&s_service, line, uptime_ms())) {
        case KG_BOARD_START: {
            kg_log_result_t result = start_recording();

            kg_board_service_answer(&s_service, 'B', result, s_log.header.id);
            break;
        }
        case KG_BOARD_STOP: {
            uint32_t id = s_log.header.id;

            kg_board_service_answer(&s_service, 'E', stop_recording(), id);
            break;
        }
        default:
            break;
    }
}

/** Sends the next frame if the link takes one. Returns true if it did. */
static bool send_frame(void)
{
    static uint8_t frame[KG_LOG_FRAME_MAX];
    size_t length;

    if (!s_config.can_send()) {
        return false;
    }
    length = kg_board_service_poll(&s_service, uptime_ms(), frame);
    /* A frame the link refuses is lost; the host asks for it again. */
    return length > 0 && s_config.send(frame, length);
}

/** Erases a free sector if the recording needs one soon or nobody is disturbed. */
static void erase_ahead(uint32_t now)
{
    static uint32_t last = 0;
    kg_log_space_t space;

    if (now - last < LOG_ERASE_PAUSE_MS) {
        return;
    }
    last = now;
    kg_board_log_space(&s_log, &space);
    if (space.clean < 2 || (!s_log.recording && !s_config.is_streaming()
                            && !s_service.listing && s_service.fetch_left == 0)) {
        kg_board_log_erase_ahead(&s_log);
    }
}

static void recorder_task(void *arg)
{
    char line[CONFIG_LINE_MAX];

    (void)arg;
    while (1) {
        uint32_t now = uptime_ms();
        bool sent;

        if (s_ready) {
            store_samples();
        }
        if (atomic_exchange(&s_link_changed, false)) {
            kg_board_service_disconnect(&s_service);
        }
        while (xQueueReceive(s_lines, line, 0) == pdTRUE) {
            handle_line(line);
        }
#if LOG_BUTTON_GPIO >= 0
        if (button_pressed(now)) {
            if (s_ready && s_log.recording) {
                stop_recording();
            } else {
                start_recording();
            }
        }
#endif
        show_led(now);
        sent = send_frame();
        if (s_ready && !sent) {
            erase_ahead(now);
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TASK_WAIT_MS));
    }
}

/* ------------------------------------------------------------- called by main.c */

void recorder_init(const recorder_config_t *config)
{
    s_config = *config;
    pins_init();
    sampling_init();

    s_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                           (esp_partition_subtype_t)LOG_PARTITION_SUBTYPE,
                                           LOG_PARTITION_NAME);
    if (s_partition != NULL) {
        uint32_t sectors = s_partition->size / KG_LOG_SECTOR_SIZE;
        const kg_log_flash_t flash = {
            .read = flash_read,
            .program = flash_program,
            .erase = flash_erase,
            .sector_count = sectors < SECTORS_MAX ? sectors : SECTORS_MAX,
        };

        s_ready = kg_board_log_open(&s_log, &flash, s_table) == KG_LOG_OK;
    }
    if (s_ready) {
        kg_log_space_t space;

        kg_board_log_space(&s_log, &space);
        ESP_LOGI(TAG, "Memory for recordings: %" PRIu32 " of %" PRIu32 " sectors free, %" PRIu32
                      " unreadable", space.free, space.total, space.damaged);
    } else {
        ESP_LOGE(TAG, "No partition '%s': flash the new partition table to record on the board",
                 LOG_PARTITION_NAME);
    }
    kg_board_service_init(&s_service, &s_log);

    s_lines = xQueueCreate(8, CONFIG_LINE_MAX);
    if (s_lines == NULL
        || xTaskCreate(recorder_task, "recorder_task", 6144, NULL, 3, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "Not enough memory for the recorder task");
    }
}

bool recorder_command(const char *line)
{
    char copy[CONFIG_LINE_MAX];

    if (s_lines == NULL || !kg_board_service_knows(line)) {
        return false;
    }
    strlcpy(copy, line, sizeof(copy));
    xQueueSend(s_lines, copy, 0); /* if it is full, the host asks again */
    recorder_wake();
    return true;
}

void recorder_link_changed(void)
{
    atomic_store(&s_link_changed, true);
    recorder_wake();
}

void recorder_wake(void)
{
    if (s_task != NULL) {
        xTaskNotifyGive(s_task);
    }
}

void recorder_settings_changed(void)
{
    taskENTER_CRITICAL(&s_change_lock);
    s_change_waiting = true;
    s_change_us = esp_timer_get_time();
    taskEXIT_CRITICAL(&s_change_lock);
}
