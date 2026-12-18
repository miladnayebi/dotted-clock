# Dotted Clock

A dot-matrix clock in the style of the ESP-Mosaico boot splash: big `HH:MM`,
small orange seconds, the date as `17 Dec 2026`, and a ring of 60 dots that
fills in orange as the minute passes.

## Features

- **Sets itself over Wi-Fi.** The clock takes internet time (SNTP) over the
  Wi-Fi network saved in Vibe Mode and checks it again every hour.
- **Live indicator, like a radio clock.** A dotted radio tower above the time
  shows where the time comes from:
  - orange: synced with the internet in the last 2 hours
  - waves lighting up in turn: asking the time server
  - grey: running on the internal clock
  - grey with an x: no Wi-Fi and no time yet
- **Tap the tower to sync now.**
- **Set the time by hand.** Hold the time to open the set screen: set hours and
  minutes, tap ✓, set day, month and year, tap ✓. ✕ cancels. The next internet
  sync replaces a time set by hand.
- **Keeps the time over a restart**, shown with a grey tower until the next sync.
- **Time zone for the whole world.** By default (Auto) the clock finds its time
  zone from the internet connection. Hold the date to pick one of about 140
  cities instead, from UTC-11 to UTC+14. Daylight saving follows each city's
  rules.
- **Auto-rotate.** Swipe up from the bottom edge for Settings. With
  Auto-rotate on (the default) the motion sensor keeps the top of the clock on
  top, whichever way you stand the board; the clock turns once the board has
  held its new position for half a second, and keeps its position while lying
  flat. Turn it off to keep the clock fixed upright.

## Good to know

- **Time zone lookup:** in Auto mode the clock asks ip-info.com once after each
  start which time zone its internet connection is in. Like any web request,
  this shows the service your public IP address. Choose a city to turn the
  lookup off.
- **Wi-Fi:** set up Wi-Fi in Vibe Mode first. Without it, set the time by hand.

---

# 点阵时钟

采用 ESP-Mosaico 开机画面风格的点阵时钟：大号 `HH:MM`、橙色小秒数、日期，以及随秒数逐点点亮的 60 点圆环。

## 功能

- **通过 Wi-Fi 自动校时**：使用在 Vibe Mode 中保存的 Wi-Fi 获取网络时间（SNTP），每小时重新校时。
- **信号塔指示**：时间上方的点阵信号塔显示时间来源——橙色表示 2 小时内已联网校时；波纹交替闪烁表示正在请求时间；灰色表示使用内部时钟；灰色带 x 表示没有 Wi-Fi 且时间未知。
- **轻点信号塔立即校时。**
- **手动设置时间**：长按时间进入设置界面，先设置时、分，点 ✓，再设置日、月、年，点 ✓；✕ 取消。下次联网校时会覆盖手动设置的时间。
- **重启后保留时间**，在下次校时前显示灰色信号塔。
- **支持全球时区**：默认（Auto）根据网络连接自动识别时区；长按日期可从约 140 个城市（UTC-11 至 UTC+14）中手动选择。夏令时按各城市规则自动切换。
- **自动旋转**：从屏幕底边向上滑动打开设置。开启自动旋转（默认开启）后，运动传感器会让时钟顶部始终朝上，无论设备如何摆放；设备在新位置保持半秒后时钟才会转动，平放时保持当前方向。关闭后时钟固定正向显示。

## 注意

- **时区查询**：Auto 模式下，时钟每次启动后会向 ip-info.com 查询一次网络所在时区。与任何网络请求一样，该服务会看到你的公网 IP 地址。手动选择城市即可关闭查询。
- **Wi-Fi**：请先在 Vibe Mode 中设置 Wi-Fi；没有 Wi-Fi 时可手动设置时间。
