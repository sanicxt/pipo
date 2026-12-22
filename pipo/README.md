# Pipo companion app

The companion app for Pipo, written in **ReactLynx** ([Lynx](https://lynxjs.org)) and built with **Rspeedy** and
**Bun**. One bundle runs on two hosts:

- **Web** (GitHub Pages): an installable PWA with Web Bluetooth in Chrome or Edge, through `@lynx-js/web-core`.
- **Android** (APK): a native LynxView with Kotlin BLE and notification forwarding.

## Features

- **Live OLED mirror:** a TypeScript port of the firmware's face engine (`src/lib/oled-renderer.ts`) draws the
  128×64 screen inside the mascot. Drag to look, double-tap to blink, hold for all faces.
- **Full firmware control:** expressions, mouths, breathing and shuffle, gesture mappings, thresholds and
  calibration, clock sync and auto-sleep, eye shape and transitions, brightness, WiFi NTP, battery and the
  read-only board profile, and firmware updates over Bluetooth.
- **Android notification forwarding:** messages, calls and calendar alerts go to Pipo's screen, with a toggle per
  category.
- **Responsive:** phones get a bottom tab bar; from 768 px wide (desktop browsers, tablets, landscape) the tabs move
  into the header, the live face sits in a left column beside the tab, and sheets open as centred dialogs.
- **Update checker:** on launch and from Device → App, the app compares itself and Pipo's firmware (reported in
  its sync JSON as `fw`) with the latest GitHub release. Android downloads the new APK; the web app reloads. Firmware
  installs over Bluetooth in one tap (Device → Firmware): Android fetches the release's `-ota.bin`, the web app the
  copy CI publishes next to the site in `firmware/` (release downloads have no CORS). See `src/lib/updates.ts`.
- **Haptics:** taps, toggles and moments like picking a face or Pipo feeling a gesture each have their own feel.
- **Mock device:** open the web build with `?mock=1` to try the whole UI without hardware.

## Layout

| Path | What |
|---|---|
| `src/App.tsx` | Shell: header, Face hero, tab bar, sheets, toast; phone or wide layout (`src/lib/layout.ts`) |
| `src/components/tabs/` | Face, Moves, Clock and Device tabs |
| `src/components/ui/kit.tsx` | Cards, rows, toggles, segmented bars, sliders, sheets, text fields |
| `src/lib/device.ts` | Device state and every BLE command (`pipoStore`) |
| `src/lib/transport.ts` | The native BLE transport and the mock device |
| `src/lib/native.ts` | Calls into the host modules (`PipoBle`, `PipoHost`) |
| `src/native.d.ts` | The host contract: module methods, callback envelope, events |
| `web/` | Web host: `<lynx-view>` page, Web Bluetooth (`web-ble.ts`), `PipoHost` for browsers; PWA manifest, icons and service worker in `web/public/` |
| `android/` | Android host: `MainActivity`, `PipoBle` (GATT queue), `PipoHost`, notification listener |

### Host contract

Both hosts register two native modules, `PipoBle` and `PipoHost`. Every callback receives one envelope,
`{ ok: true, value }` or `{ ok: false, error }`, and bytes cross the bridge as base64. Hosts push events as global
events with one JSON string argument:

- `pipo:ble`: `{ type: 'scan', devices }`, `{ type: 'notify', service, char, data }` or
  `{ type: 'disconnect' }`
- `pipo:notification`: a forwarded Android notification
- `pipo:theme`: `{ dark }` when the system theme changes
- `pipo:resume`: the app came back to the foreground

On Android the system bar insets arrive as `lynx.__globalProps.statusBarHeight` and `navBarHeight` (dp).

## Development

```sh
bun install
bun run check        # TypeScript
bun run build        # dist/main.lynx.bundle and dist/main.web.bundle
```

### Web

```sh
bun run build:web                                   # bundle + web host into dist-web/
bunx rsbuild preview -c web/rsbuild.config.ts       # http://localhost:3001, add ?mock=1 for a fake device
BASE_PATH=/pipo bun run build:web                   # as CI builds it for GitHub Pages
```

The production page registers `web/public/sw.js` (not with `?mock=1`): pages load network-first, everything else
is served from cache and refreshed in the background, so the app installs and opens offline. Bump `CACHE` in
`sw.js` when its strategy changes.

`bun run dev` serves the bundle for the Lynx Explorer app and for an Android debug build.

### Android

Needs JDK 21 and the Android SDK (`ANDROID_HOME`, or `android/local.properties`).

```sh
bun run android                                     # bundle + ./gradlew assembleDebug
cd android && ./gradlew assembleRelease -PversionName=0.2.0
```

- Gradle copies `../dist/main.lynx.bundle` into the APK; pass `-PlynxBundle=<path>` to use another one.
- A debug build can load a dev-server bundle on a cold start:
  `adb shell am start -n com.sanic.pipo/.MainActivity -e url http://<host>:3000/main.lynx.bundle`.
- Release signing reads `PIPO_KEYSTORE` (path), `PIPO_KEYSTORE_PASSWORD`, `PIPO_KEY_ALIAS` and `PIPO_KEY_PASSWORD`.
  Without all four, the release APK is signed with the debug key.
- The APK is arm64-v8a only. Only the `svg`, `x-svg`, `input`, `textarea` and `overlay` XElements are registered;
  add others to `XELEMENTS` in `MainActivity` and the excludes in `app/build.gradle.kts` before using them.

### Notes

- **Bluetooth permissions:** on Android 12+ the app asks for `BLUETOOTH_SCAN` (`neverForLocation`) and
  `BLUETOOTH_CONNECT`; on Android 11 and older, location.
- Lynx has no DOM: text lives in `<text>`, scrolling needs `<scroll-view>`, and inputs are uncontrolled. Native
  modules may only be called from effects and event handlers (the background thread).
- Design notes are in [`DESIGN.md`](DESIGN.md).
