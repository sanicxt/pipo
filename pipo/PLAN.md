# Plan: port `web/` dashboard to the Tauri app (`pipo/`), add a mobile UI, rebrand Leor → Pipo

**Targets:** desktop (Fedora, plus Windows/macOS later) and mobile (Android first; iOS needs a Mac to build).

## Where things stand

- `web/`: SvelteKit 2 + Svelte 5 + Tailwind 4 dashboard, about 5k lines. All device I/O lives in
  `src/lib/ble.svelte.ts` (918 lines) through **Web Bluetooth**. It covers the command, status, and gesture
  characteristics, plus a credit-based OTA over a second service. The layout is responsive (single column under
  `md`), but it is a website: a top header, pill tabs, hover states, a browser device chooser, and a firmware
  picker that uses `<input type="file">`.
- `pipo/`: a fresh `create-tauri-app` template (SvelteKit + adapter-static SPA, Tauri 2, bun).
  It has only the `greet` example and no Tailwind yet.

## The main problem: Web Bluetooth does not work inside Tauri

None of the webviews Tauri uses expose `navigator.bluetooth`: WebKitGTK, WKWebView, WebView2, or Android
WebView. BLE must move into Rust. **`tauri-plugin-blec`** is the one plugin that covers Linux, Windows, macOS,
**Android, and iOS** with a single JS API (scan, connect, read, write, subscribe, disconnect). Now that mobile is
a target, it is required rather than optional.

## Libraries

### Rust / Tauri plugins (`src-tauri/Cargo.toml` + JS bindings)

| Crate / JS package | Why | Platforms |
|---|---|---|
| `tauri-plugin-blec` / `@mnlphlp/plugin-blec` | All BLE: scan, connect, GATT read/write/notify, MTU | all |
| `tauri-plugin-dialog` / `@tauri-apps/plugin-dialog` | Firmware `.bin` picker. On Android it uses the system document picker, which is more reliable than `<input type=file>` | all |
| `tauri-plugin-fs` / `@tauri-apps/plugin-fs` | Read the picked `.bin` into an `ArrayBuffer` (Android returns `content://` URIs) | all |
| `tauri-plugin-store` / `@tauri-apps/plugin-store` | Persist the last device address, theme, and preferences. More durable than `localStorage` on mobile | all |
| `tauri-plugin-os` / `@tauri-apps/plugin-os` | `platform()`, so the UI can switch between desktop and mobile layout and pick the permission flow | all |
| `tauri-plugin-haptics` / `@tauri-apps/plugin-haptics` | Tap feedback on expression, look-pad, and gesture buttons | Android, iOS |
| `tauri-plugin-opener` (already present) | Open docs and links externally | all |
| `serde`, `serde_json` (already present) | Command payloads if OTA moves into Rust | all |

Optional: `tauri-plugin-log` (one log stream from Rust + JS, viewable with `adb logcat`) and
`tauri-plugin-barcode-scanner` (only if a QR pairing code is ever added).

### Frontend (`bun add`)

- **Copied from `web/`:** `tailwindcss`, `@tailwindcss/vite`, `lucide-svelte`, `clsx`, `tailwind-merge`, plus
  `svelte-motion`, `class-variance-authority`, and `mini-svg-data-uri` only if they are still imported.
  **Leave out** `@tensorflow/tfjs` (unused, several MB), `@sveltejs/package`, and `publint`.
