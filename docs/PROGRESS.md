# Voxel — Progress Tracker

Working checklist against [PLAN.md](PLAN.md). Updated as each slice lands; the git log is the source of truth
for exact code. Latest verified state: **realism pass 5 complete** (water SSR/caustics/foam/moods, micro-PBR +
metals, FXAA, capture review + READMEs done), 117 workspace tests green, `mesh`/`gpu`/`app` lint 0, CardyCraft
radius-5 run exit 0 (`889,845` opaque + `6,920` translucent quads, 121 chunks, 118 layers, 64 local lights,
1,213 metal blocks / 5 states, water level Y 68, debug layer clean, RTX 3060 Laptop via own D3D12 device).

## Fixed 2026-12-23: interactive memory leak / crash on Render 4K

The live app leaked ~140–600 MB/s (world ~1 MB/frame, demo gradient ~270 KB/frame) and eventually trapped
`arena_out_of_memory` right after saving a 4K still (the arena could no longer grab memory). Root cause: per-frame
text calls went through `std.ffi.CStr.from_str` (arena copy per call → leaked ~21 KB each in `App.text_size` /
`App.batch_text` / `App.set_title`), and `batch_text` allocated a 256-vertex scratch `Vec` per call. Fixed by:
- native length-taking text APIs `vx_text_emit_n` / `vx_text_measure_n` / `vx_app_set_title_n` (UTF-8 ptr+len, no
  NUL copy) used by `App.text_size`, `App.batch_text`, `App.set_title`; `batch_text` uses a stack scratch array;
- `App.poll` / `App.mouse_delta` / `App.ui_draw` / `App.set_lights` use fixed stack arrays instead of per-call Vecs;
- the render loop hoists `UiBatch`, translucent sort list, light-pick list and light output list; status string is
  rebuilt at the 0.5 s title cadence; demo modes skip `QuickLayout.compute`;
- `Esc` clears interaction state instead of quitting the app (close button / Alt+F4 quits).
Verified: gradient + world private memory flat over 20 s idle, 100 look-chip clicks, slider drag, two 4K F9 stills
(310 ms each, ~408 MB); check ok, lint 0, 117 tests green.

## Resume here (session paused 2026-12-23)

The PC was shut down mid "realism pass 5". The partial slice was interrupted and **committed green** so nothing
is left uncommitted:

1. **Finish pass 5 verification (quick, ~15 min):**
   - Review `captures/m8-water-reflections.png` (exists) and render/inspect the remaining captures the pass
     called for: `m8-water-calming.png` (Starry Night calm mirror + light reflections), `m8-surfaces.png`
     (micro-PBR relief + metal block), `m8-fxaa.png` (+ optional `--fxaa off` A/B — check whether an `--fxaa`
     flag exists in `app/app.blood`; FXAA param is `SceneParams.fxaa`), `m8-ui.png` (live window capture).
     Confirm the pond actually shows SSR reflections of the arch/trees (the `clean_daylight` 22° temp shot is a
     high-angle view where the pond is mostly hidden — try lower `--elev` 14–18 and a `--azimuth` that puts the
     pond in the foreground, or golden hour 17.6).
   - Run `VX_D3D12_DEBUG=1` debug-layer run (`--frames 20`) to confirm FXAA pass/targets are clean.
   - Copy chosen `design/screens/m8-*.png`, commit. Update `gpu/README.md` (new `SceneParams` fields:
     `micro_pbr`, `water_wave`, `water_reflection`, `caustics`, `foam`, `water_level`, `fxaa`; `VxSceneGpu` size;
     FXAA pass placement; SSR/caustics/foam/micro-PBR math), `mesh/` notes (`VERTEX_METAL`, `name_is_metal`),
     `app/README.md` (new fields, metal/water_level scan lines, flags), and tick the items below.
   - Confirm CardyCraft radius-4 numbers from the load log: `metal: 818 blocks (5 states)`; check the
     `water_level` value printed at load.
2. **Then continue the roadmap below** (next slice recommended: atmosphere — volumetric clouds, snow/dust
   particles, TAA; then Finishing FX layers; then Studio workspace + panels; Recipes/Find-a-shot; output
   remainder; M7 DXR path-traced stills, camera paths, legacy decoders).

---

## 1. Milestone status

