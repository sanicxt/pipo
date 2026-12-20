# Pipo — Desk Companion Bot (ESP-IDF)

<div align="center">
  <img src="assets/logo.png" alt="Pipo logo" width="120" />
  <br/>

  [![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE.md)
  [![Device](https://img.shields.io/badge/Device-ESP32_C3-teal.svg)](https://www.espressif.com/)
  [![Firmware](https://img.shields.io/badge/Firmware-ESP--IDF_v6-orange.svg)](https://docs.espressif.com/projects/esp-idf/)
  [![Web Interface](https://img.shields.io/badge/Interface-SvelteKit-green.svg)](https://kit.svelte.dev/)

  <p><strong>A small, expressive desktop companion with BLE control and OTA updates.</strong></p>

  <img src="assets/pipo.gif" alt="Pipo demo" width="480" />
  <br/>
  <em>Pipo reacting to gestures in real time.</em>
</div>

---

## Overview

Pipo is a small desk companion: an ESP32-C3 with a 128x64 OLED face, an IMU for gestures and a touch sensor, controlled over Bluetooth LE from a web dashboard. It is a native ESP-IDF project.

- Procedural pseudo-3D face with many expressions and animated transitions
- Gestures from the IMU (pat, shake, swipe, pickup, tilt to look around)
- BLE command API, status notifications and a Web Bluetooth dashboard
- BLE OTA firmware updates
- Clock with Wi-Fi time sync, menu, buzzer melodies
- LiPo power with charge level, light sleep and touch-to-wake deep sleep

---

## Features

### Face

- Eyes and mouth drawn as shapes, not bitmaps: blinks, saccades, breathing and idle wandering
- The head turns, tilts and leans in 3D with its gaze and the IMU (`depth:`)
- Expressions: happy, sad, angry, love, surprised, confused, sleepy, glee, worried, skeptic, furious, scared, uwu, xd and more (see `API.md`)
- Transitions between expressions: morph, slide, head turn or blink wipe, with a short wind-up
- Effects: tears, sweat, hearts, dizzy spirals, sleep z's; shuffle mode cycles expressions on its own

### Screens

- Animated boot screen (Pipo wakes up, yawns and says hi while the gyro calibrates)
- Clock with date, BLE and battery indicators, 12/24 h
- Menu on the touch sensor: tap to move, hold to pick
- Going-to-sleep animation before deep sleep

### Sensors

- MPU6050 / MPU6500 (auto-detected at 0x68 or 0x69). The gyro is calibrated at every boot, and the resting pose is taken as level, so Pipo can sit at any angle.
- Gesture thresholds can be tuned and calibrated from the dashboard
- Touch sensor for the menu, sleep (long press) and waking from deep sleep

### Power

- On battery: CPU at 80 MHz with automatic light sleep. The screen only sends changed areas, BLE advertises slowly after 30 s and is only on during the BLE window (a tap reopens it).
- On USB-only builds: full speed, always discoverable
- Deep sleep cuts the OLED/IMU supply through a PNP switch
- Battery level from a resistor divider, shown on the clock and in the dashboard

### Connectivity

- BLE command API (`API.md`) and settings sync
- Web Bluetooth dashboard (`web/`)
- Full-image OTA over BLE

---

## Hardware

| Component | Part | Notes |
| --- | --- | --- |
| MCU | ESP32-C3 | ESP-IDF v6 |
| Display | SH1106 or SSD1306, 128x64 I2C OLED | 0x3C |
| IMU | MPU6050 / MPU6500 | Same I2C bus |
| Touch | TTP223 module | Wake source, needs an RTC pin (GPIO0–5) |
| Optional | PNP transistor (e.g. 2N3906) | Switches the OLED/IMU supply |
| Optional | Passive buzzer | Sounds and melodies |
| Optional | LiPo cell + charger, 2 x 220k divider | Battery power and charge level |

### Default wiring (`pipo-v1`)

The firmware ships with this wiring as its default board profile:

| Part | ESP32-C3 pin | Notes |
| --- | --- | --- |
| OLED SDA / SCL | GPIO10 / GPIO7 | Powered from the switched rail |
| IMU SDA / SCL | GPIO10 / GPIO7 | Shares the bus, powered from the switched rail |
| PNP rail switch | GPIO0 (through 10k to the base) | LOW = OLED and IMU on; cut in deep sleep |
| Touch signal | GPIO3 | Powered from the always-on 3.3 V |
| Buzzer | GPIO4 | Other side to GND |
| Battery divider | GPIO1 | 220k from the cell, 220k to GND |
| LiPo | 5V pin | Through the board's regulator |

GPIO2, 5, 6, 8, 9, 20 and 21 are free. GPIO2, 8 and 9 are strapping pins and GPIO20/21 are the UART, so prefer GPIO5/6 for add-ons.

```mermaid
graph TD
    VCC[3.3V] --> PNP[PNP switch]
    PNP --> RAIL[Switched rail]
    RAIL --> OLED[OLED 0x3C] & IMU[IMU 0x68]
    VCC --> TOUCH[Touch sensor]
    ESP[ESP32-C3] -- GPIO0 --> PNP
    ESP == SDA GPIO10 / SCL GPIO7 ==> OLED & IMU
    TOUCH -- GPIO3 --> ESP
    ESP -- GPIO4 --> BUZ[Buzzer]
    BAT[LiPo] --> DIV[220k / 220k] -- GPIO1 --> ESP
```

### Board profiles

All hardware is fixed in firmware, in board profiles (`components/pipo_core/src/boards.cpp`, fields in `include/pipo/config.hpp`). A device stores its board id in NVS on its first boot and keeps it across OTA updates, so an update never re-guesses the wiring. Nothing about the hardware can be changed over BLE; `hw:status` and the dashboard's Board Hardware card show it read-only.

### Custom hardware

To run Pipo on your own wiring:

1. Open `components/pipo_core/src/board_custom.cpp` and set each value to match your wiring. It starts as a copy of the default board, and each field is explained there and in `include/pipo/config.hpp`. Rules:
   - The touch pin must be GPIO0–5, so it can wake the chip from deep sleep. Without a touch sensor, use `TouchMode::kOff`; BLE then advertises all the time.
   - The battery divider must go to an ADC1 pin (GPIO0–4). `battery_divider_ratio` is (R_top + R_bottom) / R_bottom.
   - Use `-1` for anything not fitted: power rail, LED, buzzer.
   - `has_battery = false` for a USB-only build: full CPU speed, no light sleep, always discoverable.
2. In `components/pipo_core/include/pipo/boards.hpp`, set `kFirstBootBoard = BoardId::kCustom`.
3. If the chip has run Pipo before, it has already stored a board, so set `kForceFirstBootBoard = true` too. Alternatively, wipe it with `idf.py erase-flash`, which also clears settings and the BLE name.
4. Build and flash over USB (`idf.py build flash monitor`). The log shows `board claimed: custom` and then `board: custom`.
5. If you set `kForceFirstBootBoard`, set it back to `false` and flash once more. Never ship a forced build as an OTA update.

If something is wired wrong, the boot log warns about pin clashes (for example, a buzzer on an I2C pin) and turns that part off instead of driving it.

To add a board that ships in every firmware, give it the next free `BoardId` and a profile in `boards.cpp` instead of using `kCustom`. Never renumber or remove an existing id.

---

## Repository Layout

```
├── main/app_main.cpp          entry point, 30 FPS main loop
├── components/pipo_core/      all firmware logic (namespace pipo)
│   ├── include/pipo/          headers
│   └── src/                   application, face engine, BLE, boards, ...
├── tools/face_sim/            host simulator for the face and screens
├── web/                       SvelteKit Web Bluetooth dashboard
├── API.md                     BLE command reference
└── AGENTS.md                  notes for coding agents
```

---

## Build + Flash (ESP-IDF v6)

```bash
source ~/.espressif/v6.0.2/esp-idf/export.sh   # once per shell
idf.py build
idf.py flash monitor
```

Managed dependencies are fetched by the IDF Component Manager on the first build. A build rewrites `sdkconfig`; keep intended settings in `sdkconfig.defaults`.

---

## Face Simulator

The face engine and screens also compile on the host, so changes can be checked without hardware:

```bash
cmake -S tools/face_sim -B build/face_sim && cmake --build build/face_sim
tools/face_sim/regress.sh check     # pixel diff of every scenario against the baseline
tools/face_sim/render_all.sh        # GIFs and contact sheets in tools/face_sim/out/
```

See `AGENTS.md` for the scenarios and the `ui_sim` / `eye_lab` tools.

---

## OTA

- Full-image `.bin` over BLE, chunked with credit-based flow control
- REQUEST/ACK and DONE/ACK control sequence; the new image is marked valid after it boots
- Dashboard panel: `web/src/lib/components/OtaPanel.svelte`

Use an app image built from this repository (same target and partition layout).

---

## Web Dashboard

```bash
cd web
bun install
bun run dev
```

Open `http://localhost:5173` in Chrome or Edge (Web Bluetooth required). `bun run build:pages` builds the static site.

---

## Docs

- BLE command reference: `API.md`
- Dashboard notes: `web/README.md`
- Contributor and agent notes: `AGENTS.md`

---

## License

GPL v3. See `LICENSE.md`.
