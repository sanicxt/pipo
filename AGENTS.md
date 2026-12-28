# AGENTS.md

Guidance for coding agents (Claude Code, Codex, opencode, …) working in this
repository. `CLAUDE.md` points here.

## Project

Pipo is a desk companion bot: an ESP32-C3 driving a 128x64 mono OLED
(SSD1306/SH1106 over I2C via u8g2), an MPU6050/MPU6500 IMU and a touch
sensor. It is controlled over BLE from the companion app in `pipo/`
(ReactLynx: Web Bluetooth on GitHub Pages, and an Android APK).

| Path | What |
|---|---|
| `main/app_main.cpp` | Entry point; main loop calls `Application::tick()` every 33-66 ms (`frame_interval_ms()`) |
| `components/pipo_core/` | All firmware logic (namespace `pipo`, headers in `include/pipo/`) |
| `components/pipo_core/src/command_router.cpp` | Every BLE text command and settings key |
| `components/pipo_core/src/mochi_eyes_engine.cpp` | Face engine: expressions, transitions, effects |
| `face_raster` / `face_shapes` / `face_pose` / `spring` | Engine building blocks: scanline rasteriser with dither fills, parametric eye and mouth shapes, 3D head projection, damped springs |
| `components/pipo_core/src/boards.cpp` | Board profiles (all hardware); `board_custom.cpp` is the user-editable one |
| `pipo/` | Companion app: ReactLynx + Rspeedy. `src/lib/device.ts` holds device state and commands, `src/lib/transport.ts` the native and mock transports, `src/components/tabs/` the Face, Moves, Clock and Device tabs, `src/native.d.ts` the host contract |
| `pipo/src/lib/oled-renderer.ts` | TypeScript port of the face engine for the app's live OLED mirror |
| `pipo/web/` | Web host: `<lynx-view>` page, Web Bluetooth (`src/web-ble.ts`), PWA manifest and service worker (`public/`) |
| `pipo/android/` | Android host (Kotlin, LynxView): BLE GATT queue, `PipoHost`, notification forwarding |
| `tools/face_sim/` | Host simulator for the face engine (see below) |
| `components/pipo_core/src/gesture_classifier.cpp` | Hardware-free gesture classifier; `gesture_service.cpp` feeds it IMU and touch samples. Host test: `tools/gesture_sim/test.sh` (physics simulator, see below) |
| `API.md` | BLE command reference; keep it in sync with `command_router.cpp` |

## Build

Firmware (ESP-IDF v6.1.1, the same as CI, target esp32c3; installed with EIM):

```sh
source ~/.espressif/tools/activate_idf_v6.1.1.sh
idf.py build
```

- After an ESP-IDF update, `idf.py build` refuses the old build folder
  (different Python env); run `idf.py fullclean` once, also for
  `-B build/leor-legacy`.

- `idf.py build` rewrites `sdkconfig` (comments, formatting). Afterwards run
  `git checkout -- sdkconfig` and re-apply only intended changes. Intended
  settings also belong in `sdkconfig.defaults`. The exception is an ESP-IDF
  version change: then commit the regenerated `sdkconfig` and
  `dependencies.lock` together, after checking that every
  `sdkconfig.defaults` value survived.
- A build must finish with no compiler warnings.
- **Do not flash** (`idf.py flash`) unless the user explicitly asks; the user
  flashes the board themselves.

Companion app (bun only, never npm/npx):

```sh
cd pipo && bun install
bun run check          # TypeScript, app and web host; 0 errors
bun run build          # dist/main.lynx.bundle + dist/main.web.bundle
bun run build:web      # static site in dist-web/, as CI builds it for GitHub Pages
bunx rsbuild preview -c web/rsbuild.config.ts   # http://localhost:3001, add ?mock=1 for a fake device
bun run android        # bundle + debug APK (JDK 21, Android SDK)
```

- Lynx is not a browser: text goes in `<text>`, scrolling needs
  `<scroll-view>`, and native modules may only be called from effects and
  event handlers. The web and Android hosts implement the same contract
  (`src/native.d.ts`); change both when it changes.

- `bun install` can rewrite `pipo/bun.lock`; do not commit that unless
  dependencies changed on purpose.
- Pull requests run `.github/workflows/ci.yml`: type check, gesture
  simulator, firmware build.
