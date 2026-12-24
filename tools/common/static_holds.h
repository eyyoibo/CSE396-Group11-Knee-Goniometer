/**
 * @file static_holds.h
 * @brief Static-hold accuracy analysis: finds the periods in which the knee was
 * held still and compares their mean camera angle with reference angles.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_STATIC_HOLDS_H
#define KG_STATIC_HOLDS_H

#include <stddef.h>
#include <stdio.h>

typedef struct {
    double start_s;
    double end_s;
    double mean_deg;
    double std_deg;
    size_t frames;
} static_hold;

/**
 * @brief Finds the still periods of a recording.
 *
 * A period is still while the standard deviation over the last second stays
 * below @p max_std degrees, for at least @p min_hold_s seconds. Half a second
 * is cut from both ends of a hold before averaging, so settling does not bias
 * the mean.
 *
 * @param holds Receives the holds, room for @p n of them.
 * @return Number of holds.
 */
size_t find_static_holds(const double *t, const double *angle, size_t n, double max_std,
                         double min_hold_s, static_hold *holds);

typedef struct {
    double mae;
    double rmse;
    double bias;
    double max_abs;
} hold_errors;

/** Errors of the first @p n holds against their references (n > 0). */
hold_errors summarize_holds(const static_hold *holds, const double *refs, size_t n);

/**
 * @brief Plots the angle, the holds and the references to a PNG file.
 * @return 0, or -1 if the file cannot be written.
 */
int save_holds_plot(const char *path, const double *t, const double *angle, size_t n,
                    const static_hold *holds, size_t hold_count, const double *refs,
                    size_t ref_count);

/** The command line tool; returns the exit code. */
int static_holds_main(int argc, char **argv, FILE *out, FILE *err);

#endif /* KG_STATIC_HOLDS_H */
