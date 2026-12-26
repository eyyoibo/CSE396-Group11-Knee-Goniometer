/**
 * @file main.c
 * @brief Dual-Encoder Knee Goniometer - Firmware Core Source
 *
 * Implements hardware PCNT quadrature decoding for two 5000 PPR encoders,
 * angular conversion, packet framing, and Bluetooth Classic SPP streaming.
 *
 * STATUS (see docs/issues/issue_01..04): this is a draft/skeleton written
 * against the pin map in docs/WIRING.md. The breadboard wiring (encoders ->
 * AM26LV32 -> ESP32 GPIO) is assumed to be done exactly as documented there.
 * Everything below still needs to be validated on the real bench per the
 * acceptance criteria in the issues - look for "TODO(bench)" comments for
 * the parts that can only be confirmed with real hardware in hand.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <stdio.h>
#include <stdlib.h> /* strtol / strtof for the settings command parser */
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdatomic.h>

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
#include "kg/telemetry_packet.h"
#include "kg/packet_core.h" /* CRC-16 / angle conversion / packet framing math */
#include "recorder.h" /* recordings on the board itself */

static const char *TAG = "GONIOMETER_FW";

/* ----------------------------------------------------------------
 * Global State
 * ---------------------------------------------------------------- */
/* Shared between the Bluetooth callback task and the FreeRTOS tasks
 * below, hence volatile. The two zero offsets are always read and written
 * together under s_offset_lock so a 'Z' can never be seen half-applied. */
static volatile device_state_t g_device_state = STATE_IDLE;
static uint32_t g_seq_num = 0;
static int32_t g_left_offset = 0;
static int32_t g_right_offset = 0;
static portMUX_TYPE s_offset_lock = portMUX_INITIALIZER_UNLOCKED;

/* ----------------------------------------------------------------
 * Live measurement settings
 * ----------------------------------------------------------------
 * These start from the config.h defaults and can be changed while the
 * device is running by the host's settings commands (R / F / G / D / C,
 * see telemetry_packet.h and kg/commands.h). They are kept in
 * RAM only: a power cycle restores the config.h values, so whatever the
 * bench proves should be written back into config.h.
 *
 * The four angle parameters are read together by counts_to_angles() under
 * s_config_lock, so a packet can never mix an old direction with a new
 * ratio. g_tx_period_ms is a single 32-bit word read once per loop by
 * telemetry_task(), which needs no lock. */
static uint32_t g_tx_period_ms = TX_PERIOD_MS;
static int32_t g_left_direction = LEFT_ENCODER_DIRECTION;
static int32_t g_right_direction = RIGHT_ENCODER_DIRECTION;
static float g_knee_per_encoder = KNEE_ANGLE_PER_ENCODER_ANGLE;
static bool g_angle_clamp = (ANGLE_CLAMP_ENABLE != 0);
static uint32_t g_glitch_filter_ns = PCNT_GLITCH_FILTER_NS;
static portMUX_TYPE s_config_lock = portMUX_INITIALIZER_UNLOCKED;

/* PCNT unit handles for the left/right encoders (new pulse_cnt.h driver) */
static pcnt_unit_handle_t s_pcnt_unit_left = NULL;
static pcnt_unit_handle_t s_pcnt_unit_right = NULL;

/* Bluetooth SPP connection state */
static volatile uint32_t s_spp_handle = 0;
static volatile bool s_client_connected = false;
/* Set by a new connection, cleared with its first byte. */
static volatile bool s_new_client = false;
/* True while the SPP link reports congestion (ESP_SPP_CONG_EVT). Packets
 * produced meanwhile are skipped; the host detects the gap via seq_num. */
static volatile bool s_spp_congested = false;
static volatile uint32_t s_dropped_packets = 0;
/* Writes the stack has accepted but not finished yet, live packets and
 * recordings together. A recording frame is only sent when there are none,
 * so the transfer takes what the live stream leaves over. */