| Milestone | State | Evidence |
|---|---|---|
| **M0** Toolchain + window | Done | Blood 0.0.19 bootstrap on Windows (WSL2 IR → LLVM 23 → `blood.exe`), Win32 + D3D12 device/swapchain, adapter enumeration (RTX 3060 discrete vs AMD iGPU), `dxc` offline shader build. |
| **M1** World pipeline | Done | `nbt` (7 tests), `anvil` (8 tests; region/chunk/section decode, biome cells), `tools/scan` (65,536 chunks in 3.5 s, 154 block names). |
| **M2** Assets + gallery | Mostly | `mcdata` (22 tests): 1.20.4 jar → 1060 blockstates, 5856 variants, 6494 models, 0 missing; texture array upload; block-gallery demo mode. No asset bake cache / no PBR pack maps yet. |
| **M3** First world view | Done (v0) | `mesh` (culling, AO, biome tints, alpha cutout, translucent split, parallel meshing 37 ms), orbit + wheel camera at player, 2048 shadow map, sky, first UI (`m3-world.png`, `m4-look*.png`). |
| **M4** Realism + core finishing | Partial | HDR RGBA16F pipeline + 7-pass post (bloom ½+¼, exposure, ACES, contrast/saturation/warmth/vignette), water + glass/ice shader (fresnel, analytic sky/sun reflection, depth refraction + Beer-Lambert absorption, rippled normals), sky fbm clouds + moon + stars, `--elev` (`m5-water.png`, `m5-sky.png`, `m5-night.png`). Studio backdrops (StudioWhite/Solid/Gradient) + mist band/cloud sea, 10 camera filters + grain/halation/mono/lift/tint, DOF + tilt-shift, 8 preset rigs wired to chip + `--preset`/`--filter` (`still-diorama-card.png`, `m6-diorama.png`, `m6-noir.png`, `m6-pastel.png`, `m6-snow-spires.png`). Emissive blocks as coloured local lights (658 emissive candidates radius 4, nearest 64 uploaded per frame), backlit foliage translucency, quarter-res god rays, `--azimuth`/`--time`/`--lights` flags (`m7-lights-night.png`, `m7-godrays-golden.png`, `m7-foliage-golden.png`, `m7-lights-ui.png`). Realism pass 5 done: water SSR + caustics + foam + underwater tint + calm/ocean moods, derived micro-PBR relief/specular + metal family (`VERTEX_METAL`, 1,213 metal blocks), FXAA LDR intermediate pass (`m8-water-golden.png`, `m8-water-day.png`, `m8-water-calm-night.png`, `m8-fxaa-on/off.png`). |
| **M5** Editor + Quick + Finishing UI | Partial | Quick mode UI over the live world: top bar, chips, dock, **working Light slider**, preset chip, aspect chip (16:9 ↔ 1:1 guide), hover/press states, DirectWrite Geist text, dark/light themes (`m5-ui.png`, `m5-ui-1x1.png`). **Not yet:** Studio rail + panels, popovers, Finishing stack UI, Recipes, Find-a-shot, watermarks UI, adapter selector, persistence, shortcuts beyond RMB/wheel/F9. |
| **M6** Output | Partial | Real offscreen still up to 8192, PNG via `pkg/image`, Clean/Gallery/Cinema templates, gallery border + dim, credits + logo image overlays, `Render 4K` + `F9` + toast, CLI `--render/--size/--template/--credits/--logo/--mark/--out`; 4K in ~322 ms (`still-golden.png`, `still-card-1x1.png`, `still-cinema-odd.png`). **Not yet:** accumulation/supersampling, JPG/WebP, transparent bg, shots list/batch, headless windowless path, sticky output presets UI. |
| **M7** Octane-class + extras | Not started | DXR 1.1 path-traced stills, stylised effect cards / custom HLSL cards, volumetric clouds, weather particles, camera paths/video, EXR, real-time RT experiments, LOD, legacy decoders (1.13–1.17, 1.8–1.12.2), entity rendering. |

---

## 2. Plan items still open (prioritised)

