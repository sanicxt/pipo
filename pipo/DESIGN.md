# Pipo: UI design

A warm, chunky companion UI. Cream paper, white rounded cards, one deep plum hero per screen, and lime for the
main action. The plum Face hero is Pipo itself: the gold robot whose screen is the live, touchable face.

## Mascot

Pipo is a gold cube-headed robot whose screen shows Pipo's real face: pink pixels on a navy screen, drawn with
the face engine's own eye and mouth geometry (`faceSvgPath()` in `oled-renderer.ts`). The mascot is never drawn
with made-up eyes.

- The Face hero *is* the mascot: `OledMirror` with `bot` wraps the live, touchable screen in the gold head and ears.
  The mirror strip on the other tabs uses the same screen colours.
- `PipoBot.tsx` draws the static robot as one SVG string (`botSvg()` in `src/lib/face-art.ts`). `variant="head"` (disconnected screen, Device footer),
  `variant="screen"` (mood tiles, expression picker, reaction cards) and `variant="full"` (whole robot).
  `expression` picks the engine preset and a matching mouth.
- `web/public/logo.svg`, `favicon.*` and the Android launcher icons are the head with the neutral face, generated
  from the same geometry. The Android adaptive icon keeps the head inside the 66 dp safe zone on a plum gradient layer, with a one-colour layer for themed icons.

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
- The tokens are CSS variables on `.pipo-root` (`src/app.css`). SVG markup can't read them, so `src/theme.ts`
  holds the same palette in JS for icons and the mascot; keep the two in sync.
- Cards are borderless with a soft plum-tinted shadow. Radii: card 28, tile 24, input 16, sheet 32.

## Typography

- **UI sans:** "M PLUS Rounded 1c" (300–800), sentence case.
- Scale: `.t-display` (44 px / 800, the hero mood), `.t-hero`, `.t-title`, `.t-section` (section headings outside
  cards), `.t-body`, `.t-small`, `.t-label`, `.t-tiny`, and `.t-num-xl` for the clock and battery figures.
- The web host loads the font from `@fontsource`; Android uses the system font for now.

## Components

- **Header:** logo, a title and the device name, then stat badge pills (battery or USB, disconnect). The title is a
  time-of-day greeting on Face and the tab name on the other tabs; there is no second page title.
- **Sections:** every section is a `t-section` heading flush with the card edge (`Section` in `ui/kit.tsx`), then
  one card.
- **Spacing:** 20 px page gutter, 20 px padding inside cards, tiles and rows, 24 px between sections.
- **Choice sets** are equal-width grids or segmented tracks, never wrapping chip rows: moods (3 columns), quick actions
  and mouth shapes (5 columns), mouth animations (3), auto-sleep presets (segmented), hardware status (3).
- **`TabBar`**: floating white pill at the bottom; the active tab is a plum pill with icon and label, the rest
  are icons.
- **`PillButton`**: primary is lime with dark text; `light` is cream on plum, secondary is white, subtle is beige,
  danger is red text.
- **`SettingsGroup` / `SettingsRow`**: white rounded groups of 64 px rows with solid accent icon circles.
- **`Segmented`**: active segment is plum for every accent.
- **`Chip`**: only for filters (picker categories) and eye presets in sheets.
- **Bento tiles**: two-up tiles for the most-checked facts (Device: battery and firmware; Moves: reactions).
- **`Banner`, `Toast`, `Sheet`**: the toast sits above the floating nav. Every `Sheet` renders through the single
  `SheetHost` at the app root, so a sheet opened from inside a tab still covers the header and the tab bar.
- **`SliderRow` / `RangeRow`** wrap lynx-ui's Slider. They show the live value while dragging and send the command
  once, on release.
- **`TextField`** wraps Lynx's uncontrolled `<input>`; bump its `seed` to push a value in from outside.

## Icons

- Tab icons are custom SVG strings in `TabBar.tsx`, drawn in the mascot's style: Pipo's head (Face), a shaken body
  (Moves), an alarm clock (Clock), slider knobs (Device).
- Other icons come from `lucide-static` and are drawn by `Icon.tsx`, which bakes the colour and stroke into the SVG.

## Motion

- All motion is CSS keyframes and transitions in `app.css` (`rise`, `pop-in`, `bump`, `sheet-up`/`sheet-down`).
- Presses scale down (`.pressable:active`). The tab bar's active label rises in.
- Tab content settles in on switch (`.tab-in`), reaction cards stagger in, the hero's mood name rolls in when it
  changes (keyed `.rise`), and sheets slide up over a fading backdrop.
- A reaction card bounces (`.bump`) when Pipo reports that gesture.

## Screens

- **Connect:** plum card with the sleepy robot head, "Let's find Pipo." and a lime "Find Pipo" button.
- **Face:** plum hero with the robot (live screen, mood in display type, gesture hint, Blink / All faces) → Moods
  tiles → Quick actions → Mouth (shape grid, Animate) → Idle motion → Activity.
- **Moves:** Reactions (2×2, tap for a face grid and calibration) → Detection → Sensitivity (Calm / Balanced / Eager,
  with a Fine-tune panel for the raw sliders) → Timing (show reaction for, rest between) → Touch (hold to wake or
  sleep, moved here from Device) → Gesture log. Every preset bar adds the current value when it isn't a preset.
- **Moves / Clock / Device:** a mirror strip under the header, then content. Clock's time card is plum with a lime
  or butter drift badge. Auto-sleep is one segmented preset bar.
