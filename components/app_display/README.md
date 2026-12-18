# app_display

Adapts the BSP panel and optional touch to GSP's display configuration. It owns
application display policy (RGB565, byte order, rotation, TE and render alignment),
not UI behavior.
The public dependency is ESP-GSP; BSP, display-present, LCD and logging are private
implementation dependencies. There is no dependency on `app_hello` or `main`.

```c
esp_gsp_esp_lcd_config_t display;
esp_err_t err = app_display_init(&display);
/* On ESP_OK, pass &display to esp_gsp_esp_lcd_start with the bundle config. */
```

The CO5300 QSPI panel requires both the refresh window's X origin and width to
be multiples of 4 pixels. `app_display_init()` explicitly sets GSP's
`render_alignment` to 4 pixels for X, Y, width and height on the device: when
the picture is turned 90 or 270 degrees, logical Y becomes the panel's X. Keep
these values: GSP defaults to no expansion, and the BSP's area rounder
only handles LVGL. Existing generated applications must apply the same change
to their device display configuration; updating the template does not patch them.

After changing display initialization, verify partial refresh on the physical
panel: repeated counter updates, the celebration animation, and scrolling in
applications that provide it. Check for shifted pixels, corruption and stale
regions. Host simulation and Iris screenshots cannot establish panel alignment;
Iris captures the pixel buffer before the panel transfer.

## Turning the picture

```c
app_display_set_turn(ui, 90);   /* picture top on the panel's right edge */
```

`app_display_set_turn()` pauses the running UI, detaches the display, rebinds
it with the presenter rotation for the turn (`TURNS` table: 90 maps to
`ESP_DISPLAY_PRESENT_ROTATE_90`) and resumes with a full redraw. The presenter
maps touch through the same rotation, so touches keep landing on what is drawn.
Panel and touch handles stay with the BSP. Rotation needs the TE-synchronized
presenter path (`CONFIG_BSP_CO5300_ENABLE_TE`); free-running GRAM output rejects
it. A rebind failure restores the previous rotation; a pause timeout leaves the
UI running unchanged. Call it from one application task only (the device uses
`app_orient`'s task), never from the GSP UI loop. It keeps the configuration
from `app_display_init()` in private static storage for this.

## Contracts

Call `app_display_init()` once from boot, before GSP starts; do not call from ISR or concurrently.
Configuration is copied to caller storage only on success. Hardware handles are
borrowed from the singleton BSP and remain alive until reboot. Optional touch
failure yields `ESP_OK` with `display.touch == NULL`; display failure propagates.
The caller owns configuration storage, not hardware handles; do not free those
handles or reinitialize the BSP while GSP uses them. Resolution, pixel clock (Hz),
rotation and TE wiring come from BSP settings. NULL output returns
`ESP_ERR_INVALID_ARG`; missing panel/io returns `ESP_ERR_INVALID_STATE`; other
display initialization errors propagate from the BSP.
Hardware initialization may block using driver timeouts; there is no additional
application deadline. Partial hardware initialization is not rolled back. Keep
Recovery running if UI startup cannot proceed.

Private helpers remain static in the source file. If private headers become
necessary, put them under `private/` and declare only `PRIV_INCLUDE_DIRS`.
