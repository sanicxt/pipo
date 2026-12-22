# Pipo CLI + BLE Command API (ESP-IDF)

This is the active command surface for the ESP-IDF firmware in this repository.

- Commands can be sent over BLE command characteristic or serial.
- Format: `command` or `command=value`
- Some groups use prefixes like `s:`, `sh:`, `display:`, `clock:`.

## Expressions

- `happy`
- `sad`
- `angry`
- `love`
- `surprised`
- `confused`
- `sleepy`
- `curious`
- `nervous`
- `knocked` / `dizzy`
- `neutral` / `normal` / `reset`
- `idle`
- `raised`
- Eye-shape set: `glee`, `worried`, `focused`, `annoyed`, `skeptic`, `frustrated`,
  `unimpressed`, `suspicious`, `squint`, `furious`, `scared`, `awe`
- Eye types: `joy` (closed `^ ^` arcs), `serene` (closed `u u` arcs),
  `squeeze` (`> <`), `blank` (dot eyes), `sparkle` (big eyes with a glint)
- `uwu` (cupped eyes, `w` mouth, blush) and `xd` (`> <` eyes, open `D` mouth)
  turn the eyes themselves into those shapes; `laugh` closes them into `^ ^`

## Mouth + Actions

- Mouth shapes: `smile`, `frown`, `open`, `ooo`, `flat`, `uwum`, `xdm`
- Timed animations: `talk [ms]`, `chew [ms]`, `wobble [ms]`
- Actions: `blink`, `wink`, `winkr`, `laugh`, `cry`

## Gaze

- `center`
- `n`/`up`, `ne`, `e`/`right`, `se`, `s`/`down`, `sw`, `w`/`left`, `nw`

## Breathing + Effects

- `sweat`
- `cyclops`
- `mouth`
- `mpulog`
- `br:` status
- `br=1` / `br=0`
- `br` toggle
- `bri=<float>` intensity
- `brs=<float>` speed

## 3D Face + Transitions

- `depth:` returns the 3D depth; `depth:<0-100>` sets and persists it (NVS `dep`, default 60).
  0 is the flat face; higher values turn and tilt the head with its gaze, lean it with
  the IMU, and show dithered side walls on the eyes when the head is turned.
- `tr:` returns the transition style; `tr:auto|morph|slide|turn|wipe` sets and persists it (NVS `tr`).
  - `morph`: springy squash & stretch into the new shape
  - `slide`: the old face slides out as the new one slides in
  - `turn`: the head turns edge-on and comes back with the new expression
  - `wipe`: a quick blink hides the swap
  - `auto`: wipe to/from sleepy, turn between positive and negative moods, slide into
    side-eye expressions (skeptic, suspicious, unimpressed, annoyed), morph otherwise
  - Most expressions also get a short wind-up first (duck, rise, glance away or squint).
- `head:<yaw>,<pitch>,<roll>` adds a manual head offset in degrees (testing); `head:` resets it.
- `perf:` returns the average and peak render time over the last 5 s.
- `confused` and `laugh` now play for about 1.2 s / 1.6 s and fade out instead of running forever.

## Settings Sync (`s:` / `set:`)

- `s:` returns full sync JSON
- `s:key=value,...` applies and persists settings

Common keys:

- `ew`, `eh`, `es`, `er`, `mw`
- `td` touch hold ms
- `bi`, `gs`, `os`, `ss`
- `tr` transition style (0 auto, 1 morph, 2 slide, 3 turn, 4 wipe), `dp` 3D depth 0-100, `ee` eye side edges when the head turns (0 off, 1 dotted, 2 solid; NVS `ee`)

Hardware is not a setting. Pins, the panel type, touch mode, buzzer, power rail and battery are
fixed per board in profiles (`components/pipo_core/src/boards.cpp`). Each device stores its board id
(NVS `board`) on its first boot and keeps it across OTA updates; `board` in `hw:status` names it, and
`"unknown"` means safe mode (this firmware does not know the stored board, no pins are driven). The old `wp`, `pp`, `tm`, `bm` keys and `display:type=`/`display:addr=` are gone.

