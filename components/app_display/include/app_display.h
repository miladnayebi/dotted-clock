// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "esp_gsp_esp_lcd.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize the BSP display and optional touch; fill non-NULL out_config.
 * Call once at boot before GSP; hardware ownership and timing: ../README.md.
 * Returns ESP_OK or an initialization error; output unchanged on failure. */
esp_err_t app_display_init(esp_gsp_esp_lcd_config_t *out_config);

/** Turn the picture: turn is the clockwise angle in degrees (0, 90, 180, 270)
 * from the panel's top edge to the picture's top. Pauses ui, rebinds the
 * display with the new presenter rotation (touch follows it) and resumes with
 * a full redraw. ui must be the UI started with the app_display_init()
 * configuration. Call only from one application task, never from the GSP UI
 * loop or an ISR, and not concurrently with other display lifecycle calls.
 * Returns ESP_OK when the turn is shown (or already was); ESP_ERR_TIMEOUT when
 * the UI could not pause and kept running unchanged; other errors when the
 * rebind failed and the previous rotation was restored. */
esp_err_t app_display_set_turn(esp_gsp_handle_t ui, uint16_t turn);

#ifdef __cplusplus
}
#endif
