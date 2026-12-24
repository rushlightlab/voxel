# Voxel — Progress Tracker

Working checklist against [PLAN.md](PLAN.md). Updated as each slice lands; the git log is the source of truth
for exact code. Latest verified state: **M27 named shots list** (2026-12-24). `NamedShot` snapshots
(camera pose/mode/FOV/path, look + time + live tweaks, filter, FX layer, effect card incl. custom
`.vxshader` card name, LUT, split tone/detail, FX emitters, branding text/logo/scales/opacities,
overlay image path/opacity/blend/fit, lens dirt, aspect/template/size/format/quality/transparent/
samples/renderer/PT settings, diorama clip region, loaded region chunk + shadow/light anchor, world
path) persisted to `%LOCALAPPDATA%\Voxel\shots.json` (readable JSON, `VOXEL_SHOTS_PATH` override,
case-insensitive upsert in place, cap 64, 48-byte names, corrupt/partial decode graceful) in new
`app/shotlist.blood`; Studio -> Render -> Shots section (inline `Shot name` field + Save shot, saved
list with summary + Load/Update/Delete/Render, Render all, Last shot status; full live apply incl.
logo/overlay/LUT/custom card + clip remesh; state snapshot/restore around shot renders); CLI
`--save-shot NAME`, `--use-shot NAME` (precedence defaults -> settings -> shot -> explicit CLI flags),
`--render-shot NAME DIR`, `--render-all-shots DIR`, `--list-shots` (`--shot N` Find-a-shot untouched);
`LookTweaks` is now `std.Json` for shot persistence. Toolchain: Blood **0.0.22**
(`blood 0.0.22 (#bf91a928, store vintage #97d9c993)`). **245 workspace tests green** (4 new), check ok,
scoped lint 0, build ok; `--frames 60` live `--use-shot`, `--render-shot` == `--use-shot --render`
SHA-256 identical, `--render-all-shots` 5 diverse shots, scripted PostMessage Studio UI flow, debug-layer
(0 errors, only pre-existing ClearRenderTargetView warnings) / 20 s idle flat 423.3-424.6 MB (spread
1.3 MB; earlier run 425.7 -> 424.5 MB) pass; captures `m27-ui-shots.png`, `m27-ui-shots-loaded.png`, `m27-shots-sheet.png`; earlier:
M26 overlay & branding layers + lens dirt + finishing stack, M25 3D FX emitters + Blood 0.0.22, M24
legacy asset-pack layout + 1.8.9 fixture render, DXR denoiser/clouds/mist, 22 presets, custom
`.vxshader` cards + LUT + split tone, UX home/picker/recents, camera path + MP4, material overrides,
Diorama clip region.

## Test worlds (community downloads, `C:\Users\Abraham\Downloads\worlds\_extracted\`)

| World | Version | Status (2026-12-23) |
|---|---|---|
| CardyCraft Winter Wonderland | 1.20.1 | Primary test world (radius 4/5 = 81/121 chunks, 1.20.4 jar). |
| Mosslorn v4.0 "Abandoned City" | 1.20.1 | Loads (81 chunks, 803 states, 7 missing models vs 1.20.4 jar, 281 emissive); `§` formatting codes stripped from name; player saved at high sky platform (y≈314). |
| Skyfrost Tree floating island spawn | 1.21.4 | Loads (81 chunks, 176 states, 1 missing model with 1.21.11 jar, 434 emissive; pivot = spawn 152,107,236); fixed a `brief_text` UTF-8 slice crash and jar series selection. |
| Monoliths: Remnants // Vol. 1 | 1.21.8 | Loads (81 chunks, 207 states, 21 layers, 0 missing with 1.21.11 jar); map spawn is at (0,−51,0) so use `--shot 1` / `--center` to frame builds. |
| Hello Neighbor PRE-1 | 26.3 snapshot | Loads (81 chunks, 999 states, 70 emissive, 264k quads at radius 4); new 26.x layout: regions under `dimensions/minecraft/overworld/region/`, `Data.spawn { pos: int[3] }`, player in `players/data/<uuid>.dat`, chunk palettes `{id, properties}` / string entries. 143 missing models because no 26.x jar is installed (pass `--jar` when available). |
| Legacy Test 1.8.9 (synthetic fixture) | 1.8.9 | `anvil/legacy_fixture_tests.blood` writer (`VOXEL_LEGACY_FIXTURE_DIR`, 81 chunks, legacy `Blocks`/`Data` sections, full house/garden/pond/pillar scene). Auto-picks the 1.8.9 jar; `mcdata` legacy synthesis: 91 blockstates / 160 models / 123 textures, 0 unmapped, 111 layers, 0 missing models, 90,379 quads, 11 emissive, 49 water; captures `m24-legacy-189.png`, `m24-legacy-189-night.png`, `m24-legacy-189-off.png`. |

