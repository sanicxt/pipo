# Pipo: UI design

A warm, chunky companion UI. Cream paper, white rounded cards, one deep plum hero per screen, and lime for the
main action. The plum Face hero is Pipo itself: the gold robot whose screen is the live, touchable face.

## Mascot

Pipo is a gold cube-headed robot whose screen shows Pipo's real face: pink pixels on a navy screen, drawn with
the face engine's own eye and mouth geometry (`faceSvgPath()` in `oled-renderer.ts`). The mascot is never drawn
with made-up eyes.

- The Face hero *is* the mascot: `OledMirror` with `bot` wraps the live, touchable screen in the gold head and ears.
  The phone's top strip uses the same screen colours.
- `PipoBot.svelte` draws the static robot. `variant="head"` (disconnected screen, Device footer),
  `variant="screen"` (mood tiles, expression picker, reaction cards) and `variant="full"` (whole robot).
  `expression` picks the engine preset and a matching mouth; eyes blink unless the face is already closed.
- `static/logo.svg`, `favicon.*`, `assets/logo.png` and the app icons are the head with the neutral face, generated
  from the same geometry. App icons: head on a plum rounded square, `bunx tauri icon <1024px png>`; Android adaptive
  background `#3F2129`.

## Palette & themes

| Token | Light | Dark | Role |
|---|---|---|---|
| `paper` | `#F1E8D9` | `#170E11` | App background |
| `card` | `#FFFDF9` | `#24181C` | Cards, rows, sheets, floating nav |
| `subtle` | `#F4ECE0` | `#2F2226` | Inset cards, small pill buttons, inputs |
| `ink` | `#2B171B` | `#FBF4EC` | Primary text |
| `ink-muted` | `#76625D` | `#B9A6A0` | Secondary text |
| `plum` | `#3F2129` | `#4A2833` | Hero cards, active nav tab, active segment |
| `lime` | `#D4F24C` | same | Primary buttons, "in sync" badges, check marks |
| `tangerine` | `#FF8A3D` | same | Occasional warm highlight |
| `butter` / `blossom` / `mint` / `sky` | `#FFC46B` / `#CDB9F6` / `#BCE5C9` / `#B5D4FA` | same | Tab accents: Face / Moves / Clock / Device. Icon circles, selected chips, sliders |
| `err` | `#C8373C` | lighter | Errors and destructive actions |

- Solid pastel and lime fills always use dark text (`#2B171B`) in both themes.
- Cards are borderless with a soft plum-tinted shadow. Radii: card 28, tile 24, input 16, sheet 32.
- Inside sheets, `Card` switches to `inset` via context so nested cards don't double up shadows.

## Typography

- **UI sans:** "M PLUS Rounded 1c" (300–800), sentence case.
- Scale: `.type-display` (44 px / 800, the hero mood and big stats), `.type-hero`, `.type-title`, `.type-section`
  (section headings outside cards), `.type-body`, `.type-small`, `.type-label`.
- The `.type-*` classes live in `@layer components`, so Tailwind utilities (`font-bold`, `text-[13px]`) override them.
- **Tabular numbers:** `.type-numeric-xl` / `.type-numeric` ("YouTube Marquee" when present, else Roboto Flex).

## Components

- **Header:** logo, a title and the device name, then stat badge pills (battery or USB, disconnect). The title is a
  time-of-day greeting on Face and on desktop, and the tab name on other phone tabs; there is no second page title.
- **Sections:** every section is a `type-section` heading flush with the card edge, then one card. `Card label=…`
  renders that heading outside the card on pages and as a small label inside sheets.
- **Spacing:** 20 px page gutter, 20 px padding inside cards, tiles and rows, 24 px between sections.
- **Choice sets** are equal-width grids or segmented tracks, never wrapping chip rows: moods (3 columns), quick actions
  and mouth shapes (5 columns), mouth animations (3), auto-sleep presets (segmented), hardware status (3).
- **`TabBar`** (phone): floating white pill at the bottom; the active tab is a plum pill with icon and label, the rest
  are icons.
- **`PillButton`**: primary is lime with a dark arrow dot; on pastel surfaces primary turns dark. Secondary is white,
  subtle is beige.
- **`SettingsGroup` / `SettingsRow`**: white rounded groups of 64 px rows with solid accent icon circles.
- **`SegmentedControl`**: active segment is plum for every accent.
- **`Chip`**: only for filters (picker categories) and eye presets in sheets.
- **Bento tiles**: two-up tiles for the most-checked facts (Device: battery and firmware; Moves: reactions).
- **`StatusBanner`, `Toast`, `Sheet`**: unchanged roles; the toast sits above the floating nav on phones.

## Icons

- Tab icons are custom (`TabIcon.svelte`), drawn in the mascot's style: Pipo's head (Face), a shaken body (Moves),
  an alarm clock (Clock), slider knobs (Device). The active icon fills in.
- Other icons are lucide at one weight, `strokeWidth={2.2}`.

## Motion

- Motion settings in `app.css`: `--pipo-ease-spring` for things that land (pills, knobs, presses) and
  `--pipo-ease-out` for things that arrive. Svelte transitions live in `src/lib/motion.ts` (`rise`, `pop`,
  `stagger`).
- Presses spring back (`.pipo-pressable`). Segmented controls, the desktop top nav and toggles slide one pill rather
  than repainting. The phone tab bar grows the active label open.
- Tab content settles in on switch (`.pipo-tab-in`), mood tiles and reaction cards stagger in, the hero's mood name
  rolls in when it changes, new activity entries slide in while older ones glide down, and toasts pop.
- A reaction card bounces with a ring (`.pipo-bump`) when Pipo reports that gesture.
- Everything respects `prefers-reduced-motion`: CSS durations collapse globally, and `motion.ts` helpers return
  instant transitions.

## Screens

- **Connect:** plum card with the sleepy robot head, "Let's find Pipo." and a lime "Find Pipo" button.
- **Face:** plum hero with the robot (live screen, mood in display type, gesture hint, Blink / All faces) → Moods
  tiles → Quick actions → Mouth (shape grid, Animate) → Idle motion → Activity. On phones a slim strip sticks to the
  top once the hero scrolls away.
- **Moves:** Reactions (2×2, tap for a face grid and calibration) → Detection → Sensitivity (Calm / Balanced / Eager,
  with a Fine-tune panel for the raw sliders) → Timing (show reaction for, rest between) → Touch (hold to wake or
  sleep, moved here from Device) → Gesture log. Every preset bar adds the current value when it isn't a preset.
- **Clock / Device:** a sticky mirror strip, then content. Clock's time card is
  plum with a lime or butter drift badge. Auto-sleep is one set of preset chips.