### Realism (M4 remainder)
- [x] **Emissive blocks as coloured local lights** — `mcdata/emissive.blood` table, `VERTEX_EMISSIVE`, `vx_set_lights` 64-light buffer (`b3`) in world + water PS, emissive surface glow; nearest-64 selection per frame in `app`.
- [x] **Water depth**: SSR (26-step screen-space march), caustics on submerged blocks, shoreline foam, underwater tint, calm/ocean moods (`water_wave`, `water_reflection`, `caustics`, `foam`, `water_level`). Still open: planar mirror pass, wave geometry/displacement, caustics as shadows on shadow-map receivers.
- [~] **Surfaces**: derived micro-PBR relief/specular (`micro_pbr`) + metal family (`VERTEX_METAL`) done; still open: LabPBR resource-pack `_n`/`_s`/`_e` maps, per-family roughness tables.
- [x] **Foliage translucency** — `VERTEX_LEAF` backlit transmission (`leaf_translucency` 0.15–0.6 per rig) + ambient floor in `world.hlsl`.
- [x] **God rays** — quarter-res 28-tap `godray_ps` from the blurred bright pass, `godray_intensity`/`godray_decay` per rig.
- [x] **FXAA**: LDR intermediate → FXAA 3.11-lite → swapchain/still sRGB RTV (`--fxaa on|off`), UI drawn after. Still open: TAA / supersample.
- [x] **Volumetric clouds** — ray-marched cloud slab in `gpu/shaders/sky.hlsl` (20 jittered steps, 3D value-noise fbm shaped by cover/height, 3 sun-transmittance taps with Beer-Lambert + powder + ambient + silver lining, moonlit night, wind drift, `cloud_altitude`/`cloud_thickness`/`cloud_cover`/`cloud_speed`, fast path cover <= 0.01, backdrop skip; `m10-clouds-day.png`, `m10-snow-spires.png`). Still open: vanilla cloud layer option, cloud shadows on terrain, cloud occlusion of god rays.
- [x] **Atmosphere particles** — procedural camera-volume particles in `post.hlsl` composite after DOF/pre-exposure (`particles_at`: snow flakes + big soft bokeh discs, dust motes/sparkles with backlit glow + pastel pink variant, embers; `particle_kind/amount/size/speed/bokeh`, depth-culled via scene depth, `--particles on|off|snow|dust|embers`; `m10-snow-spires.png`, `m10-golden-dust.png`, `m10-pastel-sparkles.png`, `m10-ui.png`). Still open: rain/wetness, ash/petal presets, per-particle DOF bloom feed.
- [ ] **TAA / supersample**: temporal jitter + resolve (beyond FXAA); optional 2× supersample.
- [ ] **Tone/grade extras**: AgX option, split toning, curves/HSL, `.cube` LUT; before/after `V`.
- [ ] **Backdrops**: add Image + Transparent; clamp/mist tuning for studio-white cards.

### Editor / UX (M5 remainder)
- [ ] **Studio workspace**: left icon rail + 320 px panel, tabbed World · Look · Camera · Finishing · Overlay ·
      Render · Settings; advanced expanders; scrolling.
- [x] **Finishing FX layers** (2026-12-23): procedural lens flare (`lens_flare`: warm core glow, halo ring,
      6-ray burst, anamorphic streak, 6 ghost discs along the sun→centre axis, 5-tap depth occlusion at the sun
      pixel), display-space light leaks (`leak`, `leak_phase`: 3 fbm-warped edge blobs, amber/rose, screen-
      weighted add before grain), star filter (`star_filter`: soft half-bloom base + 6-point rays from selective
      HDR highlight taps along 0/60/120°, 16 taps/side, exposure-normalized gate); `SceneParams` 496 → 512 B,
      `VxSceneGpu` 544 → 576 B (`lens_sun`, `fx`); rig values for all 8 presets (Diorama White all 0);
      functional `+ Effect` chip (Off → Flare → Leak → Star → All → Off, `+ Effect`/`FX: Flare/Leak/Star/All`
      labels, floors 0.75/0.6/0.7, preset resets) and `--fx off|flare|leak|star|all`; `m11-lens-flare.png`,
      `m11-star-filter.png`, `m11-light-leak.png`, `m11-fx-all.png`, `m11-ui-fx.png`; 134 tests green, lint 0,
      memory flat over 20 s idle with FX live. Still open: lens dirt, overlay-image layers, 3D spark/orb
      emitters, per-layer stack UI (visibility/strength/reorder/delete), stylised effect cards.
- [ ] **Finishing stack UI**: layers list (visibility, strength, reorder, delete), camera-filter cards with hover
      preview, lens dirt, spark/orb FX emitters placed by gizmo, overlay-image layers.
- [ ] **Recipes** (`Diorama Card`, `Cinematic Vista`, `Close-up Portrait`, `Night Hub Poster`, `Snow Postcard`,
      `Ocean View`, `Vertical Story`) as one-click bundles wired to the Quick bar.
