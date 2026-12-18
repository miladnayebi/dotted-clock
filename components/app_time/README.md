# app_time

Device time source for the clock. It applies the time zone setting (Auto or a
chosen city, from `app_zones`), joins the Wi-Fi network saved in Vibe Mode and
keeps the system clock synchronized over SNTP (`pool.ntp.org`, ESP-IDF default
resync interval).

```c
app_config_wifi_t wifi;
const bool have_wifi = app_config_load_wifi(&wifi) == ESP_OK;
app_time_start(have_wifi ? &wifi : NULL);   /* copies the credentials */
mbedtls_platform_zeroize(&wifi, sizeof(wifi));

struct tm local;
const app_time_state_t state = app_time_now(&local);
/* local is valid for APP_TIME_LIVE and APP_TIME_INTERNAL */
app_time_set_local(&edited);   /* manual set; the next sync replaces it */
app_time_sync_now();           /* ask the server now; app_time_receiving() while pending */

app_time_zone_t zone;
app_time_zone_get(&zone);              /* Auto? zone in use, last detected zone */
app_time_zone_set("Asia/Tokyo");       /* or NULL for Auto; saved in NVS */
```

## Contracts

- **Single instance, started once** from the startup task after
  `nvs_flash_init()`. A second start returns `ESP_ERR_INVALID_STATE`. There is no
  stop; Wi-Fi and SNTP run until reboot.
- **Credentials** are copied into the Wi-Fi driver configuration and the local
  copy is zeroized. The caller keeps ownership of its `app_config_wifi_t`.
- **States:**
  - `APP_TIME_LIVE`: the last SNTP sync is less than 2 hours old
    (`APP_TIME_LIVE_WINDOW_S`; SNTP resyncs hourly, so two misses turn it off).
  - `APP_TIME_INTERNAL`: the time is known but not live: it survived a restart,
    was set by hand, or the last sync is older than the window.
  - `APP_TIME_SYNCING`: time unknown, Wi-Fi configured.
  - `APP_TIME_NO_WIFI`: time unknown, no credentials or a start error.
- **Restart fallback:** the internal clock survives a software restart but
  restarts at 1970 after power loss. A year of 2025 or later at start counts as
  known time.
- **Manual set:** `app_time_set_local()` sets the system clock from a local
  time in the current zone (2025..2099); daylight saving is derived from the date. Internet time
  replaces it at the next sync. Losing Wi-Fi never forgets known time; the driver
  reconnects every 5 s.
- **Sync now:** `app_time_sync_now()` restarts the SNTP client so it asks the
  server at once (`ESP_ERR_INVALID_STATE` without Wi-Fi). `app_time_receiving()`
  is true until the answer arrives or `APP_TIME_SYNC_TIMEOUT_S` (30 s) passes.
  Without that, SNTP asks hourly and after every restart.
- **Threading:** shared state is atomics written by the SNTP callback and
  `app_time_set_local()`. `app_time_now()` is safe from any task and never blocks;
  call `app_time_set_local()` from one task at a time (the UI loop).
  `app_time_sync_now()` and `app_time_receiving()` are safe from any task; the
  restart itself runs on the lwIP task.
- **Shared stacks:** an already-initialized netif or default event loop is reused.

## Time zone (`app_time_zone.c`)

- **Setting:** NVS namespace `dotted_clock`, key `zone`: an IANA zone name, or
  absent/empty for Auto (the default). Key `zone_auto` keeps the last detected
  zone, so Auto shows the right time before Wi-Fi is up. Unknown saved names are
  ignored. With nothing known yet the clock runs on UTC.
- **Automatic lookup:** under Auto, once per boot after Wi-Fi gets an address
  (and at once when Auto is chosen again), a task asks
  `https://ip-info.com/json_lite` over HTTPS with the ESP-IDF certificate bundle
  and reads only the `timezone` field. The value is accepted only if it is a zone
  in the table. Timeouts and 5xx answers are retried after 1, 2 and 4 s; any other
  failure keeps the current zone until the next boot. No key or account is used.
- **Privacy:** the lookup shows the board's public IP address to that service,
  like any web request. Choosing a city turns the lookup off.
- **Applying TZ:** only `app_time_now()` and `app_time_set_local()` (the UI loop)
  call `setenv("TZ")`/`tzset()`, after another task published a new rule under a
  mutex. So TZ never changes under a running `localtime_r()`.
- **Daylight saving** follows each zone's POSIX rule from tzdata; see
  `components/app_zones/README.md` for how long those rules are checked.
