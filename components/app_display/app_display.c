// SPDX-License-Identifier: Apache-2.0

#include "app_display.h"

#include <stdbool.h>

#include "bsp/esp_mosaico.h"
#include "esp_check.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "gsp_board";

/* Budget for draining the renderer and the panel before a turn. */
#define TURN_TIMEOUT_MS 1000
/* Attempts for each step that must not leave the UI paused. */
#define TURN_ATTEMPTS 3
/* CO5300 QSPI refresh windows need X origin and width in multiples of 4 pixels.
 * With the picture turned 90/270 degrees, logical Y becomes the panel's X, so
 * both axes are aligned. */
#define PANEL_ALIGN_PIXELS 4

/* Logical-to-physical presenter rotation for each picture turn (clockwise angle
 * of the picture's top from the panel's top edge). The presenter rotates the
 * logical frame by this angle onto the panel. */
static const struct {
    uint16_t turn;
    esp_display_present_rotation_t rotation;
} TURNS[] = {
    { 0, ESP_DISPLAY_PRESENT_ROTATE_0 },
    { 90, ESP_DISPLAY_PRESENT_ROTATE_90 },
    { 180, ESP_DISPLAY_PRESENT_ROTATE_180 },
    { 270, ESP_DISPLAY_PRESENT_ROTATE_270 },
};

/* The configuration GSP was started with, kept to rebind the display with a
 * new rotation. Written by app_display_init() at boot, then only by
 * app_display_set_turn(); both run on one task at a time (see header). */
static struct {
    bool ready;
    esp_gsp_esp_lcd_config_t config;
} s_display;

static esp_err_t board_display_init(esp_display_present_target_config_t *out_target)
{
    ESP_RETURN_ON_FALSE(out_target != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "present target is null");

    const bsp_display_config_t config = BSP_DISPLAY_DEFAULT_CONFIG();
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(bsp_display_new(&config, &panel), TAG,
                        "initialize CO5300");
    ESP_RETURN_ON_FALSE(panel != NULL && bsp_display_get_panel_io() != NULL,
                        ESP_ERR_INVALID_STATE, TAG, "panel/io missing");

    *out_target = (esp_display_present_target_config_t) {
        .hw = {
            .panel = panel,
            .io = bsp_display_get_panel_io(),
            .panel_type = ESP_DISPLAY_PRESENT_PANEL_IO,
            .input_pixel_format = ESP_DISPLAY_PRESENT_PIXEL_FORMAT_RGB565,
            .rotation = ESP_DISPLAY_PRESENT_ROTATE_0,
            .swap_bytes = true,
#if CONFIG_BSP_CO5300_ENABLE_TE
            .te_enabled = true,
            .te_sync = {
                .gpio_num = BSP_LCD_TE,
                .bus_freq_hz = BSP_LCD_PIXEL_CLOCK_HZ,
                .data_lines = BSP_LCD_DATA_WIDTH,
            },
#endif
        },
        .fb = {
            .mode = ESP_DISPLAY_PRESENT_MODE_AUTO,
        },
    };
    const char *te_mode = "off";
    int te_gpio = -1;
#if CONFIG_BSP_CO5300_ENABLE_TE
    te_mode = "on";
    te_gpio = BSP_LCD_TE;
#endif
    ESP_LOGI(TAG, "GSP present target %dx%d RGB565 TE=%s GPIO=%d",
             BSP_LCD_H_RES, BSP_LCD_V_RES, te_mode, te_gpio);
    return ESP_OK;
}

static esp_err_t board_touch_init(esp_lcd_touch_handle_t *out_touch)
{
    ESP_RETURN_ON_FALSE(out_touch != NULL, ESP_ERR_INVALID_ARG, TAG,
                        "touch output is null");
    const esp_err_t err = bsp_touch_new(BSP_LCD_ROTATION_DEFAULT, out_touch);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "touch unavailable (%s); continuing without it",
                 esp_err_to_name(err));
        *out_touch = NULL;
        return ESP_OK;
    }
    return ESP_OK;
}

