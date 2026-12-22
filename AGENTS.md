# AGENTS.md

Guidance for coding agents (Claude Code, Codex, opencode, …) working in this
repository. `CLAUDE.md` points here.

## Project

Pipo is a desk companion bot: an ESP32-C3 driving a 128x64 mono OLED
(SSD1306/SH1106 over I2C via u8g2), an MPU6050/MPU6500 IMU and a touch
sensor. It is controlled over BLE from the companion app in `pipo/`
(SvelteKit + Tauri: Web Bluetooth on GitHub Pages, desktop, Android).

| Path | What |
|---|---|
| `main/app_main.cpp` | Entry point; main loop calls `Application::tick()` every 33 ms |
| `components/pipo_core/` | All firmware logic (namespace `pipo`, headers in `include/pipo/`) |
| `components/pipo_core/src/command_router.cpp` | Every BLE text command and settings key |
| `components/pipo_core/src/mochi_eyes_engine.cpp` | Face engine: expressions, transitions, effects |
| `face_raster` / `face_shapes` / `face_pose` / `spring` | Engine building blocks: scanline rasteriser with dither fills, parametric eye and mouth shapes, 3D head projection, damped springs |
| `components/pipo_core/src/boards.cpp` | Board profiles (all hardware); `board_custom.cpp` is the user-editable one |
| `pipo/` | Companion app: SvelteKit 5 + Tauri 2. `src/lib/ble.svelte.ts` holds device state, `src/lib/ble-transport.ts` the Web Bluetooth / native / mock transports, `src/lib/components/tabs/` the Face, Moves, Clock and Device tabs |
| `pipo/src/lib/oled-renderer.ts` | TypeScript port of the face engine for the app's live OLED mirror |
| `pipo/src-tauri/` | Rust shell; Android notification forwarding lives under `gen/android` |
| `tools/face_sim/` | Host simulator for the face engine (see below) |
| `API.md` | BLE command reference; keep it in sync with `command_router.cpp` |

## Build

Firmware (ESP-IDF v6.0.2, target esp32c3):

```sh
export IDF_PYTHON_ENV_PATH=$HOME/.espressif/python_env/idf6.0_py3.14_env
source ~/.espressif/v6.0.2/esp-idf/export.sh
idf.py build
```

- `idf.py build` rewrites `sdkconfig` (comments, formatting). Afterwards run
  `git checkout -- sdkconfig` and re-apply only intended changes. Intended
  settings also belong in `sdkconfig.defaults`.
- A build must finish with no compiler warnings.
- **Do not flash** (`idf.py flash`) unless the user explicitly asks; the user
  flashes the board themselves.

Companion app (bun only, never npm/npx):

```sh
cd pipo && bun install
bun run check          # 0 errors today (10 warnings); add no new ones
bun run build:pages    # static site, as CI builds it for GitHub Pages
bun run dev            # browser preview; add ?mock=1 for a fake device
bun run tauri dev      # desktop; bun run tauri android build --apk for Android
```

- `bun install` can rewrite `pipo/bun.lock`; do not commit that unless
  dependencies changed on purpose.
- CI (`.github/workflows/deploy.yml`): every push to `main` runs `bun run
  check`, deploys the site, builds the firmware (ESP-IDF v6.1.1) and the
  Android APK (in `mobiledevops/android-sdk-image`), then tags the commit and
  publishes a GitHub Release with the APK and firmware. The version is the
  latest `vX.Y.Z` tag plus one patch, or `pipo/package.json` if that is
  higher, so bump `package.json` for a minor or major release. Pushing a
  `v*` tag by hand builds and releases that version.

## Face simulator (`tools/face_sim/`)

The engine compiles on the host against a framebuffer backend, so face work
can be checked without hardware. The simulator is deterministic (fixed seed,
33 ms ticks).

```sh
tools/face_sim/regress.sh check   # pixel diff of every scenario vs the baseline
tools/face_sim/regress.sh save    # accept the current frames as the new baseline
tools/face_sim/render_all.sh      # GIFs + contact sheets into tools/face_sim/out/
tools/face_sim/size.sh            # linked flash/RAM size of the engine (after idf.py build)
```

- Scenarios: `tour`, `gaze`, `fx`, `trio`, `mouths`, `sleep`, `gallery`,
  `pick:<expr>[=<mouth>],...`, `morph:<from>,<to>`, `ftime`, `bench`.
  Run one with `build/face_sim/face_sim <scenario> out.bin [depth] [style] [edges]`,
  then `render.py out.bin out [--labeled]`.
- `ui_sim boot|sleep|menu|clock out.bin` renders the boot, sleep, menu and clock screens
  (`ui_screens.cpp`); render with `render.py` like the face scenarios.
- `eye_lab` renders eye/mouth parameter sets straight through `face_shapes`
  for tuning shapes (see the header comment in `eye_lab.cpp`).
- A refactor must report "same" for every regression case. For intended
  visual changes, check that only the expected cases differ, review the
  frames, then `save`.
- `tools/face_sim/out/` is git-ignored.

## Engine notes

- The ESP32-C3 has no FPU; battery boards run at 80 MHz (160 MHz on USB,
  see `has_battery`), so budget for 80 MHz. Floats are soft-float. Keep
  per-frame trig and sqrt to a minimum, and prefer tables and integer maths
  in hot loops.
- The main task stack is 8 KB. Avoid large stack arrays in the engine.
- BLE writes are queued and run on the main loop (`Application::run_queued_commands`),
  so the engine is only touched from one task. Keep it that way.
- Expression changes are batched: setters record a pending target, and the
  transition director starts one transition on the next `update()`.
- Eye presets live in the `kExpr` table (design space: 40 = full eye).
  Effects (uwu, xd, knocked, cry) swap in hidden presets via `shownPreset()`.
- The app's mirror (`pipo/src/lib/oled-renderer.ts`) re-implements the
  engine in TypeScript. When an engine change alters what the face looks
  like (presets, shapes, transitions, effects), update the mirror too, or
  say that it now differs.

## Conventions

- C++17, `#pragma once`, Google-ish style, snake_case public API on the
  engine (older camelCase names are kept for compatibility).
- Comments explain why, not what.
- Board hardware (panel, pins, touch, power rail, buzzer, battery) lives in
  board profiles in `src/boards.cpp` (`BoardConfig` fields in
  `include/pipo/config.hpp`). A device claims its board id once (NVS
  `board`, see `boards.hpp`) and keeps it across OTA, so every firmware must
  keep every existing profile and never renumber a `BoardId`. `pipo-v1` is
  the default board; `src/board_custom.cpp` is the user-editable `custom`
  profile (steps in README, "Board profiles & custom hardware"). BLE reports
  hardware read-only (`hw:status`, sync `hardware.props`) and must never
  change it.
- New commands or settings need: `command_router.cpp`, the NVS load in
  `application.cpp` if persisted, the sync JSON, `API.md`, and the app
  (`pipo/src/lib/ble.svelte.ts`, the mock in `ble-transport.ts`, and the
  relevant tab in `pipo/src/lib/components/tabs/`).
- Commit messages are semantic (`feat:`, `fix:`, `perf:`, `chore:`).
  **Do not add AI co-author or attribution lines.**
- Only commit or push when asked. Never commit `components/pipo_core/src/tt.txt`
  (a private notes file) or `.cache/`.
