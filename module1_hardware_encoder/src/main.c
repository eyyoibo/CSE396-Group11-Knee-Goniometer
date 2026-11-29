/**
 * @file main.c
 * @brief Dual-Encoder Knee Goniometer - Firmware Core Source
 *
 * Implements hardware PCNT quadrature decoding for two 5000 PPR encoders,
 * angular conversion, packet framing, and Bluetooth Classic SPP streaming.
 *
 * STATUS (see docs/issues/issue_01..04): this is a draft/skeleton written
 * against the pin map in docs/WIRING.md. The breadboard wiring (encoders ->
 * AM26C32 -> ESP32 GPIO) is assumed to be done exactly as documented there.
 * Everything below still needs to be validated on the real bench per the
 * acceptance criteria in the issues - look for "TODO(bench)" comments for
 * the parts that can only be confirmed with real hardware in hand.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>

/* ESP-IDF system headers */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"

/* PCNT (Pulse Counter) driver - new ESP-IDF v5.x driver API */
#include "driver/pulse_cnt.h"
#include "driver/gpio.h" /* only used by the optional quadrature self-test below */

/* Bluetooth Classic headers */
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_gap_bt_api.h"
#include "esp_spp_api.h"

/* Local project headers */
#include "config.h"
#include "telemetry_packet.h"
#include "packet_core.h" /* CRC-16 / angle conversion / packet framing math */

static const char *TAG = "GONIOMETER_FW";

/* ----------------------------------------------------------------
 * Global State
 * ---------------------------------------------------------------- */
static device_state_t g_device_state = STATE_IDLE;
static uint32_t g_seq_num = 0;
static int32_t g_left_offset = 0;
static int32_t g_right_offset = 0;

/* PCNT unit handles for the left/right encoders (new pulse_cnt.h driver) */
static pcnt_unit_handle_t s_pcnt_unit_left = NULL;
static pcnt_unit_handle_t s_pcnt_unit_right = NULL;

/* The ESP32 classic PCNT hardware register is only 16-bit. We arm watch
 * points at +/-PCNT_HIGH_LIMIT/LOW_LIMIT and, every time the register hits
 * one of them, add that limit into a 32-bit software accumulator from an
 * ISR callback. Final count = accumulator + current raw register value. */
static volatile int32_t s_left_accum = 0;
static volatile int32_t s_right_accum = 0;

/* Bluetooth SPP connection state */
static uint32_t s_spp_handle = 0;
static bool s_client_connected = false;

/* ----------------------------------------------------------------
 * pcnt_on_reach
 * ----------------------------------------------------------------
 * ISR callback fired when a PCNT unit's counter hits a registered
 * watch point (our configured high/low limits). Accumulates the
 * reached value into the 32-bit software counter passed as user_ctx.
 * ---------------------------------------------------------------- */
static bool IRAM_ATTR pcnt_on_reach(pcnt_unit_handle_t unit,
                                     const pcnt_watch_event_data_t *edata,
                                     void *user_ctx)
{
    volatile int32_t *accum = (volatile int32_t *)user_ctx;
    *accum += edata->watch_point_value;
    return false; /* no high-priority task to wake from this ISR */
}

/* ----------------------------------------------------------------
 * pcnt_setup_unit
 * ----------------------------------------------------------------
 * Configures one PCNT unit for 4x quadrature decoding on a pair of
 * GPIOs (encoder channel A and B). Called once per encoder (left/right).
 *
 * Quadrature decoding logic:
 * - Channel A edge: count up/down depending on level of B (direction)
 * - Channel B edge: count up/down depending on level of A (direction)
 * This combination yields 4 counts per physical encoder line pulse.
 * ---------------------------------------------------------------- */
