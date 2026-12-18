// SPDX-License-Identifier: Apache-2.0
/* Time zone setting: Auto (internet lookup) or a chosen IANA zone, saved in
 * NVS and applied to the C library's TZ.
 *
 * Threading: s_zone is guarded by s_zone.lock. The lookup task and the
 * setters publish a new POSIX rule and bump `generation`; only
 * time_zone_apply_pending(), called on the UI loop, calls setenv()/tzset(),
 * so TZ never changes under a running localtime_r(). time_zone_init() runs
 * on the startup task before the UI exists. */

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_time.h"
#include "app_time_priv.h"
#include "app_zones.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

#define NVS_NAMESPACE "dotted_clock"
#define NVS_KEY_ZONE "zone"             /* chosen IANA zone; absent or "" = Auto */
#define NVS_KEY_DETECTED "zone_auto"    /* last zone found by the lookup */
#define FALLBACK_POSIX "UTC0"           /* nothing chosen or detected yet */

/* ip-info.com (Shifter): HTTPS, no key, commercial use allowed. Returns
 * country_code, region, city and timezone; only timezone is read. */
#define LOOKUP_URL "https://ip-info.com/json_lite"
#define LOOKUP_TIMEOUT_MS 10000
#define LOOKUP_BODY_MAX 512
#define LOOKUP_ATTEMPTS 4               /* backoff 1, 2, 4 s, as the service asks */
#define LOOKUP_STACK 8192               /* TLS handshake */
#define LOOKUP_PRIORITY 3

static const char *TAG = "app_time_zone";

static struct {
    SemaphoreHandle_t lock;
    bool automatic;
    char chosen[APP_TIME_ZONE_LEN];     /* used when !automatic */
    char detected[APP_TIME_ZONE_LEN];   /* last lookup result, "" if none */
    char posix[APP_ZONES_POSIX_MAX];    /* rule to apply */
    uint32_t generation;                /* bumped on every published change */
    uint32_t applied;                   /* UI loop only */
    _Atomic bool online;
    _Atomic bool lookup_running;
    _Atomic bool lookup_done;           /* succeeded this boot */
} s_zone;

/* --- storage ----------------------------------------------------------- */

static void load_string(nvs_handle_t nvs, const char *key, char *out, size_t len)
{
    size_t size = len;
    if (nvs_get_str(nvs, key, out, &size) != ESP_OK || !app_zones_find(out)) {
        out[0] = '\0';                  /* missing, too long or unknown: ignore */
    }
}

static esp_err_t save_string(const char *key, const char *value)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(nvs, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

/* --- state, caller holds the lock -------------------------------------- */

static const char *zone_in_use_locked(void)
{
    return s_zone.automatic ? s_zone.detected : s_zone.chosen;
}

static void publish_locked(void)
{
    const app_zones_rule_t *rule = app_zones_find(zone_in_use_locked());
    snprintf(s_zone.posix, sizeof(s_zone.posix), "%s", rule ? rule->posix : FALLBACK_POSIX);
    ++s_zone.generation;
}

static void apply_now(void)
{
    char posix[APP_ZONES_POSIX_MAX];
    xSemaphoreTake(s_zone.lock, portMAX_DELAY);
    snprintf(posix, sizeof(posix), "%s", s_zone.posix);
    s_zone.applied = s_zone.generation;
    xSemaphoreGive(s_zone.lock);
    setenv("TZ", posix, 1);
    tzset();
}

/* --- internet lookup --------------------------------------------------- */

/* Strictly extract the "timezone" string from the small JSON reply. The value
 * is only accepted if it is a known zone, so no parser state can leak. */
static bool parse_timezone(const char *body, char *out, size_t out_len)
{
    const char *key = strstr(body, "\"timezone\"");
    if (!key) {
        return false;
    }
    const char *p = key + strlen("\"timezone\"");
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        ++p;
    }
    if (*p++ != ':') {
        return false;
    }
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        ++p;
    }
    if (*p++ != '"') {
        return false;                   /* null or not a string */
    }
    size_t n = 0;
    for (; *p && *p != '"'; ++p) {
        const char c = *p;
        const bool allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                             (c >= '0' && c <= '9') || c == '/' || c == '_' ||
                             c == '-' || c == '+';
        if (!allowed || n + 1 >= out_len) {
            return false;
        }
        out[n++] = c;
    }
    out[n] = '\0';
    return *p == '"' && app_zones_find(out) != NULL;
}

static esp_err_t lookup_once(char *zone, size_t zone_len)
{
    const esp_http_client_config_t config = {
        .url = LOOKUP_URL,
        .timeout_ms = LOOKUP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return ESP_ERR_NO_MEM;
    }
    char body[LOOKUP_BODY_MAX];
    esp_err_t err = esp_http_client_open(client, 0);
    if (err == ESP_OK) {
        const int64_t length = esp_http_client_fetch_headers(client);
        const int status = esp_http_client_get_status_code(client);
        if (length < 0 || status != 200) {
            err = status >= 500 || length < 0 ? ESP_ERR_TIMEOUT : ESP_FAIL;
        } else {
            int total = 0;
            int got;
            while (total < (int)sizeof(body) - 1 &&
                   (got = esp_http_client_read(client, body + total,
                                               (int)sizeof(body) - 1 - total)) > 0) {
                total += got;
            }
            body[total] = '\0';
            err = parse_timezone(body, zone, zone_len) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
        }
    }
    esp_http_client_cleanup(client);
    return err;
}