- CI (`.github/workflows/deploy.yml`): every push to `main` runs `bun run
  check`, deploys the site, builds the firmware (ESP-IDF v6.1.1) and the
  Android APK (Gradle in `mobiledevops/android-sdk-image`), then tags the commit and
  publishes a GitHub Release with the APK and the firmware as `-ota.bin`
  (app image), `-full.bin` (merged, flash at 0x0) and a zip of the parts. The version is the
  latest `vX.Y.Z` tag plus one patch, or `pipo/package.json` if that is
  higher, so bump `package.json` for a minor or major release. Pushing a
  `v*` tag by hand builds and releases that version. CI writes the version
  to `version.txt` before the firmware build, so ESP-IDF stamps it into the
  app image; Pipo reports it as `fw` in the sync JSON and `ver`, and the app's
  update checker (`pipo/src/lib/updates.ts`) compares it with the latest
  release. Local builds report `git describe`. The Pages site also carries
  the matching `firmware/pipo-esp32c3-ota.bin` for the web app's updater.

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
  `acts` (every look playing its act),
  `pick:<expr>[=<mouth>],...`, `morph:<from>,<to>`, `ftime`, `bench`.
  Run one with `build/face_sim/face_sim <scenario> out.bin [depth] [style] [edges]`,
  then `render.py out.bin out [--labeled]`.
- `ui_sim boot|sleep|menu|clock|notify|misc out.bin` renders the boot, sleep, menu, clock and
  notification screens, and with `misc` the update, head-tap, practice and low-power ones (`ui_screens.cpp`); render with `render.py` like the face scenarios.
- `eye_lab` renders eye/mouth parameter sets straight through `face_shapes`
  for tuning shapes (see the header comment in `eye_lab.cpp`).
- A refactor must report "same" for every regression case. For intended
  visual changes, check that only the expected cases differ, review the
  frames, then `save`.
- `tools/face_sim/out/` is git-ignored.

## Gesture simulator (`tools/gesture_sim/`)

`test.sh` builds and runs `gesture_mc`, a Monte Carlo test of the real
classifier on simulated physics: a rigid Pipo on four feet standing on a
desk, a mat or a bouncy bed (each with its own spring and damping), hands
that grip, lift, slide and tremble, a fingertip that also drives the touch
sensor, knuckle knocks, and the IMU as the firmware sees it (DLPF, bias,
scale error, noise, clipping, mount calibration, 200 Hz FIFO read once per
frame). Each scenario runs many times with random people, surfaces and
sensors and the report is a confusion matrix per surface. The full suite
exits non-zero below its targets (95% overall, 88% per gesture, at most 1%
false or repeated recognitions).

```sh
tools/gesture_sim/test.sh                 # full suite (~20 s)
tools/gesture_sim/test.sh -n 10 -o pat -v # 10 runs of scenarios matching "pat", print misses
build/gesture_sim/gesture_mc --trace pickup desk 3 out.csv   # dump one run's samples
DUMP_WINDOWS=1 build/gesture_sim/gesture_mc -o knock           # features of every window
```

- `sim_world.hpp` is the physics, `sim_device.hpp` the sensor, touch module
  and `GestureService` emulation, `gesture_mc.cpp` the scenarios.
- Add a scenario for a misfire before tuning, and check the whole suite
  after: thresholds trade one gesture against another.
- The driver's Mahony filter lives in `include/pipo/mahony_filter.hpp` so
  the simulator runs the same code.

## Engine notes

- The ESP32-C3 has no FPU; battery boards run at 80 MHz (160 MHz on USB,
  see `has_battery`), so budget for 80 MHz. Floats are soft-float. Keep
  per-frame trig and sqrt to a minimum, and prefer tables and integer maths
  in hot loops.
- The main task stack is 8 KB. Avoid large stack arrays in the engine.
- BLE writes are queued and run on the main loop (`Application::run_queued_commands`),
  so the engine is only touched from one task. Keep it that way.
  Worker tasks (Wi-Fi) hand their results over the same way, through
  `WifiTimeSyncService::set_poster`; don't call services from them.
- Command values are untrusted: parse floats with `parse_float`, clamp in the
  setter (NVS values go through it too) and save what the getter returns.
  Take names and message text from `original`, not the lowercased `cmd`.
- Expression changes are batched: setters record a pending target, and the
  transition director starts one transition on the next `update()`.
- What each expression looks like lives in `face_looks.cpp`: `kLooks` (eyes,
  eyebrows, cheeks, mouth, symbol, act; design space: 40 = full eye) and the
  `k*Keys` acts, small keyframe loops (hop, eye roll, doze) that cost under
  200 bytes each. Prefer a new look or act over new drawing code. Effects
  (uwu, love, curious, ...) swap in the looks after `EXPR_COUNT` via
  `shownPreset()`. After changing a table run
  `python3 tools/face_sim/gen_looks_ts.py`, which writes the app's copy.
- Eye styles (`kStyles`: bubble, robo, bean) reshape every look and set its
  springs, blinks and idle/happy acts. There are no size settings: change
  or add a style (append only, the index is stored in NVS `eye_style`) and
  check `acts` with each one (`face_sim acts out.bin 60 0 1 <style>`).
