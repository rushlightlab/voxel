# `app` — Voxel executable (`voxel.exe`)

Blood executable that drives the `gpu` shim: window/device creation, world loading + meshing,
the render loop, and from M5 the **Quick mode** UI shell over the live world. `main` provides
`std.sys.SystemEnv`, `std.sys.SystemFs`, `std.sys.SystemStdio`, `std.sys.Clock.Live`,
`std.mem.Arena`, `std.tasks.PoolTasks`, and `gpu.Vx` and calls `run()`.

## Files

| File | Contents |
|---|---|
| `package.blood` | Deps: `gpu` (`allow_ffi`), `anvil`, `mcdata`, `mesh`, `scene`, `image` (PNG logo decode + PNG still encode). Entry `app.main`. |
| `app.blood` | CLI flags, DXGI adapter list, window/device creation, world loading (chunks → registry → bake → mesh → upload), the render loop (shadow → sky/world → translucent → UI), still triggers (Render 4K / F9 / `--render`), title bar, load report, summary, exit codes. |
| `theme.blood` | Design tokens from `docs/ui-drafts.md` ("Colors — dark and light themes"): `Theme.dark()` / `Theme.light()` / `theme_for(name)`, RGBA8 packing helpers (`rgba`, `rgb`, `with_alpha`), `clamp01`, `lerpf`. |
| `ui.blood` | 2D primitives over `gpu.UiBatch` (rects, rounded rects via CPU triangle fans, circles, panels, outlines, text helpers) and the Voxel widgets: `chip`, `primary_button`, `plain_text_toggle`, `slider`, plus `Rect` + `hit(rect, x, y)`. |
| `quick_mode.blood` | Quick mode state, layout, interaction and drawing: light rigs (`time_rig`, `look_rig`, `rig_to_params`), preset/recipe/filter/aspect cycles, orbit camera helpers, `QuickState` (incl. `render_requested` + still-save toast), `QuickLayout.compute`, `QuickState.on_event`, `QuickState.tick`, `draw_quick`. |
| `still.blood` | Still composition/export: `StillTemplate` (clean / gallery / cinema), target-size defaults + `--size` parsing, pure `still_layout` (frame crop, dim strips, gallery border inset, credits/logo boxes, letterbox bars, text scale from the 760 px live reference), `still_view_proj` (vertical-FOV-preserving reprojection), output naming (`StillName`, `still_file_name`, `still_output_path`, `unique_output_path`, `sanitize_slug`, `path_dir`), `LogoImage` + `load_logo` (pkg/image decode + Lanczos cap), `build_still_overlay` (overlay-only UI batches: guide/border/credits/mark + logo image quads), `render_still_png` (gpu still render → PNG encode). |
| `app_tests.blood` | 23 pure-logic tests (tokens, hit testing, time→sun arc, time/preset rigs incl. HDR post/cloud/moon/star values, `SceneParams` mapping, clock formatting, slider mapping, aspect + frame-guide geometry, orbit drag / zoom clamps, recipe/filter cycles, `QuickState` transitions; still target sizes + `--size`/template parsing, gallery/clean/cinema layout geometry, output naming + paths, 1:1 vertical-FOV projection, render request + toast). |

## Flags

```
voxel [--world <folder>] [--jar <path>] [--radius N] [--demo mesh|gradient]
      [--adapter N] [--w N] [--h N] [--frames N] [--tearing] [--help]
      [--theme dark|light] [--aspect 16:9|1:1] [--preset ID] [--elev DEG]
      [--render <out.png>] [--size WxH] [--template clean|gallery|cinema]
      [--credits "TITLE | BY AUTHOR"] [--logo <path.png>] [--mark "text"] [--out <dir>]
```

- `--world DIR` — render a Minecraft Java world around the player/spawn (the only mode with the
  Quick mode UI shell). `--jar`, `--radius` (0..8, default 4) as before.
- `--demo mesh|gradient` — demo modes, unchanged (no UI drawn; mesh demo renders through the
  HDR/post chain).
- `--theme dark|light` — Quick mode tokens (default dark).
- `--aspect 16:9|1:1` — initial output frame; `1:1` shows the square gallery frame guide and
  selects the gallery still template + 2048×2048 default target.
- `--preset ID` — initial look: `golden_hour` (default), `clean_daylight`, `blue_hour`,
  `starry_night` (ids or labels, case-insensitive).
