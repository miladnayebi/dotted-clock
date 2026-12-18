// SPDX-License-Identifier: Apache-2.0
/* Auto-rotate: reads the BMI270 accelerometer, picks the quarter turn that keeps
 * the picture's top up, and asks the display (through the apply callback) to
 * turn. Single instance. The orientation task owns the sensor, the filter and
 * the applied turn; the Auto-rotate flag is shared and atomic. */

#include "app_orient.h"

#include <stdatomic.h>

#include "bsp/esp_mosaico.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "orient_filter.h"

#define NVS_NAMESPACE "dotted_clock"
#define NVS_KEY_AUTO "auto_rotate"
#define AUTO_DEFAULT true

#define SAMPLE_PERIOD_MS 100
#define RETRY_DELAY_US (5 * 1000 * 1000)   /* after a failed display turn */
#define TASK_STACK_BYTES 4096
#define TASK_PRIORITY 2                     /* below the GSP render task (4) */
#define READ_ERROR_LOG_EVERY 50             /* 5 s of failed reads */

/* BMI270 axes to the panel frame (x right, y down, z out of the screen), as
 * mounted on ESP-Mosaico; the same mapping tilt_cascade uses. */
#define PANEL_X_FROM_IMU_X 1.0f
#define PANEL_Y_FROM_IMU_Y (-1.0f)
#define PANEL_Z_FROM_IMU_Z 1.0f

static const char *TAG = "app_orient";

static struct {
    atomic_bool auto_rotate;
    bool loaded;
    bool started;
    app_orient_config_t config;
    TaskHandle_t task;
    /* Owned by the orientation task after start. */
    bool imu_ready;
    orient_filter_t filter;
    app_orient_turn_t applied;
    int64_t retry_at_us;
    uint32_t read_errors;
} s_orient = {
    .auto_rotate = AUTO_DEFAULT,
};

static void load_setting(void)
{
    nvs_handle_t nvs;
    uint8_t value = AUTO_DEFAULT;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_u8(nvs, NVS_KEY_AUTO, &value) != ESP_OK) {
            value = AUTO_DEFAULT;       /* never saved: default */
        }
        nvs_close(nvs);
    }
    atomic_store(&s_orient.auto_rotate, value != 0);
    s_orient.loaded = true;
}

bool app_orient_auto_get(void)
{
    return atomic_load(&s_orient.auto_rotate);
}

esp_err_t app_orient_auto_set(bool enabled)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(nvs, NVS_KEY_AUTO, enabled ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    if (err != ESP_OK) {
        return err;
    }
    atomic_store(&s_orient.auto_rotate, enabled);
    ESP_LOGI(TAG, "Auto-rotate %s", enabled ? "on" : "off");
    if (s_orient.task) {
        xTaskNotifyGive(s_orient.task);     /* act now, not at the next sample */
    }
    return ESP_OK;
}

static void start_imu(void)
{
    bsp_imu_config_t config = BSP_IMU_CONFIG_DEFAULT();
    esp_err_t err = bsp_imu_init();
    if (err == ESP_OK) {
        err = bsp_imu_start(&config);
        if (err != ESP_OK) {
            bsp_imu_deinit();
        }
    }
    s_orient.imu_ready = err == ESP_OK;
    if (!s_orient.imu_ready) {
        ESP_LOGW(TAG, "Motion sensor unavailable (%s); the clock stays upright",
                 esp_err_to_name(err));
    }
}

/* One sample through the filter; returns the turn the board asks for. */
static app_orient_turn_t sample_board_turn(void)
{
    float x, y, z;
    const esp_err_t err = bsp_imu_get_accel(&x, &y, &z);
    if (err != ESP_OK) {
        if (s_orient.read_errors++ % READ_ERROR_LOG_EVERY == 0) {
            ESP_LOGW(TAG, "Accelerometer read failed (%s)", esp_err_to_name(err));
        }
        return (app_orient_turn_t)s_orient.filter.current;
    }
    return (app_orient_turn_t)orient_filter_push(&s_orient.filter,
            PANEL_X_FROM_IMU_X * x, PANEL_Y_FROM_IMU_Y * y, PANEL_Z_FROM_IMU_Z * z);
}

static void apply_turn(app_orient_turn_t wanted)
{
    if (wanted == s_orient.applied || esp_timer_get_time() < s_orient.retry_at_us) {
        return;
    }
    const esp_err_t err = s_orient.config.apply(s_orient.config.ctx, wanted);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Picture turned to %d degrees", (int)wanted);
        s_orient.applied = wanted;
        s_orient.retry_at_us = 0;
    } else {
        ESP_LOGW(TAG, "Turning the picture to %d degrees failed (%s); retrying in 5 s",
                 (int)wanted, esp_err_to_name(err));
        s_orient.retry_at_us = esp_timer_get_time() + RETRY_DELAY_US;
    }
}

static void orient_task(void *arg)
{
    (void)arg;
    start_imu();
    for (;;) {
        /* Woken early by app_orient_auto_set(); otherwise one sample per period. */
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
        /* The filter keeps tracking while Auto-rotate is off, so turning it
         * back on uses the board's current position at once. */
        const app_orient_turn_t board = s_orient.imu_ready
                                        ? sample_board_turn() : APP_ORIENT_TURN_0;
        apply_turn(app_orient_auto_get() ? board : APP_ORIENT_TURN_0);
    }
}

esp_err_t app_orient_start(const app_orient_config_t *config)
{
    ESP_RETURN_ON_FALSE(config && config->apply, ESP_ERR_INVALID_ARG, TAG, "apply is required");
    ESP_RETURN_ON_FALSE(!s_orient.started, ESP_ERR_INVALID_STATE, TAG, "already started");
    if (!s_orient.loaded) {
        load_setting();
    }
    s_orient.config = *config;
    s_orient.applied = APP_ORIENT_TURN_0;       /* the display starts upright */
    orient_filter_init(&s_orient.filter, APP_ORIENT_TURN_0);
    ESP_LOGI(TAG, "Auto-rotate %s", app_orient_auto_get() ? "on" : "off");
    /* The sensor starts on the task so a slow I2C bus never delays the UI. */
    if (xTaskCreate(orient_task, "app_orient", TASK_STACK_BYTES, NULL, TASK_PRIORITY,
                    &s_orient.task) != pdPASS) {
        s_orient.task = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_orient.started = true;
    return ESP_OK;
}
