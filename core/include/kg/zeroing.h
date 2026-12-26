/**
 * @file zeroing.h
 * @brief Setting the zero of both encoders without mistakes.
 *
 * The board takes the position of the moment it receives 'Z' as 0 degrees. If a
 * knee moves at that moment, every angle afterwards is wrong by the same amount
 * and nothing shows it. So the program waits until both knees have kept still,
 * sends 'Z' and then checks that the board really reads 0 degrees.
 *
 * Whether the knees are straight cannot be measured before there is a zero; the
 * program has to ask the person.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_ZEROING_H
#define KG_ZEROING_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KG_ZERO_STILL_DEG 3.0  /**< Turn of the encoder that still counts as standing still */
#define KG_ZERO_STILL_S 1.0    /**< How long both knees must keep still                     */
#define KG_ZERO_WAIT_S 10.0    /**< Then it gives up                                        */
#define KG_ZERO_CHECK_S 2.0    /**< How long the board may take to show the new zero        */
#define KG_ZERO_ACCEPT_DEG 2.5 /**< Largest angle that is accepted as zero afterwards       */

typedef enum {
    KG_ZERO_IDLE,
    KG_ZERO_WAITING,  /**< For both knees to keep still             */
    KG_ZERO_SEND,     /**< Returned once: send 'Z' now              */
    KG_ZERO_CHECKING, /**< Sent; waiting for angles near 0          */
    KG_ZERO_DONE,     /**< The board reads 0                        */
    KG_ZERO_MOVED,    /**< The knees did not keep still; nothing sent */
    KG_ZERO_NO_DATA,  /**< No packets; nothing sent                 */
    KG_ZERO_REFUSED   /**< The board still shows other angles       */
} kg_zero_state_t;

typedef struct {
    kg_zero_state_t state;
    double begin;       /**< Start of waiting or of checking           */
    double still_since; /**< NaN until the first packet                */
    int32_t low[2];     /**< Range of the counts since still_since     */
    int32_t high[2];
} kg_zeroing_t;

/** @brief Starts to wait. @p now is in seconds, on the clock of the packets' arrival. */
void kg_zeroing_start(kg_zeroing_t *zeroing, double now);

/** @brief Back to idle. */
void kg_zeroing_cancel(kg_zeroing_t *zeroing);

/** @brief 1 while it waits or checks. */
int kg_zeroing_active(const kg_zeroing_t *zeroing);

/**
 * @brief Takes one packet.
 * @param count Raw counts, indexed by kg_side_t. They show a movement that the
 *              board's limit to 0..180 degrees would hide.
 * @param angle Angles of the same packet.
 * @return The state; KG_ZERO_SEND exactly once, then the caller sends 'Z'.
 */
kg_zero_state_t kg_zeroing_packet(kg_zeroing_t *zeroing, double now, const int32_t count[2],
                                  const double angle[2]);

/** @brief Ends the waiting when nothing arrives; call it a few times per second. */
kg_zero_state_t kg_zeroing_tick(kg_zeroing_t *zeroing, double now);

#ifdef __cplusplus
}
#endif

#endif /* KG_ZEROING_H */