static void pcnt_setup_unit(pcnt_unit_handle_t *unit_out, int gpio_a, int gpio_b,
                             volatile int32_t *accum)
{
    pcnt_unit_config_t unit_config = {
        .high_limit = PCNT_HIGH_LIMIT,
        .low_limit = PCNT_LOW_LIMIT,
    };
    pcnt_unit_handle_t unit = NULL;
    ESP_ERROR_CHECK(pcnt_new_unit(&unit_config, &unit));

    /* Hardware glitch filter (~1us) to reject contact bounce / HF noise */
    pcnt_glitch_filter_config_t filter_config = {
        .max_glitch_ns = PCNT_GLITCH_FILTER_NS,
    };
    ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(unit, &filter_config));

    pcnt_chan_config_t chan_a_config = {
        .edge_gpio_num = gpio_a,
        .level_gpio_num = gpio_b,
    };
    pcnt_channel_handle_t chan_a = NULL;
    ESP_ERROR_CHECK(pcnt_new_channel(unit, &chan_a_config, &chan_a));

    pcnt_chan_config_t chan_b_config = {
        .edge_gpio_num = gpio_b,
        .level_gpio_num = gpio_a,
    };
    pcnt_channel_handle_t chan_b = NULL;
    ESP_ERROR_CHECK(pcnt_new_channel(unit, &chan_b_config, &chan_b));

    /* Channel A: rising edge -> decrease, falling edge -> increase;
     * inverted again depending on B level -> net effect is 4x decoding. */
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(chan_a,
        PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE));
    ESP_ERROR_CHECK(pcnt_channel_set_level_action(chan_a,
        PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE));

    /* Channel B: mirror configuration of channel A */
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(chan_b,
        PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE));
    ESP_ERROR_CHECK(pcnt_channel_set_level_action(chan_b,
        PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE));

    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(unit, PCNT_HIGH_LIMIT));
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(unit, PCNT_LOW_LIMIT));

    pcnt_event_callbacks_t cbs = {
        .on_reach = pcnt_on_reach,
    };
    ESP_ERROR_CHECK(pcnt_unit_register_event_callbacks(unit, &cbs, (void *)accum));

    ESP_ERROR_CHECK(pcnt_unit_enable(unit));
    ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));
    ESP_ERROR_CHECK(pcnt_unit_start(unit));

    *unit_out = unit;
}

/* ----------------------------------------------------------------
 * pcnt_init_encoders
 * ----------------------------------------------------------------
 * Configures both PCNT units (left + right encoder) using the pin
 * map from config.h, which mirrors docs/WIRING.md.
 *
 * TODO(bench): confirm on an oscilloscope / logic analyzer that one
 * full mechanical revolution produces exactly 20000 counts on each
 * unit, per issue_01 acceptance criteria.
 * ---------------------------------------------------------------- */
static void pcnt_init_encoders(void)
{
    ESP_LOGI(TAG, "Initializing PCNT hardware counters for dual encoders...");
    pcnt_setup_unit(&s_pcnt_unit_left, GPIO_LEFT_ENCODER_A, GPIO_LEFT_ENCODER_B, &s_left_accum);
    pcnt_setup_unit(&s_pcnt_unit_right, GPIO_RIGHT_ENCODER_A, GPIO_RIGHT_ENCODER_B, &s_right_accum);
}

/* ----------------------------------------------------------------
 * pcnt_get_counts
 * ----------------------------------------------------------------
 * Atomically-enough retrieves the cumulative 32-bit count for each
 * encoder (16-bit hardware register + software overflow accumulator).
 * ---------------------------------------------------------------- */
static void pcnt_get_counts(int32_t *left, int32_t *right)
{
    int raw_left = 0;
    int raw_right = 0;
    pcnt_unit_get_count(s_pcnt_unit_left, &raw_left);
    pcnt_unit_get_count(s_pcnt_unit_right, &raw_right);
    *left = s_left_accum + raw_left;
    *right = s_right_accum + raw_right;
}

/* NOTE: CRC-16, angle conversion and packet building used to be defined
 * here as static helpers; they were moved to packet_core.c / packet_core.h
 * purely to keep main.c focused on hardware/Bluetooth glue code. */

#if ENABLE_QUADRATURE_SELF_TEST
/* ----------------------------------------------------------------
 * self_test_signal_task
 * ----------------------------------------------------------------
 * Bit-bangs a synthetic quadrature signal on two SPARE GPIOs
 * (GPIO_SELFTEST_A / GPIO_SELFTEST_B, see config.h) that you jumper
 * directly into one encoder's input pins INSTEAD of the real
 * AM26C32 output, while the real encoder wiring is unplugged/being
 * soldered. This proves PCNT + angle calc + serial/Bluetooth output
 * all work correctly, with nothing more than 2 jumper wires -
 * see docs/BREADBOARD_ASSEMBLY.md section 2 for the exact wiring.
 *
 * Standard 4-step quadrature (Gray code) sequence for A,B: 00,01,11,10
 * repeating = forward rotation; reverse the array for the other
 * direction.
 * ---------------------------------------------------------------- */