static atomic_int s_writes_pending;
static volatile uint32_t s_last_write_ms = 0;
#define WRITE_LOST_MS 1000 /* a write without an answer for this long is forgotten */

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
static void pcnt_setup_unit(pcnt_unit_handle_t *unit_out, int gpio_a, int gpio_b)
{
    /* accum_count: the 16-bit hardware register overflows at the limits
     * below; with this flag the driver accumulates every overflow itself
     * (atomically, inside its ISR), so pcnt_unit_get_count() returns the
     * full 32-bit position. A manual "accumulator + raw register" read
     * would race with the overflow ISR and could jump by a whole limit
     * (e.g. 1000 counts = 18 deg) for one sample. */
    pcnt_unit_config_t unit_config = {
        .high_limit = PCNT_HIGH_LIMIT,
        .low_limit = PCNT_LOW_LIMIT,
        .flags.accum_count = 1,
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

    /* Watch points at both limits are required for accum_count to see
     * every overflow/underflow. No user callback is needed. */
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(unit, PCNT_HIGH_LIMIT));
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(unit, PCNT_LOW_LIMIT));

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
    pcnt_setup_unit(&s_pcnt_unit_left, GPIO_LEFT_ENCODER_A, GPIO_LEFT_ENCODER_B);
    pcnt_setup_unit(&s_pcnt_unit_right, GPIO_RIGHT_ENCODER_A, GPIO_RIGHT_ENCODER_B);
}

/* ----------------------------------------------------------------
 * pcnt_get_counts
 * ----------------------------------------------------------------
 * Retrieves the cumulative 32-bit count of each encoder. With
 * accum_count enabled the driver already includes every overflow.
 * ---------------------------------------------------------------- */
static void pcnt_get_counts(int32_t *left, int32_t *right)
{
    int count_left = 0;
    int count_right = 0;
    pcnt_unit_get_count(s_pcnt_unit_left, &count_left);
    pcnt_unit_get_count(s_pcnt_unit_right, &count_right);
    *left = (int32_t)count_left;
    *right = (int32_t)count_right;
}

/* ----------------------------------------------------------------
 * counts_to_angles
 * ----------------------------------------------------------------
 * Applies the zero offsets, mounting direction and brace ratio from
 * config.h to a pair of raw counts.
 * ---------------------------------------------------------------- */
static void counts_to_angles(int32_t left_count, int32_t right_count,
                             float *left_angle, float *right_angle)
{
    int32_t left_offset;
    int32_t right_offset;
    taskENTER_CRITICAL(&s_offset_lock);
    left_offset = g_left_offset;
    right_offset = g_right_offset;
    taskEXIT_CRITICAL(&s_offset_lock);

    /* Snapshot the live settings so both knees use the same values even if
     * a settings command arrives between the two conversions. */
    int32_t left_dir;
    int32_t right_dir;
    float knee_per_encoder;
    bool clamp;
    taskENTER_CRITICAL(&s_config_lock);
    left_dir = g_left_direction;
    right_dir = g_right_direction;
    knee_per_encoder = g_knee_per_encoder;
    clamp = g_angle_clamp;
    taskEXIT_CRITICAL(&s_config_lock);

    *left_angle = calculate_angle_from_counts(left_count, left_offset,
                                              left_dir, knee_per_encoder, clamp);
    *right_angle = calculate_angle_from_counts(right_count, right_offset,
                                               right_dir, knee_per_encoder, clamp);
}

/* ----------------------------------------------------------------
 * pcnt_apply_glitch_filter
 * ----------------------------------------------------------------
 * Changes the hardware glitch filter width of both PCNT units while the
 * firmware is running (host command 'F'). A unit only accepts a new filter
 * configuration in the "init" state, so each one is stopped, reconfigured,
 * then enabled and started again.
 *
 * TODO(bench): the driver's overflow accumulator (flags.accum_count) is
 * reset when a unit is disabled, so the raw count - and with it the angle -
 * can jump if the encoder has already passed a limit this session. Press
 * 'Z' after changing the filter, and prefer setting the final value in
 * config.h once the bench has decided on it.
 *
 * @param nanoseconds New filter width; 0 disables filtering entirely.
 * @return ESP_OK, or the first driver error. Counting is always restarted,
 *         even when the new width was refused.
 * ---------------------------------------------------------------- */