- [ ] **Find a shot** auto-scout chips from the world inventory; world-mood look suggestion.
- [ ] **Overlay / watermark layers** in UI (title/byline/mark editing, size/opacity, logo path picker) driving
      the still layout.
- [ ] **Settings persistence** (`%LOCALAPPDATA%\Voxel\settings.json`), Appearance System/Dark/Light default,
      recent worlds, adapter selector, output folder picker, open-folder dialogs.
- [x] **Camera modes + region streaming** (2026-12-23): Orbit / Fly / Iso (`Tab`/`C` cycle, `--camera`,
      `--center`/`--center-chunk`/`--fly`), Shift+RMB/MMB pan, Fly WASD/QE + RMB look + Shift×4/Ctrl×0.25 +
      wheel speed, Iso ortho orbit + wheel `iso_size`, Home spawn/player, `[`/`]` time, `H` hide UI, stills in
      every mode; synchronous region re-center reload (`region:` line, reuse + old GPU mesh destroy, memory
      flat over 11 reloads; 0.52–0.75 s hitch at radius 5). Still open from this item: `F11` fullscreen,
      `P` time-lapse, `V` compare, `F` focus; no async streaming/prefetch ring, no Walk mode, no click-pick focus.
- [ ] **Diorama clip region** (box/cylinder cut) + clip-region frame helper (needed for studio diorama cards).
- [ ] **Dimensions switcher**, mini-map, bookmarks.

### Output (M6 remainder)
- [ ] **Accumulation / supersample** still mode (jittered samples, exposure locked).
- [ ] **JPG / WebP** export + quality; **transparent-background PNG** (alpha matte).
- [ ] **Shots list + batch render** (named shots, render one/all, queue progress).
- [ ] **Output presets UI** (aspect × size table: 1080×1080, 1920×1080, 3840×2160, 2160×3840…), remembered target.
- [ ] Windowless CLI render path (no warm-up window) for automation.
- [ ] Clipboard copy of last still; open output folder.

### Extras / M7
- [ ] **DXR 1.1 path-traced still** (BVH over loaded meshes, sun/sky/emissive area lights, GGX, cutouts,
      accumulation + denoise, raster fallback).
- [ ] Stylised effect cards (cel/outline, pixelate, posterize, halftone, dither, CRT, RGB split, watercolour).
- [ ] Custom `.vxshader` HLSL post-effect cards.
- [ ] Camera paths/timeline + image sequence / MP4 export.
- [ ] EXR/HDR 16-bit output; layered exports.
- [ ] Legacy version decoders: 1.13–1.17 (`Palette`/`BlockStates`), then 1.8–1.12.2 (ID+meta + flattening table
      + legacy asset layout).
- [ ] Asset bake cache; block-entity detail (signs, skulls, banners); entity rendering (stretch).

---

## 3. Known perf / budget facts (CardyCraft, radius 4, RTX 3060 Laptop)

| Stage | Number |
|---|---|
| Region / chunk decode | ~65–100 ms |
| Asset bake | ~20–26 ms |
| Meshing | 26–37 ms (81 chunks) |
| Upload | ~187–250 ms |
| Opaque quads / verts | 607,395 / 2,429,580 (32 B/vertex) |
| Translucent quads / meshes | 4,777 / 37 |
| Texture layers / block states | 118 / 282 |
| Live frame (uncapped) | 245–271 fps average in `--frames` smoke runs |
| Still 1920×1080 | ~93–116 ms |
| Still 3840×2160 | ~322 ms |
| Still 2048×2048 gallery card | ~168 ms |

VRAM usage readout and pass timings are not instrumented yet (planned in diagnostics HUD).

---

## 4. Integration loop (how slices land)

1. One subagent at a time on `gpu/` + `app/` (plus `mesh/`/`mcdata/` when the slice needs data) with no git access.
2. Lead verifies: `blood check gpu app`, `blood lint gpu app`, `blood test` (count must not drop), build
   `target\voxel.exe`, `--frames 60` world smoke, `--render` stills, review captures in `design/screens/`.
3. Commit integrated files only (never agent work-in-progress from elsewhere), message style
   `m4/m6 <slice>: …`, include `design/screens/<capture>.png`.
4. Launch the next non-overlapping slice immediately; keep the user updated with screenshots and numbers.
