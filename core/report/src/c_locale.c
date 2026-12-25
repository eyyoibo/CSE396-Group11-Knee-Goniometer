/**
 * @file c_locale.c
 * @brief Locale of the current thread (see c_locale.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _XOPEN_SOURCE 700
#endif

#include "kg_report/c_locale.h"

#include <locale.h>
#include <stdio.h>

#ifdef _WIN32

static void keep_name(int category, char *out, size_t capacity)
{
    const char *name = setlocale(category, NULL);

    snprintf(out, capacity, "%s", name != NULL ? name : "C");
}

void kg_c_locale_begin(kg_c_locale_t *saved)
{
    saved->thread_mode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    keep_name(LC_NUMERIC, saved->numeric, sizeof(saved->numeric));
    keep_name(LC_CTYPE, saved->characters, sizeof(saved->characters));
    setlocale(LC_NUMERIC, "C");
    setlocale(LC_CTYPE, ".UTF8"); /* fopen() then takes UTF-8 paths */
}

void kg_c_locale_end(const kg_c_locale_t *saved)
{
    setlocale(LC_NUMERIC, saved->numeric);
    setlocale(LC_CTYPE, saved->characters);
    _configthreadlocale(saved->thread_mode);
}

#else

void kg_c_locale_begin(kg_c_locale_t *saved)
{
    locale_t numeric = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);

    saved->own = (void *)numeric;
    saved->previous = numeric != (locale_t)0 ? (void *)uselocale(numeric) : NULL;
}

void kg_c_locale_end(const kg_c_locale_t *saved)
{
    if (saved->own != NULL) {
        uselocale((locale_t)saved->previous);
        freelocale((locale_t)saved->own);
    }
}

#endif
