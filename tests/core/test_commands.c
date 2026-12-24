/**
 * @file test_commands.c
 * @brief kg/commands.h against the Python reference and by hand.
 *
 * Ports tests/shared/test_device_commands.py.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <locale.h>

#include "../../module1_hardware_encoder/include/config.h"
#include "kg/commands.h"
#include "kg/telemetry_packet.h"
#include "kg_test.h"

/* ---- golden ------------------------------------------------------------- */

static kg_status_t build_from(kg_golden_t *g, char *out, size_t capacity)
{
    const char *kind = g->field[0];
    int32_t first = (int32_t)strtol(g->field[1], NULL, 10);

    if (strcmp(kind, "rate") == 0) {
        return kg_command_build_rate(first, out, capacity);
    }
    if (strcmp(kind, "filter") == 0) {
        return kg_command_build_filter(first, out, capacity);
    }
    if (strcmp(kind, "ratio") == 0) {
        return kg_command_build_ratio(strtod(g->field[1], NULL), out, capacity);
    }
    if (strcmp(kind, "direction") == 0) {
        return kg_command_build_direction(first, (int32_t)strtol(g->field[2], NULL, 10), out,
                                          capacity);
    }
    CHECK_TEXT(kind, "clamp");
    return kg_command_build_clamp(first != 0, out, capacity);
}

static void check_golden_parse(kg_golden_t *g)
{
    char line[256];
    char expected[256];
    char actual[256];
    kg_command_t command;
    kg_status_t status;

    kg_golden_bytes(g->field[1], (uint8_t *)line, sizeof(line));
    kg_golden_bytes(g->field[g->count - 1], (uint8_t *)expected, sizeof(expected));
    status = kg_command_parse(line, &command);
    if (strcmp(g->field[2], "none") == 0) {
        CHECK(status != KG_OK);
    } else if (CHECK(status == KG_OK)) {
        CHECK(command.letter == g->field[2][0]);
        CHECK(command.value == strtol(g->field[3], NULL, 10));
        CHECK(command.left == strtol(g->field[4], NULL, 10));
        CHECK(command.right == strtol(g->field[5], NULL, 10));
        CHECK_NEAR(command.ratio, strtod(g->field[6], NULL), 0.0);
    }
    CHECK(kg_command_describe(line, actual, sizeof(actual)) == KG_OK);
    CHECK_TEXT(actual, expected);
}

static void test_golden_commands(void)
{
    static kg_golden_t g;
    char actual[KG_COMMAND_MAX];
    char expected[KG_COMMAND_MAX];

    if (!kg_golden_open(&g, "commands.txt")) {
        return;
    }
    while (kg_golden_next(&g)) {
        const char *result = g.field[g.count - 1];

        if (strcmp(g.field[0], "parse") == 0) {
            check_golden_parse(&g);
        } else if (strcmp(result, "error") == 0) {
            CHECK(build_from(&g, actual, sizeof(actual)) == KG_ERR_RANGE);
        } else {
            kg_golden_bytes(result, (uint8_t *)expected, sizeof(expected));
            CHECK(build_from(&g, actual, sizeof(actual)) == KG_OK);
            CHECK_TEXT(actual, expected);
        }
    }
}

/* ---- by hand ------------------------------------------------------------ */

static void test_limits_match_the_firmware(void)
{
    CHECK(KG_RATE_MIN_HZ == TX_FREQ_MIN_HZ);
    CHECK(KG_RATE_MAX_HZ == TX_FREQ_MAX_HZ);
    CHECK(KG_FILTER_MAX_NS == PCNT_GLITCH_FILTER_MAX_NS);
    CHECK(KG_COMMAND_MAX <= CONFIG_LINE_MAX);
}