static void lookup_task(void *arg)
{
    (void)arg;
    char zone[APP_TIME_ZONE_LEN];
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < LOOKUP_ATTEMPTS && atomic_load(&s_zone.online); ++attempt) {
        if (attempt > 0) {
            vTaskDelay(pdMS_TO_TICKS(1000 << (attempt - 1)));
        }
        err = lookup_once(zone, sizeof(zone));
        if (err == ESP_OK || err == ESP_ERR_INVALID_RESPONSE || err == ESP_FAIL) {
            break;                      /* only timeouts and 5xx are retried */
        }
    }
    if (err == ESP_OK) {
        xSemaphoreTake(s_zone.lock, portMAX_DELAY);
        const bool changed = strcmp(s_zone.detected, zone) != 0;
        snprintf(s_zone.detected, sizeof(s_zone.detected), "%s", zone);
        if (changed && s_zone.automatic) {
            publish_locked();
        }
        xSemaphoreGive(s_zone.lock);
        atomic_store(&s_zone.lookup_done, true);
        if (changed) {
            const esp_err_t saved = save_string(NVS_KEY_DETECTED, zone);
            if (saved != ESP_OK) {
                ESP_LOGW(TAG, "Could not save detected zone (%s)", esp_err_to_name(saved));
            }
        }
        ESP_LOGI(TAG, "Time zone detected: %s", zone);
    } else {
        ESP_LOGW(TAG, "Time zone lookup failed (%s); keeping the current zone",
                 esp_err_to_name(err));
    }
    atomic_store(&s_zone.lookup_running, false);
    vTaskDelete(NULL);
}

static void start_lookup_if_needed(void)
{
    xSemaphoreTake(s_zone.lock, portMAX_DELAY);
    const bool automatic = s_zone.automatic;
    xSemaphoreGive(s_zone.lock);
    if (!automatic || !atomic_load(&s_zone.online) || atomic_load(&s_zone.lookup_done)) {
        return;
    }
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_zone.lookup_running, &expected, true)) {
        return;                         /* one lookup at a time */
    }
    if (xTaskCreate(lookup_task, "tz_lookup", LOOKUP_STACK, NULL, LOOKUP_PRIORITY,
                    NULL) != pdPASS) {
        atomic_store(&s_zone.lookup_running, false);
        ESP_LOGW(TAG, "No memory for the time zone lookup");
    }
}

/* --- private hooks ----------------------------------------------------- */

esp_err_t time_zone_init(void)
{
    s_zone.lock = xSemaphoreCreateMutex();
    if (!s_zone.lock) {
        return ESP_ERR_NO_MEM;
    }
    s_zone.automatic = true;
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        load_string(nvs, NVS_KEY_ZONE, s_zone.chosen, sizeof(s_zone.chosen));
        load_string(nvs, NVS_KEY_DETECTED, s_zone.detected, sizeof(s_zone.detected));
        nvs_close(nvs);
    }
    s_zone.automatic = s_zone.chosen[0] == '\0';
    xSemaphoreTake(s_zone.lock, portMAX_DELAY);
    publish_locked();
    const char *zone = zone_in_use_locked();
    ESP_LOGI(TAG, "Time zone %s%s", s_zone.automatic ? "Auto: " : "",
             zone[0] ? zone : "not known yet (UTC)");
    xSemaphoreGive(s_zone.lock);
    apply_now();
    return ESP_OK;
}

void time_zone_network_up(void)
{
    atomic_store(&s_zone.online, true);
    start_lookup_if_needed();
}

void time_zone_network_down(void)
{
    atomic_store(&s_zone.online, false);
}

void time_zone_apply_pending(void)
{
    if (!s_zone.lock) {
        return;
    }
    xSemaphoreTake(s_zone.lock, portMAX_DELAY);
    const bool pending = s_zone.applied != s_zone.generation;
    xSemaphoreGive(s_zone.lock);
    if (pending) {
        apply_now();
    }
}

/* --- public API -------------------------------------------------------- */

void app_time_zone_get(app_time_zone_t *out)
{
    if (!out) {
        return;
    }
    *out = (app_time_zone_t) { .automatic = true };
    if (!s_zone.lock) {
        return;
    }
    xSemaphoreTake(s_zone.lock, portMAX_DELAY);
    out->automatic = s_zone.automatic;
    snprintf(out->iana, sizeof(out->iana), "%s", zone_in_use_locked());
    snprintf(out->detected, sizeof(out->detected), "%s", s_zone.detected);
    xSemaphoreGive(s_zone.lock);
    out->looking_up = atomic_load(&s_zone.lookup_running);
}

esp_err_t app_time_zone_set(const char *iana)
{
    if (!s_zone.lock) {
        return ESP_ERR_INVALID_STATE;
    }
    const bool automatic = iana == NULL;
    if (!automatic && (strlen(iana) >= APP_TIME_ZONE_LEN || !app_zones_find(iana))) {
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t err = save_string(NVS_KEY_ZONE, automatic ? "" : iana);
    if (err != ESP_OK) {
        return err;                     /* nothing changes unless it is saved */
    }
    xSemaphoreTake(s_zone.lock, portMAX_DELAY);
    s_zone.automatic = automatic;
    snprintf(s_zone.chosen, sizeof(s_zone.chosen), "%s", automatic ? "" : iana);
    publish_locked();
    xSemaphoreGive(s_zone.lock);
    if (automatic) {
        atomic_store(&s_zone.lookup_done, false);   /* look again now */
        start_lookup_if_needed();
    }
    return ESP_OK;
}
