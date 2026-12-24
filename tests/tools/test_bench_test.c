/**
 * @file test_bench_test.c
 * @brief The whole bench test with a simulated board, over USB and Bluetooth.
 *
 * Without arguments this is the test; it starts itself with arguments as the tool.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "fake_board.h"
#include "kg_test.h"

/* Every command line of the test; they run at the same time. */
static const char *const RUNS[] = {
    "--side both --log bench_usb.csv", /* picks the port */
    "--bluetooth BT --side right --log bench_bt.csv",
    "--port USB_BAD --side both --log=",
    "--bluetooth BT_BAD --log=",
    "--bluetooth SILENT --log=",
    "--port LEAVES --log=",
    "--port CTRL_C --log=",
    "--port NOWHERE --log=",
    "--port USB --log no/such/folder/log.csv",
    "--port CTRL_C --live --log=",
    "--bluetooth CTRL_C_BT --live --log=",
    "--list",
    "--side middle",
};
#define RUN_COUNT (sizeof(RUNS) / sizeof(RUNS[0]))

static tool_run_t *started[RUN_COUNT];
static const char *output = "";

/** Looks at the output of one of the RUNS from now on. */
static void run(const char *arguments, int expected_code)
{
    size_t i = 0;
    int code;

    while (strcmp(RUNS[i], arguments) != 0) {
        i++;
    }
    output = tool_finish(started[i], &code);
    if (!CHECK(code == expected_code)) {
        printf("        bench_test %s: exit code %d, not %d\n%s\n", arguments, code,
               expected_code, output);
    }
}

static void has(const char *text)
{
    if (!CHECK(strstr(output, text) != NULL)) {
        printf("        not printed: '%s'\n", text);
    }
}

static void has_not(const char *text)
{
    if (!CHECK(strstr(output, text) == NULL)) {
        printf("        printed: '%s'\n", text);
    }
}

/** Number of lines of a CSV that end with CR LF; its start goes to @p output. */
static int csv_lines(const char *path)
{
    static char text[1 << 18];
    int lines = 0;

    read_text(path, text, sizeof(text));
    output = text;
    for (const char *p = output; (p = strchr(p, '\n')) != NULL; p++) {
        CHECK(p > output && p[-1] == '\r');
        lines++;
    }
    remove(path);
    return lines;
}

static void test_good_encoders(void)
{
    run("--side both --log bench_usb.csv", 0);
    has("Module 1 bench test on USB (USB console). Battery switch OFF.");
    has("  Link                     PASS  ");
    has(" console lines/s (expected ~5)\n");
    has("  left still               PASS  spread 1 counts (0.018 deg)\n");
    has("  left direction           PASS  forward +5100, backward -9900 counts; forward counts "
        "positive\n");
    has("  left full turn           PASS  +20012 counts, expected +/-20000 (0.06 % off)\n");
    has("  left return to mark      PASS  -3 counts from the start (-0.05 deg)\n");
    has("  left -> right crosstalk  PASS  right encoder moved 1 counts\n");
    has("  left cable wiggle        PASS  count moved 1 counts\n");
    has("  right direction          PASS  forward -4900, backward +10050 counts; forward counts "
        "negative\n");
    has("  right return to mark     PASS  +7 counts from the start (+0.13 deg)\n");
    has("  Reboots                  PASS  none during the test\n");
    has("\n  PASS 14   WARN 0   FAIL 0\n\n  Raw readings saved to bench_usb.csv\n");
    has("\r    left    +5100 counts    +91.80 deg   ");
    has_not("Lost packets");
    CHECK(csv_lines("bench_usb.csv") > 100);
    has("t_s,left_count,right_count,left_deg,right_deg,dropped\r\n");
    has(",1500,-800,27.0,-14.4,0\r\n");

    run("--bluetooth BT --side right --log bench_bt.csv", 1);
    has("Opening BT (Bluetooth can take up to ~10 s)...");
    has("[board] received S\n[board] received Z\n");
    has("[board] received P\n[board] closed\n");
    has(" packets/s (expected ~50)\n");
    has("  Lost packets          PASS  0 of ");
    has("  CRC errors            PASS  0\n");
    has("  Reboots               PASS  none during the test\n");
    has_not("left");
    has_not("crosstalk");
    CHECK(csv_lines("bench_bt.csv") > 1000);
    has("t_s,seq,left_count,right_count,left_deg,right_deg\r\n");
    has(",4294967295,1500,-800,27.000,-14.400\r\n");
    has(",0,150"); /* the sequence number wrapped around */
}

static void test_bad_encoders(void)
{
    run("--port USB_BAD --side both --log=", 1);
    has("  left still               WARN  spread 6 counts (0.108 deg)\n");
    has("FAIL  forward +2500, backward +5000 counts (same sign: channel A or B missing?)\n");
    has("(49.95 % off) (about half: one channel may count single edges only)\n");
    has("  left return to mark      WARN  -40 counts from the start (-0.72 deg)\n");
    has("  left -> right crosstalk  FAIL  right encoder moved 120 counts\n");
    has("  left cable wiggle        FAIL  count moved 30 counts\n");
    has("(turn at least a quarter turn each way)\n");
    has("  right full turn          WARN  -19400 counts, expected +/-20000 (3.00 % off)\n");
    has("  right return to mark     FAIL  +300 counts from the start (+5.40 deg)\n");
    has("  Reboots                  FAIL  ESP32 restarted 1 time(s)\n");
    has("  Hints: no counts");
    has_not("Raw readings");

    run("--bluetooth BT_BAD --log=", 1);
    has("  Lost packets         FAIL  ");
    has("  CRC errors           WARN  1\n");
    has("  Reboots              FAIL  ESP32 restarted 1 time(s)\n");
}

static void test_stopped_or_without_data(void)
{
    run("--bluetooth SILENT --log=", 1);
    has("[1] Link: FAIL - 0.0 packets/s (expected ~50)\n    No data. Wrong port");
    has("\n  PASS 0   WARN 0   FAIL 1\n");

    run("--port LEAVES --log=", 1);
    has("  Direction: PASS");
    has("\nStopped.\n");
    has_not("SUMMARY");

    run("--port CTRL_C --log=", 1);
    has("\nStopped.\n");
    run("--port NOWHERE --log=", 1);
    has("Could not open the port: could not open port 'NOWHERE': no such board\n"
        "Close any other program using it first.\n");
    run("--port USB --log no/such/folder/log.csv", 1);
    has("Could not open the port: cannot write 'no/such/folder/log.csv'\n");
}

static void test_live_and_list(void)
{
    run("--port CTRL_C --live --log=", 0);
    has("Live view - both encoders. Ctrl+C to stop.\n\n");
    has("\r  LEFT   +27.00 deg (  +1500)   RIGHT   -14.40 deg (   -800)     ");
    has(" Hz   ");
    has("\nStopped.\n");
    has_not("lost");
    run("--bluetooth CTRL_C_BT --live --log=", 0);
    has(" Hz  lost 1");

    run("--list", 0);
    has("OTHER      Bluetooth ba\xC4\x9Flant\xC4\xB1s\xC4\xB1\n"
        "USB        Silicon Labs CP210x (USB)\n");
    run("--side middle", 2);
    has("invalid choice: 'middle' (choose from 'left', 'right', 'both')\n");
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        return tool_main(argc, argv);
    }
    for (size_t i = 0; i < RUN_COUNT; i++) {
        started[i] = tool_start(argv[0], RUNS[i]);
    }
    test_good_encoders();
    test_bad_encoders();
    test_stopped_or_without_data();
    test_live_and_list();
    return kg_test_result("test_bench_test");
}
