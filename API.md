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
- `neutral` / `normal` / `idle` / `reset` (looks around at random and plays a small act now and then)
- `raised`
- Eye-shape set: `glee`, `worried`, `focused`, `annoyed`, `skeptic`, `frustrated`,
  `unimpressed`, `suspicious`, `squint`, `furious`, `scared`, `awe`
- Eye types: `joy` (closed `^ ^` arcs), `serene` (closed `u u` arcs),
  `squeeze` (`> <`), `blank` (dot eyes), `sparkle` (big eyes with a glint)
- `uwu` (cupped eyes, `w` mouth, blush) and `xd` (`> <` eyes, open `D` mouth)
  turn the eyes themselves into those shapes; `laugh` closes them into `^ ^`

## Mouth + Actions

- Mouth shapes: `smile`, `frown`, `open`, `ooo`, `flat`, `uwum`, `xdm`, `smirk`, `zigzag`, `bigo`, `grin`, `pout`, `wavy`, `blep`, `grit`, `tiny`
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
- `laugh` plays for about 1.6 s and fades out; the other expressions and effects stay until the next one.
- Every expression brings its own mouth, eyebrows, symbol and movement; a mouth command after it changes only the mouth.

## Settings Sync (`s:` / `set:`)

- `s:` returns full sync JSON (`{"type":"sync","fw":"<firmware version>","face":"<expression>","settings":{...},...}`)
- `face=<expression>` is pushed on the status characteristic whenever the expression changes, including changes Pipo makes itself (shuffle, gesture reactions), so the app can follow. `"face"` in the sync JSON is the same name.
- `s:key=value,...` applies and persists settings

Common keys:

- `ep`: eye style, 0 `bubble`, 1 `robo`, 2 `bean`: the shape of the eyes and how they move (also `eyes:<name>`; `eyes:`
  reads it). It replaces the old size and timing keys `ew`, `eh`, `es`, `er`, `mw`, `bi`, `gs`, `os` and `ss`, which are ignored now.
- `td` touch hold ms
- `tr` transition style (0 auto, 1 morph, 2 slide, 3 turn, 4 wipe), `dp` 3D depth 0-100, `ee` eye side edges when the head turns (0 off, 1 dotted, 2 solid; NVS `ee`)
- `st` auto-sleep minutes (see `sleep:timer=`), `so` screen-off minutes (see `set:so=`)

Hardware is not a setting. Pins, the panel type, touch mode, buzzer, power rail and battery are
fixed per board in profiles (`components/pipo_core/src/boards.cpp`). Each device stores its board id
(NVS `board`) on its first boot and keeps it across OTA updates; `board` in `hw:status` names it, and
`"unknown"` means safe mode (this firmware does not know the stored board, no pins are driven). The old `wp`, `pp`, `tm`, `bm` keys and `display:type=`/`display:addr=` are gone.

## Gesture Commands

- `gs` / `gx`
- `ga=index:action` (up to 24 characters, no commas, quotes or backslashes; `ga:err` otherwise)
- `gm=1|0`
- `gc`
- `gi`
- `gs:` gesture settings payload
- `grt=<ms>` how long a reaction is shown; afterwards Pipo goes back to the face it had, unless the app changed it meanwhile (reactions don't stop shuffle). 100-60000
- `gcf=<percent>` match confidence: how clearly the best gesture must beat the runner-up (0 accepts any match)
- `gcd=<ms>` cooldown after a reaction, 0-60000
- `gst=<dps>` shake, `gpt=<g>` pat, `gvt=<g>` swipe, `gtt=<0-1>` touch share, `gtd=<deg>` pickup tilt thresholds
- `ginv=1|0` inverted mount
- `mpu:` reads the motion sensor's power state: `full`, `accel` (still for 4 s: gyro off, about 0.5 mA instead of 3.5-4;
  any motion or touch brings it back), `doze` (screen off, watching to be picked up, well under 0.1 mA) or `off` (`gm=0`, clock, menu)
- `gcal:pat|shake|swipe|pickup`, `gcal:status`, `gcal:stop` guided calibration. Without an IMU only pat
  calibrates; it sets the taps per pat (NVS `gtn`, 1-3).

How gestures are classified (`gesture_classifier.cpp`, host test in `tools/gesture_sim/test.sh`):
the IMU samples at 200 Hz into its FIFO (~94 Hz low-pass) and every sample is classified, so
10-20 ms jolts like a knock are caught even though the main loop runs at 30 Hz. The classifier
tracks which way is up (gyro, corrected by the accelerometer), so it can split motion into
vertical and sideways parts, measure height since Pipo last rested, and tell resting from held.
A window opens on the first jolt, rotation, tilt, lift or touch and closes once Pipo has been
still for 150 ms (250 ms to 1.2 s, and always 250 ms before a held touch would open the menu).
A possible pickup then waits up to 500 ms to see whether Pipo is held or settles back. Each
gesture is then scored against its threshold. Indices are fixed (`ga=<index>:<action>`); new gestures are appended.