static esp_err_t pcnt_apply_glitch_filter(uint32_t nanoseconds)
{
    pcnt_unit_handle_t units[2] = { s_pcnt_unit_left, s_pcnt_unit_right };
    pcnt_glitch_filter_config_t filter_config = {
        .max_glitch_ns = nanoseconds,
    };

    for (int i = 0; i < 2; i++) {
        if (units[i] == NULL) {
            continue;
        }
        esp_err_t err = pcnt_unit_disable(units[i]);
        if (err != ESP_OK) {
            return err;
        }
        /* A NULL config pointer is how the driver spells "no filter". */
        esp_err_t set_err = pcnt_unit_set_glitch_filter(
            units[i], nanoseconds > 0 ? &filter_config : NULL);
        /* Re-enable and restart even if the new width was refused, so the
         * encoder never stops being counted because of a bad command. */
        esp_err_t enable_err = pcnt_unit_enable(units[i]);
        esp_err_t start_err = pcnt_unit_start(units[i]);
        if (set_err != ESP_OK) {
            return set_err;
        }
        if (enable_err != ESP_OK) {
            return enable_err;
        }
        if (start_err != ESP_OK) {
            return start_err;
        }
    }
    return ESP_OK;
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
 * AM26LV32 output, while the real encoder wiring is unplugged/being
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
 * spp_write
 * ----------------------------------------------------------------
 * Hands bytes to the stack and counts the write until ESP_SPP_WRITE_EVT.
 * ---------------------------------------------------------------- */
static esp_err_t spp_write(const uint8_t *data, size_t length)
{
    s_last_write_ms = (uint32_t)(esp_timer_get_time() / 1000);
    atomic_fetch_add(&s_writes_pending, 1);
    esp_err_t err = esp_spp_write(s_spp_handle, (int)length, (uint8_t *)data);
    if (err != ESP_OK) {
        atomic_fetch_sub(&s_writes_pending, 1); /* no event follows */
    }
    return err;
}

/* ----------------------------------------------------------------
 * What the recorder (recorder.c) needs from this file
 * ---------------------------------------------------------------- */
static bool recorder_can_send(void)
{
    if (!s_client_connected || s_spp_congested) {
        return false;
    }
    if (atomic_load(&s_writes_pending) <= 0) {
        return true;
    }
    if ((uint32_t)(esp_timer_get_time() / 1000) - s_last_write_ms < WRITE_LOST_MS) {
        return false;
    }
    atomic_store(&s_writes_pending, 0);
    return true;
}

static bool recorder_send(const uint8_t *data, size_t length)
{
    return spp_write(data, length) == ESP_OK;
}

static bool recorder_is_streaming(void)
{
    return s_client_connected && g_device_state == STATE_STREAMING;
}

static void recorder_read_settings(kg_log_settings_t *out)
{
    taskENTER_CRITICAL(&s_offset_lock);
    out->left_offset = g_left_offset;
    out->right_offset = g_right_offset;
    taskEXIT_CRITICAL(&s_offset_lock);
    taskENTER_CRITICAL(&s_config_lock);
    out->left_direction = (int8_t)g_left_direction;
    out->right_direction = (int8_t)g_right_direction;
    out->knee_per_encoder = g_knee_per_encoder;
    out->clamp = g_angle_clamp;
    taskEXIT_CRITICAL(&s_config_lock);
}

/* ----------------------------------------------------------------
 * send_telemetry_packet
 * ----------------------------------------------------------------
 * Writes a packet over the active SPP connection, if any client
 * is currently connected. While the link is congested the packet is
 * dropped instead of queued: stale angles are useless for live
 * comparison, and the host sees the gap through seq_num.
 * ---------------------------------------------------------------- */
static void send_telemetry_packet(const telemetry_packet_t *pkt)
{
    if (!s_client_connected) {
        return;
    }
    if (s_spp_congested) {
        s_dropped_packets++;
        return;
    }
    esp_err_t err = spp_write((const uint8_t *)pkt, PACKET_SIZE);
    if (err != ESP_OK) {
        s_dropped_packets++;
        ESP_LOGW(TAG, "esp_spp_write failed: %s", esp_err_to_name(err));
    }
}

/* ----------------------------------------------------------------
 * handle_command
 * ----------------------------------------------------------------
 * Processes single-byte ASCII commands from host ('Z', 'S', 'P').
 * Returns true if the byte was one of them.
 * ---------------------------------------------------------------- */
static bool handle_command(uint8_t cmd)
{
    switch (cmd) {
        case CMD_ZERO:
            ESP_LOGI(TAG, "Command [Z]: Calibrating current positions as zero offset");
            {
                int32_t left = 0;
                int32_t right = 0;
                pcnt_get_counts(&left, &right);
                taskENTER_CRITICAL(&s_offset_lock);
                g_left_offset = left;
                g_right_offset = right;
                taskEXIT_CRITICAL(&s_offset_lock);
                recorder_settings_changed();
            }
            return true;
        case CMD_START:
            ESP_LOGI(TAG, "Command [S]: Starting telemetry stream at %" PRIu32 " ms period",
                     g_tx_period_ms);
            g_device_state = STATE_STREAMING;
            return true;
        case CMD_PAUSE:
            ESP_LOGI(TAG, "Command [P]: Pausing telemetry stream");
            g_device_state = STATE_IDLE;
            return true;
        default:
            return false;
    }
}

/* ----------------------------------------------------------------
 * handle_config_line
 * ----------------------------------------------------------------
 * Applies one complete settings line (see config_command_t in
 * telemetry_packet.h): a letter plus its value, e.g. "R50" or "D1,-1".
 * Out-of-range or malformed values are logged and ignored, so a typo on
 * the host can never leave the device in an unusable state.
 *
 * @param line NUL-terminated line without its newline terminator.
 * ---------------------------------------------------------------- */
static void handle_config_line(const char *line)
{
    const char *value = line + 1;
    char *end = NULL;

    if (recorder_command(line)) {
        return; /* L / B / E / Q / X / T, see kg/board_log.h */
    }
    switch (line[0]) {
        case CFG_RATE: {
            long hz = strtol(value, &end, 10);
            if (end == value || hz < TX_FREQ_MIN_HZ || hz > TX_FREQ_MAX_HZ) {
                ESP_LOGW(TAG, "Command [R]: rejected rate '%s' (allowed %d-%d Hz)",
                         value, TX_FREQ_MIN_HZ, TX_FREQ_MAX_HZ);
                return;
            }
            /* Rounded to whole milliseconds (1 ms tick, see CONFIG_FREERTOS_HZ
             * in sdkconfig.defaults): 50 Hz -> 20 ms. */
            uint32_t period_ms = (uint32_t)((1000 + hz / 2) / hz);
            if (period_ms == 0) {
                period_ms = 1;
            }
            g_tx_period_ms = period_ms;
            ESP_LOGI(TAG, "Command [R]: stream rate %ld Hz (%" PRIu32 " ms period)",
                     hz, period_ms);
            break;
        }
        case CFG_FILTER: {
            long ns = strtol(value, &end, 10);
            if (end == value || ns < 0 || ns > PCNT_GLITCH_FILTER_MAX_NS) {
                ESP_LOGW(TAG, "Command [F]: rejected filter '%s' (allowed 0-%d ns)",
                         value, PCNT_GLITCH_FILTER_MAX_NS);
                return;
            }
            esp_err_t err = pcnt_apply_glitch_filter((uint32_t)ns);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Command [F]: driver refused %ld ns: %s",
                         ns, esp_err_to_name(err));
                return;
            }
            g_glitch_filter_ns = (uint32_t)ns;
            ESP_LOGI(TAG, "Command [F]: glitch filter %ld ns%s", ns,
                     ns == 0 ? " (disabled)" : "");
            break;
        }
        case CFG_RATIO: {
            float ratio = strtof(value, &end);
            if (end == value || !(ratio >= 0.1f && ratio <= 10.0f)) {
                ESP_LOGW(TAG, "Command [G]: rejected ratio '%s' (allowed 0.1-10.0)", value);
                return;
            }
            taskENTER_CRITICAL(&s_config_lock);
            g_knee_per_encoder = ratio;
            taskEXIT_CRITICAL(&s_config_lock);
            recorder_settings_changed();
            ESP_LOGI(TAG, "Command [G]: knee angle per encoder angle %.3f", ratio);
            break;
        }
        case CFG_DIRECTION: {
            long left = strtol(value, &end, 10);
            if (end == value || *end != ',') {
                ESP_LOGW(TAG, "Command [D]: expected '<left>,<right>', got '%s'", value);
                return;
            }
            const char *right_text = end + 1;
            long right = strtol(right_text, &end, 10);
            if (end == right_text || (left != 1 && left != -1) ||
                (right != 1 && right != -1)) {
                ESP_LOGW(TAG, "Command [D]: directions must be +1 or -1, got '%s'", value);
                return;
            }
            taskENTER_CRITICAL(&s_config_lock);
            g_left_direction = (int32_t)left;
            g_right_direction = (int32_t)right;
            taskEXIT_CRITICAL(&s_config_lock);
            recorder_settings_changed();
            ESP_LOGI(TAG, "Command [D]: direction left %+ld, right %+ld", left, right);
            break;
        }
        case CFG_CLAMP: {
            if (value[0] != '0' && value[0] != '1') {
                ESP_LOGW(TAG, "Command [C]: expected 0 or 1, got '%s'", value);
                return;
            }
            bool clamp = (value[0] == '1');
            taskENTER_CRITICAL(&s_config_lock);
            g_angle_clamp = clamp;
            taskEXIT_CRITICAL(&s_config_lock);
            recorder_settings_changed();
            ESP_LOGI(TAG, "Command [C]: angle clamping %s", clamp ? "on" : "off");
            break;
        }
        default:
            ESP_LOGW(TAG, "Unrecognized settings line: '%s'", line);
            break;
    }
}

