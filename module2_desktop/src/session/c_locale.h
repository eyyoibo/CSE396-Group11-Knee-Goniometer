/**
 * @file c_locale.h
 * @brief "." as the decimal point and UTF-8 file names for a piece of C code,
 * whatever the locale of the program is.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_C_LOCALE_H
#define KG_DESKTOP_SESSION_C_LOCALE_H

#ifdef __cplusplus
extern "C" {
#endif

/** What kg_c_locale_end() has to restore. */
typedef struct {
#ifdef _WIN32
    int thread_mode;
    char numeric[128];
    char characters[128];
#else
    void *previous;
    void *own;
#endif
} kg_c_locale_t;

/** @brief Changes the locale of this thread only. */
void kg_c_locale_begin(kg_c_locale_t *saved);

void kg_c_locale_end(const kg_c_locale_t *saved);

#ifdef __cplusplus
}
#endif

#endif /* KG_DESKTOP_SESSION_C_LOCALE_H */