- `--elev DEG` — initial orbit camera elevation in degrees, −5..85 (default 38; low values like
  `10`/`12` show the sky above the terrain for sky/night captures).
- `--render PATH` — **CLI render mode** (world mode only): after the load report and 3 warm-up
  frames (or `--frames N` when smaller), renders one offscreen still of the current
  camera/look/time, writes the PNG to PATH, prints
  `still saved: <path> (WxH, N ms)`, prints the normal summary and exits 0 (exit 2 on bad
  arguments, 5 if the still render/write fails).
- `--size WxH` — still target size, 1..8192 per side (default: 3840×2160 for 16:9, 2048×2048 for
  1:1). Applies to both `--render` and the in-app Render 4K / F9 path.
- `--template clean|gallery|cinema` — still frame template (default follows `--aspect`: 16:9 →
  `clean`, 1:1 → `gallery`).
- `--credits "TITLE | BY AUTHOR"` — credits text drawn bottom-left in stills (gallery defaults to
  the placeholder `credits` when omitted).
- `--logo PATH` — logo image (PNG/JPEG/etc., decoded through `pkg/image`, downscaled to ≤ 512 px
  on the long edge) drawn bottom-right in stills; in-app the logo also applies to the Render 4K /
  F9 stills. Missing/unreadable files exit 2 before the window is created.
- `--mark "text"` — text drawn bottom-right when no `--logo` image is given (gallery defaults to
  the placeholder `logo`).
- `--out DIR` — in-app still output directory (default `%USERPROFILE%\Pictures\Voxel`); useful
  for tests. `--render PATH` uses PATH directly and ignores `--out`.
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
- **Render 4K** — renders the current view as an offscreen PNG still (see below), saves it to
  the output directory and shows a transient `Saved 3840×2160 PNG` toast in the status bar
  (~3 s, green; red error pill on failure). **F9** (world mode) does the same. **Quick / Studio**
  — display state only (Studio shows as inactive text3; hover lightens it). **World chip / Find
  a shot / + Effect / Logo / ⋯ / Orbit chip** — hover affordance only, no popovers yet.
- All chips lighten on hover (`hover` fill, text1); primary button hover is `accent_hover`;
  slider knob grows slightly on hover/drag.

## Stills: Render 4K, F9 and CLI `--render`

One still is **one complete frame rendered offscreen** (`gpu.App.still_render` →
`vx_still_render`) at the target size with the same pass chain as the live frame: shadow pass
(opaque + cutout meshes only, `light_view_proj` from the current rig) → HDR RGBA16F scene +
depth (sky + opaque meshes) → scene copy + read-only depth → translucent water/glass meshes
(the shim sorts them back-to-front by distance to the still camera) → 7-pass post chain
(bloom 1/2 + 1/4, ACES, grade, vignette) onto an sRGB target → overlay-only UI batch + optional
logo image → readback to tight RGBA8 (top-to-bottom) → `pkg/image` PNG encode → file write.

- **What is in the frame:** world + post + **frame composition only** (dim strips, gallery
  hairline, letterbox bars, credits text, placeholder mark text, logo image). Editor chrome
  (top bar, chips, dock, status bar) is never part of the still overlay.
- **Camera / look:** same orbit camera (`azimuth`, `elevation_deg`, `distance`), look/time rig
  and animation clock as the live frame; only `view_proj` is recomputed for the target aspect
  with the **vertical FOV kept** (`still_view_proj`: same `mat4_look_at`, `mat4_perspective`
  with `aspect = W/H`), so a 1:1 still is the centered horizontal crop of the 16:9 view (same
  vertical extent as the preview's square guide, same center column).
- **Target size:** `--size WxH` when given, else 3840×2160 for 16:9 and 2048×2048 for 1:1
  (the aspect follows the current chip / `--aspect`).
- **Templates** (`app/still.blood`): `clean` (16:9 default) = full-bleed output, no dim/border,
  credits/logo only when provided; `gallery` (1:1 default) = output is the square card, hairline
  border inset 3 % of the square (2 px × H/760, white ~38 % alpha), credits bottom-left and
  logo/mark bottom-right inside the border (placeholders `credits`/`logo` when omitted); if a
  gallery still is rendered at a non-square size, the centered square crop is kept and the rest
  is dimmed 55 % black. `cinema` = 2.39:1 content band with black letterbox bars (or pillarbox
  for outputs wider than 2.39:1), credits left and logo right on the bottom bar. All sizes
  (credits `15 × H/760`, logo box `62 × H/760` in gallery / `52 × H/760` clean, border
  thickness, margins) scale from the 760 px live reference; credits and marks get a soft drop
  shadow so they stay readable over snow/sky.
- **Logo image:** `--logo path` is decoded with `pkg/image` (`load_logo`), Lanczos-resampled
  down to ≤ 512 px on the long edge if larger, and passed to the shim as straight RGBA8. The
  shim uploads it into a temporary `R8G8B8A8_UNORM_SRGB` texture (SRV slot 73) and draws the
  overlay batch's logo quads with the **same UI PSO** (the UI shader multiplies by the sampled
  RGB, which is white in the glyph/fill atlas, so ordinary UI draws are unchanged). With no
  logo image, `--mark "text"` (or the gallery placeholder `logo`) is drawn as text in the logo
  box instead.