## Gesture Commands

- `gs` / `gx`
- `ga=index:action`
- `gm=1|0`
- `gc`
- `gi`
- `gs:` gesture settings payload
- `grt=<ms>`
- `gcf=<percent>`
- `gcd=<ms>`

## BLE Commands

- `ble:` -> BLE window status
- `ble:win=<ms>`
- `ble:name`
- `ble:name=<new_name>`

## Touch / Power

- `tw:` -> touch wake status
- `sleep` / `sleep:now` -> enters deep sleep immediately (returns `sleep:ok`, or `sleep:unavailable` if the board lacks a touch wake pin or power rail)
- `sleep:timer=<0-120>` (or `set:st=<0-120>`) -> battery-saver auto-sleep inactivity timer in minutes (`0` = off; persisted in NVS)

## Shuffle

- `sh:` status
- `sh:on`, `sh:off`, `sh:quick`, `sh:slow`
- `sh:expr=min-max`, `sh:neutral=min-max`

## Display

- The panel itself is fixed in firmware (see `hw:status`); only brightness is set over BLE.
- `display:contrast=0-255`
- `display:test`
- `display:clear`
- `display:info`

## Clock

- `clock:` status
- `clock:on` / `clock:off`
- `clock:set=HH:MM[:SS]`
- `clock:sync=EPOCH_MS[,TZ]`
- `clock:fmt=12|24`

## System

- `restart` / `reboot`
- `help` / `?`
- `music` — plays Beethoven's "Ode to Joy" on the buzzer
- `hw:status` — returns `{"type":"hw","display":N,"gyro":N,"buzzer":N,"touch":N,"power":N,"battery":N,"props":{...}}`.
  N is 0=present, 1=absent, 2=probe-failed (battery: 1 = not fitted on this build, 2 = fitted but no cell seen at boot).
  `props` are the read-only properties of the board profile (`boards.cpp`, fields in `config.hpp`); pins are GPIO numbers, -1 = not fitted; `battery` 1 = runs from a cell (power saving on), 0 = USB powered:
  `{"board":"pipo-v1","panel":"sh1106","addr":"0x3C","w":128,"h":64,"sda":10,"scl":7,"imu":"MPU-6500","touch_mode":"fixed","touch_pin":3,"power_rail_pin":0,"buzzer_pin":4,"status_led_pin":-1,"battery_adc_pin":1,"battery":1,"battery_divider_ratio":2.00}`.
  The same object is in the sync JSON under `hardware.props`.
- `bat` — battery status: `bat:87% mv=3990 pin=1`, `bat:none pin=1 mv=12` (enabled, no cell on the pin) or `bat:off` (no gauge on this board; set in the board profile, not over BLE). The sync JSON carries `"battery":{"on":0|1,"mv":N,"pct":N,"health":N,"cycles":N,"cal":0|1}` (`pct`/`health` -1 = unknown; `cal` = 1 once auto-calibration locks after 3 cycles)
- `bat:cal` / `bat:cal=<gain>,<offset_mv>` / `bat:cal=reset` — view, set (gain `0.5–1.5`, offset `-500..500 mV`), or reset two-point battery calibration saved in NVS (`bat_gain`, `bat_off`). `bat:cal` also reports the latest unfiltered `raw` mV reading for multimeter calibration.
- `wifi:ssid=<ssid>` — stores the WiFi SSID in NVS (used for time sync)
- `wifi:pass=<password>` — stores the WiFi password in NVS
- `wifi:sync` — one-shot WiFi connect + NTP sync (pool.ntp.org), sets the clock, then disconnects WiFi

## OTA Notes

- OTA transport is BLE chunked full-image update (`.bin`)
- Credit notifications are used for throughput/backpressure
- Web OTA panel streams chunks and finalizes with DONE/ACK control sequence
