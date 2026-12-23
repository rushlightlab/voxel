# Voxel UI — ASCII rough drafts (v0.1)

Status: rough direction for discussion, not final visuals. The final UI goes through the design pass in
[PLAN.md](PLAN.md) §9.3: designed in code, rendered at 1600×900, compared against the `product-design-rules`
references and checked control-by-control before it ships.

**How to read the drafts**

- Everything is inside a 1600 × 900 (16:9) window. `[ text ]` is a control or chip, `▸` marks the selected item,
  `⋯` is the overflow menu, and `✕` closes a popover.
- The viewport is drawn as a labelled box with the **frame guide** (the 1:1 crop with gallery border, credits and
  logo placeholders). In the real app the rendered world fills the viewport.
- In the Studio drafts the left rail is lettered `W L C F O R S` = World, Look, Camera, Finishing, Overlay, Render,
  Settings (placeholders for the final custom icons). Layer-type letters in the Finishing stack: `F` filter,
  `A` adjustment, `L` HDR light/effect, `S` spark/FX emitter, `O` overlay; `◉` on the active row is the visibility
  toggle.

## Direction in one paragraph

A dark, quiet, professional tool where **the image is the hero and the chrome gets out of the way**. Neutral
charcoal surfaces (no tinted purple/blue greys), one restrained amber accent that only marks the primary action,
active dots and focus rings, flat borderless controls separated by spacing and hairlines — not strokes around
everything. Quick mode is a viewport, a slim top bar, two chips on the canvas, and one anchored dock; Studio mode
is the familiar pro layout (compact icon rail + panel + canvas + inspector) with the same tokens. The thing that
makes it feel "Voxel" is not decoration — it is the live frame guide, the recipe thumbnails rendered from the
user's own world, and the finishing stack that behaves like layers in Figma.

## Design tokens (proposed)

| Token | Value |
|---|---|
| Surfaces | app `#0c0c0c` · panel `#141414` · raised/hover `#1c1c1c` · selected `#262626` (dark-mode hover/selected go **lighter**, never darker) |
| Hairlines | `rgba(255,255,255,0.07)`, only at panel edges and major group breaks; never around buttons, chips or rows |
| Text | primary `#ededed` · secondary `#9c9c9c` · tertiary `#6f6f6f`; neutral greys, no blue cast |
| Accent | amber `#e6a23c` — Render action, active dot, focus ring, active card hairline. Nothing else |
| Type | **Switzer** (open-source variable, Fontshare — confirm licence before bundling) with tabular numerals for values; fallback Segoe UI Variable. One family, three weights (400 / 500 / 600). UI 13 px, secondary/labels 12 px, section headers 15 px semibold. No all-caps, no decorative mono |
| Spacing | 4 · 8 · 12 · 16 · 24 px. Panel padding 12 px; row heights: top bar 48, panel row 30, inspector row 28, status bar 28, buttons 32 |
| Radii | controls 6 px · popovers 10 px · dock 14 px (outer = inner + inset, concentric) |
| Icons | custom set on a 20 px grid, 1.6 px stroke, rounded joins; no generic Lucide/Phosphor/Heroicons defaults, no paperclips or sparkle clichés; `+` means add |
| Shadows | none on bars, docks and popovers; elevation comes from surface lightness + one faint hairline. One soft shadow only under modal palettes |

## Draft 1 — Quick mode (the default screen)

