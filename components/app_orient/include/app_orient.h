// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Where the top of the picture should be: the clockwise angle in degrees from
 * the panel's own top edge. 90 puts the picture's top on the panel's right
 * edge, which is what a board turned 90° counter-clockwise needs. */
typedef enum {
    APP_ORIENT_TURN_0 = 0,
    APP_ORIENT_TURN_90 = 90,
    APP_ORIENT_TURN_180 = 180,
    APP_ORIENT_TURN_270 = 270,
} app_orient_turn_t;

/** Turns the picture. Runs on the orientation task, never on the UI loop; it
 * may block for a frame or two. Returns ESP_OK once the new turn is shown. */
typedef esp_err_t (*app_orient_apply_fn)(void *ctx, app_orient_turn_t turn);

typedef struct {
    app_orient_apply_fn apply;  /**< required */
    void *ctx;                  /**< passed to apply; must outlive the task */
} app_orient_config_t;

/** Load the Auto-rotate setting from NVS (default on), start the motion
 * sensor and the orientation task. Call once from the startup task after
 * nvs_flash_init() and after the display is running. A missing sensor is
 * logged and leaves the picture upright; it is not an error. Returns
 * ESP_ERR_INVALID_ARG without apply, ESP_ERR_INVALID_STATE on a second call,
 * ESP_ERR_NO_MEM when the task cannot start. */
esp_err_t app_orient_start(const app_orient_config_t *config);

/** The Auto-rotate setting. Any task; valid before start (default on). */
bool app_orient_auto_get(void);

/** Change the Auto-rotate setting, save it in NVS and wake the orientation
 * task: off turns the picture upright, on follows the board again. Any task;
 * short NVS write. On a save error the setting is unchanged. */
esp_err_t app_orient_auto_set(bool enabled);

#ifdef __cplusplus
}
#endif
