# app_orient

Auto-rotate for the device. It reads the BMI270 accelerometer ten times a
second, works out which panel edge points up, and asks the display to turn the
picture so its top stays on top. It also keeps the Auto-rotate setting
(default on) in NVS (namespace `dotted_clock`, key `auto_rotate`).

```c
static esp_err_t turn_display(void *ctx, app_orient_turn_t turn)
{
    return app_display_set_turn(ui, (uint16_t)turn);
}

const app_orient_config_t orient = { .apply = turn_display };
app_orient_start(&orient);          /* after nvs_flash_init() and GSP start */
app_orient_auto_get();              /* the setting */
app_orient_auto_set(false);         /* saved; the picture turns upright */
```

## Behavior

- A turn is 0, 90, 180 or 270 degrees: the clockwise angle from the panel's
  own top edge to the picture's top.
- `orient_filter.c` picks the turn. It ignores samples while the board lies
  nearly flat (less than 0.5 g in the screen plane) or is moving (total force
  outside 0.75..1.25 g). A new turn must be within 30 degrees of its centre
  (15 degrees of hysteresis around the diagonals) and hold for 5 samples
  (0.5 s). Lying flat keeps the last turn.
- With Auto-rotate off the picture turns upright (0). The filter keeps tracking,
  so switching it back on turns the picture straight away.
- The BMI270 axes map to the panel frame as `x = +imu_x`, `y = -imu_y`,
  `z = +imu_z` (`PANEL_*_FROM_IMU_*` in `app_orient.c`).
- A failed turn is retried after 5 s. A missing sensor is logged once and the
  picture stays upright.

## Contracts

- **Single instance**, started once from the startup task. Second start:
  `ESP_ERR_INVALID_STATE`; no `apply`: `ESP_ERR_INVALID_ARG`; task creation
  failure: `ESP_ERR_NO_MEM` (the setting still works, nothing turns). There is
  no stop; the task runs until reboot.
- **Threading:** the orientation task (priority 2) owns the sensor, the filter
  and the applied turn, and is the only caller of `apply`. `app_orient_auto_get`
  and `app_orient_auto_set` may run on any task (the clock calls them on the GSP
  UI loop); the flag is atomic and a set wakes the task.
- **Errors:** `app_orient_auto_set` returns the NVS error and leaves the setting
  unchanged when the save fails.

## Files

- `app_orient.c`: setting, sensor and task. `orient_filter.c` with
  `private/orient_filter.h`: the pure turn filter.
