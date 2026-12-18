// SPDX-License-Identifier: Apache-2.0
/* Private to app_orient: turns accelerometer samples into a stable picture
 * turn (0/90/180/270). Pure C, no allocation, one owner. */
#pragma once

#include <stdint.h>

typedef struct {
    int current;        /* turn in force, degrees */
    int candidate;      /* turn the recent samples point at, -1 when none */
    uint8_t count;      /* consecutive samples agreeing with candidate */
} orient_filter_t;

void orient_filter_init(orient_filter_t *filter, int current);

/* Push one sample of specific force in g, in the panel frame: x to the panel's
 * right, y towards its bottom, z out of the screen. When the panel stands
 * still, this points up, away from gravity. Returns the turn now in force. */
int orient_filter_push(orient_filter_t *filter, float fx, float fy, float fz);