- **New for mobile:** `bits-ui` (accessible headless primitives for the bottom sheet, dialog, and switch with
  good touch and focus handling), `vaul-svelte` (a draggable bottom sheet for the device scan list and
  settings sections), `@fontsource/m-plus-rounded-1c` (the rounded UI font), and
  `@fontsource-variable/roboto-flex` (condensed numbers; it stands in for YouTube Marquee, see
  [DESIGN.md](DESIGN.md#youtube-marquee-licensing)). Gasoek One and Bricolage Grotesque are dropped.

### System toolchain (Fedora)

- **Desktop:**
  `sudo dnf install webkit2gtk4.1-devel libsoup3-devel javascriptcoregtk4.1-devel dbus-devel openssl-devel librsvg2-devel`.
  BlueZ must be running (`systemctl status bluetooth`).
- **Android.** This was checked on 2026-12-09. The Android Studio flatpak is installed, and the SDK is at
  `~/Android/Sdk`.
  - **Already installed:**
    - `platforms/android-37.0`
    - `build-tools/36.0.0`
    - `platform-tools` 37.0.3 (adb)
    - the emulator, with an AVD `Medium_Phone_API_37.0` (the emulator has no BLE, so it is for UI checks only)
    - Studio's bundled JDK (JBR 25) at `/var/lib/flatpak/app/com.google.AndroidStudio/current/active/files/extra/jbr`
  - **Set up on 2026-12-09:**
    - NDK 30.0.16248370 and the cmdline-tools are installed.
    - The environment variables (`ANDROID_HOME`, `NDK_HOME`, `JAVA_HOME`, `PATH`) are set in `~/.bashrc.d/android.sh`.
    - The Rust targets `aarch64/armv7/i686/x86_64-linux-android` are installed.
  - **Java:** use Studio's JBR 25 for `JAVA_HOME`. The system `java` is OpenJDK 27, which is newer than the
    Android Gradle plugin officially supports.
  - **Testing BLE** needs a real phone with USB debugging on, checked with `adb devices`.
- **iOS:** Xcode on macOS only. The config can be prepared here, but builds must happen on a Mac.

## Phase 1: Prepare the Tauri project

1. Install the toolchain above. Run `bun run tauri android init` (this generates `src-tauri/gen/android`).
2. `bun add` the frontend libraries. In `vite.config.js`, add `tailwindcss()` before `sveltekit()` and keep the
   Tauri port/HMR settings. `TAURI_DEV_HOST` is already handled, which `tauri android dev` needs.
3. Add the Rust plugins with `cargo add` and register them in `lib.rs`. Remove `greet`.
4. In `capabilities/default.json`, add `blec:default`, `dialog:allow-open`, `fs:allow-read-file` (scoped), and
   `store:default`, `os:default`, `haptics:default`. Add a separate `mobile.json` capability with
   `"platforms": ["android","iOS"]` for haptics.
5. Keep the SPA `svelte.config.js` from pipo, without the GitHub Pages `base` logic. Keep
   `export const ssr = false`.

## Phase 2: Copy the frontend

1. Copy the following from `web/`:
   - `src/app.css`, `src/app.d.ts`, `src/app.html`
   - `src/lib/**`, except `sim*.py`
   - both route pages
   - `static/favicon.svg`
2. Use `+layout.svelte` from `web/`. Remove the Google Fonts `<link>`; fonts come from `tokens.css`
   (see DESIGN.md).
3. `bun run check` must report 0 errors.

## Phase 3: Replace the BLE transport

- **`ble-transport.ts`** (new): `scan()`, `connect(addr)`, `disconnect()`, `write(char, bytes, withResponse)`,
  `subscribe(char, cb)`, `onDisconnect(cb)`, `mtu()`. It has a `blec` implementation and a `mock`
  implementation. The mock lets the UI run in Chrome with `bun run dev` and be checked in chrome-devtools
  device emulation without hardware.
- **`ble.svelte.ts`** keeps `bleState`, every getter and setter, the JSON reassembly and regex parsing, the write
  queue, and calibration. Only `connect`, `reconnect`, `setupConnection`, `cleanup`, `sendCommand`, and
  `sendOTA` change. The components do not change.

| Web behaviour | Tauri replacement |
|---|---|
| `requestDevice` chooser | A scan sheet in the app that lists devices advertising `SERVICE_UUID` (name + RSSI). On mobile it is a bottom sheet. |
| `getDevices()` reconnect | Save the last address in `plugin-store`, auto-reconnect at launch, and on mobile also when the app returns to the foreground. |
| `gattserverdisconnected` | The plugin's connection-state listener, which calls `cleanup()`. |
| "Browser unsupported" | Check whether the adapter is off or permissions are missing, with a "Turn on Bluetooth" / "Grant permission" call to action. |
| `<input type=file>` + `arrayBuffer()` in `OtaPanel` | `dialog.open({ filters: [{ extensions: ['bin'] }] })` then `fs.readFile()`. |
| OTA write-without-response bursts at MTU 512 | Read the negotiated MTU and size chunks from it (Android often reports 517, iOS about 185). If IPC overhead per chunk is too slow, move the loop into a Rust command `ota_flash(bytes)` that emits progress events. |

**Android permissions** in `gen/android/.../AndroidManifest.xml`:
- `BLUETOOTH_SCAN` (`neverForLocation`) and `BLUETOOTH_CONNECT` for Android 12 and newer
- `ACCESS_FINE_LOCATION` with `maxSdkVersion=30` for older phones
- `<uses-feature android:name="android.hardware.bluetooth_le" android:required="true"/>`

The plugin asks for these at runtime. The UI must handle a denial gracefully.

**iOS:** add `NSBluetoothAlwaysUsageDescription` to `Info.plist`.

## Phase 4: New UI and mobile layout

**The full visual design is in [DESIGN.md](DESIGN.md).** In short:
- the style follows the user's reference board: warm Paper `#F7F3EF`, Ink `#111`, and pastel tiles
- each tab owns a pastel: Face Butter, Moves Blossom, Clock Mint, Device Sky
- black pill buttons with a yellow arrow dot
- the M PLUS Rounded 1c font for all UI text
- condensed YouTube Marquee / Roboto Flex for numbers only
- a pixel-exact OLED mirror is the main control
- a blob Pipo mascot with expression eyes
- an activity log
- four tabs: Face, Moves, Clock, Device

Build order:
0. `tokens.css` and the shared building blocks (`Card`, `Tile`, `PillButton`, `Chip`, `Toggle`, `Slider`, `Sheet`, `TabBar`, `Blob`), then
   `OledMirror` phase A.
1. Rebuild each existing panel with the new building blocks. Keep the `ble.svelte.ts` API so behaviour does
   not change.
2. Remove `MasterBackground`, `ShimmerButton`, `AnimatedTabs`, and the `.bento-*` styles.
3. `OledMirror` phase B: port the expression geometry from the firmware.

The mobile requirements below still apply on top of that design. Switch the layout on viewport width
(`< md`), using `plugin-os` only for platform-specific behaviour.

1. **App shell:**
   - On phones, replace the top pill `AnimatedTabs` with a fixed **bottom tab bar** (Home, Gestures, Settings,
     Device), with icon + label and targets of at least 48px. On desktop, keep the top tabs.
   - Make the header compact: name, a connection dot, and the connect button. Move the theme toggle into
     Device.
2. **Safe areas and viewport:**
   - Add `viewport-fit=cover` to `app.html`.
   - Pad the header and bottom bar with `env(safe-area-inset-*)`.
   - Use `100dvh` instead of `100vh`.
   - Add `overscroll-behavior: none` and `-webkit-tap-highlight-color: transparent`.
   - Set `user-select: none` on controls.
3. **Touch:**
   - Every `hover:` style also gets an `active:` state, and hover-only visuals are gated behind
     `@media (hover: hover)`.
   - LookPad and `DualRangeSlider` use pointer events with `touch-action: none`, so dragging does not scroll the
     page.
   - Add haptics on expression and look taps.
4. **Settings:** on phones, the long `settings` page becomes accordion sections, or a list that opens each
   section in a `vaul-svelte` bottom sheet. Forms (WiFi, power) use `inputmode` and `enterkeyhint`, and are
   kept clear of the on-screen keyboard.
5. **Sheets:** use bottom sheets for the device scan list, OTA progress (which must block navigation while
   flashing), and the gesture-calibration wizard.
6. **Lifecycle:**
   - On pause/background, stop polling calibration status.
   - On resume, recheck the connection and re-sync with `s:`.
   - Keep the screen awake during OTA, if the plugin or a small Kotlin snippet allows it.
7. **Theme:** follow the system dark mode on mobile by default, with the user's toggle overriding it. Set the
   Android status-bar colour to match the header.
8. **Window:** desktop starts at about 480×900 and is resizable. Mobile is portrait-only.

## Phase 5: Rename Leor → Pipo (`pipo/` only)

The firmware (`leor_core`, `project(leor_idf)`, `API.md`) and the `web/` folder stay unchanged.

- **UI text:**
  - "Leor OS" → "Pipo" (title and header)
  - "Leor Robot Control v1.0.0" → "Pipo Control"
  - placeholder "e.g. Leor" → "e.g. Pipo"
  - error "No paired Leor device found" → "No Pipo found nearby"
- **Storage key:** `leor-theme` → `pipo-theme`. It now lives in `plugin-store`.
- **`OtaPanel` hint:** change `sketch/Leor.ino.bin` → `build/leor_idf.bin`, the real ESP-IDF output.
- **Device filter:** filter scans by `SERVICE_UUID`, not by the name `'Testkit'`.
- **Tauri metadata:**
  - `productName: "Pipo"`, window title "Pipo"
  - `identifier: "com.sanic.pipo"`, which also becomes the Android package
  - `package.json` `name: "pipo"`, plus the Cargo description/authors
- **Icons:** `bunx tauri icon pipo.png` generates the desktop, Android adaptive, and iOS icon sets.
- **README:** replace the template with a Pipo README (desktop + Android dev/build, BLE and permission notes).

## Phase 6: Check the result

1. `bun run check` and `cargo clippy` must both pass.
2. **UI without hardware:** run `bun run dev` with the mock transport and check it in chrome-devtools at
   360×800, 412×915, and desktop widths. Check the bottom bar, safe areas, sheets, touch targets, and dark
   mode.
3. **Desktop:** `bun run tauri dev` on Fedora with the real device:
   - scan, connect, and the full sync
   - every panel
   - disconnect, then reconnect
   - OTA, timed against the browser build
4. **Android:** `bun run tauri android dev` on a physical phone:
   - the permission prompt and the denial path
   - Bluetooth turned off
   - scan and connect
   - background and resume, then re-sync
   - OTA from the document picker, with the screen staying on
5. **Release builds:** `bun run tauri build` (RPM/AppImage) and `bun run tauri android build --apk` (signed).

## Open questions

1. **`web/`:** keep it as the browser version, or retire it once the app works?
2. **Firmware rebrand:** should the BLE device name or project name become Pipo? If so, the OTA hint changes
   too.
3. **iOS:** is a Mac available for iOS builds, or is it Android-only for now?