| # | Name | Detected as | Needs |
|---|---|---|---|
| 0 | `pat` | a vertical jolt while touched, or a tap (press under 600 ms) with the body still | touch |
| 1 | `shake` | rotation or sideways swings that keep changing direction (a sustained rhythm, not one bounce) | IMU |
| 2 | `swipe` | a sideways push while touched | both |
| 3 | `pickup` | lifted (about 3 cm) or tilted off a rest, and still held afterwards (setting down, sliding and spinning on the desk do not count) | IMU |
| 4 | `double` | more taps than a pat needs | touch |
| 5 | `knock` | one short jolt that dies away, on a resting Pipo nobody touches (on Pipo or the desk) | IMU |
| 6 | `spin` | retired: never reported, index reserved | — |
| 7 | `flip` | turned upside down | IMU |
| 8 | `toss` | retired (fired on ordinary handling); a toss now reads as a pickup | — |
| 9 | `rock` | retired: never reported, index reserved | — |
| 10 | `hug` | a pickup while the head is held (replaces pickup then) | both |

Each recognised gesture is sent as its name on the gesture characteristic. The `gesture.map` in
the sync JSON lists all of them in index order; an `ga` value saved by older firmware (4 entries)
keeps the defaults for the rest. Retired gestures stay in the map (so indices do not shift) and
the app hides them.

`gdbg:on` / `gdbg:off` (`gdbg` toggles) streams one status line per gesture window for tuning on
real hardware, RAM only and off at boot:
`gdbg:<winner> c<conf%> w<window ms> g<peak dps> z<g> xy<g> p<push g> t<tilt°> y<yaw°> h<lift cm>[R][H] tp<touch %>[T] st<strong ms> d<decay> r<rev>/<soft> k<taps> | <name><score> …`
(`R` rested before, `H` held after, `d` how much of the peak jolt is left 150 ms later).
The app shows it under Moves → Tuning in developer builds only (`PIPO_DEV=1`, which
`bun run android` sets); debug APKs also log it to `adb logcat -s PipoGest`.

## Notifications

Sent by the phone (the Android app forwards them); shown over the face until they time out
(`nd`, default 5 s) or the head is tapped.

- `notify:msg:<icon>|<text>`: `<text>` as `Sender: message` puts the sender on its own line.
  Long text scrolls a line at a time.
- `notify:call:<icon>|<caller>`: rings until `notify:call:end` (a short goodbye, then the face),
  a tap, or 60 s.
- `notify:cal:<icon>|<title>|<when>`: an upcoming event (`icon|when|` from older apps still works).

`<icon>` picks the 16x16 app icon and header name (`whatsapp`, `discord`, `telegram`, `email`,
`phone`, `calendar`, …; unknown names get a bell). Text is UTF-8: accented Latin letters show,
curly quotes, dashes and `…` become ASCII, emoji are dropped. Render the screens on the host with
`build/face_sim/ui_sim notify out.bin`.

## BLE Commands

- `ble:` -> BLE window status
- `ble:win=<ms>`
- `ble:name`
- `ble:name=<new_name>`

## Touch / Power

- `tw:` -> touch wake status
- `sleep` / `sleep:now` -> enters deep sleep immediately (returns `sleep:ok`, or `sleep:unavailable` if the board lacks a touch wake pin or power rail)
- `sleep:timer=<0-120>` (or `set:st=<0-120>`) -> battery-saver auto-sleep inactivity timer in minutes (`0` = off; persisted in NVS). Until set, battery boards default to `30` and USB boards to `0`. Touch, gestures and app commands (not the `s:`/`bat` polls) count as activity, and the timer doesn't run while a phone is connected.
- `set:so=<0-60>` -> screen off after this many minutes without activity (`0` = never, the default; NVS `scr_off`, sync `settings.so`). The OLED powers down while BLE stays connected and advertising. Touch, picking Pipo up (unless gestures are off) and interactive app commands turn it back on; a `notify:` notice lights it only while the notice shows. `notify:` and the app's `clock:sync=` don't count as activity.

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
- `ver` / `version` — firmware version: `ver=0.1.3`. Release builds carry the release version (CI writes it to `version.txt`); local builds report `git describe`, e.g. `ver=v0.1.2-3-gabc1234-dirty`. The sync JSON has it as `"fw"`.
- `help` / `?`
- `music` — plays Beethoven's "Ode to Joy" on the buzzer
- `hw:status` — returns `{"type":"hw","display":N,"gyro":N,"buzzer":N,"touch":N,"power":N,"battery":N,"reset":"brownout","props":{...}}`.
  `reset` is why Pipo last restarted: `power-on`, `restart`, `brownout` (the supply sagged, e.g. a low cell
  during WiFi), `crash`, `watchdog`, `wake`, `reset pin`, `usb` or `other`; the sync JSON has it as `hardware.reset`.
  N is 0=present, 1=absent, 2=probe-failed (battery: 1 = not fitted on this build, 2 = fitted but no cell seen at boot).
  `props` are the read-only properties of the board profile (`boards.cpp`, fields in `config.hpp`); pins are GPIO numbers, -1 = not fitted; `battery` 1 = runs from a cell (power saving on), 0 = USB powered:
  `{"board":"pipo-v1","panel":"sh1106","addr":"0x3C","w":128,"h":64,"sda":10,"scl":7,"imu":"MPU-6500","touch_mode":"fixed","touch_pin":3,"power_rail_pin":0,"buzzer_pin":4,"status_led_pin":-1,"battery_adc_pin":1,"battery":1,"battery_divider_ratio":2.00}`.
  The same object is in the sync JSON under `hardware.props`.