static void self_test_signal_task(void *arg)
{
    static const int sequence[4][2] = {
        {0, 0}, {0, 1}, {1, 1}, {1, 0},
    };

    gpio_set_direction(GPIO_SELFTEST_A, GPIO_MODE_OUTPUT);
    gpio_set_direction(GPIO_SELFTEST_B, GPIO_MODE_OUTPUT);

    int step = 0;
    ESP_LOGW(TAG, "QUADRATURE SELF-TEST ENABLED: generating fake encoder pulses on "
                  "GPIO %d (A) / GPIO %d (B). Jumper these to an encoder's input pins.",
             GPIO_SELFTEST_A, GPIO_SELFTEST_B);

    while (1) {
        gpio_set_level(GPIO_SELFTEST_A, sequence[step][0]);
        gpio_set_level(GPIO_SELFTEST_B, sequence[step][1]);
        step = (step + 1) % 4;
        vTaskDelay(pdMS_TO_TICKS(SELFTEST_STEP_DELAY_MS));
    }
}
#endif /* ENABLE_QUADRATURE_SELF_TEST */

/* ----------------------------------------------------------------
 * send_telemetry_packet
 * ----------------------------------------------------------------
 * Writes a packet over the active SPP connection, if any client
 * is currently connected.
 * ---------------------------------------------------------------- */
static void send_telemetry_packet(const telemetry_packet_t *pkt)
{
    if (!s_client_connected) {
        return;
    }
    esp_spp_write(s_spp_handle, PACKET_SIZE, (uint8_t *)pkt);
}

/* ----------------------------------------------------------------
 * handle_command
 * ----------------------------------------------------------------
 * Processes single-byte ASCII commands from host ('Z', 'S', 'P').
 * ---------------------------------------------------------------- */
static void handle_command(uint8_t cmd)
{
    switch (cmd) {
        case CMD_ZERO:
            ESP_LOGI(TAG, "Command [Z]: Calibrating current positions as zero offset");
            pcnt_get_counts(&g_left_offset, &g_right_offset);
            break;
        case CMD_START:
            ESP_LOGI(TAG, "Command [S]: Starting 50 Hz telemetry stream");
            g_device_state = STATE_STREAMING;
            break;
        case CMD_PAUSE:
            ESP_LOGI(TAG, "Command [P]: Pausing telemetry stream");
            g_device_state = STATE_IDLE;
            break;
        default:
            ESP_LOGW(TAG, "Unrecognized command received: 0x%02X ('%c')", cmd, cmd);
            break;
    }
}

/* ----------------------------------------------------------------
 * spp_event_handler
 * ----------------------------------------------------------------
 * Bluetooth Classic SPP event callback: starts the server once the
 * SPP layer is up, tracks the connected client's handle, and routes
 * incoming bytes to handle_command().
 * ---------------------------------------------------------------- */
static void spp_event_handler(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    switch (event) {
        case ESP_SPP_INIT_EVT:
            ESP_LOGI(TAG, "SPP initialized, starting server '%s'", BT_SPP_SERVER_NAME);
            esp_spp_start_srv(ESP_SPP_SEC_NONE, ESP_SPP_ROLE_SLAVE, 0, BT_SPP_SERVER_NAME);
            break;
        case ESP_SPP_SRV_OPEN_EVT:
            ESP_LOGI(TAG, "Client connected (handle=%" PRIu32 ")", (uint32_t)param->srv_open.handle);
            s_spp_handle = param->srv_open.handle;
            s_client_connected = true;
            g_device_state = STATE_IDLE;
            break;
        case ESP_SPP_CLOSE_EVT:
            ESP_LOGI(TAG, "Client disconnected");
            s_client_connected = false;
            g_device_state = STATE_IDLE;
            break;
        case ESP_SPP_DATA_IND_EVT:
            for (int i = 0; i < param->data_ind.len; i++) {
                handle_command(param->data_ind.data[i]);
            }
            break;
        default:
            break;
    }
}

/* ----------------------------------------------------------------
 * bluetooth_spp_init
 * ----------------------------------------------------------------
 * Initializes Bluetooth Classic subsystem and registers the SPP
 * profile. Requires sdkconfig.defaults to have Bluetooth Classic +
 * SPP enabled (see module1_hardware_encoder/sdkconfig.defaults).
 *
 * TODO(bench): confirm the device is discoverable as "ESP32_GONIOMETER"
 * from a phone/PC Bluetooth scan, and that a paired SPP terminal can
 * send 'Z'/'S'/'P' and receive 28-byte packets once streaming starts.
 * ---------------------------------------------------------------- */