/* ----------------------------------------------------------------
 * feed_command_byte
 * ----------------------------------------------------------------
 * Byte-level demultiplexer for everything the host sends.
 *
 * 'Z' / 'S' / 'P' act immediately, with no terminator, so hosts that only
 * know the original single-byte protocol (including the Module 4 mobile
 * app) are unaffected. Any other printable byte is collected into a line
 * buffer and handed to handle_config_line() on CR or LF. An over-long line
 * is dropped rather than truncated, so a half-received value is never
 * applied.
 * ---------------------------------------------------------------- */
static void feed_command_byte(uint8_t byte)
{
    static char line[CONFIG_LINE_MAX];
    static size_t length = 0;
    static bool overflow = false;

    /* The rest of a line that the previous client did not finish would change
     * the first one of this client: "R5" and "R50" would mean 5 Hz. */
    if (s_new_client) {
        s_new_client = false;
        length = 0;
        overflow = false;
    }
    if (byte == '\n' || byte == '\r') {
        line[length] = '\0';
        if (overflow) {
            ESP_LOGW(TAG, "Settings line longer than %d bytes, ignored", CONFIG_LINE_MAX - 1);
        } else if (length > 0) {
            handle_config_line(line);
        }
        length = 0;
        overflow = false;
        return;
    }

    if (handle_command(byte)) {
        return; /* Z / S / P: immediate, never part of a settings line */
    }

    if (byte < 0x20 || byte > 0x7E) {
        return; /* ignore stray control bytes from the serial link */
    }
    if (length + 1 >= sizeof(line)) {
        overflow = true;
        return;
    }
    line[length++] = (char)byte;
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
            s_spp_congested = false;
            atomic_store(&s_writes_pending, 0);
            s_new_client = true;
            s_client_connected = true;
            g_device_state = STATE_IDLE;
            recorder_link_changed();
            break;
        case ESP_SPP_CLOSE_EVT:
            ESP_LOGI(TAG, "Client disconnected");
            s_client_connected = false;
            s_spp_congested = false;
            g_device_state = STATE_IDLE;
            recorder_link_changed(); /* a running recording goes on */
            break;
        case ESP_SPP_CONG_EVT:
            s_spp_congested = param->cong.cong;
            if (param->cong.cong) {
                ESP_LOGW(TAG, "SPP link congested, dropping packets until it clears");
            } else {
                recorder_wake();
            }
            break;
        case ESP_SPP_WRITE_EVT:
            s_spp_congested = param->write.cong;
            if (atomic_load(&s_writes_pending) > 0) {
                atomic_fetch_sub(&s_writes_pending, 1);
            }
            recorder_wake();
            break;
        case ESP_SPP_DATA_IND_EVT:
            for (int i = 0; i < param->data_ind.len; i++) {
                feed_command_byte(param->data_ind.data[i]);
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

    /* Bluetooth stores pairing data in NVS. A fresh board or an NVS
     * partition written by an older IDF version reports one of these two
     * errors; erasing and retrying is the standard ESP-IDF pattern. */
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    /* BLE is not used; give its memory back before starting the controller. */
    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));

