/**
 * @file test_serial_monitor.c
 * @brief The serial monitor with a simulated board.
 *
 * Without arguments this is the test; it starts itself with arguments as the tool.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "fake_board.h"
#include "kg_test.h"

/* Every command line of the test; they run at the same time. */
static const char *const RUNS[] = {
    "--port CTRL_C --send \" r50 \"", "--port CTRL_C --send Z", "--port CTRL_C --send X9",
    "--port UNPLUG", "--port NOWHERE", "--list",
};
#define RUN_COUNT (sizeof(RUNS) / sizeof(RUNS[0]))

static tool_run_t *started[RUN_COUNT];
static const char *output = "";

/** Looks at the output of RUNS[i] from now on; returns the exit code. */
static int run(size_t i)
{
    int code;

    output = tool_finish(started[i], &code);
    return code;
}

static void has(const char *text)
{
    if (!CHECK(strstr(output, text) != NULL)) {
        printf("        '%s' is not in\n%s\n", text, output);
    }
}

int main(int argc, char **argv)
{
    const char *line;

    if (argc > 1) {
        return tool_main(argc, argv);
    }
    for (size_t i = 0; i < RUN_COUNT; i++) {
        started[i] = tool_start(argv[0], RUNS[i]);
    }
    CHECK(run(0) == 0);
    has("Listening on CTRL_C at 115200 baud. Ctrl+C to stop.\n");
    has("Sent: stream rate 50 Hz\n");
    has("[board] received r50\n\n"); /* a settings line ends with a newline */
    has("\nStopped.\n");
    has("] \x1b[0;32mI (200) GONIO: LEFT  count=  1500 angle=  27.00 deg | RIGHT count=  -800 "
        "angle= -14.40 deg | dropped=0\x1b[0m\n"); /* without the CR */
    line = strchr(output, '[');
    while (line != NULL && line[3] != ':') {
        line = strchr(line + 1, '[');
    }
    CHECK(line != NULL && line[6] == ':' && line[9] == ']'); /* [HH:MM:SS] */

    CHECK(run(1) == 0);
    has("[board] received Z\nListening"); /* a single byte does not */
    CHECK(run(2) == 0);
    has("Refusing to send 'X9': not a known command (Z / S / P, or R / F / G / D / C with a "
        "value).\n");
    CHECK(strstr(output, "received") == NULL);

    CHECK(run(3) == 1);
    has("Lost the connection to UNPLUG.\n");
    CHECK(run(4) == 1);
    has("Could not open NOWHERE: could not open port 'NOWHERE': no such board\n");
    CHECK(run(5) == 0);
    has("Serial ports:\n  OTHER      Bluetooth ba\xC4\x9Flant\xC4\xB1s\xC4\xB1\n"
        "  USB        Silicon Labs CP210x (USB)\n");
    return kg_test_result("test_serial_monitor");
}