static void test_status_tells_malformed_from_out_of_range(void)
{
    kg_command_t command;

    CHECK(kg_command_parse("R201", &command) == KG_ERR_RANGE);
    CHECK(kg_command_parse("Rfast", &command) == KG_ERR_FORMAT);
    CHECK(kg_command_parse("G11", &command) == KG_ERR_RANGE);
    CHECK(kg_command_parse("D2,1", &command) == KG_ERR_RANGE);
    CHECK(kg_command_parse(NULL, &command) == KG_ERR_ARGUMENT);
    CHECK(kg_command_parse("R50", NULL) == KG_ERR_ARGUMENT);
}

static void test_digit_separators_are_refused(void)
{
    /* Python's int() reads "5_0" as 50, but the firmware would read 5. */
    kg_command_t command;

    CHECK(kg_command_parse("R5_0", &command) == KG_ERR_FORMAT);
    CHECK(kg_command_parse("G1_0.0", &command) == KG_ERR_FORMAT);
}

static void test_small_buffers_are_reported(void)
{
    char out[8];

    CHECK(kg_command_build_filter(10000, out, 7) == KG_ERR_SIZE); /* needs 8 */
    CHECK(kg_command_build_filter(10000, out, 8) == KG_OK);
    CHECK(kg_command_build_ratio(3.14159, out, 4) == KG_ERR_SIZE);
    CHECK(kg_command_build_direction(-1, -1, out, 5) == KG_ERR_SIZE);
    CHECK(kg_command_describe("R50", out, sizeof(out)) == KG_ERR_SIZE);
    CHECK(kg_command_describe("X", out, sizeof(out)) == KG_ERR_SIZE);
    CHECK(kg_command_describe("X", out, 0) == KG_ERR_SIZE);
}

static void test_every_builder_output_parses_back(void)
{
    char out[KG_COMMAND_MAX];
    kg_command_t command;

    CHECK(kg_command_build_rate(50, out, sizeof(out)) == KG_OK);
    CHECK(kg_command_parse(out, &command) == KG_OK && command.letter == CFG_RATE);
    CHECK(kg_command_build_filter(1000, out, sizeof(out)) == KG_OK);
    CHECK(kg_command_parse(out, &command) == KG_OK && command.letter == CFG_FILTER);
    CHECK(kg_command_build_ratio(2.5, out, sizeof(out)) == KG_OK);
    CHECK(kg_command_parse(out, &command) == KG_OK && command.ratio == 2.5);
    CHECK(kg_command_build_direction(1, -1, out, sizeof(out)) == KG_OK);
    CHECK(kg_command_parse(out, &command) == KG_OK && command.right == -1);
    CHECK(kg_command_build_clamp(true, out, sizeof(out)) == KG_OK);
    CHECK(kg_command_parse(out, &command) == KG_OK && command.value == 1);
}

static void test_a_comma_locale_changes_nothing(void)
{
    static const char *const names[] = { "tr-TR", "tr_TR.UTF-8", "de-DE", "de_DE.UTF-8" };
    char out[KG_COMMAND_MAX];
    kg_command_t command;

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (setlocale(LC_ALL, names[i]) != NULL && localeconv()->decimal_point[0] == ',') {
            printf("commands: locale %s\n", names[i]);
            CHECK(kg_command_build_ratio(2.5, out, sizeof(out)) == KG_OK);
            CHECK_TEXT(out, "G2.5\n");
            CHECK(kg_command_parse("G2.5", &command) == KG_OK && command.ratio == 2.5);
            CHECK(kg_command_parse("G2,5", &command) == KG_ERR_FORMAT);
            CHECK(kg_command_describe("G2.5", out, sizeof(out)) == KG_OK);
            CHECK_TEXT(out, "brace ratio 2.5x");
            break;
        }
    }
    setlocale(LC_ALL, "C");
}

int main(void)
{
    test_golden_commands();
    test_limits_match_the_firmware();
    test_status_tells_malformed_from_out_of_range();
    test_digit_separators_are_refused();
    test_small_buffers_are_reported();
    test_every_builder_output_parses_back();
    test_a_comma_locale_changes_nothing();
    return kg_test_result("commands");
}
