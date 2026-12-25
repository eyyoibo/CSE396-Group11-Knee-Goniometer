/**
 * @file test_csv_report.c
 * @brief Tests of kg_report/csv_report.h: the report of the phone app, from the text of a
 * recording to the bytes of the file.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "kg/session_csv.h"
#include "kg_report/csv_report.h"
#include "kg_test.h"

#define ROWS 500

static const char HEADER[] = "# Session\nProfile\tI\xC5\x9F\xC4\xB1l_01\nTask\tSQUAT\n\n"
                             "# Device settings\r\nPort\tCOM7\r\n";
static char csv[ROWS * 120];

/** Both knees from 0 to 90 degrees and back; the camera reads the left one 2 degrees higher. */
static size_t make_csv(int rows)
{
    size_t length = (size_t)snprintf(csv, sizeof(csv), "%s\n", KG_SESSION_CSV_HEADER);

    for (int i = 0; i < rows; i++) {
        const double angle = 45.0 - 45.0 * cos(i * 0.05);
        const kg_session_row_t row = { .timestamp_ms = 1000u + 20u * (uint32_t)i,
                                       .seq = (uint32_t)i,
                                       .left_angle = angle,
                                       .right_angle = angle,
                                       .camera_side = KG_LEFT,
                                       .camera_angle = angle + 2.0,
                                       .camera_ankle = NAN,
                                       .visibility = 0.9,
                                       .valid = true };

        CHECK(kg_session_csv_row(&row, 3, csv + length, sizeof(csv) - length) == KG_OK);
        length += strlen(csv + length);
        csv[length++] = '\n';
    }
    return length;
}

static const char *report(kg_report_kind_t kind, size_t length, const char *header, char **data,
                          size_t *size)
{
    return kg_report_from_csv(kind, csv, length, header, strlen(header), NULL, data, size);
}

static bool contains(const char *data, size_t size, const char *text)
{
    const size_t length = strlen(text);

    for (size_t i = 0; i + length <= size; i++) {
        if (memcmp(data + i, text, length) == 0) {
            return true;
        }
    }
    return false;
}

static void test_text(void)
{
    static const char *const expected[] = { "\xEF\xBB\xBF", "Session", "I\xC5\x9F\xC4\xB1l_01",
                                            "SQUAT", "Device settings", "COM7", "RMSE", "2.00" };
    const size_t length = make_csv(ROWS);
    char *data;
    size_t size;

    CHECK(report(KG_REPORT_TEXT, length, HEADER, &data, &size) == NULL);
    for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
        if (!CHECK(contains(data, size, expected[i]))) {
            printf("        %s\n", expected[i]);
        }
    }
    free(data);
}

static void test_workbook(void)
{
    const size_t length = make_csv(ROWS);
    char *data;
    size_t size;

    CHECK(report(KG_REPORT_WORKBOOK, length, HEADER, &data, &size) == NULL);
    CHECK(size > 10000 && memcmp(data, "PK\x03\x04", 4) == 0);
    CHECK(contains(data, size, "xl/worksheets/sheet2.xml"));
    CHECK(contains(data, size, "xl/charts/chart2.xml"));
    free(data);
}

/** A lost last line, a recording without rows, and a header that ends early. */
static void test_unusual_input(void)
{
    size_t length = make_csv(3);
    char *data;
    size_t size;

    CHECK(report(KG_REPORT_TEXT, length - 20, "", &data, &size) == NULL);
    CHECK(contains(data, size, "1020") && !contains(data, size, "1040"));
    free(data);
    length = make_csv(0);
    for (int kind = KG_REPORT_TEXT; kind <= KG_REPORT_WORKBOOK; kind++) {
        CHECK(report((kg_report_kind_t)kind, length, "# Session", &data, &size) == NULL);
        CHECK(data != NULL && size > 0);
        free(data);
    }
}

static void test_errors(void)
{
    static const char *const headers[] = { "Task\tSQUAT", "# Session\nno value", "#Session" };
    const size_t length = make_csv(3);
    char *data;
    size_t size;

    for (size_t i = 0; i < sizeof(headers) / sizeof(headers[0]); i++) {
        CHECK(report(KG_REPORT_TEXT, length, headers[i], &data, &size) != NULL);
        CHECK(data == NULL && size == 0);
    }
    CHECK(report((kg_report_kind_t)2, length, HEADER, &data, &size) != NULL && data == NULL);
    CHECK(kg_report_from_csv(KG_REPORT_TEXT, "a,b\n1,2\n", 8, "", 0, NULL, &data, &size) != NULL);
    CHECK(data == NULL);
    CHECK(kg_report_from_csv(KG_REPORT_TEXT, "", 0, "", 0, NULL, &data, &size) != NULL);
}

int main(void)
{
    test_text();
    test_workbook();
    test_unusual_input();
    test_errors();
    return kg_test_result("test_csv_report");
}
