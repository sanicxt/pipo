<div align="center">
  <img src="assets/logo.png" alt="Pipo logo" width="128" />

  <h1>Pipo</h1>

  <p><strong>A tiny, expressive ESP32-C3 desk companion with a procedural 3D OLED face, gesture reactions, Android notification forwarding, and a cross-platform companion app.</strong></p>

  <p>
    <a href="LICENSE.md"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg?style=flat-square" alt="License: GPL v3" /></a>
    <img src="https://img.shields.io/badge/MCU-ESP32--C3-00979D.svg?style=flat-square" alt="ESP32-C3" />
    <img src="https://img.shields.io/badge/Firmware-ESP--IDF_v6.1-E7352C.svg?style=flat-square" alt="ESP-IDF v6.1" />
    <img src="https://img.shields.io/badge/App-ReactLynx-FFC131.svg?style=flat-square" alt="ReactLynx" />
    <img src="https://img.shields.io/badge/Runtime-Bun-14151a.svg?style=flat-square" alt="Bun" />
  </p>

  <br />

  <img src="assets/pipo.gif" alt="Pipo reacting to gestures in real time" width="480" />
  <br />
  <sub>Pipo reacting to gestures on a 128×64 monochrome OLED.</sub>
</div>

---

## Highlights

- **Procedural 3D face engine** — Eyes, brows, cheeks, mouths and manga symbols are drawn mathematically on a 128×64 1-bit display, and every mood plays its own little keyframed act (hops, eye rolls, dozing off) in under 200 bytes, with perspective projection, sub-stepped harmonic springs, curved/chevron eye profiles, 4×4 Bayer dithering, saccades, breathing, blinks, and expression transitions (`morph`, `slide`, `turn`, `wipe`).
- **30+ moods & effects** — Happy, sad, angry, love, surprised, confused, sleepy, curious, nervous, knocked, joy, serene, squeeze, blank, sparkle, glee, worried, focused, annoyed, skeptic, frustrated, unimpressed, suspicious, squint, furious, scared, awe, plus UwU, XD, hearts, blush, teardrops, dizzy spirals, orbiting stars, and animated mouths (`talk`, `chew`, `wobble`, `laugh`, `cry`).
- **IMU & touch gestures** — Eight gestures from the MPU6050/MPU6500 (auto-detected at `0x68`/`0x69`) and the touch sensor, alone or fused: pat, double tap, shake, swipe, pickup, knock, flip and hug. Per-gesture action mapping, live sensitivity tuning, and guided calibration.
- **Cross-platform companion app (`pipo/`)** — One ReactLynx codebase targeting **Web Bluetooth (GitHub Pages)** and an **Android APK** with a pixel-exact 128×64 mirror powered by a TypeScript port of the firmware's 3D face engine.
- **Android notification forwarding** — Built-in Android `NotificationListenerService` forwards messages, incoming calls, call-end dismissals, and calendar alerts directly to Pipo's OLED overlay with app icons.
- **Battery-smart ESP-IDF v6 firmware** — 80 MHz auto light sleep on LiPo, dirty-rect OLED updates, PNP power-rail cutoff in deep sleep, touch-to-wake, a 4-bar battery gauge, radio power kept low on battery so a small cell doesn't brown out, Wi-Fi NTP clock sync, passive buzzer melodies, and streamed BLE OTA firmware updates.

---

## Companion App (`pipo/`)

