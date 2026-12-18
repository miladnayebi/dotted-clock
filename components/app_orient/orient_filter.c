// SPDX-License-Identifier: Apache-2.0
#include "orient_filter.h"

#include <math.h>
#include <stdbool.h>

/* Below this in-plane force the board lies (nearly) flat: keep the turn. */
#define MIN_TILT_G 0.5f
/* Reject samples while the board is moving: |force| must be close to 1 g. */
#define STILL_MIN_G 0.75f
#define STILL_MAX_G 1.25f
/* A new turn must be within 45 - 15 = 30 degrees of its centre, so the picture
 * does not flip back and forth when the board stands near a diagonal. */
#define HYSTERESIS_DEG 15.0f
#define QUARTER_DEG 90.0f
/* Samples that must agree before the picture turns (5 x 100 ms = 0.5 s). */
#define STABLE_SAMPLES 5
#define RAD_TO_DEG (180.0f / 3.14159265f)

void orient_filter_init(orient_filter_t *filter, int current)
{
    *filter = (orient_filter_t) { .current = current, .candidate = -1, .count = 0 };
}

/* Nearest quarter turn to angle_deg (0..360), or -1 inside the dead bands. */
static int quarter_of(float angle_deg)
{
    const int nearest = ((int)lroundf(angle_deg / QUARTER_DEG) % 4) * (int)QUARTER_DEG;
    float off = fabsf(angle_deg - (float)nearest);
    if (off > 180.0f) {
        off = 360.0f - off;     /* 350 degrees is 10 from turn 0 */
    }
    return off <= QUARTER_DEG / 2 - HYSTERESIS_DEG ? nearest : -1;
}

int orient_filter_push(orient_filter_t *filter, float fx, float fy, float fz)
{
    const float in_plane = sqrtf(fx * fx + fy * fy);
    const float total = sqrtf(fx * fx + fy * fy + fz * fz);
    int turn = -1;
    if (in_plane >= MIN_TILT_G && total >= STILL_MIN_G && total <= STILL_MAX_G) {
        /* Up in screen coordinates is (fx, fy); upright is (0, -1). Measure
         * the clockwise angle of "up" from the panel's top edge. */
        float angle = atan2f(fx, -fy) * RAD_TO_DEG;
        if (angle < 0.0f) {
            angle += 360.0f;
        }
        turn = quarter_of(angle);
    }
    if (turn < 0 || turn == filter->current) {
        filter->candidate = -1;
        filter->count = 0;
        return filter->current;
    }
    if (turn != filter->candidate) {
        filter->candidate = turn;
        filter->count = 0;
    }
    if (++filter->count >= STABLE_SAMPLES) {
        filter->current = turn;
        filter->candidate = -1;
        filter->count = 0;
    }
    return filter->current;
}