- `bat` — battery status: `bat:3/4 mv=3990 pin=1` (bars of 4), `bat:none pin=1 mv=12` (enabled, no cell on the pin) or `bat:off` (no gauge on this board; set in the board profile, not over BLE). The sync JSON carries `"battery":{"on":0|1,"mv":N,"bars":N,"pct":N}` (`bars` 0–4, -1 = unknown; `pct` is `bars` × 25 for older apps).
  Bars, not a percentage: the ADC behind the divider is only good to 100–200 mV under load. A bar needs the cell 40 mV past its threshold (3.55 / 3.70 / 3.80 / 3.95 V) for three readings in a row (10 s apart) before it changes, so load spikes and a charger's wobble don't flip it. While charging the cell sits near the charger's 4.2 V, so it shows full early; the charger's LED is the real "full".
- `bat:cal` / `bat:cal=<gain>,<offset_mv>` / `bat:cal=reset` — view, set (gain `0.5–1.5`, offset `-500..500 mV`), or reset two-point battery calibration saved in NVS (`bat_gain`, `bat_off`). `bat:cal` also reports the latest unfiltered `raw` mV reading for multimeter calibration.
- `wifi:ssid=<ssid>` — stores the WiFi SSID in NVS (used for time sync)
- `wifi:pass=<password>` — stores the WiFi password in NVS
- `wifi:get` — replies `{"type":"wifi","ssid":…,"pass":…}`. With a touch sensor Pipo first asks for a tap on
  its head: `confirm:tap` while it waits (25 s), then the reply, or `confirm:no`. One tap covers the connection.
- `wifi:sync` — one-shot WiFi connect + NTP sync (time.google.com), sets the clock, then disconnects WiFi.
  Notifies `wifi sync ok` or `wifi sync failed: <reason>`. WiFi transmits at 8.5 dBm so its bursts don't brown
  out a battery board, and with a battery gauge it is skipped below 3.5 V (`battery too low for wifi`), at boot too.

## OTA Notes

- OTA transport is BLE chunked full-image update (`.bin`): the app writes the packet size (2 bytes LE) and
  an 8-byte meta block (`4c 52`, packet size, total size u32 LE) to the data characteristic, then `01`
  (request) to the control characteristic.
- With a touch sensor, `01` is answered only after a tap on Pipo's head (once per connection): the ack comes then, or
  `03` after 25 s without one. Apps should wait longer than that. Boards without touch answer at once.
- An update whose data stops for 30 s is abandoned with `06`.
- The request ack is `02 <protocol> <credit batch> <window>`; current firmware sends `02 02 08 10`
  (credit every 8 packets, window 16).
  With protocol 2 the app writes firmware packets **without response** and keeps at most `<window>`
  packets beyond the last credit. Every `<credit batch>` packets written to flash Pipo notifies a credit
  `07 <packets written u32 LE>` (cumulative, so a lost credit can't stall the app).
- Packets are `min(509, ATT MTU - 3)` bytes; every packet but the last must be full size, and `04` checks
  the received size against the meta block, so a write cut short or lost fails the update (`06`)
  instead of corrupting it. The web app uses 182-byte packets until the browser reports the MTU
  (`maxWriteWithoutResponseSize`, Chrome 160+).
- Older firmware acks with the single byte `02`; the app then writes every packet with response and
  ignores its one-byte `07` credits.
- `04` (done) validates the image: `05` means it is set to boot and Pipo restarts, `06` means it failed.
  A `06` during the transfer means Pipo rejected a packet and abandoned the update.