```
┌────────────────────────────────────────────────────────────────────────────────────────────────────┐
│ ◆ Voxel    Winter Wonderland ▾                           ▸Quick   Studio        [ Render 4K ]    ⋯ │
├────────────────────────────────────────────────────────────────────────────────────────────────────┤
│  ▸ [ Orbit · 35 mm · f/4 ]                                                        [ Find a shot ]  │
│                             ┌──────────────────────────────────────────┐                           │
│                             │                                          │                           │
│                             │                                          │                           │
│                             │                                          │                           │
│                             │                                          │                           │
│                             │    rendered world fills the viewport     │                           │
│                             │ 1:1 frame · Gallery border · credits on  │                           │
│                             │                                          │                           │
│                             │                                          │                           │
│                             │                                          │                           │
│                             │  credits                           logo  │                           │
│                             │                                          │                           │
│                             └──────────────────────────────────────────┘                           │
│                                                                                                    │
│   ┌──────────────────────────────────────────────────────────────────────────────────────────────┐ │
│   │ [ Diorama Card ▾ ]   Light 17:20 ━━●━━   [ Natural ▾ ]   [ 1:1 ▾ ]   [ + Effect ]   [ Logo ] │ │
│   └──────────────────────────────────────────────────────────────────────────────────────────────┘ │
│                                                                                                    │
├────────────────────────────────────────────────────────────────────────────────────────────────────┤
│ RTX 3060 Laptop    2560 × 1440    74 fps    1.6 GB VRAM                       Auto quality: High   │
└────────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**What is where**

- **Top bar (48 px):** small mark + wordmark (mark around 20 px, never a giant logo), world chip (switch / recent),
  the `Quick / Studio` switch as plain text (active is white, inactive grey — no pill, no numbers), the primary
  `Render 4K` action (the one place the charcoal "portfolio" button finish is used), overflow.
- **Canvas chips:** top-left is the camera state (`Orbit · 35 mm · f/4`) — click opens mode + lens popover;
  top-right is `Find a shot` (the auto scout). Both are quiet chips on the viewport, nothing else floats over the
  image.
- **Frame guide:** the 1:1 crop with the gallery hairline, dimmed surroundings and credits/logo placeholders — it
  updates live as aspect or template changes, and is never baked into the lighting.
- **Bottom dock (anchored, centered, ~80 px above the status bar):** one flat surface, hairline stroke, radius 14,
  no drop shadow. Six controls, all popovers so the dock never grows: `Diorama Card` (recipes), `Light 17:20`
  (drag the sun), `Natural` (camera filter), `1:1` (aspect + frame template + credits), `+ Effect` (sparks, orbs,
  lens flare, light leak, star sparkle, film grain, vignette), `Logo` (watermark layers).
- **Status bar (28 px):** adapter, resolution, fps, VRAM on the left; auto-tuned quality on the right. No clutter.

### Detail A — Style (Recipe) picker

Opens upward from the dock. Cards are **live thumbnails of the current view rendered under each recipe** (not
stock art), name + one-line framing underneath. Hover previews on the canvas; click commits; `Esc` reverts.
`Featured / Classics / My presets` are plain text tabs with an underline (no segmented pill, no counts).

```
┌──────────────────────────────────────────────────────────────────────┐
│  Style                                                            ✕  │
│                                                                      │
│  Suggested for this world    Snow Spires                             │
│                                                                      │
│   ┌──────────────────┐  ┌──────────────────┐  ┌──────────────────┐   │
│   │    live thumb    │  │    live thumb    │  │    live thumb    │   │
│   │                  │  │                  │  │                  │   │
│   └──────────────────┘  └──────────────────┘  └──────────────────┘   │
│   Diorama Card        Cinematic Vista     Close-up Portrait          │
│   1:1 · Gallery       2.39:1 · Letterbox  4:5 · Clean                │
│                                                                      │
│   ┌──────────────────┐  ┌──────────────────┐  ┌──────────────────┐   │
│   │    live thumb    │  │    live thumb    │  │    live thumb    │   │
│   │                  │  │                  │  │                  │   │
│   └──────────────────┘  └──────────────────┘  └──────────────────┘   │
│   Night Hub Poster    Snow Postcard       Ocean View                 │
│   16:9 · Clean        3:2 · Clean         16:9 · Clean               │
│                                                                      │
│  Featured   Classics   My presets                                    │
│  ────────                                                            │
└──────────────────────────────────────────────────────────────────────┘
```

### Detail B — Add layer palette (Finishing)

`+ Effect` in Quick mode and `+` in Studio → Finishing open the same searchable palette: a dark modal with a
search field, grouped rows (name + three or four words), arrow keys + Enter. No grid of icons, no helper essays.

```
┌────────────────────────────────────────────────────────────────┐
│  Search   Add filter or effect…                             ✕  │
├────────────────────────────────────────────────────────────────┤
│  Filters                                                       │
│    Portrait 400             warm daylight film                 │
│    Tungsten 800             cool shadows, red halation         │
│    Vivid                    saturated greens and blues         │
│    Mono Classic             black and white                    │
│                                                                │
│  Adjustments                                                   │
│    Curves                   RGB and per-channel                │
│    Color mixer              hue · saturation · luminance       │
│    Split toning             shadow and highlight tint          │
│                                                                │
│  Light effects                                                 │
│    Halation                 red-orange highlight halo          │
│    Pro-Mist                 soft highlight diffusion           │
│    Lens flare               ghosts and streaks                 │
│    Star filter              4, 6 or 8 point sparkle            │
│                                                                │
│  Sparks and particles                                          │
│    Sparks — Ember burst     3D emitter, placed in world        │
│    Sparks — Magic sparkle   3D emitter, twinkling              │
│    Floating orbs            drifting bokeh lights              │
│                                                                │
│  Overlays                                                      │
│    Light leak               procedural, screen blend           │
│    Lens dirt                smudges and specks                 │
│    Image…                   your own PNG or JPG                │
└────────────────────────────────────────────────────────────────┘
```

## Draft 2 — Studio mode, Finishing tab

`Quick | Studio` (or `Ctrl+2`) reveals the editor shell: 48 px icon rail, 264 px panel, canvas, 288 px inspector,
28 px status bar. The Finishing tab is the layer stack — same interaction model as layers in Figma: drag rows to
reorder, click to inspect, eye toggle on the active row; parameters live in the inspector on the right.

```
┌────────────────────────────────────────────────────────────────────────────────────────────────────────┐
│ ◆ Voxel    Winter Wonderland ▾    Look: Golden Hour ▾        Quick   ▸Studio        [ Render 4K ]    ⋯ │
├─────┬─────────────────────────┬────────────────────────────────────────┬───────────────────────────────┤
│     │ Finishing            +  │ [ Orbit · 35 mm ]      [ Find a shot ] │ Portrait 400            Reset │
│  W  │                         │  ┌────────────────────────────────────┐│  Camera filter                │
│  L  │▸ F  Portrait 400      ◉ │  │                                    ││  Strength    ━━━━━━━●━━  75%  │
│  C  │  A  Curves              │  │                                    ││                               │
│ ▸F  │  L  Halation            │  │                                    ││  Color                        │
│  O  │  S  Sparks · Ember burst│  │                                    ││  Temperature               +6 │
│  R  │  O  Light leak · Warm   │  │           rendered world           ││  Tint                      +2 │
│     │  A  Vignette            │  │        1:1 frame · Gallery         ││  Contrast                  +8 │
│     │                         │  │                                    ││  Saturation                -4 │
│     │                         │  │                                    ││                               │
│     │                         │  │  credits                     logo  ││  Film                         │
│     │                         │  │                                    ││  Halation    ━━━●━━━━━━   30  │
│     │                         │  └────────────────────────────────────┘│  Grain       ━●━━━━━━━━   12  │
│     │                         │                                        │  Vignette    ━●━━━━━━━━   15  │
│     │                         │                                        │                               │
│     │                         │                                        │  More controls ▾              │
│     │                         │                                        │                               │
│     │                         │                                        │  [ Save preset ]  [ Remove ]  │
│     │                         │                                        │                               │
│     │                         │                                        │                               │
│  S  │                         │                                        │                               │
│     │                         │                                        │                               │
├─────┴─────────────────────────┴────────────────────────────────────────┴───────────────────────────────┤
│ RTX 3060 Laptop    2560 × 1440    74 fps    GPU 9.8 ms    1.6 GB VRAM                    Saved 14:32   │
└────────────────────────────────────────────────────────────────────────────────────────────────────────┘
```

**Notes**

- **Layer rows (30 px):** type letter, name, quiet. Selected row is a raised neutral fill with 6 px radius — no
  outline. Names are human: `Portrait 400`, `Curves`, `Halation`, `Sparks · Ember burst`, `Light leak · Warm`.
- **Inspector:** title + `Reset` on the first line; a one-line type label; the strength slider; then two groups
  (`Color`, `Film`) with only the controls that matter for this filter. Curves, color wheels and other rarely
  needed parameters sit behind `More controls ▾` (progressive disclosure). Bottom actions are quiet text buttons;
  destructive `Remove` is never the loudest thing on screen.
- **When a spark emitter is selected** the inspector swaps to its controls (count, lifetime, speed, gravity,
  streak, colour ramp…) and the canvas shows the placement gizmo — a drop point with a radius ring — instead of
  this filter panel. The layout does not change.
- **Everything else** (Look, Camera, Overlay, Render, Settings) follows the same left-list → right-inspector
  pattern, so there is one thing to learn.

## Draft 3 — Studio mode, Look tab

The same shell, Look tab selected. Left panel lists the look groups (plus the active look preset); the inspector
shows the selected group's essentials. This is where the deep controls live — Quick mode's `Light`, `Natural` and
`1:1` popovers write to exactly these values.

```
┌────────────────────────────────────────────────────────────────────────────────────────────────────────┐
│ ◆ Voxel    Winter Wonderland ▾    Look: Golden Hour ▾        Quick   ▸Studio        [ Render 4K ]    ⋯ │
├─────┬─────────────────────────┬────────────────────────────────────────┬───────────────────────────────┤
│     │ Look                    │ [ Orbit · 35 mm ]      [ Find a shot ] │ Sky & Sun               Reset │
│  W  │ Preset  Golden Hour ▾   │  ┌────────────────────────────────────┐│                               │
│ ▸L  │                         │  │                                    ││  Time          17:20   ▸ play │
│  C  │ ▸ Sky & Sun             │  │                                    ││  00:00 ━━━━━━━●━━━━━ 24:00    │
│  F  │   Backdrop              │  │                                    ││                               │
│  O  │   Clouds & mist         │  │                                    ││  Sun                          │
│  R  │   Particles             │  │           rendered world           ││  Elevation                20° │
│     │   Water                 │  │        1:1 frame · Gallery         ││  Intensity                3.4 │
│     │   Materials             │  │                                    ││  Temperature           4200 K │
│     │   Lighting & shadows    │  │                                    ││  Softness                0.35 │
│     │   Post & grade          │  │  credits                     logo  ││                               │
│     │                         │  │                                    ││  Moon                         │
│     │                         │  └────────────────────────────────────┘│  Intensity                0.2 │
│     │                         │                                        │  Size                    1.0× │
│     │                         │                                        │                               │
│     │                         │                                        │  Sky                          │
│     │                         │                                        │  ▸Clear   Haze   Overcast   … │
│     │                         │                                        │  Haze        ━━━●━━━━━━ 0.30  │
│     │                         │                                        │                               │
│     │                         │                                        │                               │
│  S  │                         │                                        │                               │
│     │                         │                                        │                               │
├─────┴─────────────────────────┴────────────────────────────────────────┴───────────────────────────────┤
│ RTX 3060 Laptop    2560 × 1440    74 fps    GPU 9.8 ms    1.6 GB VRAM                    Saved 14:32   │
└────────────────────────────────────────────────────────────────────────────────────────────────────────┘
```

## Draft 4 — First run (no world open)

Typographic empty state: no marketing copy, no gradient background, no stock illustration. One action
(`Choose a world folder…`, also drag-and-drop anywhere), a real recent world, and one quiet line telling the user
which Minecraft assets were found.

```
┌────────────────────────────────────────────────────────────────────────────────┐
│ ◆ Voxel                                                                        │
│                                                                                │
│                                                                                │
│                             Open a Minecraft world                             │
│                                                                                │
│                           [ Choose a world folder… ]                           │
│                        or drop a world folder anywhere                         │
│                                                                                │
│                                                                                │
│  Recent                                                                        │
│  ┌──────────────────────────────────────────────────────────────────────────┐  │
│  │  Winter Wonderland          1.20.1 · 4,096 × 4,096               Open  → │  │
│  └──────────────────────────────────────────────────────────────────────────┘  │
│                                                                                │
├────────────────────────────────────────────────────────────────────────────────┤
│ Assets   .minecraft found, version 1.20.4                             Change…  │
└────────────────────────────────────────────────────────────────────────────────┘
```

## What we deliberately avoid (from the `avoid/` set)

| Avoided | What we do instead |
|---|---|
| Tinted purple/blue-grey surfaces, saturated backgrounds washing the UI | Neutral charcoal greys only; amber is the single accent and only on action/selection/focus |
| Strokes and shadows on everything; heavy floating drop shadows on bars | Flat, borderless controls; hairlines only at panel boundaries; dock/popovers ride on surface lightness, not shadows |
| Generic segmented pills, numbered tabs, paperclip and sparkle icons | Text-only mode switch, plain text tabs, `+` to add, custom icons where an icon genuinely helps |
| All-caps muted eyebrow labels, decorative mono, emoji | Sentence case everywhere; one type family (Switzer) with tabular numerals; no emoji in chrome |
| Long helper essays floating in the UI | Short labels; explanations live in tooltips and the 3–4 word descriptions in the Add palette |
| Giant logo / huge buttons / rainbow brand colors | ~20 px mark, 32 px buttons, one accent, quiet text buttons for secondary actions |
| Floating, unanchored layouts | Top bar, panels, dock and status bar all anchor to the window; the viewport fills what is left |
| Light-mode hover darker / dark-mode hover darker (confused states) | Dark-mode hover and selected states are lighter than their surface; light mode (if ever added) inverts that |
| AI-slop gradient art / cluttered dashboards | The rendered world and live recipe thumbnails are the only imagery |

## Open questions for the visual design pass

1. Accent: amber `#e6a23c` (warm, film-gold, ties to golden hour) vs. a cool teal. Amber is the current draft.
2. Dock placement: centered over the bottom of the viewport (Figma-like, as drawn) vs. attached to the status bar.
3. Should Quick mode show the frame guide dimming by default, or only once an aspect/frame template is chosen?
4. Light theme: skip for v1 (dark only) or plan the token set now?
