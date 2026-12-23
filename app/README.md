# `app` — Voxel executable (`voxel.exe`)

Blood executable that drives the `gpu` shim: window/device creation, world loading + meshing,
the render loop, and from M5 the **Quick mode** UI shell over the live world. `main` provides
`std.sys.SystemEnv`, `std.sys.SystemFs`, `std.sys.SystemStdio`, `std.sys.Clock.Live`,
`std.mem.Arena`, `std.tasks.PoolTasks`, and `gpu.Vx` and calls `run()`.

## Files

| File | Contents |
|---|---|
| `package.blood` | Deps: `gpu` (`allow_ffi`), `anvil`, `mcdata`, `mesh`, `scene`. Entry `app.main`. |
| `app.blood` | CLI flags, DXGI adapter list, window/device creation, world loading (chunks → registry → bake → mesh → upload), the render loop (shadow → sky/world → translucent → UI), title bar, load report, summary, exit codes. |
| `theme.blood` | Design tokens from `docs/ui-drafts.md` ("Colors — dark and light themes"): `Theme.dark()` / `Theme.light()` / `theme_for(name)`, RGBA8 packing helpers (`rgba`, `rgb`, `with_alpha`), `clamp01`, `lerpf`. |
| `ui.blood` | 2D primitives over `gpu.UiBatch` (rects, rounded rects via CPU triangle fans, circles, panels, outlines, text helpers) and the Voxel widgets: `chip`, `primary_button`, `plain_text_toggle`, `slider`, plus `Rect` + `hit(rect, x, y)`. |
| `quick_mode.blood` | Quick mode state, layout, interaction and drawing: light rigs (`time_rig`, `look_rig`, `rig_to_params`), preset/recipe/filter/aspect cycles, orbit camera helpers, `QuickState`, `QuickLayout.compute`, `QuickState.on_event`, `QuickState.tick`, `draw_quick`. |
| `app_tests.blood` | 16 pure-logic tests (tokens, hit testing, time→sun arc, time/preset rigs incl. HDR post/cloud/moon/star values, `SceneParams` mapping, clock formatting, slider mapping, aspect + frame-guide geometry, orbit drag / zoom clamps, recipe/filter cycles, `QuickState` transitions). |

## Flags

```
voxel [--world <folder>] [--jar <path>] [--radius N] [--demo mesh|gradient]
      [--adapter N] [--w N] [--h N] [--frames N] [--tearing] [--help]
      [--theme dark|light] [--aspect 16:9|1:1] [--preset ID] [--elev DEG]
```

- `--world DIR` — render a Minecraft Java world around the player/spawn (the only mode with the
  Quick mode UI shell). `--jar`, `--radius` (0..8, default 4) as before.
- `--demo mesh|gradient` — demo modes, unchanged (no UI drawn; mesh demo renders through the
  HDR/post chain).
- `--theme dark|light` — Quick mode tokens (default dark).
- `--aspect 16:9|1:1` — initial output frame; `1:1` shows the square gallery frame guide.
- `--preset ID` — initial look: `golden_hour` (default), `clean_daylight`, `blue_hour`,
  `starry_night` (ids or labels, case-insensitive).
- `--elev DEG` — initial orbit camera elevation in degrees, −5..85 (default 38; low values like
  `10`/`12` show the sky above the terrain for sky/night captures).
- `--frames N`, `--w N`, `--h N`, `--adapter N`, `--tearing`, `--help` as before. `--frames N`
  still renders the UI each frame and exits with code 0; ESC / `WM_CLOSE` exit; the title bar
  refreshes ~2×/s (`Voxel · <short adapter> · <fps> fps`).

## Quick mode (world mode)

Layout follows `docs/ui-drafts.md` "Draft 1 — Quick mode", scaled to the live client size
(read from `Resize` events / `App.stats()`):

- **Top bar (48 px, surface1 + bottom hairline):** 20 px amber mark (rounded tile + dark cut-out
  + amber core), "Voxel" wordmark (15 px semibold), world chip "Christmas Island ▾" (quiet
  chip), look chip (active accent hairline; click cycles Golden Hour → Clean Daylight → Blue
  Hour → Starry Night → …), plain-text `Quick` (text1 medium) / `Studio` (text3), amber
  `Render 4K` primary button (hover `accent_hover`, press flash `accent_pressed`), `⋯`
  overflow glyph.
- **Canvas chips (over the viewport, 28 px tall, radius 6, surface2 @ 90% alpha):** top-left
  `Orbit · 35 mm · f/4`, top-right `Find a shot`.
- **Frame guide:** only for `1:1` — the canvas outside the centered square crop (the square sits
  between the top bar and the dock band) is dimmed with black 55%, a 1 px white 59% hairline is
  inset 3% inside the square (gallery border), and "credits" / "logo" placeholders sit
  bottom-left / bottom-right inside the square.