static void bluetooth_spp_init(void)
{
    ESP_LOGI(TAG, "Initializing Bluetooth Classic SPP...");

    ESP_ERROR_CHECK(nvs_flash_init());

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));

    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_dev_set_device_name(BT_DEVICE_NAME));
    ESP_ERROR_CHECK(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE));

    ESP_ERROR_CHECK(esp_spp_register_callback(spp_event_handler));
    ESP_ERROR_CHECK(esp_spp_init(ESP_SPP_MODE_CB));
}

/* ----------------------------------------------------------------
 * telemetry_task
 * ----------------------------------------------------------------
 * FreeRTOS task running at a steady TX_PERIOD_MS (20 ms / 50 Hz)
 * cadence. Reads encoder counts, converts to angles, builds a
 * packet and ships it over SPP while in STATE_STREAMING.
 *
 * TODO(bench): measure sustained rate over a 5-minute run and
 * confirm >=48 Hz average with <1% packet loss (issue_03).
 * ---------------------------------------------------------------- */
static void telemetry_task(void *arg)
{
    TickType_t last_wake_time = xTaskGetTickCount();

    while (1) {
        vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(TX_PERIOD_MS));

        if (g_device_state != STATE_STREAMING) {
            continue;
        }

        int32_t left_count = 0;
        int32_t right_count = 0;
        pcnt_get_counts(&left_count, &right_count);

        float left_angle = calculate_angle_from_counts(left_count, g_left_offset);
        float right_angle = calculate_angle_from_counts(right_count, g_right_offset);
        uint32_t timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000);

        telemetry_packet_t pkt;
        build_telemetry_packet(&pkt, g_seq_num++, timestamp_ms, left_count, right_count,
                                left_angle, right_angle);
        send_telemetry_packet(&pkt);
    }
}

/* ----------------------------------------------------------------
 * debug_print_task
 * ----------------------------------------------------------------
 * Prints raw counts + calculated angles straight to the USB serial
 * console (ESP_LOGI -> "pio device monitor") at a human-readable
 * 5 Hz rate.
 *
 * Unlike telemetry_task, this does NOT depend on Bluetooth being
 * connected or on STATE_STREAMING - it always runs. This is on
 * purpose: the very first thing to check on the bench is "does
 * turning the encoder by hand change the printed numbers", with
 * nothing more than a USB cable and a serial monitor. Once that
 * works, move on to testing the Bluetooth/SPP path.
 * ---------------------------------------------------------------- */
static void debug_print_task(void *arg)
{
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(200)); /* 5 Hz, slow enough to read by eye */

        int32_t left_count = 0;
        int32_t right_count = 0;
        pcnt_get_counts(&left_count, &right_count);

        float left_angle = calculate_angle_from_counts(left_count, g_left_offset);
        float right_angle = calculate_angle_from_counts(right_count, g_right_offset);

        ESP_LOGI(TAG, "LEFT  count=%6ld angle=%6.2f deg | RIGHT count=%6ld angle=%6.2f deg",
                 (long)left_count, left_angle, (long)right_count, right_angle);
    }
}

/* ----------------------------------------------------------------
 * app_main
 * ----------------------------------------------------------------
 * Application entry point.
 * ---------------------------------------------------------------- */
void app_main(void)
{
    ESP_LOGI(TAG, "Starting Knee Goniometer Firmware (Group 11)...");

    pcnt_init_encoders();
    bluetooth_spp_init();

    xTaskCreate(telemetry_task, "telemetry_task", 4096, NULL, 5, NULL);
    xTaskCreate(debug_print_task, "debug_print_task", 4096, NULL, 4, NULL);

#if ENABLE_QUADRATURE_SELF_TEST
    xTaskCreate(self_test_signal_task, "self_test_signal_task", 2048, NULL, 3, NULL);
#endif

    ESP_LOGI(TAG, "Firmware initialized. Rotate an encoder by hand and watch this console.");
    ESP_LOGI(TAG, "Waiting for Bluetooth host connection to stream 50 Hz packets...");

    /* app_main can return on ESP-IDF (the task is deleted automatically),
     * but we keep it alive for easy future additions (watchdog, battery
     * monitor task, etc.) without changing the entry point signature. */
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