Jar resolution: exact world version -> newest installed jar with the same release series (`1.21.8` -> `1.21.11`,
numeric comparison) -> (legacy worlds only, `DataVersion < 1519`) newest installed legacy-series jar `1.12` ->
`1.11` -> `1.10` -> `1.9` -> `1.8` (a 1.8.9 world / 1.12.2 world without a 1.12 jar picks `1.8.9\1.8.9.jar`) ->
newest `1.20*` -> any. `anvil.find_regions`/`region_dir_of` fall back to the
`dimensions/minecraft/overworld/region` layout; world names are cleaned of ` codes and control bytes.

## Legacy asset-pack layout (1.8-1.12.2) + end-to-end legacy render (M24, 2026-12-23)

- **`mcdata/legacy_assets.blood`:** `Pack.layout_kind(pack) -> LayoutKind { Modern, Legacy, Unknown }`
  (`pack_has_legacy_textures` / `pack_has_modern_textures`): Legacy = `textures/blocks/*.png` without modern
  `textures/block/*.png` (covers the real 1.8.9 jar, which also carries old-style blockstates/models under
  pre-flattening names); Modern = modern `textures/block` or blockstates without legacy textures. `augment_legacy_pack`
  / `augment_legacy_pack_forced` synthesize one appended in-memory pack source: aliased PNGs at
  `textures/block/<slot>.png` (`legacy_tex_candidates`, colour families with `light_gray` -> `silver`, wood
  families suffix-coloured with `dark_oak` -> `big_oak`, `stonebrick_*`, `brick`, `nether_brick`, `planks_oak`,
  `leaves_spruce`, ...), modern blockstate JSON per world block name and full-geometry model JSON (no reliance on
  blockstate variant rotations, which `mcdata` ignores: separate models per stairs facing/half, slab kind, log
  axis, furnace facing/lit, fence gate facing, snow layers, crops age, ...). Families: terrain/ores/mineral cubes,
  stone/sandstone/quartz/purpur/prismarine + 16-colour wool/terracotta/concrete/stained glass/carpet/glazed
  terracotta, wood planks/logs/leaves/saplings/stairs/slabs/fences/fence gates, grass/mycelium/podzol (tinted top),
  bookshelf/crafting table/furnace/TNT/melon/cactus/hay/bone/redstone lamp/farmland, snow layers/block,
  water/lava/fire, flowers/grass/fern/dead bush/mushrooms/sugar cane/vines/lily pads/crops/double plants,
  torches/wall torches/redstone torches, glass panes/iron bars (as cubes), walls (posts). Legacy grayscale textures
  keep modern tintindex behaviour (grass top, leaves, short grass/fern/double grass/fern, vine, lily pad);
  `LegacyReport { layout, applied, synthesized_models, synthesized_blockstates, aliased_textures, missed }`
  (air skipped; missing legacy files / unsupported blocks land in `missed`).
- **App wiring:** `--legacy-assets auto|on|off` (default auto; on = forced when legacy textures exist; off =
  disabled), `RegionState.legacy_assets/legacy_augmented/legacy_line`, `load_region` runs
  `augment_pack_for_legacy` after registry interning and before the bake (once per world; streaming reloads reuse
  the augmented pack). Load report adds `assets: legacy pack layout (synthesized N models, M textures)` +
  `legacy assets: 1.8-1.12 jar -> B blockstates, N models, M textures synthesized (K unmapped names)` (+
  `legacy unmapped: ...`). Legacy jar selection added to `resolve_world_jar(version_name, data_version)` (see
  above); modern worlds unchanged.
- **Fixture + verification:** synthetic 1.8.9 world written by `anvil/legacy_fixture_tests.blood`
  (`VOXEL_LEGACY_FIXTURE_DIR`; `level.dat` DataVersion/Version.Id 47 + 81-chunk `region/r.0.0.mca` with 5 legacy
  numeric sections; house with stairs roof/chimney/awning/glass/wool, pond, ice, snow patch + spruce, farm plot,
  flower garden, fence + gate, slab path, treasure pillar + fire, trees). `blood test` 231 green (8 new
  `legacy_assets_tests`, 2 new fixture tests), `blood lint mcdata anvil app` 0 findings, `blood check` ok.
  Legacy render log: jar `1.8.9\1.8.9.jar`, 81 chunks, 107 states (46 opaque cubes, 42 cutout, 6 translucent),
  90,379 quads, 136 translucent quads (5 meshes), 111 texture layers (0 missing), 0 missing models, 11 emissive,
  49 water (level Y 64.0), 12 metal, decode 71 ms / bake 2 ms / mesh 8 ms / upload 101 ms, exit 0; `--frames 60`
  exit 0; idle private memory flat 307.5 MB over 20 s. `--legacy-assets off`: 58 layers / 45 missing models
  (magenta fallback, `m24-legacy-189-off.png`). Night capture `m24-legacy-189-night.png` (`starry_night`,
  elev 16) shows torches, sea lantern, jack-o'-lantern and fire lighting the scene. Modern CardyCraft radius 5
  unchanged (1.20.4 jar, 121 chunks, 889,845 quads, 6,920 translucent, 118 layers, 0 missing, 64 lights, no
  legacy lines).
- **Captures:** `captures\m24-legacy-189.png`, `m24-legacy-189-night.png`, `m24-legacy-189-off.png`.
- **Gaps:** legacy states have no connection props -> fences always render 4-way rails, walls are posts, panes /
  iron bars render as textured cubes; stairs only straight shape, fence gates ignore open/in_wall; doors/trapdoors,
  chests/block entities (signs, banners, skulls, beds, flower pots, brewing stands, enchanting tables, anvils,
  beacons, cakes, cauldrons, jukeboxes, note blocks, spawners), redstone/rails/pistons/buttons/pressure plates/
  levers/tripwire/comparators/daylight detectors/hoppers/dispensers, cocoa, chorus, shulker boxes unmapped ->
  magenta fallback + `missed`; water/lava full cubes (no flow/level heights, legacy colours untinted); animated
  strips decode first 16x16 frame; biome tints use the legacy jar's colormaps with default climate (no biome JSONs
  in 1.8.9); 1.12-only blocks absent from the 1.8.9 jar (concrete, concrete powder, glazed terracotta, plus 1.9+
  red nether bricks / bone block / end stone bricks / magma / frosted ice / beetroots / nether wart block) are
  `missed` unless a jar with those textures is used.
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

## M14 output remainder (2026-12-23)

- **Accumulation:** `--samples N` (1..32, default 1) + Studio Samples cycle (1/4/8/16) + settings
  `samples`; N sub-pixel Halton(2,3) jittered full stills (`jitter_view_proj` clip-space row0/row1
  jitter, `sample_jitter` in [-0.5, 0.5) px), averaged in linear light on the CPU (256-entry sRGB LUT,
  `Vec<f32>` W*H*4 accumulator with coverage alpha, exact sRGB round-trip) — 1 sample is the direct
  unjittered legacy path. 1080p: 111 ms (s1) / 523 ms (s8); 4K: 397 ms (s1) / 2169 ms (s8).
- **Formats:** `StillFormat` Png/Jpg/Webp, `--format`, `--quality` (1..100, default 92), `--render`
  extension inference, Studio Format cycle + settings; PNG via `png_encode` (RGBA8 when alpha < 255),
  JPG baseline 4:4:4 via `jpeg_encode` (transparent flattened over white), WebP lossless VP8L via
  `webp_encode` (no quality knob).
- **Transparent PNG:** `backdrop_kind = 4` (`BACKDROP_TRANSPARENT`), HDR clear alpha 0, sky `(0,0,0,0)`,
  world/water alpha 1, composite/DOF/FXAA carry coverage alpha, UI overlay premultiplied blend, readback
  copies A; `--transparent` + Studio toggle + settings. 1024×576 check: 15.6 % alpha-0 sky, 81.8 %
  alpha-255 world, 2.55 % partial edge coverage; composited over magenta checker (`m14-transparent.png`).
- **Batch + headless:** CLI `--batch DIR`, `--batch-recipes a,b,c`, `--batch-size WxH` → 7 recipes at
  their own aspects/templates as `<n>-<recipe-id>.<ext>`, `batch: n/7 ...` + `batch done: 7 files in
  404 ms` (1280×720, headless); in-app Render batch = one recipe per frame at 1280-long-edge preview of
  its aspect, toast `Rendered n/7` → `Batch: 7 saved`, pre-batch state restored. `--headless`
  (`VX_APP_HIDDEN 0x4`) hides the window; headless vs windowed `--render --clock 2.0` PNGs are
  byte-identical (SHA-256 match); windowed batch subset matches headless files byte-for-byte.
- **Clipboard / folder / clock:** `vx_clipboard_copy_png` (registered "PNG" format), `vx_open_folder`
  (ShellExecuteW), `App.copy_png`/`App.open_folder`, Studio "Copy last still" + Ctrl+C + "Open folder";
  `--clock S` deterministic still animation clock.
- **Checks:** 158 tests (7 new), check ok, lint 0, `--frames 60` Quick/Studio + headless exit 0, debug
  layer clean (incl. transparent/samples/batch), demos exit 0, memory flat 20 s idle (350.8→350.9 MB
  private), 4× F9 bounded (355→~460 MB peak→369.9 MB after 2 s), 3× F9 samples=4 bounded; captures
  `m14-accum-s1/s8/crop`, `m14-transparent(-raw)`, `m14-fmt.jpg/.webp`, `m14-batch-sheet` + `batch\*`,
  `m14-ui-*.png`.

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
| **M6** Output | Mostly | Real offscreen still up to 8192, templates/border/dim/credits/logo overlays, `Render 4K` + `F9` + toast, CLI `--render/--size/--template/--credits/--logo/--mark/--out` (`still-golden.png`, `still-card-1x1.png`, `still-cinema-odd.png`); M14: `--samples` 1..32 linear-light accumulation, PNG/JPG/WebP + quality, transparent-background alpha matte (`--transparent`), 7-recipe batch (CLI `--batch`/`--batch-recipes`/`--batch-size` + in-app queue), `--headless`, clipboard copy + open folder, `--clock` deterministic stills (`m14-*` captures); M27 named shots list (`shots.json` + Studio Render -> Shots + `--save-shot`/`--use-shot`/`--render-shot`/`--render-all-shots`/`--list-shots`). **Not yet:** time-budget accumulation/progress/cancel, EXR/16-bit output, Studio quality slider, lossy WebP; per-shot material overrides / thumbnails / video shots (see M27 gaps). |
| **M7** Octane-class + extras | Partial | DXR 1.1 path-traced stills Phase 1 (`--renderer pathtrace`, see Extras checklist; raster remains default/live/fallback) + M21 polish (2026-12-23: à-trous denoiser with primary-hit guides, per-mesh BLAS cache, PT mist band/cloud sea + volumetric cloud slab in Miss, leaf translucency; `pt_denoise` default on). Still open: DOF/tilt-shift parity, micro-PBR/caustics/water absorption, EXR, live PT viewport, LOD, entity rendering (custom HLSL cards landed in M23 below; legacy asset layout landed in M24 above). |

---

## 2. Plan items still open (prioritised)

### Realism (M4 remainder)
- [x] **Emissive blocks as coloured local lights** — `mcdata/emissive.blood` table, `VERTEX_EMISSIVE`, `vx_set_lights` 64-light buffer (`b3`) in world + water PS, emissive surface glow; nearest-64 selection per frame in `app`.
- [x] **Water depth**: SSR (26-step screen-space march), caustics on submerged blocks, shoreline foam, underwater tint, calm/ocean moods (`water_wave`, `water_reflection`, `caustics`, `foam`, `water_level`). Still open: planar mirror pass, wave geometry/displacement, caustics as shadows on shadow-map receivers.
- [~] **Surfaces**: derived micro-PBR relief/specular (`micro_pbr`) + metal family (`VERTEX_METAL`) done; still open: LabPBR resource-pack `_n`/`_s`/`_e` maps, per-family roughness tables.
- [x] **Foliage translucency** — `VERTEX_LEAF` backlit transmission (`leaf_translucency` 0.15–0.6 per rig) + ambient floor in `world.hlsl`.
- [x] **God rays** — quarter-res 28-tap `godray_ps` from the blurred bright pass, `godray_intensity`/`godray_decay` per rig.
- [x] **FXAA**: LDR intermediate → FXAA 3.11-lite → swapchain/still sRGB RTV (`--fxaa on|off`), UI drawn after. Still open: TAA / supersample.
- [x] **Volumetric clouds** — ray-marched cloud slab in `gpu/shaders/sky.hlsl` (20 jittered steps, 3D value-noise fbm shaped by cover/height, 3 sun-transmittance taps with Beer-Lambert + powder + ambient + silver lining, moonlit night, wind drift, `cloud_altitude`/`cloud_thickness`/`cloud_cover`/`cloud_speed`, fast path cover <= 0.01, backdrop skip; `m10-clouds-day.png`, `m10-snow-spires.png`). PT parity for the cloud slab + mist band landed in M21 below. Still open: vanilla cloud layer option, cloud shadows on terrain, cloud occlusion of god rays.
- [x] **Atmosphere particles** — procedural camera-volume particles in `post.hlsl` composite after DOF/pre-exposure (`particles_at`: snow flakes + big soft bokeh discs, dust motes/sparkles with backlit glow + pastel pink variant, embers; `particle_kind/amount/size/speed/bokeh`, depth-culled via scene depth, `--particles on|off|snow|dust|embers`; `m10-snow-spires.png`, `m10-golden-dust.png`, `m10-pastel-sparkles.png`, `m10-ui.png`). Still open: rain/wetness, ash/petal presets, per-particle DOF bloom feed.
- [ ] **TAA / supersample**: temporal jitter + resolve (beyond FXAA); optional 2× supersample.
- [~] **Tone/grade extras**: split toning (shadow/highlight tint cycles + balance/strength) and `.cube` LUT import (+ strength) done in M23 below; still open: AgX option, curves/HSL editor, before/after `V`.
- [~] **Backdrops**: Transparent alpha-matte backdrop done (M14, `backdrop_kind = 4`, `--transparent`); Image backdrop still open; clamp/mist tuning for studio-white cards.

### Editor / UX (M5 remainder)
- [x] **Studio workspace** (2026-12-23): functional `Quick | Studio` toggle (click, `Ctrl+1`/`Ctrl+2`,
      `--studio`) over the live world — 48 px icon rail (7 tabs: World · Look · Camera · Finishing · Overlay ·
      Render · Settings) + 320 px opaque panel with tab header, collapsible sections, Look → Advanced
      expander (collapsed by default), scrolling panel with slim scrollbar (wheel over rail/panel scrolls, else
      zooms camera; rows clipped manually; shared fixed-size row list for draw + hit-test), reusable widgets
      (`panel_slider` with drag + 350 ms double-click reset, `panel_toggle`, `panel_cycle`, `panel_button`,
      `section_header`, `info_row`/`info_wide`), hover/press states and 180 ms press flash. Tabs: World info +
      Reload region / Back to player / Back to spawn; Look 8-preset grid + Essentials (Light, Filter, Exposure,
      Bloom, Clouds, Particles kind/amount, Water wave, God rays, FX) + Advanced (grade, clouds/mist, emissive/
      leaf, water/caustics/foam/micro-PBR, DOF, tilt-shift, FX strength) + Reset overrides; Camera Orbit/Fly/Iso
      buttons, FOV 25–80°, orbit elevation/azimuth, Iso size, Fly speed/yaw/pitch, DOF toggle/focus/aperture/max
      blur/tilt-shift, Home spawn/player + Reset camera; Finishing filter + FX layer cycle, FX preset buttons,
      strength sliders, live Active effects summary; Overlay aspect/template cycles + credits/mark/logo rows;
      Render 7 size presets (1080p→8K incl. 1024/2048/4096 squares), target row, template/aspect, output folder,
      amber Render still, Last saved; Settings Appearance System/Dark/Light (System → dark today: no registry API
      in std), resolved theme, renderer/quality/accent rows, data folder + settings file paths, Reset all
      settings. `LookTweaks` live overrides on `QuickState` (28 has_* fields; exposure multiplier, rest absolute;
      applied in `current_rig()` after `time_in_rig` and before filter/FX; cleared by preset/reset/double-click,
      preserved by the Light slider) and camera FOV on state (live + stills). Settings persistence:
      `%LOCALAPPDATA%\Voxel\settings.json` via std.json (`theme`, `studio_on`, `look`, `filter`, `fx_layer`,
      `aspect`, `template`, `still_w/h`, `out_dir`; corrupt/partial → defaults; CLI > settings > defaults; saves
      on change + exit; `--no-settings` skips). `gpu.App.ui_draw` now uses the native 16,384-vertex UI budget
      (was clamped to 4,096 in the Blood wrapper). 144 tests green (10 new), lint 0, `--frames 60` Quick+Studio
      exit 0, debug layer clean, demos exit 0, stills unchanged (m11-lens-flare diff 0.003), memory flat over
      20 s idle in Studio Look tab (425.5 MB private), captures `m12-studio-look/render/light/edit.png`. Still
      open: popovers/tooltips, text-field editing + pickers for credits/logo, Recipes, Find-a-shot, Finishing
      layer stack, watermark stack/gizmos, adapter/quality selectors, OS theme detection, search, undo.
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
- [x] **3D FX emitter layers** (2026-12-23, M25): world-space HDR sparks + floating orbs/fireflies —
      `gpu/shaders/fx.hlsl` → `fx_dxil.inc`, lazy PSO (procedural `SV_VertexID` quads, 52-dword `b0` root
      constants = emitter + camera basis derived from `inv_view_proj` + time + view_proj; additive ONE/ONE,
      depth test LESS / write off, RGBA16F scene pass before `run_post` so bloom/DOF bokeh/star filter pick
      them up); `VxFxEmitter` (80 B) + `vx_set_fx_emitters` (16 emitters / 4096 particles, CPU pending list,
      persists across frames/stills) + `vx_fx_draw(handle, time_seconds)` (`VX_STATS_FLAG_FX` = 0x400; no-op,
      no PSO, no draw call when empty); `gpu.FxEmitter` + `App.set_fx_emitters`/`App.draw_fx`; sparks =
      closed-form ballistic arcs (fixed drag 0.5, gravity, turbulence, shrink, white-hot → colour → ember
      ramp, twinkle, velocity-aligned streak quads), orbs = wander drift + breathe + squared-sine blink; live
      loop draws after translucent meshes before `end_scene`, raster stills draw the pending list at
      `params->time_seconds` (F9 / Render / CLI `--render` / batch / animation frames all include emitters),
      DXR PT stills skip emitters. `app/fx.blood` (pure): 7 presets (Ember burst, Campfire sparks, Magic
      sparkle, Welding spray, Fireflies, Floating orbs, Fairy dust), 8-colour cycle (Warm embers, White-hot,
      Orange, Gold, Teal magic, Violet, Cyan, Pink), `FxEmitterInst` + clamps, `fx_to_gpu`/`fx_fill_gpu`
      4096-particle budget, `parse_fx_emitter_arg`, settings `fx_emitters` round-trip/normalization; CLI
      `--fx-emitter SPEC` (repeatable, `kind:preset,x,y,z[,count[,size[,speed]]]`, bad → exit 2) +
      `--no-fx-emitters`; Studio → Finishing → `FX emitters` (info row, + Sparks / + Fireflies / + Orbs /
      + Magic at focus, up to 8 list rows with select/×, Place in viewport pick [Esc cancels] + hint,
      Preset/Colour cycles, Radius..Twinkle sliders, Clear emitters; 128-slot fmt cache, cached labels, no
      per-frame allocations). 236 tests green (5 new), check ok, lint 0; `--frames 60` exit 0; debug layer 0
      errors; no-emitter still byte-identical; 20 s idle flat 418.6 MB with 6 emitters / 1000 particles
      (spread 0.1 MB); 1000-particle headless fps 140.7–149.9 vs 149.3–150.5 without; captures
      `m25-fx-embers.png`, `m25-fx-fireflies.png`, `m25-fx-orbs.png`, `m25-fx-magic.png`,
      `m25-fx-welding.png`, `m25-fx-sheet.png`, `m25-ui-fx-emitters.png`; scripted UI test (add 3 → place →
      F9 → WM_CLOSE) exit 0. Still open: raster only (no PT emitters), no collision / light-list
      contribution / cone-box-line shapes / viewport gizmo / drag control.
- [x] **Finishing stack UI** (M26, 2026-12-24): Studio -> Finishing top "Finishing stack" overview - 9 rows in
      fixed pipeline order (Camera filter, Effect card, LUT, Split toning / detail, Lens dirt, Overlay image, FX
      layer, FX emitters, Particles) with summary values and On/Off toggles (Effect card off, LUT off, Lens dirt
      off, Overlay image on/off, FX layer off, Clear emitters); `Lens dirt` section (procedural display-space
      dust specks + soft smudges + 2 scratches in `composite_ps`, lit by bright display luma, `lens_dirt` 0..1.2
      default 0, `--lens-dirt N`, settings `lens_dirt`); `Overlay image` section (user PNG/JPG/WebP/BMP via
      `pkg/image`, `vx_set_overlay_image` -> SRV slot 78 / composite `t6`, blend Normal/Screen/Add/Multiply/
      Overlay/Soft Light, fit Fit/Fill/Stretch, opacity, source alpha respected, coverage alpha kept; CLI
      `--overlay-image PATH[,OPACITY[,BLEND[,FIT]]]` + `--overlay-opacity/-blend/-fit`; works live, raster + DXR PT
      stills, JPG, batch and animations). `SceneParams` 656 -> 688 B, `VxSceneGpu` 688 -> 720 B (`overlay[4]` @688,
      `lens_dirt[4]` @704), post root signature 6 -> 7 SRV tables (`t6` overlay), SRV heap 78 -> 79; 241 tests green
      (5 new), check ok, lint 0, debug layer 0 errors, 20 s idle flat 425.7 MB, captures `m26-*` + scripted
      PostMessage test `target/m26-ui-test.ps1`. Still open: drag-reorder / duplicate / delete layers in the stack,
      camera-filter cards with hover preview, per-layer masks, per-rig lens dirt defaults, overlay transform gizmo.
- [x] **Recipes** (2026-12-23): 7 one-click bundles (`diorama_card`, `cinematic_vista`, `close_up_portrait`,
      `night_hub_poster`, `snow_postcard`, `ocean_view`, `vertical_story`) wired to the Quick recipe chip,
      Studio → Look → Recipes grid and `--recipe ID` — each sets look/filter/FX/aspect/template/camera/FOV/time
      + DOF/tilt/water/particle/flare/exposure tweaks (`apply_recipe`); explicit CLI flags override.
- [x] **Find a shot** (auto scout, 2026-12-23): `block_is_interesting`/`shot_block_weight` classify build
      blocks vs natural terrain during `load_region`; per-chunk stats ranked with adaptive horizontal NMS
      + camera eye/ray clearance → top 5 candidates (`shots:` load log); Quick chip `Find a shot`/`Shot i/N ▾`
      cycles, `Ctrl+Shift+F`, Studio → World list + `Next shot`, `--shot N`, toast `"<Block> · N blocks"`.
      Still open: candidate thumbnails, clip-region fit, player-placed tracking.
- [x] **22 look presets in Featured + Classics rows; world-mood look suggestion** (2026-12-23, M20):
      `LOOK_IDS` 22 rigs in PLAN §6.4 order — Featured 12 (`golden_hour` default, `clean_daylight`,
      `blue_hour`, `starry_night`, `snowfall`, `snow_spires`, `ocean_aerial`, `mirror_palace`,
      `diorama_white`, `golden_aerial`, `pastel_dream`, `moonlit_hub`) then Classics 10
      (`vanilla_morning`, `clear_noon`, `sunset_drama`, `artemis_night`, `aurora_night`, `dark_peaks`,
      `winter_overcast`, `neon_night`, `neon_city`, `noir`); the 8 original rigs keep their tuned
      values (golden_hour / diorama_white / pastel_dream / noir stills SHA-256 identical to
      pre-M20); 14 new rigs fill all `LightRig` fields from the `scene.builtin_presets()` data +
      tuning (snowfall heavy flakes/bokeh; ocean_aerial wave 1.4/refl 1.3; mirror_palace pink/teal
      Gradient + mirror-calm water + golden_warm; golden_aerial tilt-shift 0.45; moonlit_hub night
      stars/moon 1.6; vanilla_morning low morning; clear_noon crisp micro 0.7; sunset_drama god
      rays 1.0 + flare 0.75 + leak; artemis_night indigo + halation/warm tint; aurora_night navy/
      teal horizon glow + stars; dark_peaks cool overcast contrast 1.14; winter_overcast cool
      whiteout + light snow; neon_night bloom 0.45/emissive 1.9/leak/star; neon_city dusk bloom
      0.5/emissive 1.8). `look_cycle`/`look_id_at`/`look_title`/`look_index_of`/`look_category`/
      `look_default_filter` (golden_warm for mirror_palace/golden_aerial/sunset_drama)/
      `look_fallback_time` cover all 22; `--preset` accepts every id or label (case/space/hyphen
      tolerant, bad → exit 2); `time_in_rig`/`apply_filter`/`apply_fx`/tweaks/recipes/settings
      paths preserve the new fields. Studio → Look → Preset now has `Featured` (12, 2×6) and
      `Classics` (10, 2×5) sections (`CID_B_PRESET0..+21` = 300..321, `StudioRows` cap 96 → 128).
      World-mood suggestion: `scan_water_metal_rules_clip` also records the surface palette (top
      non-air block per XZ column, snow/ice-family tops vs water-class tops; total non-air/snow
      kept for reference since CardyCraft is 0.9% snow/ice of all non-air vs 82% of surface
      columns) + total non-air/snow; `MoodStats`/pure `suggest_look` thresholds (empty →
      golden_hour; snow/ice ≥ 8% → snow_spires; water ≥ 14% → ocean_aerial; emissive ≥ 12/chunk
      or ≥ 2% → neon_night; else golden_hour), `mood_why`/`mood_suggest_line` load log
      (`suggested look: snow_spires (snow 82% water 14% emissive 8/chunk)` on CardyCraft r5).
      `QuickState.suggested_look`/`suggestion_active`/`suggestion_txt`/`look_picked`/
      `suggest_enabled` + `SuggestionGate`/`offer_suggestion`/`apply_suggested_look`; Quick
      canvas chip `Suggested: Snow Spires` with accent dot under the camera chip (click applies
      look, clears chip, toast), Studio Look row "For this world: <Name>" + `Apply suggestion`
      button while live; explicit `--preset`/`--recipe`, any look pick (session) or `--suggest
      off` hides it (log still prints). 208 app tests (+3), check ok, lint 0, build ok, all 22
      `--preset` ids exit 0, bad args exit 2, `--frames 60` / demos exit 0, debug layer 20 frames
      `--preset neon_night` 0 errors; 20 s idle memory flat 416.1 MB Quick / 416.4 MB Studio Look
      (spread ≤ 0.1 MB); scripted UI `target\m20-ui-test.ps1` (chip click → Snow Spires + chip
      gone + F9 still, Studio grid capture, `--preset neon_night` hides chip, WM_CLOSE exit 0, no
      leftover voxel). Captures `m20-presets-sheet.png` (4×4, 14 new + golden_hour/snow_spires
      refs), `m20-preset-<id>.png` × 16 (1280×720), `m20-ui-suggest.png`,
      `m20-ui-suggest-applied.png`, `m20-ui-presets.png`, `m20-ui-preset-explicit.png`. Still
      open: no aurora ribbon, no moon phases/`moon_size` modelling, ocean_aerial look-only (no
      wave geometry/planar mirror/ocean generator), suggestion has 4 outcomes + surface-only
      recompute on load/reload (not remesh), gradient-backdrop looks show lower colour at low
      orbit elevation, no preset thumbnails/user-editable presets.
- [x] **App UX pass: home/empty state, world picker, recent worlds, live world switching, System theme**
      (2026-12-23, M22): `app/home.blood` (pure/tested) — `HomeState`/`HomeLayout`/`HomeAction`,
      `home_layout` (centered 560 px card: amber mark + "Voxel" 28 px, "Open a Minecraft world to start",
      hint, amber **Open folder…**, quiet **Try the demo scene**, inline danger error line, up to 5 recent
      rows name + dim path + `Open →`, footer `Assets: <jar>` + `Voxel 0.1 · Blood`; dark/light themes,
      hover states, scrim over the gradient demo backdrop), `home_on_event` (clicks, Enter = open folder),
      `draw_home`, QuickState recents helpers (`set_recents`/`record_recent`/`remove_recent`, cached labels +
      short paths). Startup precedence `choose_start_mode` (pure): explicit `--world` > explicit
      `--demo mesh|gradient` > settings `last_world` (exists, not `--home`, not `--no-settings`) > **home**
      (no args now opens home, not the mesh demo); new `--home` flag; `--help` updated. Native
      (`vx_win32.c`/`vx_gpu.h`/`abi.blood`/`gpu.blood`/`package.blood` libs `ole32 oleaut32 advapi32 uuid`):
      `vx_open_folder_dialog` (modal `IFileOpenDialog`, `FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|
      FOS_NOCHANGEDIR`, STA COM init/uninit balanced, UTF-8 path out safely truncated, owner = app hwnd,
      env test hook `VOXEL_TEST_WORLD_PICK=<folder>`), `vx_system_light_theme` (`RegGetValueW`
      `AppsUseLightTheme`: 1/0/-1), `WM_DROPFILES` + `vx_take_dropped_path` (drag-drop folder on home/world).
      Blood API `App.open_folder_dialog(title) -> Option<str>`, `App.take_dropped_path()`, `system_light_theme()`.
      World load split into `prepare_world` (validate: root/level.dat/jar/pack/tints/regions — nothing
      touched on error) + `commit_world` (region load, Orbit reset, clip off, suggestions/shots recomputed,
      world chip label, load report); `init_mesh_demo` for the home demo button. **World chip**: real
      `world_name` shortened to ~24 bytes UTF-8-safe + ` ▾` (`world_chip_label`; "Christmas Island" hard-code
      removed); click world chip (Quick & Studio) → folder picker → **live switch** in the running app
      (`world switched: <old> -> <new> (N ms)` + full load report, toast, rollback to previous world if the
      region load itself fails; per-world state reset, material rules + settings kept, `last_world`/recents
      updated + persisted); Studio → World new "Open world" section (amber **Open world…**, `Recent worlds
      N saved` info row, up to 5 recent buttons loading that path). Settings: `last_world: str`,
      `recent_worlds: Vec<str>` (trim, case-insensitive `/`≡`\` dedupe, cap 8; old files → "" / []).
      System theme: `resolve_theme_name(appearance, system_light)` / `appearance_summary(...)` (System+1 →
      Light, System+0/-1 → Dark, explicit overrides), `q.system_light` refreshed at title cadence while
      System, Studio Settings "Resolved theme" shows `Light/Dark (System)`, home uses the same theme.
      Verified: 216 tests (+7), check ok, lint 0, build ok, `--frames 10 --home --headless` exit 0, demos
      exit 0, CardyCraft `--frames 10` exit 0; `VX_D3D12_DEBUG=1` home 20 frames 0 messages/0 errors,
      world 0 errors (20 pre-existing ClearRenderTargetView warnings); memory flat 20 s idle home 255.8 MB
      (spread 0.0), world 413.0 MB (spread 0.0); 3 live chip switches 416.2 → 380.9 → 390.6 → 388.7 →
      381.8 MB settled; scripted `target\m22-ui-test.ps1` exit 0 (home invalid pick → inline error; home
      Open folder… → Skyfrost load in 417 ms + F9 still; chip click CardyCraft → Skyfrost in 464 ms +
      F9 + WM_CLOSE exit 0; temp-LOCALAPPDATA recents/last_world persistence, no-args reopen last world,
      `--home` override, missing recent → inline error + removed + last_world cleared, Studio recent row
      click switch 442 ms, home Try the demo scene → demo mesh, no leftover voxel); captures
      `m22-home.png`, `m22-home-light.png`, `m22-home-error.png`, `m22-home-recents.png`,
      `m22-home-missing.png`, `m22-after-load.png`, `m22-ui-chip.png` / `m22-switch.png`,
      `m22-reopen-last.png`, `m22-ui-world-tab.png`. Still open: drag-drop not scripted (native path only),
      recent display names not persisted (folder leaf until reloaded), no recent thumbnails / per-world
      settings / "Close world", synchronous ~0.45 s switch hitch, modal picker blocks the frame loop,
      byte-based chip truncation.
- [x] **Overlay / watermark layers** in UI (M26, 2026-12-24): Studio -> Overlay branding editor - inline
      Credits / Mark text fields (native `WM_CHAR` -> `VX_EV_CHAR` / `Event.Char` input, UTF-8 append + Backspace,
      Enter/Esc/click blur, global shortcuts suppressed while focused), `Load logo...` / `Clear logo` via native
      `IFileOpenDialog` image picker (`vx_open_file_dialog`, `VOXEL_TEST_FILE_PICK` hook), logo size/opacity +
      credits size/opacity sliders, logo info row; branding text/paths/scales persisted in `settings.json`, CLI
      `--credits/--mark/--logo` (+ `--logo-scale/-opacity`, `--credits-scale/-opacity`); `still_layout_brand`
      honours scales (logo box clamped inside the frame), `build_still_overlay` honours opacities (image quad alpha
      + text/shadow alpha; defaults pixel-identical), Clean/Cinema draw credits/mark only when the text differs
      from the `credits`/`logo` placeholders (Gallery always shows them); Quick frame guide shows real truncated
      text and dims `logo` when a logo is loaded. Still open: world-plane watermark placement + gizmos, multi-layer
      watermark stack with per-layer transforms / anchors / blend / tint / shadow / drag-reorder, text
      selection/clipboard, freehand masks.
- [~] **Settings persistence** (`%LOCALAPPDATA%\Voxel\settings.json`), Appearance System/Dark/Light default,
      recent worlds, adapter selector, output folder picker, open-folder dialogs. **Done:** settings.json
      persistence (M12) + `last_world` / `recent_worlds` (cap 8, case-insensitive dedupe) round-trip;
      Appearance → System follows Windows `AppsUseLightTheme` via `gpu.system_light_theme()`
      (1 → light, 0/-1 → dark, live-refreshed; `--theme` explicit override; Studio "Resolved theme" row
      shows `Light/Dark (System)`); native folder picker `App.open_folder_dialog` (`IFileOpenDialog`,
      `VOXEL_TEST_WORLD_PICK` hook) + drag-drop (`WM_DROPFILES`); home screen, recent worlds, reopened
      last world (M22 below). **Still open:** adapter selector, output folder picker (output dir is still
      `--out` / settings `out_dir`), per-world settings, recent thumbnails.
- [x] **Camera modes + region streaming** (2026-12-23): Orbit / Fly / Iso (`Tab`/`C` cycle, `--camera`,
      `--center`/`--center-chunk`/`--fly`), Shift+RMB/MMB pan, Fly WASD/QE + RMB look + Shift×4/Ctrl×0.25 +
      wheel speed, Iso ortho orbit + wheel `iso_size`, Home spawn/player, `[`/`]` time, `H` hide UI, stills in
      every mode; synchronous region re-center reload (`region:` line, reuse + old GPU mesh destroy, memory
      flat over 11 reloads; 0.52–0.75 s hitch at radius 5). Still open from this item: `F11` fullscreen,
      `P` time-lapse, `V` compare, `F` focus; no async streaming/prefetch ring, no Walk mode, no click-pick focus.
- [x] **Per-block / per-zone material overrides (Materials)** (2026-12-23, M15): `app/materials.blood`
      rule model (selector globs, scopes World/Single/Box/Connected with captured sorted positions,
      class Water/Glass/Ice/Emissive/Metal/Foliage/Snow/Stone, texture layer, tint multiplier, light
      colour/power/intensity/radius; `materials.json` persistence; `--mat` CLI), `mesh/overrides.blood`
      + `mesh_chunk_at_ov` (per-state bound `MatOverrides`, effective neighbor-info grid and
      cross-chunk culling/AO, texture/tint overrides), light/water/metal scans + state inventory
      (remesh re-bakes/re-meshes without chunk re-decode, 584–742 ms radius 5, `materials:` log line),
      Studio 8th `Materials` tab (inventory pager, live editor, scope + viewport pick via
      `camera_pick_ray`/`raycast_blocks` DDA, rules list, clear all); 110 mesh/gpu/app tests (+19),
      lint 0, captures `m15-*`. Still open: per-block emissive surface gain (needs vertex data), brush
      painting, per-world/scene rules, undo, rules list > 10 rows shown.
- [x] **Diorama clip region** (2026-12-23, M17): world cut to a cylinder or box with an inclusive
      Y range, hard cut edges + closed underside. `app/clip.blood` (`ClipRegion`/`ClipShape`/`ClipArg`,
      `clip_active`/`clip_contains` on block cells at centre +0.5, `clip_chunk_maybe_intersects`,
      `clip_bounds`, `clip_from_pivot` (default cylinder r=26, −14..+34), `clip_same`,
      `clip_to_mesh`, `clip_describe`, CLI parsers); `mesh/clip.blood` `MeshClip` + `mesh_chunk_clip`/
      `mesh_chunk_at_clip` (clipped blocks are air for emission/culling/AO across section/chunk
      borders + overrides; outside chunks/sections skip; existing signatures keep `MeshClip.none()`);
      every region scan clip-aware (emissive lights, water/metal + water level, Find-a-shot stats +
      camera clearance, Materials state inventory); clip remesh via `remesh_region` without chunk
      re-decode (`clip: enabled cylinder r=24 center=(499.3,899.8) y=[54..98], 15 chunks (14
      meshed), 18626 quads (157 ms)`; radius 5 remeshes 66–240 ms on, 433–540 ms off); Studio Camera
      tab `Clip region` section (toggle, Shape cycle, Radius or Half width/depth 8..120, Bottom/Top
      offset −80..0 / 0..120, `Center on pivot`, cached `Clip` info row; sliders apply on drag end);
      `diorama_card` recipe = clip cylinder r=24 around the pivot, −14..+30, camera elev 22 / dist
      68 (other recipes clip off; `set_look` keeps the clip); CLI `--clip cylinder,R|box,HW,HD`,
      `--clip-y BOT,TOP`, `--clip-center X,Z`, `--no-clip` (`--clip` > recipe > settings > off);
      settings `clip_enabled/clip_shape/clip_radius/clip_half_w/clip_half_d/clip_bottom_off/
      clip_top_off` round-trip. 197 workspace tests (+9: 4 mesh, 5 app), lint 0, check ok, debug
      layer clean, `--frames 60` with/without clip exit 0, demos exit 0, 20 s idle flat (316.5 MB),
      3× clip toggles bounded (329→470s→345 MB after settle, exit 0), no-clip radius-4 geometry
      unchanged (607,395 quads, still mean diff 2.54/255 vs `still-diorama-card.png`), PT clip still
      works. Captures `m17-diorama-floating.png`, `m17-diorama-floating-pt.png`,
      `m17-clip-golden.png`, `m17-clip-box.png`, `m17-ui-clip.png` (+ `-box`/`-radius`). Still open:
      clip-region frame helpers ("frame clip region" / "fit clip region to frame" / "copy region
      from selected bounds", P1), soft cut feather, viewport outline/gizmo + drag center, multi-region
      (PT mist cloud sea landed in M21 below).
- [ ] **Dimensions switcher**, mini-map, bookmarks.

### Output (M6 remainder)
- [x] **Accumulation / supersample** still mode (jittered samples, exposure locked). (2026-12-23: `--samples
      N` 1..32 + Studio Samples cycle 1/4/8/16 + settings `samples`; Halton(2,3) sub-pixel view-proj jitter in
      `app/still.blood`, N full stills averaged in linear light on CPU with coverage alpha; 1 sample = direct
      legacy path. 1080p 111 ms s1 / 523 ms s8; 4K 397 ms s1 / 2169 ms s8. Still open: time-budget
      accumulation with progress/cancel, tiled 8K, 16-bit/EXR resolve.)
- [x] **JPG / WebP** export + quality; **transparent-background PNG** (alpha matte). (2026-12-23: `StillFormat`
      Png/Jpg/Webp, `--format`/`--quality` 1..100 default 92, `--render` extension inference, Studio Format
      cycle + settings; `png_encode`/`jpeg_encode` 4:4:4/`webp_encode` lossless VP8L; `--transparent` +
      `backdrop_kind = 4` alpha matte through clear/sky/world/composite/DOF/FXAA/UI overlay/readback, Studio
      "Transparent bg" toggle; transparent JPG flattens over white. WebP has no lossy quality option in
      `pkg/image`; no Studio quality row yet.)
- [x] **Batch render** (all 7 recipes, CLI + in-app queue). (2026-12-23: `--batch DIR` + `--batch-recipes` +
      `--batch-size` → `<n>-<recipe-id>.<ext>` at each recipe's aspect/template with per-recipe light select,
      `batch: n/7 …` + `batch done: 7 files in 404 ms` at 1280×720 headless; Studio Render `Render batch`
      queues one recipe per frame at a 1280-long-edge preview, toasts `Rendered n/7` → `Batch: 7 saved`,
      restores pre-batch state.)
- [x] **Shots list** (named shots: save camera + look + output size + watermark state, re-render one/all).
      (2026-12-24: new `app/shotlist.blood` `NamedShot` full state snapshot (camera/scene focus/path/FOV,
      look/time/tweaks/filter/FX/card/custom card/LUT/split+detail/emitters, branding text/logo/scales/
      opacities, overlay image path/opacity/blend/fit, lens dirt, aspect/template/size/format/quality/
      transparent/samples/renderer/PT, clip region, region chunk + world anchor, world path) in
      `%LOCALAPPDATA%\Voxel\shots.json` (readable JSON, `VOXEL_SHOTS_PATH` override, case-insensitive
      upsert in place, cap 64, 48-byte UTF-8 names, corrupt/partial decode graceful) + pure list/state/
      summary/file-name helpers; Studio -> Render -> Shots section (inline Shot name field + Save shot,
      saved list rows with summaries + Load/Update/Delete/Render, Render all, Last shot status, empty
      state; Load applies full state live incl. logo/overlay upload + LUT sync + camera snap + clip
      remesh; Render/Render all snapshot+restore state and render each shot with its own aspect/template/
      size/format into `<dir>/<safe-name>.<ext>`); CLI `--save-shot NAME`, `--use-shot NAME` (defaults ->
      settings -> shot -> explicit CLI flags), `--render-shot NAME DIR`, `--render-all-shots DIR`,
      `--list-shots` (`--shot N` Find-a-shot untouched); verification: 245 tests (4 new), lint 0,
      `--render-shot` == `--use-shot --render` SHA-256 identical, 5-shot `--render-all-shots` + scripted
      UI flow (save/load/update/delete/render/render-all) + debug-layer 0 errors + 20 s idle flat
      423.3-424.6 MB (spread 1.3 MB); captures `m27-ui-shots.png`, `m27-ui-shots-loaded.png`, `m27-shots-sheet.png`.
      Remaining: per-shot material override sets, thumbnails, encoding preview, drag reorder, rename UI,
      cross-world auto-switching in render-all/Studio, video/animation shots, list paging beyond 16 rows.)
- [x] **Output presets UI** (aspect × size table: 1080×1080, 1920×1080, 3840×2160, 2160×3840…), remembered target.
      (2026-12-23: full aspect set 16:9 / 1:1 / 4:5 / 3:2 / 9:16 / 2.39:1 with live frame guides + per-aspect
      default still sizes/templates, 8 Render size presets incl. 2160×3840, remembered target via settings.json.)
- [x] Windowless CLI render path (no warm-up window) for automation. (2026-12-23: `--headless` →
      `VX_APP_HIDDEN 0x4` hides the window; frame pump/offscreen still paths unchanged, byte-identical PNGs vs
      windowed with `--clock S`; works with `--render`, `--batch`, `--frames`; a hidden Win32 window is still
      created, not a windowless device path.)
- [x] Clipboard copy of last still; open output folder. (2026-12-23: `vx_clipboard_copy_png` registered "PNG"
      format, `vx_open_folder` ShellExecuteW, `App.copy_png`/`App.open_folder`; Studio "Copy last still"
      (highlighted while PNG bytes kept) + Ctrl+C + "Open folder"; clipboard verified via Windows clipboard —
      exact 284,402 PNG bytes; JPG/WebP/batch clears the copy buffer.)

### Extras / M7
- [x] **DXR 1.1 path-traced stills (Phase 1)** (2026-12-23, M16): opt-in offscreen still renderer
      (`--renderer raster|pathtrace`, `--pathtrace`, `--pt-samples N` 1..512 default 32, `--pt-bounces N`
      1..4 default 2; `SceneParams.pt_samples`/`pt_bounces`, `VxSceneGpu.pt`; `Stats.dxr`/`dxr_tier`,
      `VX_STATS_FLAG_DXR`; load line `dxr: tier 1.2`; RTX 3060 tier 1.2; `VX_NO_DXR=1` + no-DXR raster
      fallback with note, exit 0). Native: DXR-qualified raytracing state object
      (`pathtrace_dxil.inc` lib_6_3 exports RayGen/Miss/ClosestHit/AnyHit, hit group
      `TriangleHitGroup`, payload 48 B, recursion 8), global root sig (per-sample `VxPtGpu` CBV ring
      512x512 B, 64-light CBV, unified vertex/index/mesh-record root SRVs, texarray+TLAS table,
      accumulation root UAV), SBT (3x64 B), resolve PSO (`pathtrace_resolve.hlsl`, RGBA32F acc ->
      RGBA16F still HDR), geometry cache (~109.5+20.5 MB at radius 5, keyed by mesh revision), per-still
      BLAS per unique mesh + TLAS over opaque+translucent draws with UAV barriers, per-sample
      DispatchRays + accumulate, existing `run_post` (bloom/god rays/FX/particles/exposure/ACES/grade)
      + overlay/logo/readback tail unchanged (DOF/tilt-shift off, FXAA off in PT). Transport: Halton
      jittered primary (persp+ortho), analytic sky + backdrop kinds + approximate single-plane clouds,
      sun cone NEE soft shadows (0.014 rad), 64 point lights NEE with shortened shadow rays, GGX
      specular, emissive x3, metal flag, AnyHit alpha cutouts, cosine hemisphere bounces up to 4,
      water/glass/ice Fresnel reflection + tinted straight-through transmission + ripple normals with
      transparent shadows, primary-hit fog, transparent alpha coverage. App: Studio Render `Renderer`
      cycle + `DXR path tracing` info row + `PT samples` (8/16/32/64) / `PT bounces` (1/2/3) rows when
      PT selected; settings `renderer`/`pt_samples`/`pt_bounces` round-trip; in-app F9/Render still/
      batch use the selected renderer; PT log `still saved: ... (WxH, pathtrace N spp, M ms)`. Verified:
      188 tests (+1), check ok, lint 0, debug layer 0 errors (only pre-existing clear-value warnings),
      raster `--frames 60`/demos unchanged, fallback + bad flags exit 2, PT transparent matte, batch
      subset + settings persistence, 20 s idle flat (468.9 MB), 5x F9 PT peak bounded (881.8 -> 913.2
      MB, settles 687 MB). Timings (CardyCraft radius 5, GPU/save): 720p 16 spp 405/454 ms, 32 spp
      615/664 ms, 64 spp 954/1009 ms; 1080p 32 spp 1142/1248 ms. Captures `m16-raster-golden.png`,
      `m16-pathtrace-golden.png`, `m16-pathtrace-diorama.png`, `m16-pathtrace-night.png`,
      `m16-ui-render-pt.png`. (Denoiser, BLAS cache, PT clouds/mist parity + foliage translucency
      landed in M21 below.) Still open: TLAS rebuild per still, DOF/tilt-shift parity, micro-PBR
      derived normals, caustics/water absorption/refraction bending, lens-flare occlusion in PT,
      live PT viewport, 4K transient accumulation (133 MB).
- [x] **Stylised effect cards** (2026-12-23, M19): display-space style pass (`style_ps` in
      `post.hlsl` / `post_dxil.inc`) on the LDR intermediate between composite and FXAA/swapchain
      (`ldr_styled` RTV 11 / SRV 76, SRV heap 77, RTV heap 12; `post_style_pso` on the existing
      post root signature; kind 0 or amount 0 skips the draw, no-style still byte-identical to
      pre-M19). `VxSceneParams` 520 -> 560 B (`style_kind` @520, `style_amount` @524,
      `style_param` @528, `style_param2` @532, `style_rgb[3]` @536), `VxSceneGpu` 592 -> 624 B
      (`style` @592, `style_rgb` @608). Cards: 1 cel/toon (3-6 luma bands + 3x3 Sobel ink
      outline), 2 pixelate (4-48 px), 3 posterize (2-16 levels), 4 halftone (45 deg dots,
      4-24 px cell, ink+paper), 5 dither (Bayer 4x4, 2-8 levels), 6 CRT (barrel curvature +
      black border, scanlines, phosphor mask, vignette), 7 RGB split (radial 2-16 px), 8
      sketch/crosshatch (Sobel edges + paper + hatching); ink colour `style_rgb` for
      cel/halftone/sketch. `app/style.blood` (pure helpers, param mapping, outline cycle
      Black/Ink navy/Neon amber/White, `--style` / `--style-color` parsers), `LightRig`/
      `QuickState` style fields (stamped in `current_rig` after filter/FX so filters never
      scale it; `set_look` keeps it; recipes + reset-all reset to None; batch snapshot restores
      it), Studio Finishing "Effect card" section (Card cycle, Strength, Param + dynamic hint,
      Outline for Cel/Sketch, Active summary) + Active effects row, settings `style_kind`/
      `style_amount`/`style_param`/`style_outline`; CLI `--style KIND[,AMOUNT[,PARAM]]`
      (off|cel|toon|pixelate|posterize|halftone|dither|crt|rgb_split|sketch; bad -> exit 2),
      `--style-color R,G,B`. Verified: 205 tests (+3), check ok, lint 0, build, `--frames 60
      --style cel` / demos debug-layer clean, no-style MD5 identical to pre-M19, raster/PT/
      FXAA-off/transparent/JPG/anim stills, settings e2e byte-identical, scripted Studio test
      exit 0, 20 s idle flat (415.1 MB world, 415.4 MB Studio), captures `m19-style-sheet.png`
      2x3 + cel/pixelate/halftone/crt/rgb-split/dither/posterize/sketch, `m19-ui-style.png`
      (+ none/ink). Still open: single card only (no reorderable stack/masks), no watercolour
      card, no outline-thickness slider, custom colours not persisted, no Quick chip.
- [x] **Finishing depth: custom `.vxshader` HLSL cards, `.cube` LUT import, split toning, sharpen/clarity**
      (2026-12-23, M23): (1) **Custom `.vxshader` cards**: drop-in folder `%LOCALAPPDATA%\Voxel\shaders`
      (`--shader-dir` / env `VOXEL_SHADERS`, samples `app/vxshader_samples/` neon_heat / dream_glow /
      lomo_frame), header directives `@name` + up to 4 × `@param id min max default`, fixed prelude
      (`cbuffer CustomCard b0`: `g_res`, `g_time_amt`, `g_p0` = 4 actual param values, `g_p1`, `g_col`,
      `g_extra`; `g_src t0` graded LDR sRGB-encoded, `g_samp s0` linear clamp), runtime dxc compile
      (`find_dxc`: `VOXEL_DXC` -> PATH -> newest Windows Kits `bin\*\x64\dxc.exe`; `-T ps_6_0 -E main -O3
      -Qstrip_debug -Qstrip_reflect` via `std.sys.Process` argv, temp files cleaned, first-line error with
      temp path stripped); native custom root signature (`b0` root constants 24 DWORDs, `t0` table, `s0`
      static sampler) + `custom_pso[0..15]` (`B8G8R8A8_UNORM`, VS `custom_vs` in `post.hlsl` so
      `float2 uv : TEXCOORD0` matches, writes `ldr_styled` through UNORM RTV 12 then `fxaa_ps` always
      runs); `vx_style_register_custom`/`vx_style_clear_custom`, `App.register_custom_style`/
      `clear_custom_styles`, `GpuError.StyleFailed`; `SceneParams` 576 -> 656 B (`style_param3` @576,
      `style_param4` @580, `style_custom_slot` @584, `lut_strength` @588, `split_strength` @592,
      `split_balance` @596, `shadow_tint[3]` @600, `highlight_tint[3]` @612, `sharpen` @624, `clarity`
      @628; `pad7[2]`/`pad8[4]`), `VxSceneGpu` 624 -> 688 B (`style2` @624, `grade2` @640, `split_sh`
      @656, `split_hi` @672); SRV heap 77 -> 78 (`VX_SRV_LUT_SLOT` 77), RTV heap 12 -> 13 (UNORM styled
      RTV 12); Studio Finishing Effect card: Card cycle built-ins + custom (`Custom: <name>`, failed =
      `Custom: <name> (error)`), dynamic param sliders (header label/min/max/default), Param hint,
      Active summary, **Reload custom cards** button (re-scan + recompile + re-register, keeps
      selection), `Custom cards: N loaded (M failed)` info row + Shader error row; startup/reload log
      `custom cards: …` + `vxshader <file>: <error>`; CLI `--style hlsl:<name>[,AMOUNT[,P0..P3]]`
      (alias `custom:`; unknown -> exit 2 listing available), `--shader-dir DIR`; custom selection
      not persisted (gap). (2) **`.cube` LUT**: `parse_cube_lut` (LUT_3D_SIZE 2..64, TITLE,
      DOMAIN_MIN/MAX, comments, N³ RGB lines, line-numbered errors, 1D rejected), `cube_lut_to_rgba8`
      strip (N x N*N, row = b*N+g, col = r), native `vx_set_lut`/`vx_clear_lut` (R8G8B8A8_UNORM strip,
      SRV 77, 1x1 dummy at init), post root sig + tables `t5` (8 root params), composite display-referred
      manual-trilinear LUT (linear_to_srgb -> 2 slice samples -> lerp by strength -> srgb_to_linear)
      after underwater tint / before vignette; samples `app/luts/` teal_orange / warm_film / bleach_cool
      (17³); CLI `--lut PATH|off`, `--lut-strength S`, `--lut-dir DIR`; Studio Finishing LUT section
      (cycle None + .cube files, LUT strength, Reload LUTs, LUT files info); settings `lut_name`
      (resolved on start), `lut_strength`. (3) **Split toning + sharpen/clarity** in composite:
      shadow/highlight tint weights by luma around `split_balance` (`w_sh = 1 - smoothstep(0, sb, l)`,
      `w_hi = smoothstep(sb, 1, l)`, multiplicative gains `2*tint`, 0.5 neutral) after mono / before
      warmth; sharpen 9-tap unsharp `* 0.55` + clarity 8-tap ring radius 10 px×h/720 `* 0.30` on linear
      HDR after DOF / before particles; Studio Finishing `Split toning & detail` (Shadow tint Off/Teal/
      Blue/Purple/Warm brown, Highlight tint Off/Warm/Cream/Cool, Split balance 0.2..0.8, Split
      strength 0..1 default 0.6, Sharpen, Clarity); CLI `--split-shadow`, `--split-highlight`,
      `--split-strength`, `--split-balance`, `--sharpen`, `--clarity`; settings `split_shadow`,
      `split_highlight`, `split_strength`, `split_balance`, `sharpen`, `clarity` (`grade_reset` in
      reset-all). Verified: 221 tests (+5: vxshader header/wrapper/dxc lookup, `--style hlsl:` args,
      custom selection/cycle/Studio rows+sliders/rig stamping, cube parser/conversion, LUT+split+
      sharpen cycles/sliders/settings), `blood check gpu app` ok, lint 0, build ok, runtime dxc compile
      3/3 samples, bad shader surfaced + app alive (exit 0), `--style hlsl:nope` exit 2 with available
      list, `--frames 60` custom+LUT exit 0 (0 D3D12 debug errors; only pre-existing ClearRenderTargetView
      warnings), no-feature still byte-identical (`--clock 2.0`, `--style off --lut off`), PT 16 spp +
      custom + LUT 531 ms, JPG + transparent (alpha via `src.a`) spot checks, 20 s idle flat
      (419.0 -> 418.9 MB world custom+LUT+split+sharpen; 406.5 -> 406.4 MB Studio Finishing, spread
      0.1 MB), scripted `target\m23-ui-test.ps1` exit 0 (Finishing capture, fix card + Reload 3 loaded
      1 failed -> 4 loaded 0 failed live, prev-cycle to Custom: Lomo Frame styled live view, F9 still,
      WM_CLOSE, no leftover voxel/dxc), captures `m23-lut-before.png` / `m23-lut-teal-orange.png`,
      `m23-custom-neon.png`, `m23-custom-glow.png`, `m23-pt-custom.png`, `m23-split-tone.png`,
      `m23-sharpen.png`, `m23-ui-finishing.png` (+ `-reloaded`, `-cycle`), `m23-ui-still.png`. Still open:
      per-card param / custom-card selection persistence, >16 cards, shader hot-reload watcher,
      reflection-driven UI (header only), extra shader textures/includes, single-pass only; LUT: single
      3D LUT (2..64), no 1D shaper/`.3dl`/PNG LUTs, no curves/HSL editor, no AgX, no before/after `V`;
      split tone has no colour wheels/midtone range; no lens dirt/overlay images.
- [x] **Camera paths & timeline + image-sequence / MP4 export** (2026-12-23, M18): `app/timeline.blood`
      (pure/tested) — `PathEase { Linear, Smooth }` (smoothstep), `CameraKey { time_s, eye, target,
      fov_deg }`, `CameraPose`, `CameraPath { keys, duration_s (2..120 s UI, default 12), easing }`
      on `QuickState.path`, `sample_path`/`sample_keys` (1 key static, 2 keys eased lerp, 3+ keys
      uniform Catmull-Rom with duplicated endpoints on eye/target, fov lerp, clamp to [0, duration],
      first/last pose holds), `path_view_proj`/`path_still_view_proj` (look-at + vertical-FOV
      perspective / still reprojection), `capture_key` (Orbit/Fly/Iso; Fly target = pos + forward*24),
      QuickState playback (`path_playing`, `path_playhead_s`, `path_preview`; Play/Pause loops at
      duration; scrubbing pauses + turns Preview on; pausing returns the interactive camera; q's
      orbit/fly/iso fields never overwritten), key editing (upsert-replace within 1 ms, sorted,
      cap 32, remove last, clear), cached HUD text (`Path 3.2s / 12.0s`) + viewport chip + timeline
      pill (key ticks + playhead). Studio Camera tab `Camera path & animation` section (Keys info,
      Add key here | Remove last, Clear path | Play / Pause, Easing cycle, Duration slider 2..120 s,
      Playhead slider 0..duration, Preview path toggle, FPS cycle 12/24/30/60, Render animation
      primary, Output + Last animation info rows); keys `K` add at playhead, `Shift+K` remove last,
      `L` play/pause. In-app animation queue (`anim_render_next`, one frame per UI frame through the
      still pipeline at current size/format/renderer (raster or DXR PT)/samples/template/credits/
      logo; frames `<out>/anim-<stamp>/frame-0001.<ext>…`, then ffmpeg → `<out>/anim-<stamp>.mp4`,
      toasts `Rendering i/N` → `Saved anim-….mp4`). CLI `--path-keys "t|ex,ey,ez|tx,ty,tz[|fov];…"`,
      `--path-ease linear|smooth`, `--path-duration S` / `--seconds S` (rescales key times),
      `--anim DIR` / `--anim-frames DIR`, `--video OUT.mp4`, `--fps N` (1..120, default 24); ffmpeg
      located via `VOXEL_FFMPEG` or `std.sys.which` (PATH), spawned through `std.sys.Process`
      (`std.sys.SystemProcess` layer in `main`, argv array, no shell); exit 5 on frame/encode
      failure with frames kept, exit 2 on bad args. 202 workspace tests (+4), check ok, lint 0,
      `--frames 60` / demos exit 0, debug layer clean; raster 3 s @ 12 fps 640×360 36 frames
      24–27 ms/frame + mp4 926 KB (1338 ms encode); PT 4 frames 320×180 8 spp JPG 102–133 ms/frame
      + mp4; scripted Studio test (K×3, Play preview, pause, F9 still, in-app Render animation 36
      frames 1280×720 50 ms/frame + mp4 2.9 MB) exit 0; 20 s idle flat 412.3→412.2 MB, 20 s playing
      flat 410.1 MB, 48-frame CLI run 410→383 MB bounded. Captures `m18-anim-sheet.png`,
      `m18-anim.mp4`, `m18-ui-camera-path.png`, `m18-ui-preview.png`, `m18-ui-anim.png`. Still open:
      no per-key easing/tangents/roll, no timeline keyframe drag/delete-one, no path persistence or
      `--path-file` JSON, time-of-day not per-key, synchronous ffmpeg encode (brief UI freeze), ffmpeg
      external, no audio/GIF/WebM/EXR.
- [x] **DXR polish — denoiser, BLAS/TLAS caching, PT mist band + volumetric clouds** (2026-12-23,
      M21): `SceneParams.pt_denoise` @560 (`VxSceneParams` 560 → 576 B; `VxSceneGpu` stays 624 B
      `pt.w` flag; `VxPtGpu.clouds.w`), CLI `--pt-denoise on|off`, Studio Render "PT denoise"
      toggle (`CID_G_PT_DENOISE = 209`), settings `pt_denoise` (default true), log
      `pathtrace N spp + denoise`, `still: ... + denoise (blas N reused, M built)`. Guides
      (`u1` guide0 = world normal+hit dist, `u2` guide1 = albedo+coverage; miss = cloud opacity)
      written on sample 0; `pt_denoise.hlsl` (`pt_denoise_cs` cs_6_0) 5-pass à-trous (steps
      1/2/4/8/16, 5×5 B3 kernel, weights normal exp(-24(1-dot)), depth exp(-16 rel),
      albedo exp(-6), coverage; sky only steps ≤ 4 px) ping-pong RGBA32F; resolve reads denoised
      buffer (`r0.w` flag + `t1`). Per-mesh BLAS cache (`pt_blas[]`) reused across stills until
      `mesh_revision`/geometry cache rebuild (flushed on reload/remesh/destroy); TLAS/acc/guides/
      ping-pong per-still transients. PT Miss: 14-step volumetric cloud slab march (same density/
      3 taps/powder/ambient/silver lining/moon as `sky.hlsl`), primary-miss horizon mist ray
      march (`dir.y < 0.03`, 12 jittered steps, extinction 0.10) + primary-hit `apply_mist`;
      backlit FLAG_LEAF translucency. Verified: 209 tests (+1: denoise parsing/clamping/Studio
      toggle/settings), check ok, lint 0, build ok, `VX_D3D12_DEBUG=1` PT 16 spp denoise+cache
      0 errors (3 pre-existing clear-value warnings), `VX_NO_DXR=1` fallback exit 0, bad flag
      exit 2, `--frames 60` Quick+Studio exit 0, raster still byte-identical to pre-M19 exe
      (SHA-256 `60AE14B5…`, `--clock 2.0`), transparent PT partial-coverage 0.33 % preserved.
      Timings 720p golden: BLAS cache 32 spp first 864 → repeat 728 ms GPU (~136 ms / ~16 %
      saved; 16 spp 460 → 379, 64 spp 1566 → 1489); denoise fixed overhead ~19 ms (2 spp 72.2 on
      vs 53.5 off); 16 spp repeat on 378.8 vs off 374.3/380.9 ms (saved 418/417 vs 420/422),
      32 spp 741.3/732.7 vs 727.1/727.2 (saved 781/773 vs 768/770), 64 spp 1489/1547 vs
      1440/1425 (saved 1536/1586 vs 1481/1466); 1080p 32 spp 1739/1819 ms once. Memory: 20 s idle flat 478.6 MB private; 5× F9 32 spp denoise on
      459.5 → 935.9/935.5/951.6/951.6/951.6 → 817.8 MB settled (bounded); 5× F9 16 spp 476.6 →
      952.8/981.6/974.1/988.2/974.3 → 819.4; clip/recipe reload batch rebuilds geometry cache +
      BLAS (15 then 178 built) peak 932.6 MB exit 0. Captures `m21-pt-golden-32-dn.png`,
      `m21-pt-golden-16-noisy.png` / `-dn.png`, `m21-denoise-ab.png`, `m21-pt-diorama-mist.png`,
      `m21-pt-clouds-day.png`, `m21-pt-night.png`, `m21-ui-render-pt.png`. Still open: no
      OIDN/temporal reuse/albedo demodulation; TLAS rebuilt per still; PT lacks DOF/tilt-shift,
      micro-PBR, caustics/water absorption/refraction, lens-flare occlusion, live viewport; 4K
      guide/ping-pong transient memory (≈1.3 GB with acc).
- [ ] EXR/HDR 16-bit output; layered exports.
- [x] Legacy version decoders (2026-12-23): 1.13–1.17 `Palette`/`BlockStates` (spanning <1.16, non-spanning
      1.16+, legacy biomes) and 1.8–1.12.2 `Blocks`/`Data`/`Add` + flattening table (`anvil/flatten.blood`, all
      real ids 0–252 + 255; unknown → `minecraft:legacy_<id>`); scan stats `legacy_chunks`/`legacy_unflattened`;
      9 new anvil tests. Remaining: `mcdata` legacy asset-pack layout (1.8–1.12 `textures/blocks/*.png` without
      blockstate JSON), legacy block-entity details, full biome id table.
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