#if BT_LIMIT_TX_POWER
    /* ~0 dBm is plenty for a 2-3 m link and lowers current spikes. */
    ESP_ERROR_CHECK(esp_bredr_tx_power_set(ESP_PWR_LVL_N0, ESP_PWR_LVL_N0));
#endif

    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_set_device_name(BT_DEVICE_NAME));

    /* Legacy pairing: with a FIXED pin type the Bluedroid stack answers the
     * host's PIN request itself. With the default (variable) pin type the
     * request would need a GAP callback, which this firmware does not have,
     * so pairing from Windows would never complete. */
    esp_bt_pin_code_t pin_code = {0};
    memcpy(pin_code, BT_PAIRING_PIN, sizeof(BT_PAIRING_PIN) - 1);
    ESP_ERROR_CHECK(esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_FIXED,
                                       (uint8_t)(sizeof(BT_PAIRING_PIN) - 1), pin_code));
    ESP_ERROR_CHECK(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE));

    ESP_ERROR_CHECK(esp_spp_register_callback(spp_event_handler));
    /* esp_spp_init() is deprecated in ESP-IDF 5.x */
    esp_spp_cfg_t spp_cfg = {
        .mode = ESP_SPP_MODE_CB,
        .enable_l2cap_ertm = true,
        .tx_buffer_size = 0, /* only used in VFS mode */
    };
    ESP_ERROR_CHECK(esp_spp_enhanced_init(&spp_cfg));
}

