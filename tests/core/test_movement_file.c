/**
 * @file test_movement_file.c
 * @brief Tests of the .kgmove file: round trip, strictness, damaged and hostile files.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <locale.h>

#include "../support/kg_test.h"
#include "test_movement_person.h"

static char text[KG_MOVEMENT_FILE_CAPACITY + 1];
static char again[KG_MOVEMENT_FILE_CAPACITY + 1];
static char hostile[2 * KG_MOVEMENT_FILE_CAPACITY];
static size_t length;

static kg_status_t read_text(const char *content, kg_movement_t *out)
{
    return kg_movement_read(content, strlen(content), out);
}

static void test_round_trip(void)
{
    kg_movement_t movement;
    kg_movement_t copy;
    size_t second = 0;

    kg_movement_example(&movement);
    CHECK(kg_movement_check(&movement) == KG_OK);
    CHECK(strstr(movement.name, "Example") != NULL && !movement.pose_from_camera);
    CHECK(movement.recorded_repetitions == 0);
    CHECK(kg_movement_set_text(&movement, "  \xC3\x87\xC3\xB6melme \xF0\x9F\x99\x82 ",
                               "Line 1\nC:\\new \\ 2,5\n") == KG_OK);
    movement.rest_deg[KG_LEFT] = -1.25;
    movement.pose_from_camera = true;
    movement.leg_seen[KG_RIGHT] = true;
    CHECK(kg_movement_write(&movement, text, sizeof(text), &length) == KG_OK);
    CHECK(length == strlen(text) && length < KG_MOVEMENT_FILE_CAPACITY);
    CHECK(memcmp(text, "kgmove 1\nid ", 12) == 0);
    CHECK(strstr(text, "\ndescription Line 1\\nC:\\\\new \\\\ 2,5\n") != NULL);
    CHECK(strstr(text, "\nrest_l -1.25\n") != NULL && strstr(text, "\nseen right\n") != NULL);
    CHECK(read_text(text, &copy) == KG_OK);
    CHECK_TEXT(copy.name, "\xC3\x87\xC3\xB6melme \xF0\x9F\x99\x82");
    CHECK_TEXT(copy.description, "Line 1\nC:\\new \\ 2,5");
    CHECK(!copy.leg_seen[KG_LEFT] && copy.leg_seen[KG_RIGHT]);
    CHECK_NEAR(copy.pose[50].knee[1], 90.0, 0.005);
    CHECK(kg_movement_write(&copy, again, sizeof(again), &second) == KG_OK);
    CHECK(second == length && memcmp(text, again, length) == 0);

    /* line ends of Windows and a byte order mark */
    {
        size_t n = 3;

        memcpy(hostile, "\xEF\xBB\xBF", 3);
        for (size_t i = 0; i < length; i++) {
            if (text[i] == '\n') {
                hostile[n++] = '\r';
            }
            hostile[n++] = text[i];
        }
        CHECK(kg_movement_read(hostile, n, &copy) == KG_OK);
    }
}

