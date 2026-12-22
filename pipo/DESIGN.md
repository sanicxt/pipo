# Pipo: UI design

A calm, consistent warm-studio companion UI for Pipo (ESP32 + 128×64 OLED). Surfaces stay quiet and neutral
(`Paper` + crisp `Card` + subtle hairlines) so the live black OLED mirror is always the focal point. Each tab owns
one restrained pastel accent for active indicators, sliders, and meaningful character moments.

## Palette & Themes

| Token | Light | Dark | Role |
|---|---|---|---|
| `paper` | `#F7F3EF` | `#171514` | App background |
| `card` | `#FFFFFF` | `#221F1D` | Elevated page cards & sheets |
| `subtle` | `#F0EAE3` | `#2D2926` | Inset cards inside sheets, segmented tracks, icon wells |
| `ink` | `#141210` | `#F5F1EC` | Primary text, active pills |
| `ink-muted` | `#625C56` | `#ADA59C` | Secondary labels & captions (AA contrast) |
| `edge` | `#E3DCD3` | `rgba(245,241,236,0.11)` | Hairline borders & dividers |
| `butter` | `#FFE59A` | `#FFE59A` (soft 15%) | **Face** accent, connect hero card |
| `blossom` | `#FFB5C1` | `#FFB5C1` (soft 15%) | **Moves** accent |
| `mint` | `#B7E1D1` | `#B7E1D1` (soft 15%) | **Clock** accent, active switch `#37A879` |
| `sky` | `#A9D3FF` | `#A9D3FF` (soft 15%) | **Device** accent |
| `err` | `#D93D42` | `#FF787C` | Errors & destructive actions |

- Solid pastel fills always pair with dark text (`#141210`) for AA contrast in both themes.
- Inside sheets, `Card` automatically switches to `inset` (`bg-subtle/70`) via Svelte context (`pipo-in-sheet`) so
  nested cards never require manual borders or create double shadows.
- `PillButton` takes an explicit `accent` matching its tab (`butter`, `blossom`, `mint`, `sky`) and `size="sm" | "md"`.

## Typography

- **UI sans:** `"M PLUS Rounded 1c"` (weights 300, 400, 500, 700), sentence case everywhere.
- **Tabular numbers:** `"YouTube Marquee", "Roboto Flex Variable"` (`wdth` 25, `wght` 600, `tabular-nums`) via
  `.type-numeric-xl` (64px clock readout) and `.type-numeric` (18px unified slider & row values).
- `youtube-marquee.woff2` is git-ignored and loaded only when present (zero 404 errors in release builds).

## Shared Component System

- **`SettingsGroup` / `SettingsRow`**: Grouped 58px rows with optional accent icon wells, value, chevron, or trailing
  `Toggle` (supports rows that both toggle inline and open a detail sheet).
- **`SegmentedControl`**: Single-choice pill selector for every 2–3 option setting (`12h/24h`, `Driver`, `I2C`,
  `Touch mode`, `Buzzer`, `WiFi mode`, `Theme`).
- **`SliderRow`**: Unified label + description + tabular value + themed `Slider` (`h-1.5` track).
- **`StatusBanner`**: Shared inline status/offline/error notice used consistently across sheets and hero states.
- **`Toast`**: Global non-blocking confirmation toast above the phone tab bar / bottom-right on desktop.
- **`Tile` & `Blob`**: Reserved for the expression picker grid, gesture reaction avatars, connect hero, empty states,
  and subtle footer character — never stamped randomly across unrelated settings rows.

## Workflows

- **Connect:** Warm Butter hero card (`Let's find Pipo.`) → `Find Pipo` sheet with clean signal-bar rows &
  last-paired reconnect.
- **Face (`butter`):** Pinned live OLED mirror (phone top / desktop sticky left) + recent chips (`+ All` opens
  `60dvh` picker with category filters keeping the mirror visible) → **1-tap Quick actions** (`Blink`, `Wink left`,
  `Wink right`, `Laugh`, `Cry`) → **Mouth** shapes & animations → **Idle motion** (`Breathing` & `Shuffle moods`
  with inline toggles + tuning sheets) → **Activity**.
- **Moves (`blossom`):** 2×2 **Reactions** cards showing each gesture's mapped expression blob → tap opens picker
  (optimistic update + toast) + guided **Calibrate** flow → **Detection** toggles → **Sensitivity** sliders with
  collapsible **Advanced thresholds** → **Gesture log**.
- **Clock (`mint`):** Mint time hero with live drift badge (`In sync` / `X min off`) + `Sync now` toast → OLED toggle
  & segmented `12-hour / 24-hour` → **Sleep timer** slider + quick presets (`Off`, `15 min`, `30 min`, `60 min`).
- **Device (`sky`):** Grouped rows: **Face and display** (`Eye shape` sheet includes a live mini OLED preview +
  matched presets, `Display`, `Notifications`), **Connection and power** (`Bluetooth and power`, `WiFi`), **System**
  (`Firmware update`, `Hardware` icon+word status pills), and **App** (segmented `Theme`, version).
