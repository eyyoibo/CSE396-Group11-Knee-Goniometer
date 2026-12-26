/**
 * @file zeroing.c
 * @brief Setting the zero of both encoders (see kg/zeroing.h).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "kg/zeroing.h"

#include <math.h>

#include "kg/telemetry_packet.h"

void kg_zeroing_start(kg_zeroing_t *zeroing, double now)
{
    *zeroing = (kg_zeroing_t){ .state = KG_ZERO_WAITING, .begin = now, .still_since = NAN };
}

void kg_zeroing_cancel(kg_zeroing_t *zeroing)
{
    zeroing->state = KG_ZERO_IDLE;
}

int kg_zeroing_active(const kg_zeroing_t *zeroing)
{
    return zeroing->state == KG_ZERO_WAITING || zeroing->state == KG_ZERO_CHECKING;
}

/** Widens the range by one packet; 0 if a knee has moved too far. */
static int keeps_still(kg_zeroing_t *z, const int32_t count[2])
{
    const double limit = KG_ZERO_STILL_DEG * COUNTS_PER_REV / 360.0;
    int still = 1;

    for (int side = 0; side < 2; side++) {
        z->low[side] = count[side] < z->low[side] ? count[side] : z->low[side];
        z->high[side] = count[side] > z->high[side] ? count[side] : z->high[side];
        if ((double)z->high[side] - (double)z->low[side] > limit) {
            still = 0;
        }
    }
    return still;
}

static void restart_range(kg_zeroing_t *z, double now, const int32_t count[2])
{
    z->still_since = now;
    for (int side = 0; side < 2; side++) {
        z->low[side] = z->high[side] = count[side];
    }
}

kg_zero_state_t kg_zeroing_packet(kg_zeroing_t *z, double now, const int32_t count[2],
                                  const double angle[2])
{
    if (z->state == KG_ZERO_WAITING) {
        if (isnan(z->still_since) || !keeps_still(z, count)) {
            restart_range(z, now, count);
        } else if (now - z->still_since >= KG_ZERO_STILL_S) {
            z->state = KG_ZERO_CHECKING;
            z->begin = now;
            return KG_ZERO_SEND;
        }
    } else if (z->state == KG_ZERO_CHECKING && fabs(angle[0]) <= KG_ZERO_ACCEPT_DEG
               && fabs(angle[1]) <= KG_ZERO_ACCEPT_DEG) {
        z->state = KG_ZERO_DONE;
    }
    return kg_zeroing_tick(z, now);
}

kg_zero_state_t kg_zeroing_tick(kg_zeroing_t *z, double now)
{
    if (z->state == KG_ZERO_WAITING && now - z->begin > KG_ZERO_WAIT_S) {
        z->state = isnan(z->still_since) ? KG_ZERO_NO_DATA : KG_ZERO_MOVED;
    } else if (z->state == KG_ZERO_CHECKING && now - z->begin > KG_ZERO_CHECK_S) {
        z->state = KG_ZERO_REFUSED;
    }
    return z->state;
}