/* ----------------------------------------------------------------
 * telemetry_task
 * ----------------------------------------------------------------
 * FreeRTOS task running at a steady g_tx_period_ms cadence (20 ms /
 * 50 Hz by default, changed live by the host's 'R' command). Reads encoder
 * counts, converts to angles, builds a packet and ships it over SPP while
 * in STATE_STREAMING.
 *
 * TODO(bench): measure sustained rate over a 5-minute run and
 * confirm >=48 Hz average with <1% packet loss (issue_03).
 * ---------------------------------------------------------------- */
static void telemetry_task(void *arg)
{
    TickType_t last_wake_time = xTaskGetTickCount();

    while (1) {
        /* Re-read the period every cycle: an 'R' command changes it live. */
        TickType_t period_ticks = pdMS_TO_TICKS(g_tx_period_ms);
        if (period_ticks == 0) {
            period_ticks = 1; /* a zero increment would trip configASSERT */
        }
        vTaskDelayUntil(&last_wake_time, period_ticks);

        if (g_device_state != STATE_STREAMING) {
            continue;
        }

        int32_t left_count = 0;
        int32_t right_count = 0;
        pcnt_get_counts(&left_count, &right_count);

        float left_angle = 0.0f;
        float right_angle = 0.0f;
        counts_to_angles(left_count, right_count, &left_angle, &right_angle);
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

        float left_angle = 0.0f;
        float right_angle = 0.0f;
        counts_to_angles(left_count, right_count, &left_angle, &right_angle);

        ESP_LOGI(TAG, "LEFT  count=%6ld angle=%7.2f deg | RIGHT count=%6ld angle=%7.2f deg"
                      " | dropped=%" PRIu32,
                 (long)left_count, left_angle, (long)right_count, right_angle,
                 (uint32_t)s_dropped_packets);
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
    recorder_init(&(recorder_config_t){
        .left = s_pcnt_unit_left,
        .right = s_pcnt_unit_right,
        .read_settings = recorder_read_settings,
        .is_streaming = recorder_is_streaming,
        .can_send = recorder_can_send,
        .send = recorder_send,
    });
    bluetooth_spp_init();

    xTaskCreate(telemetry_task, "telemetry_task", 4096, NULL, 5, NULL);
    xTaskCreate(debug_print_task, "debug_print_task", 4096, NULL, 4, NULL);

#if ENABLE_QUADRATURE_SELF_TEST
    xTaskCreate(self_test_signal_task, "self_test_signal_task", 2048, NULL, 3, NULL);
#endif

    ESP_LOGI(TAG, "Firmware initialized. Rotate an encoder by hand and watch this console.");
    ESP_LOGI(TAG, "Settings: %" PRIu32 " ms period, glitch filter %" PRIu32 " ns, "
                  "direction L%+ld/R%+ld, ratio %.2f, clamp %s",
             g_tx_period_ms, g_glitch_filter_ns, (long)g_left_direction,
             (long)g_right_direction, g_knee_per_encoder, g_angle_clamp ? "on" : "off");
    ESP_LOGI(TAG, "Waiting for a Bluetooth host; it may change these with R/F/G/D/C.");

    /* app_main can return on ESP-IDF (the task is deleted automatically),
     * but we keep it alive for easy future additions (watchdog, battery
     * monitor task, etc.) without changing the entry point signature. */
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