/** The longest texts fit, and every smaller buffer is refused. */
static void test_sizes(void)
{
    static char name[KG_MOVEMENT_NAME_CAPACITY + 1];
    static char description[KG_MOVEMENT_DESCRIPTION_CAPACITY + 1];
    kg_movement_t movement;
    kg_movement_t copy;

    kg_movement_example(&movement);
    memset(name, 'n', KG_MOVEMENT_NAME_CAPACITY - 1);
    memset(description, '\\', KG_MOVEMENT_DESCRIPTION_CAPACITY - 1);
    CHECK(kg_movement_set_text(&movement, name, description) == KG_OK);
    for (int i = 0; i < KG_MOVEMENT_POINTS; i++) { /* the longest numbers */
        movement.pose[i].trunk = movement.pose[i].head = -179.99;
        for (int s = 0; s < 2; s++) {
            movement.pose[i].hip[s] = movement.pose[i].ankle[s] = -179.99;
            movement.pose[i].shoulder[s] = movement.pose[i].elbow[s] = -179.99;
            movement.pose[i].knee[s] = i % 2 ? -179.99 : -139.99;
            movement.tolerance_deg[s][i] = 44.99;
        }
    }
    CHECK(kg_movement_write(&movement, text, sizeof(text), &length) == KG_OK);
    CHECK(kg_movement_read(text, length, &copy) == KG_OK);
    CHECK_TEXT(copy.description, description);
    for (size_t size = 1; size <= length; size += 37) {
        size_t unused;

        CHECK(kg_movement_write(&movement, again, size, &unused) == KG_ERR_SIZE);
    }
    name[KG_MOVEMENT_NAME_CAPACITY - 1] = 'n';
    CHECK(kg_movement_set_text(&movement, name, "") == KG_ERR_SIZE);
    CHECK(kg_movement_set_text(&movement, " \n ", "") == KG_ERR_SIZE);
    CHECK(kg_movement_set_text(&movement, "a\nb", "") == KG_ERR_FORMAT);
    CHECK(kg_movement_set_text(&movement, "a\xC3", "") == KG_ERR_FORMAT);
    CHECK(kg_movement_set_text(&movement, "a\xC0\xAF", "") == KG_ERR_FORMAT);
    CHECK(kg_movement_set_text(&movement, "a\xED\xA0\x80", "") == KG_ERR_FORMAT);
    CHECK(kg_movement_set_text(&movement, "a", "b\x1B[2J") == KG_ERR_FORMAT);
    CHECK(kg_movement_set_text(NULL, "a", "") == KG_ERR_ARGUMENT);
    CHECK_TEXT(movement.description, description); /* nothing was changed */
}

/** Replaces the first @p from; the result must be refused and @p out unchanged. */
static void refuse(const char *from, const char *to)
{
    const char *at = strstr(text, from);
    kg_movement_t out;
    kg_movement_t before;

    memset(&out, 0x5A, sizeof(out));
    before = out;
    if (!CHECK(at != NULL)) {
        printf("        %s\n", from);
        return;
    }
    snprintf(hostile, sizeof(hostile), "%.*s%s%s", (int)(at - text), text, to,
             at + strlen(from));
    if (!CHECK(read_text(hostile, &out) != KG_OK)) {
        printf("        accepted: %s -> %s\n", from, to);
    }
    CHECK(memcmp(&out, &before, sizeof(out)) == 0);
}

static void test_refusals(void)
{
    kg_movement_t movement;

    kg_movement_example(&movement);
    CHECK(kg_movement_write(&movement, text, sizeof(text), &length) == KG_OK);
    CHECK(read_text(text, &movement) == KG_OK);
    refuse("kgmove 1", "kgmove 2");
    refuse("kgmove", "kgmovf");
    refuse("id 0", "id /0");
    refuse("id 0", "id 00");
    refuse("version 1", "version 0");
    refuse("version 1", "version 1.5");
    refuse("version 1", "version 99999999999");
    refuse("name Example", "name \tExample");
    refuse("name Example: squat", "name ");
    refuse("description ", "description \\x");
    refuse("description ", "description \xFF");
    refuse("kind cyclic", "kind Cyclic");
    refuse("kind cyclic", "kind hold");
    refuse("legs both", "legs");
    refuse("seen none", "seen both");
    refuse("repetitions 5", "repetitions 0");
    refuse("repetitions 5", "repetitions 101");
    refuse("repetitions 5", "repetitions -5");
    refuse("duration 3", "duration 0");
    refuse("duration 3", "duration nan");
    refuse("duration 3", "duration 3,5");
    refuse("duration 3", "duration 1e1");
    refuse("duration 3", "duration  3");
    refuse("rest_l 0", "rest_l -");
    refuse("rest_l 0", "rest_l 500");
    refuse("points 101", "points 100");
    refuse("columns trunk", "columns head");
    refuse("\n0 0 0 ", "\n0 0 ");
    refuse("\n0 0 0 ", "\n0 0 0 0 ");
    refuse("\n0 0 0 ", "\n0  0 0 ");
    refuse("\n0 0 0 ", "\n0 999 0 ");
    refuse("\n0 0 0 ", "\n0 inf 0 ");
    refuse(" 7 7\n", " 7 1\n");
    refuse("end\n", "end");
    refuse("end\n", "end\n\n");
    refuse("end\n", "");
    CHECK(kg_movement_read(NULL, 0, &movement) == KG_ERR_ARGUMENT);
    CHECK(kg_movement_read("", 0, &movement) == KG_ERR_FORMAT);
    memset(hostile, 'a', sizeof(hostile));
    CHECK(kg_movement_read(hostile, sizeof(hostile), &movement) == KG_ERR_SIZE);
}

