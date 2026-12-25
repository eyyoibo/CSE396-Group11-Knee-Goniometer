/**
 * @file clock.h
 * @brief Monotonic time and precise sleeping for the console tools.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_TOOLS_CLOCK_H
#define KG_TOOLS_CLOCK_H

/** Seconds since an arbitrary start; never goes back. */
double clock_seconds(void);

/** Sleeps for @p seconds, to about a millisecond. Not ended by Ctrl+C. */
void clock_sleep(double seconds);

#endif /* KG_TOOLS_CLOCK_H */