A companion app built with **ReactLynx** ([Lynx](https://lynxjs.org)), **Rspeedy** and **Bun**. The same bundle runs in the browser and in a native Android LynxView.

| Target | Transport | How to run / build |
| --- | --- | --- |
| **Web (GitHub Pages)** | Web Bluetooth API (Chrome / Edge) | Deployed automatically on push to `main`, or `BASE_PATH=/pipo bun run build:web` |
| **Browser UI preview** | Built-in mock BLE device | `bun run build:web`, `bunx rsbuild preview -c web/rsbuild.config.ts`, open `http://localhost:3001/?mock=1` |
| **Android** | Native BLE + `NotificationListenerService` | `bun run android` (debug APK) or `./gradlew assembleRelease` in `pipo/android` |

### What's inside

- **Face** — Live pixel-exact 3D OLED mirror (drag to look around, double-tap to blink, long-press to browse all expressions), quick actions, mouth animations, breathing, and mood shuffle.
- **Moves** — Toggle gesture matching and inverted mount, remap every gesture to a reaction, tune confidence/cooldown/thresholds, and run guided calibration.
- **Clock** — Live drift indicator against your phone or computer clock, one-tap sync, `12h`/`24h` toggle, and sleep timer presets.
- **Device** — 3D eye shape & transition presets with live mirror preview, read-only OLED panel info with brightness & test pattern, Android notification forwarding controls, device name & BLE window, Wi-Fi NTP sync, battery voltage and level (4 bars) readout, read-only board profile inspector, BLE OTA updates, and theme switcher (`System` / `Light` / `Dark`).

### Quick start

```bash
cd pipo
bun install
bun run build:web
bunx rsbuild preview -c web/rsbuild.config.ts
```

Open `http://localhost:3001` in Chrome or Edge to use Web Bluetooth with real hardware, or append **`?mock=1`** to explore every screen, sheet, and animation without a Pipo nearby.

### Android & notification forwarding

With JDK 21 and `ANDROID_HOME` configured:

```bash
cd pipo
bun run android      # Lynx bundle + android/app/build/outputs/apk/debug/app-debug.apk
```

After installing on Android (minSdk 24 / Android 7.0+):

1. Open **Device → Notifications** inside the app.
2. Tap to open Android **Notification Access** settings and allow **Pipo**.
3. Toggle which categories to forward (Messages, Calls, Calendar), adjust display duration, and test with the built-in test buttons.

---

## Hardware

| Component | Part | Notes |
| --- | --- | --- |
| MCU | ESP32-C3 | Native ESP-IDF v6.1 |
| Display | SH1106 or SSD1306 128×64 I²C OLED | Address `0x3C` |
| IMU | MPU6050 / MPU6500 | Auto-detected at `0x68` or `0x69` |
| Touch | TTP223 capacitive sensor | Wake source (RTC pin GPIO0–5) |
| Optional | PNP transistor (e.g. 2N3906) | Cuts OLED/IMU rail in deep sleep |
| Optional | Passive buzzer | UI tones and melodies |
| Optional | LiPo cell + charger + 2 × 220 kΩ divider | Battery level (4 bars) and voltage |

### Default wiring (`pipo-v1`)

| Part | ESP32-C3 pin | Notes |
| --- | --- | --- |
| OLED SDA / SCL | `GPIO10` / `GPIO7` | Powered from switched rail |
| IMU SDA / SCL | `GPIO10` / `GPIO7` | Shared I²C bus on switched rail |
| PNP rail switch | `GPIO0` (10 kΩ to base) | `LOW` = OLED & IMU on; cut in deep sleep |
| Touch signal | `GPIO3` | Always-on 3.3 V |
| Buzzer | `GPIO4` | Other side to `GND` |
| Battery divider | `GPIO1` | 220 kΩ from cell, 220 kΩ to `GND` |
| LiPo supply | `5V` pin | Via board regulator |

Free GPIOs: `2`, `5`, `6`, `8`, `9`, `20`, `21` (`2`/`8`/`9` are strapping pins; `20`/`21` are UART, so prefer `5`/`6` for add-ons).

```mermaid
flowchart TD
    VCC["3.3V"] --> PNP["PNP switch"]
    PNP --> RAIL["Switched rail"]
    RAIL --> OLED["OLED (0x3C)"]
    RAIL --> IMU["IMU (0x68 / 0x69)"]
    VCC --> TOUCH["Touch sensor"]
    ESP["ESP32-C3"] -- "GPIO0" --> PNP
    ESP == "SDA GPIO10 / SCL GPIO7" ==> OLED
    ESP == "SDA GPIO10 / SCL GPIO7" ==> IMU
    TOUCH -- "GPIO3" --> ESP
    ESP -- "GPIO4" --> BUZ["Passive buzzer"]
    BAT["LiPo cell"] --> DIV["220k / 220k divider"] -- "GPIO1" --> ESP
```

### Battery & power

- **Level in bars, not percent.** The gauge reads the cell through the 220 kΩ divider on the ESP32-C3's ADC while Pipo draws current, which is only good to 100–200 mV, so Pipo shows 0–4 bars (from 3.55 / 3.70 / 3.80 / 3.95 V). A bar changes only after three readings in a row past its threshold, so it doesn't flicker.
- **Charging.** The TP4056 holds the cell at 4.2 V for the last part of the charge, so Pipo shows full before the cell is; the charger's blue/green LED is the real "full".
- **Radio power on battery.** Wi-Fi transmits at 8.5 dBm and BLE at 0 dBm (+6 dBm on USB). With a gauge, Wi-Fi is skipped below 3.5 V.
- **Idle saving on battery.** After 2 minutes without a touch, gesture or app command the OLED dims to a quarter of its brightness; while the app is connected but quiet for 20 s the BLE link slows down (the first tap after that can take about half a second); and after 30 minutes untouched with no phone connected Pipo goes to deep sleep (**Clock → Auto-sleep**, `0` turns it off). On any board the face renders at 30 fps only while something moves, 20 fps when idle and 15 fps on the clock, so the CPU light-sleeps more.
- **Screen off.** **Clock → Screen off** (`set:so=<minutes>`, off by default) turns the OLED off after that long untouched, on any board, while Bluetooth stays up and the motion sensor dozes. A forwarded phone notification lights the screen while it shows, then it goes dark again; a tap on the head or picking Pipo up brings it back.
- **Motion sensor.** The gyro, most of the sensor's current, switches off after 4 seconds of rest; the accelerometer keeps watching, and any motion or touch brings the gyro back. With gestures off (**Moves → Gestures**) the whole sensor sleeps.
- **Brownouts.** If the supply dips below the chip's brownout level (about 2.5 V), the ESP32-C3 restarts. On a battery Pipo then shows "low power, charge me" and sleeps until tapped instead of looping (unless the gauge reads a healthy cell, 3.7 V or more). **Device → Hardware → Last restart** in the app says why Pipo last restarted.

If Pipo restarts on Wi-Fi or Bluetooth and Last restart says *Power dip (brownout)*:

1. Run it on USB with the cell unplugged. If the restarts stop, it's the cell: a charged cell should read 4.15–4.2 V and drop less than about 0.3 V under load; a worn one sags far more.
2. Add a 220–1000 µF capacitor across 3.3 V and GND next to the ESP32.
3. Check the board's regulator: the tiny `662K` regulators on mini ESP32-C3 boards only manage about 200 mA, and Wi-Fi bursts need more.

### Board profiles & custom hardware

Hardware wiring is declared statically in firmware board profiles (`components/pipo_core/src/boards.cpp` and `include/pipo/config.hpp`). On first boot, a device records its board ID in NVS and preserves it across OTA updates. The companion app displays board properties read-only from `hw:status`.

| Profile | Board |
| --- | --- |
| `pipo-v1` | Default wiring above |
| `leor-legacy` | The original Leor: SH1106, power rail `GPIO1`, touch `GPIO0`, buzzer `GPIO3`, no battery gauge |
| `custom` | Your own wiring (below) |

**Updating an original Leor.** A Leor running the ESP-IDF Leor firmware updates over Bluetooth like any Pipo: connect with the app and install the latest release from the Device tab. On its first boot the release firmware finds the old Leor settings, which have no board id, and claims `leor-legacy`. It keeps that board across every later update. A Leor on the older Arduino firmware has a different partition layout, so it needs one USB flash first:

```sh
idf.py -B build/leor-legacy -DPIPO_FIRST_BOOT_BOARD=kLeorLegacy build
cd build/leor-legacy && esptool.py --chip esp32c3 write_flash @flash_args
```

Don't use a release's `-full.bin` for this. It wipes NVS, so the device would boot as a fresh `pipo-v1`.

To build for custom wiring:

1. Edit `components/pipo_core/src/board_custom.cpp` to match your pins:
   - Touch pin must be `GPIO0`–`5` for deep-sleep wake (or `TouchMode::kOff` if omitted).
   - Battery divider must use an ADC1 pin (`GPIO0`–`4`); `battery_divider_ratio = (R_top + R_bottom) / R_bottom`.
   - Use `-1` for unused pins (power rail, LED, buzzer).
   - Set `has_battery = false` for USB-only builds (full CPU speed, always discoverable).
2. Set `kFirstBootBoard = BoardId::kCustom` in `components/pipo_core/include/pipo/boards.hpp`, or build with `-DPIPO_FIRST_BOOT_BOARD=kCustom`.
3. If reusing a previously flashed board, set `kForceFirstBootBoard = true` for one USB flash (or run `idf.py erase-flash`).
4. Flash with `idf.py build flash monitor` and confirm `board claimed: custom`.
5. Revert `kForceFirstBootBoard = false` before shipping any OTA image.

---

## Build & Flash Firmware (ESP-IDF v6.1)

```bash
source ~/.espressif/tools/activate_idf_v6.1.1.sh   # once per shell (EIM install; or $IDF_PATH/export.sh)
idf.py build
idf.py flash monitor
```

Managed dependencies are fetched automatically by the IDF Component Manager on first build. `idf.py build` rewrites `sdkconfig`; put persistent configuration changes in `sdkconfig.defaults` and restore `sdkconfig` with `git checkout -- sdkconfig` after a build. After an ESP-IDF update, run `idf.py fullclean` once.

### Face Simulator (host)

The C++ face engine and screens also build natively on your host machine for fast visual checks:

```bash
cmake -S tools/face_sim -B build/face_sim && cmake --build build/face_sim
tools/face_sim/regress.sh check     # pixel diff against baseline
tools/face_sim/render_all.sh        # GIFs and contact sheets in tools/face_sim/out/
```

### Gesture Simulator (host)

The gesture classifier runs against simulated physics: Pipo on a desk, a mat or a bouncy bed, with hands, taps, knocks and a noisy IMU. The script prints what was recognised per surface and fails below its accuracy targets:

```bash
tools/gesture_sim/test.sh                  # full suite (~20 s)
tools/gesture_sim/test.sh -n 10 -o pat -v  # only scenarios matching "pat", listing misses
```

### OTA Firmware Updates

- Open **Device → Firmware update** in the app, pick an ESP32-C3 app `.bin` built from this repository (matching target and partition table), and wait for validation and reboot. Every GitHub Release has one: `pipo-<version>-esp32c3-ota.bin`.
- The image is streamed as writes without response, paced by credits Pipo sends as it writes flash (details in [`API.md`](API.md#ota-notes)). Pipo rejects a lost or cut-short chunk, so a bad transfer fails instead of installing a broken image, and the old image keeps running.
- Firmware from before streaming takes one chunk per round trip, so the first update onto it is slow; updates after that are fast.
- On the web, chunks are 182 bytes until the browser reports the link's MTU (Chrome 160+); Android uses the negotiated MTU (up to 509-byte chunks).

---

## CI & Deployment

[`.github/workflows/deploy.yml`](.github/workflows/deploy.yml) builds and deploys automatically on `main`, `v*` tags, and manual dispatch:

- **`web-build` / `deploy-web`** (`main`, `workflow_dispatch`) — Installs `pipo/` dependencies with Bun, runs `bun run check`, builds the static site with `BASE_PATH=/<repo> bun run build:web`, and deploys `pipo/dist-web` to GitHub Pages.
- **`firmware-build`** (`main`, `v*` tags, `workflow_dispatch`) — Builds the ESP32-C3 firmware with `espressif/esp-idf-ci-action@v1` (ESP-IDF `v6.1.1`), then `idf.py merge-bin` for a single flash image.
- **`android-build`** (every run) — Builds the Lynx bundle, then an **`aarch64` APK** with Gradle in `mobiledevops/android-sdk-image`. Produces a signed release APK when `ANDROID_KEYSTORE_BASE64`, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, and `ANDROID_KEY_PASSWORD` secrets are set, otherwise falls back to an installable debug-signed APK.
- **`release`** (pushes to `main` and `v*` tags) — Tags the commit (`main`: latest tag plus one patch, or `pipo/package.json` if higher) and publishes a GitHub Release with:
  - `pipo-<version>-android-aarch64.apk`
  - `pipo-<version>-esp32c3-ota.bin`: the app image, for the app's firmware update over Bluetooth
  - `pipo-<version>-esp32c3-full.bin`: bootloader, partition table and app merged; flash a new board with `esptool --chip esp32c3 write-flash 0x0 pipo-<version>-esp32c3-full.bin`
  - `pipo-<version>-firmware-esp32c3.zip`: the separate parts and `flash_args`

---

## Repository Layout

```text
├── main/app_main.cpp          Firmware entry point and 30 FPS loop
├── components/pipo_core/      C++ firmware modules (face engine, BLE, IMU, boards, power)
├── pipo/                      Companion app (ReactLynx: web + Android)
│   ├── src/                   UI, device state, BLE transport, 3D OLED mirror renderer
│   ├── web/                   Web host (<lynx-view> + Web Bluetooth)
│   ├── android/               Android host (Kotlin LynxView, BLE, NotificationListenerService)
│   └── DESIGN.md              Visual design system & layout guidelines
├── tools/face_sim/            Host simulator, regression script, and render tools
├── tools/gesture_sim/         Physics simulator and accuracy test for the gesture classifier
├── assets/                    Logo and demo GIF
├── .github/workflows/         GitHub Pages & ESP-IDF v6 firmware CI
├── API.md                     BLE command and JSON sync reference
└── AGENTS.md                  Repository conventions and contributor notes
```

---

## Documentation

- BLE API reference: [`API.md`](API.md)
- Companion app notes: [`pipo/README.md`](pipo/README.md)
- Design system: [`pipo/DESIGN.md`](pipo/DESIGN.md)
- Contributor notes: [`AGENTS.md`](AGENTS.md)

---

## License

Licensed under **GPL v3**. See [`LICENSE.md`](LICENSE.md).