- **Output naming:** in-app saves go to `--out DIR` or `%USERPROFILE%\Pictures\Voxel` as
  `voxel-<world>-<preset>-<YYYYMMDD-HHMMSS>.png` (slugs lowercased with `-` separators; `-2`,
  `-3`, … appended if a file with that name exists; `preset` is `custom` while a Light-slider
  time is active). The directory is created with `std.sys.Fs.make_dir_all`.
- **Output line / toast:** every save prints
  `still saved: <path> (WxH, N ms)` to stdout (N = render + encode + write wall time); in-app
  also shows `Saved <W>×<H> PNG` in the status bar for ~3 s (or a red `Still failed` /
  `Save failed` pill).
- **CLI render mode:** `voxel --world DIR --render out.png [--size WxH] [--aspect 16:9|1:1]
  [--preset ID] [--elev DEG] [--radius N] [--credits "..."] [--logo path.png] [--mark "..."]
  [--template ...]` opens the normal window, loads the world, renders 3 warm-up frames, renders
  the still, writes `out.png`, prints `still saved: …`, prints the summary and exits 0. This is
  the automated verification path; `--frames N`, `--demo mesh`, `--demo gradient` are unchanged.

Verification captures (from the `CardyCraft_Winter_Wonderland` world, radius 4, 1280×720 live
window; all in `captures\`, gitignored):

- `captures\still-golden.png` — 1920×1080 clean full-frame Golden Hour still (world + post only,
  no overlay, no editor chrome).
- `captures\still-card-1x1.png` — 2048×2048 Blue Hour gallery card: square render, hairline
  border, credits `WINTER WONDERLAND | CHRISTMAS ISLAND` bottom-left, `voxel-icon-256.png` logo
  bottom-right, no dim (the whole output is the card), no editor chrome.
- `captures\still-4k.png` / `captures\still-golden-4k.png` — 3840×2160 Golden Hour full-frame
  4K still (identical files).
- `captures\still-cinema-odd.png` — 1921×1080 (non-multiple-of-4 width) cinema template check:
  2.39:1 letterbox bars, credits + `VOXEL` mark on the bottom bar.

### Quick mode visuals / known gaps

- No popovers/menus, no Studio workspace, no recipe thumbnails, no effect/logo layers, no
  watermarks beyond one credits line + one logo/mark, no batch shots, no JPEG/WebP output and no
  accumulated/supersampled still mode (one sample per pixel through the live post chain; stills
  are non-transparent sRGB PNGs). The live 1:1 guide still shows the `credits` / `logo` text
  placeholders (the logo image is drawn in exported stills only). `--render` still opens the
  window for warm-up (no headless/windowless mode).
- No scissor/clipping in the UI batch: everything is placed to stay on screen; very narrow
  windows clamp the dock width and controls may overlap instead of scrolling.
- Physical pixels only (no DPI scaling of the UI); font falls back Geist → Segoe UI Variable
  Text → Segoe UI with Segoe UI / Segoe UI Symbol for symbols (`▾ ⋯ × ·`).
- `--frames N` with world mode is the smoke path (`captures\m5-ui.png`,
  `captures\m5-ui-1x1.png`, `captures\m5-water.png`, `captures\m5-sky.png` and
  `captures\m5-night.png` were captured from a 1280×760 outer window → 1264×721 client).
- Water reflections are analytic sky only (no SSR/planar reflections), clouds are a single
  procedural fbm deck, and the post chain is bloom + ACES + a simple grade (no TAA/DOF/grain).