- The other screens (`ui_screens.cpp`) draw the same looks small with
  `draw_little_face`, so Pipo is one character everywhere.
- The app's mirror (`pipo/src/lib/oled-renderer.ts`) re-implements the
  drawing in TypeScript; its tables are generated. When an engine change alters what the face looks
  like (shapes, symbols, transitions, effects), update the mirror too, or
  say that it now differs.

## Power, battery and OTA notes

- Battery boards brown out easily (small cells, tiny regulators). Keep radio
  bursts low: Wi-Fi is capped at 8.5 dBm (`kWifiTxPowerQdbm`) and BLE runs at
  0 dBm on battery (`set_low_power_radio`). Don't raise either without a
  reason; `hw:status` `reset` reports `brownout` when it goes wrong.
- After a brownout reset on battery, `Application::start` sleeps until a
  touch instead of starting BLE again (the restart-loop guard).
- Idle saving lives in `Application::update_power_saving`: dim after 2 min,
  a quiet BLE link after 20 s without app commands (`set_link_quiet`), and
  the frame interval (`frame_interval_ms`, read by `app_main`): 33 ms while
  anything moves (`MochiEyesEngine::animating()`, recent activity, a face
  change), 50 ms idle, 66 ms on the clock. Touch is polled once per frame,
  so don't go slower or quick taps get missed. Anything a person does should
  call `note_activity()`. Auto-sleep defaults to 30 min on battery and is
  held off while a phone is connected.
- The gyro is most of the IMU's current, so `MotionGate` switches it off after
  4 s of rest (`set_gyro`) while the accelerometer keeps streaming at 200 Hz;
  duty-cycled modes would miss knocks. The gesture simulator starts most runs
  with the gyro asleep (`--gyro-always` compares). With the screen off the
  IMU dozes (`doze`) and a pickup turns the screen on. `mpu:` tells the state.
- Screen off (`scr_off`, `set:so`) is checked in `Application::tick` before
  the notice overlay: the panel goes to power save (`set_power_save`), the
  IMU dozes and the tick returns early, with BLE left alone.
  `notify:` commands and `clock:sync=` don't call `note_activity()`, so a
  notice lights the screen only while it shows.
- The battery gauge reports 0-4 bars from voltage alone, with hysteresis and
  three-reading confirmation (`battery_service.cpp`). The ADC behind the
  divider is only good to 100-200 mV, so don't bring back a percentage.
- An update request and `wifi:get` need a tap on the head once per
  connection (`Application::update_confirm`), because anyone in range can
  connect. Boards without a touch sensor skip it. Put anything else that
  gives private data away behind the same callback.
- BLE OTA streams writes without response paced by credits (protocol 2,
  `API.md`, "OTA Notes"). esp_nimble_hci drops an incoming ACL packet after
  ~30 ms without a host buffer, so keep the window small
  (`kStreamWindow`) and keep length and size checks in `ota_service.cpp`.
  The app must keep working with protocol-1 firmware (one-byte ack).

## Conventions

- C++17, `#pragma once`, Google-ish style, snake_case public API on the
  engine (older camelCase names are kept for compatibility).
- Comments explain why, not what.
- Board hardware (panel, pins, touch, power rail, buzzer, battery) lives in
  board profiles in `src/boards.cpp` (`BoardConfig` fields in
  `include/pipo/config.hpp`). A device claims its board id once (NVS
  `board`, see `boards.hpp`) and keeps it across OTA, so every firmware must
  keep every existing profile and never renumber a `BoardId`. `pipo-v1` is
  the default board; `leor-legacy` is the original Leor, which a release
  claims on its own when it finds pre-profile Leor settings in NVS
  (`first_boot_board()` in `application.cpp`). `src/board_custom.cpp` is the
  user-editable `custom` profile (steps in README, "Board profiles & custom
  hardware"). `-DPIPO_FIRST_BOOT_BOARD=<BoardId>` picks the first-boot board
  for a USB build. BLE reports
  hardware read-only (`hw:status`, sync `hardware.props`) and must never
  change it.
- New commands or settings need: `command_router.cpp`, the NVS load in
  `application.cpp` if persisted, the sync JSON, `API.md`, and the app
  (`pipo/src/lib/device.ts`, the mock in `transport.ts`, and the relevant
  tab in `pipo/src/components/tabs/`).
- Commit messages are semantic (`feat:`, `fix:`, `perf:`, `chore:`).
  **Do not add AI co-author or attribution lines.**
- Only commit or push when asked. Never commit `components/pipo_core/src/tt.txt`
  (a private notes file) or `.cache/`.