esp_err_t app_display_init(esp_gsp_esp_lcd_config_t *out_config)
{
    ESP_RETURN_ON_FALSE(out_config != NULL, ESP_ERR_INVALID_ARG, TAG, "output is null");
    esp_gsp_esp_lcd_config_t config = ESP_GSP_ESP_LCD_CONFIG_INIT();
    /* CO5300 QSPI requires both the X origin and width in multiples of 4 pixels.
     * GSP defaults to no expansion; the BSP rounder only covers LVGL. */
    config.render_alignment = (esp_display_present_render_alignment_t) {
        .x_pixels = PANEL_ALIGN_PIXELS,
        .y_pixels = PANEL_ALIGN_PIXELS,
        .width_pixels = PANEL_ALIGN_PIXELS,
        .height_pixels = PANEL_ALIGN_PIXELS,
    };
    ESP_RETURN_ON_ERROR(board_display_init(&config.display), TAG, "display initialization");
    ESP_RETURN_ON_ERROR(board_touch_init(&config.touch), TAG, "touch initialization");
    *out_config = config;
    s_display.config = config;
    s_display.ready = true;
    return ESP_OK;
}

/* Rebind the detached UI; on failure fall back to the configuration in force. */
static esp_err_t rebind(esp_gsp_esp_lcd_pause_t *pause, const esp_gsp_esp_lcd_config_t *config)
{
    esp_err_t err = esp_gsp_esp_lcd_rebind_paused(pause, config);
    if (err == ESP_OK) {
        s_display.config = *config;
        return ESP_OK;
    }
    ESP_LOGW(TAG, "rebind with new rotation failed (%s); restoring", esp_err_to_name(err));
    for (int i = 0; i < TURN_ATTEMPTS; ++i) {
        if (esp_gsp_esp_lcd_rebind_paused(pause, &s_display.config) == ESP_OK) {
            return err;
        }
    }
    ESP_LOGE(TAG, "display could not be rebound");
    return err;
}

esp_err_t app_display_set_turn(esp_gsp_handle_t ui, uint16_t turn)
{
    ESP_RETURN_ON_FALSE(ui != NULL, ESP_ERR_INVALID_ARG, TAG, "ui is null");
    ESP_RETURN_ON_FALSE(s_display.ready, ESP_ERR_INVALID_STATE, TAG, "display not started");
    esp_display_present_rotation_t rotation = ESP_DISPLAY_PRESENT_ROTATE_0;
    bool known = false;
    for (size_t i = 0; i < sizeof(TURNS) / sizeof(TURNS[0]); ++i) {
        if (TURNS[i].turn == turn) {
            rotation = TURNS[i].rotation;
            known = true;
        }
    }
    ESP_RETURN_ON_FALSE(known, ESP_ERR_INVALID_ARG, TAG, "turn %u", (unsigned)turn);
    if (rotation == s_display.config.display.hw.rotation) {
        return ESP_OK;
    }

    esp_gsp_esp_lcd_pause_t *pause = NULL;
    esp_err_t err = esp_gsp_esp_lcd_pause(ui, TURN_TIMEOUT_MS, &pause);
    if (err != ESP_OK) {
        if (err == ESP_ERR_NOT_FINISHED && pause) {
            /* Rollback failed; the token must be resumed. */
            esp_gsp_handle_t resumed = NULL;
            for (int i = 0; i < TURN_ATTEMPTS; ++i) {
                if (esp_gsp_esp_lcd_resume_paused(pause, &resumed) == ESP_OK) {
                    break;
                }
            }
        }
        return err;     /* ESP_ERR_TIMEOUT: the UI kept running unchanged */
    }

    /* The presenter is rebuilt for the new rotation; panel and touch handles
     * stay with the BSP and are bound again unchanged. */
    err = ESP_FAIL;
    for (int i = 0; i < TURN_ATTEMPTS && err != ESP_OK; ++i) {
        err = esp_gsp_esp_lcd_detach_paused(pause, TURN_TIMEOUT_MS);
    }
    if (err == ESP_OK) {
        esp_gsp_esp_lcd_config_t turned = s_display.config;
        turned.display.hw.rotation = rotation;
        err = rebind(pause, &turned);
    } else {
        ESP_LOGE(TAG, "display detach failed (%s)", esp_err_to_name(err));
    }

    esp_gsp_handle_t resumed = NULL;
    esp_err_t resume_err = ESP_FAIL;
    for (int i = 0; i < TURN_ATTEMPTS && resume_err != ESP_OK; ++i) {
        resume_err = esp_gsp_esp_lcd_resume_paused(pause, &resumed);
    }
    if (resume_err != ESP_OK) {
        ESP_LOGE(TAG, "UI could not resume after a turn (%s)", esp_err_to_name(resume_err));
        return resume_err;
    }
    if (resumed != ui) {
        ESP_LOGE(TAG, "UI handle changed on resume");
        return ESP_ERR_INVALID_STATE;
    }
    return err;
}
