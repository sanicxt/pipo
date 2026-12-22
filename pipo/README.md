# Pipo Companion App

Unified companion controller for Pipo, built with **Tauri 2**, **SvelteKit 5**, **Tailwind CSS 4**, and **Bun**.

Supports three targets from one codebase:
- **Web Bluetooth (GitHub Pages)** in Chrome / Edge
- **Linux desktop** via native BlueZ (`tauri-plugin-blec`)
- **Android APK** (minSdk 26+) via native BLE + `NotificationListenerService`

## Features

- **Pixel-exact 3D OLED mirror:** TypeScript port of the firmware's 3D face engine (`src/lib/oled-renderer.ts`) with perspective projection, harmonic springs, 4×4 Bayer dithering, hearts/blush/tears/spirals/stars, and continuous mouth animations. Drag to look, double-tap to blink, long-press to browse all expressions.
- **Full firmware parity:** Controls all expressions, breathing, shuffle, gesture mappings/thresholds/calibration, clock sync, 3D eye shape & transitions, display contrast & test pattern, Wi-Fi NTP sync, battery & read-only board profile inspection, and BLE OTA firmware updates.
- **Android notification forwarding:** Forwards messages, calls, call-end dismissals, and calendar alerts via `PipoNotificationListenerService.kt` with per-category toggles and duration control.
- **Mock BLE transport:** Append `?mock=1` in any browser to test the complete UI without hardware.

## Development

### Browser (Web Bluetooth or Mock)

```bash
bun install
bun run dev
```

- Real hardware (Chrome/Edge): `http://localhost:5173`
- Mock device (any browser): `http://localhost:5173/?mock=1`
- Static GitHub Pages build: `BASE_PATH=/Leor bun run build:pages`

### Desktop (Fedora Linux)

```bash
sudo dnf install webkit2gtk4.1-devel libsoup3-devel javascriptcoregtk4.1-devel dbus-devel openssl-devel librsvg2-devel
bun run tauri dev
```

### Android

Requires `ANDROID_HOME`, `NDK_HOME`, and `JAVA_HOME`:

```bash
bun run tauri android dev
bun run tauri android build --apk
```

### Notes

- **Bluetooth permissions:** On Android 12+, requests `BLUETOOTH_SCAN` (`neverForLocation`) and `BLUETOOTH_CONNECT`; on Android 11 and older, `ACCESS_FINE_LOCATION`.
- **Optional local display font:** Place a personal copy at `static/fonts/youtube-marquee.woff2` (git-ignored). Release builds fall back cleanly to condensed `@fontsource-variable/roboto-flex`.