- **Bottom dock (44 px tall, centered, bottom edge 56 px above the window bottom = 28 px above
  the status bar, surface1, 1 px hairline, radius 14, no shadow):** recipe chip (label cycles
  Diorama Card → Cinematic Vista → Close-up Portrait → Night Hub Poster → Snow Postcard → Ocean
  View → Vertical Story), `Light` label + slider (124 px track, 4 px track, accent fill, 12 px
  knob) + `HH:MM` readout, filter chip (Natural → Golden Warm → Portrait 400), aspect chip
  (`16:9 ▾` ↔ `1:1 ▾`, active accent hairline when 1:1), `+ Effect`, `Logo`.
- **Status bar (28 px, surface1 + top hairline):** left `<short adapter>    <client w> ×
  <client h>    <fps> fps` built from the real adapter name, client size and the measured
  frame rate (~0.5 s window, rounded); right `Auto quality: High`.

### Interactions

- **RMB drag** — orbit camera with relative mouse capture (`App.set_mouse_capture(true)` on
  right-button down, `App.mouse_delta()` each frame: dx → azimuth `- dx*0.0045` rad, dy →
  elevation `- dy*0.25°` clamped −5°..85°, distance unchanged; release / focus loss restores
  cursor and ends capture). Initial camera: azimuth 0.72 rad, elevation 38°, distance 40 blocks
  around the world pivot (the M4 Golden Hour framing, static — no auto-orbit).
- **Wheel** — zoom: distance `- (delta/120)*3.5`, clamped 12..120 blocks.
- **Light slider** — press/drag maps mouse x to 0..24 h, switches lighting to `time_rig(t)`
  (day arc 58° at noon, night dip −32° at midnight; warm low sun → white noon → dim blue
  moonlit night) and updates the world live every frame. The look chip label becomes
  `Custom ▾` while a dragged time is active; clicking the look chip returns to preset lighting
  and moves the slider/readout to that preset's `time_hours` from `scene.builtin_presets()`.
- **Look chip** — cycles presets and maps each to a `SceneParams` rig: Golden Hour (existing
  `gpu.golden_hour_sun_dir()` values, clouds 0.35, bloom 0.22 @ threshold 1.0, saturation
  1.05, contrast 1.04, warmth 0.03, vignette 0.08), Clean Daylight (noon preset, clouds 0.30,
  bloom 0.15 @ 1.10, subtle grade), Blue Hour (low warm rim, cool twilight sky/fog, exposure
  0.78, ambient 1.25, clouds 0.45, bloom 0.20 @ 0.95, slight moon 0.35 + stars 0.35), Starry
  Night (sun below the horizon so the sky shows stars, moon on at ~6° elevation up-left of the
  default view, stars 1.0, clouds 0.12, bloom 0.25 @ 0.95, vignette 0.15, dim blue
  ambient-only night, exposure 1.10, ambient 1.65, no key shadow). The Light slider
  (`time_rig`) interpolates the sun/sky/fog colours and turns moon/stars on at night while
  keeping the cloud cover/speed, bloom and grade fixed.
- **Recipe / filter chips** — cycle labels (recipes and filters are labels only in this shell).
- **Aspect chip** — toggles 16:9 ↔ 1:1, showing/hiding the frame guide live.
- **Render 4K** — press flash only (no output yet). **Quick / Studio** — display state only
  (Studio shows as inactive text3; hover lightens it). **World chip / Find a shot / + Effect /
  Logo / ⋯ / Orbit chip** — hover affordance only, no popovers yet.
- All chips lighten on hover (`hover` fill, text1); primary button hover is `accent_hover`;
  slider knob grows slightly on hover/drag.

### Quick mode visuals / known gaps

- No popovers/menus, no Studio workspace, no recipe thumbnails, no real export (Render 4K is a
  flash), no effect/logo layers, no icon set beyond the mark and typographic glyphs.
- No scissor/clipping in the UI batch: everything is placed to stay on screen; very narrow
  windows clamp the dock width and controls may overlap instead of scrolling.
- Physical pixels only (no DPI scaling of the UI); font falls back Geist → Segoe UI Variable
  Text → Segoe UI with Segoe UI / Segoe UI Symbol for symbols (`▾ ⋯ × ·`).
- `--frames N` with world mode is the smoke path (`captures\m5-ui.png`,
  `captures\m5-ui-1x1.png`, `captures\m5-water.png`, `captures\m5-sky.png` and
  `captures\m5-night.png` were captured from a 1280×760 outer window → 1264×721 client).
- Water reflections are analytic sky only (no SSR/planar reflections), clouds are a single
  procedural fbm deck, and the post chain is bloom + ACES + a simple grade (no TAA/DOF/grain).