/** Damaged files are refused, or what is read is a usable movement. */
static void test_fuzz(void)
{
    static kg_scorer_t scorer;
    static char exact[KG_MOVEMENT_FILE_CAPACITY];
    int accepted = 0;
    kg_movement_t movement;

    for (size_t cut = 0; cut < length; cut += cut < 700 ? 1 : 97) {
        CHECK(kg_movement_read(text, cut, &movement) != KG_OK);
    }
    for (int round = 0; round < 30000; round++) {
        size_t size = length;
        const int changes = 1 + (int)(random_unit() * 4.0);

        memcpy(exact, text, length);
        for (int i = 0; i < changes; i++) {
            /* most changes in the head, where the structure is */
            const size_t at = (size_t)(random_unit()
                                       * (random_unit() < 0.6 ? 700.0 : (double)size));
            const size_t many = (size_t)(random_unit() * 20.0);

            switch ((int)(random_unit() * 4.0)) {
            case 0:
                exact[at] = (char)(random_unit() * 256.0);
                break;
            case 1:
                exact[at] = "0123456789.- \n\\"[(int)(random_unit() * 15.0)];
                break;
            case 2: /* something is missing */
                if (at + many < size) {
                    memmove(exact + at, exact + at + many, size - at - many);
                    size -= many;
                }
                break;
            default: /* something is there twice */
                if (size + many < sizeof(exact) && at + many < size) {
                    memmove(exact + at + many, exact + at, size - at);
                    size += many;
                }
                break;
            }
        }
        if (kg_movement_read(exact, size, &movement) == KG_OK) {
            size_t unused;

            accepted++;
            CHECK(kg_movement_check(&movement) == KG_OK);
            CHECK(kg_movement_write(&movement, again, sizeof(again), &unused) == KG_OK);
            CHECK(kg_scorer_init(&scorer, &movement) == KG_OK && scorer.range >= 9.9);
        }
    }
    CHECK(accepted > 100); /* a changed digit is still a movement */
}

static void test_locale(void)
{
    static const char *const names[] = { "tr_TR.UTF-8", "Turkish_Turkey.1254", "de_DE.UTF-8",
                                         "German_Germany.1252" };
    kg_movement_t movement;

    kg_movement_example(&movement);
    CHECK(kg_movement_write(&movement, text, sizeof(text), &length) == KG_OK);
    for (int i = 0; i < 4; i++) {
        size_t second = 0;

        if (setlocale(LC_ALL, names[i]) == NULL) {
            continue;
        }
        CHECK(kg_movement_write(&movement, again, sizeof(again), &second) == KG_OK);
        CHECK(second == length && memcmp(text, again, length) == 0);
        CHECK(kg_movement_read(text, length, &movement) == KG_OK);
        setlocale(LC_ALL, "C");
    }
}

int main(void)
{
    test_round_trip();
    test_sizes();
    test_refusals();
    test_fuzz();
    test_locale();
    return kg_test_result("test_movement_file");
}
