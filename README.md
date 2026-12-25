# Voxel

A native Windows render studio for **Minecraft: Java Edition** and **Bedrock Edition** worlds. Open a world
folder or `.mcworld` file, explore it in real time on the GPU, art-direct the look, and produce finished stills
and animations — cinematic renders, gallery cards, portrait stories, stylised prints — including optional
**DXR path-traced stills**, without ever leaving the app. Written in [Blood](https://github.com/anomalyco/blood)
with a thin C23/D3D12 native shim.

![Voxel — Skyfrost village render in Golden Hour](design/screens/hero-village.png)

**Status: complete.** The full plan has been built and verified against real worlds (1.8.9 legacy layout,
1.20.1, 1.21.4, 1.21.8, and a 26.3 snapshot with the new folder layout). No Minecraft assets are bundled:
textures and block models are read at runtime from your own `.minecraft` install or a resource pack.

## Gallery

| | |
|---|---|
| ![22 built-in look presets](design/screens/look-presets.png) **22 look presets** — featured + classics, plus world-mood suggestions | ![DXR path-traced still](design/screens/pathtrace-golden.png) **DXR path-traced stills** — denoised, with volumetric mist/clouds and leaf translucency |
| ![Cinematic vista recipe](design/screens/cinematic-vista.png) **Recipes & Find-a-shot** — one-click setups for cinematic vistas, dioramas, portraits, posters | ![Branded 1:1 gallery card](design/screens/branded-card.png) **Branding & frame templates** — Clean, Gallery (1:1) and Cinema (2.39:1) with credits, mark and logo |
| ![3D FX emitters](design/screens/fx-emitters.png) **3D FX emitters** — world-space sparks, fireflies, floating orbs, fairy dust | ![Stylised effect cards](design/screens/style-cards.png) **Stylised effect cards** — Cel, Pixelate, Halftone, CRT, RGB Split, Sketch, and custom HLSL cards |
| ![Camera path animation](design/screens/camera-path.png) **Camera paths & animation** — Catmull-Rom keyframes to PNG sequences or MP4 | ![Snowfall look](design/screens/snowfall.png) **Atmosphere** — volumetric clouds, weather particles, god rays, bloom, DOF / tilt-shift |
| ![Overlay image layer](design/screens/overlay-image.png) **Overlay image layer** — user PNG/JPG with blend modes and fit | ![Lens dirt](design/screens/lens-dirt.png) **Lens dirt** — procedural dust and smudges glinting in highlights |
| ![Portrait story 9:16](design/screens/portrait-story.png) **Six aspect ratios** — 16:9, 1:1, 4:5, 3:2, 9:16, 2.39:1 | ![Home screen](design/screens/ui-home.png) **Home screen** — folder picker, recent worlds, drag-and-drop |
| ![Named shots contact sheet](design/screens/shots-sheet.png) **Named shots** — save look, camera, branding and finishing state; re-render one or all from Studio or the CLI | ![Studio Render tab with Shots list](design/screens/ui-shots.png) **Studio → Render → Shots** — name field, Load / Update / Delete / Render per shot, Render all |
| ![Bedrock world render: The Great Cheese II](design/screens/bedrock-cheese.png) **Bedrock Edition worlds** — open `.mcworld` files or folders: LevelDB decoder + Bedrock→Java block-state mapping | ![Bedrock world render: Squid Game](design/screens/bedrock-squid.png) **Same pipeline, Bedrock input** — looks, finishing, stills, clips, shots and path tracing work on `.mcworld` worlds |

![Voxel Studio — Light theme](design/screens/ui-studio.png)

| | |
|---|---|
| ![Studio Overlay tab with branding editor](design/screens/ui-overlay-branding.png) **Studio → Overlay** — edit credits/mark text inline, load a logo, adjust sizes and opacity | ![Studio Finishing stack overview](design/screens/ui-finishing-stack.png) **Studio → Finishing** — layer stack overview, lens dirt and overlay image |

## Features

**Worlds & assets**
- Reads Java Edition Anvil saves (1.13–1.21.x native; 1.8–1.12 with block flattening; 26.x snapshot
  `dimensions/.../region` layout and `{id, properties}` palettes) and **Bedrock Edition `.mcworld` files or
  folders** (read-only decoder: LevelDB, v8/v9 subchunks, Bedrock block-state alias/property mapping to Java
  assets with the Java client jar; LegacyTerrain old chunks are reported as unsupported). Worlds are opened
  read-only.
- Assets from your `.minecraft` client jar, a resource-pack zip, an extracted folder, or a legacy 1.8–1.12
  asset layout (synthesised in memory: textures, blockstates, models). Blockstate/model baking, waterlogged
  and multipart states, biome tints, emissive block tables.
- Region streaming around the camera (orbit / fly / isometric modes), parallel chunk meshing with model-derived
  culling, vertex AO, cutout + translucent passes; diorama clip region (cylinder/box); per-block/per-zone
  material overrides (texture swap, water/glass/ice class, emissive colour/intensity/radius, metal, tint).

**Real-time renderer (Direct3D 12, HDR)**
- Procedural sky with sun/moon/stars, sun shadow map (PCF), hemisphere ambient, ACES tone mapping.
- Water and glass with screen-space reflections, caustics, shoreline foam, absorption, wave profiles.
- Volumetric clouds, weather particles (snow/dust/embers), god rays, bloom, FXAA, DOF / tilt-shift, lens
  flare, light leaks, star filter, derived micro-PBR relief and metals, backlit foliage, 64 emissive local
  lights, 3D FX emitters (sparks/orbs), lens dirt, overlay images.
- **DXR 1.1 path-traced stills** (opt-in): accumulation, à-trous edge-avoiding denoiser with normal/depth/
  albedo guides, BLAS cache, mist/cloud-sea, volumetric clouds, leaf translucency; raster fallback when DXR
  is unavailable.

**Looks, grading & effects**
- **22 look presets** (12 Featured + 10 Classics), 10 camera filters, 7 one-click recipes, world-mood
  suggestion, Find-a-shot camera framing.
- Finishing stack: split toning (shadow/highlight tint, balance, strength), sharpen, clarity, `.cube` LUT
  import with strength, 8 stylised effect cards + custom runtime-compiled `.vxshader` HLSL cards, lens
  flare / leaks / star / all, 3D FX emitters, lens dirt, overlay image.
- **Camera paths**: keyframed timeline (Catmull-Rom, linear/smooth easing, FOV per key), in-app preview,
  animation frame export and MP4 encoding (ffmpeg).

**Branding, overlays & output**
- Credits / mark text (inline editing in Studio), logo image (size, opacity), credits size and opacity,
  templates Clean / Gallery / Cinema, six aspect ratios, transparent PNG alpha matte.
- Stills up to 8K in PNG, JPG or WebP, accumulation supersampling (1–32 samples), batch rendering of all
  recipes, headless CLI for everything, clipboard/folder shortcuts.
- **Named shots**: save the full look, camera, branding and finishing state under a name, load/update/delete
  it, re-render one shot or all shots from Studio or the CLI.

**App**
- Default **Quick mode** with top bar, look chip, recipes, frame guide and keyboard shortcuts; **Studio**
  workspace with 8 tabs (Look, Finishing, Render, Overlay, World, Camera, Settings, Materials), including
  **Orbit Distance** and **View distance / streaming radius** sliders (1-16 chunks, persisted, live region reload;
  streaming re-centers on the focus chunk using the active view footprint, so wide Iso/Orbit shots stay inside the loaded region).
- **Studio → World minimap**: top-down map of the loaded region (top-most non-air block per column, coloured
  from the block textures with grass/foliage/water tints and relief shading) with camera view arrow, pivot,
  spawn/player dots and the diorama clip outline; **click or drag on the map to move the camera** there
  (Orbit/Iso move the orbit pivot to the clicked surface; Fly jumps `fly_pos` above the surface keeping
  yaw/pitch; moves the pivot too so an active clip centered on the pivot recenters on release; far clicks
  stream the region around the new spot).
- Home screen with native folder picker, recent worlds, live world switching, drag-and-drop, dark/light/
  System theme, persistent settings (`%LOCALAPPDATA%\Voxel\settings.json`).

## Building

Prerequisites: Windows 10/11 x64 (AVX2), Direct3D 12 GPU, **Blood 0.0.22**, Visual Studio 2022 Build Tools +
Windows SDK (with `dxc.exe`), LLVM/Clang, optionally ffmpeg. See [docs/building.md](docs/building.md) for
setup, toolchain upgrade notes, shader rebuild and debug variables.

```powershell
. .\.toolchain\env.ps1            # local helper: VS x64 env, LLVM, Blood on PATH
blood load .
blood check                       # ok
blood lint nbt anvil mcdata mesh gpu app bedrock tools/scan tools/bedscan   # 0 findings
blood test                        # workspace tests
blood bench                       # microbenchmarks (public bench_* functions)
blood profile app.main --static --release   # static code-size/L1I profile
blood build app.main --release --opt 3 --lto thin -o target\voxel.exe   # optimized build
powershell -NoProfile -File tools\stamp_exe_icon.ps1   # stamp voxel.ico into voxel.exe (Explorer icon)
# or: powershell -NoProfile -File tools\build.ps1      # build + stamp in one step
```

The app icon comes from [design/icon/voxel.ico](design/icon/voxel.ico): `gpu/native/vx_win32.c`
embeds the ICO bytes (`tools/embed_icon.ps1` regenerates `voxel_icon.inc`) and sets the window's
title-bar/taskbar `HICON` at startup, while `tools/stamp_exe_icon.ps1` adds `RT_ICON` /
`RT_GROUP_ICON` to `voxel.exe` so Windows Explorer shows the same icon.

## Usage

```powershell
target\voxel.exe                                        # home screen
target\voxel.exe --world "C:\path\to\world"             # open a Java world directly (Quick mode)
target\voxel.exe --world "C:\path\to\world.mcworld"     # open a Bedrock .mcworld file/folder
target\voxel.exe --world "C:\path\to\world" --studio    # start in Studio
target\voxel.exe --help                                 # full flag reference
```

Common CLI examples:

```powershell
# Cinematic raster still (Golden Hour, 16:9, 4K default per aspect)
voxel --world W --preset golden_hour --recipe cinematic_vista --render out\vista.png

# Named shot capture, list and re-render
voxel --world W --preset snow_spires --camera orbit --elev 24 --save-shot "Snow Spires"
voxel --list-shots
voxel --render-all-shots out\shots

# DXR path-traced still
voxel --world W --renderer pathtrace --pt-samples 32 --pt-denoise on --preset golden_hour --elev 14 --render out\pt.png --size 1920x1080

# Gallery card with credits + logo
voxel --world W --aspect 1:1 --template gallery --size 2048x2048 --credits "TITLE | BY AUTHOR" --logo logo.png --render out\card.png

# Finishing: style card, LUT, split tone, FX layer, overlay image, lens dirt, FX emitters
voxel --world W --style cel --style-color 255,158,26 --lut app\luts\teal_orange.cube --split-shadow teal --fx all \
      --overlay-image app\overlays\sample_vignette.png,0.8,overlay,fit --lens-dirt 0.9 --render out\graded.png

# Camera path frames and MP4
voxel --world W --path-keys "0|...|...;6|...|..." --seconds 6 --fps 24 --anim out\clip --video out\clip.mp4

# Batch all 7 recipes
voxel --world W --batch out\batch --format jpg --size 2560x1440
```

Key flags (see `--help` for every flag, range and default):
`--world DIR|FILE.mcworld`, `--jar PATH`, `--radius N`, `--demo mesh|gradient`, `--adapter N`, `--preset ID`,
`--filter ID`, `--recipe ID`, `--shot N`, `--suggest on|off`, `--time H`, `--elev DEG`, `--azimuth DEG`,
`--camera orbit|fly|iso`, `--center X Z`, `--fly X Y Z`, `--lights on|off`, `--particles MODE`,
`--fx off|flare|leak|star|all`, `--style SPEC`, `--shader-dir DIR`, `--lut PATH|off`, `--lut-strength S`,
`--split-shadow`, `--split-highlight`, `--split-strength`, `--split-balance`, `--sharpen S`, `--clarity S`,
`--lens-dirt N`, `--overlay-image SPEC`, `--overlay-fit fit|fill|stretch`, `--fx-emitter SPEC`,
`--clip cylinder,R|box,HW,HD`, `--clip-y BOT,TOP`, `--clip-center X,Z`, `--no-clip`, `--mat RULE`,
`--render PATH`, `--size WxH`, `--aspect A`, `--template clean|gallery|cinema`, `--samples N`,
`--format png|jpg|webp`, `--quality Q`, `--transparent`, `--renderer raster|pathtrace`, `--pt-samples N`,
`--pt-bounces N`, `--pt-denoise on|off`, `--credits TEXT`, `--mark TEXT`, `--logo PATH`, `--logo-scale S`,
`--logo-opacity S`, `--credits-scale S`, `--credits-opacity S`, `--out DIR`, `--batch DIR`,
`--batch-recipes a,b,c`, `--batch-size WxH`, `--path-keys SPEC`, `--path-ease`, `--path-duration S`,
`--anim DIR`, `--video OUT.mp4`, `--fps N`, `--save-shot NAME`, `--use-shot NAME`,
`--render-shot NAME DIR`, `--render-all-shots DIR`, `--list-shots`, `--theme dark|light|system`,
`--studio`, `--home`, `--no-settings`, `--headless`, `--clock S`, `--frames N`, `--w N`, `--h N`.

Settings, material rules, saved shots and caches live in `%LOCALAPPDATA%\Voxel\` (`settings.json`,
`materials.json`, `shots.json`). Stills are written to `%USERPROFILE%\Pictures\Voxel` by default
(`--out DIR` overrides).

## Project layout

| Path | What it is |
|---|---|
| `nbt/` | Pure-Blood NBT reader (big-endian tags, gzip/zlib payloads, bounded sizes/depth) |
| `anvil/` | World folder resolution, `level.dat`, region index, chunk/section decode (1.8 → 26.x) |
| `mcdata/` | Pack sources (jar/zip/folder), block-state registry, model baker, tints, emissive table, legacy asset synthesis |
| `mesh/` | Texture array bank, chunk/section meshing (culling, AO, tints, cutouts, translucent split), overrides, clip |
| `gpu/` | Blood wrapper over the native D3D12/Win32 shim; HLSL shaders in `gpu/shaders/` ([gpu/README.md](gpu/README.md)) |
| `app/` | `voxel.exe`: CLI, world/stream runtime, Quick mode + Studio UI, stills, DXR driver, animations, shots, settings ([app/README.md](app/README.md)) |
| `bedrock/` | Bedrock Edition world access (read-only): `.mcworld`/folder container, little-endian NBT, LevelDB (SSTable/WAL/MANIFEST), chunk/subchunk palettes, Bedrock→Java state/alias mapping + coverage report, chunk→`RawSection` bridge ([bedrock/README.md](bedrock/README.md)) |
| `tools/scan/` | CLI world scanner for Java worlds (world info, block inventory, biomes, block entities, timings) |
| `tools/bedscan/` | CLI inspector for Bedrock worlds (`.mcworld` or folder): versions, chunks, subchunk formats, block inventory, `--map` Java-asset coverage report |
| `design/` | App icon assets (`design/icon/`) and curated screenshots (`design/screens/`) |
| `docs/` | [docs/building.md](docs/building.md) — toolchain, build, shader rebuild, debugging |
| `benchmarks/` | Before/after benchmark summaries, microbenchmark output and static-profile notes ([benchmarks/README.md](benchmarks/README.md)) |
| `tools/bench/` | Repeatable end-to-end benchmark script (`run_bench.ps1`) |

Package-level docs: [gpu/README.md](gpu/README.md), [app/README.md](app/README.md),
[mcdata/README.md](mcdata/README.md), [mesh/README.md](mesh/README.md), [bedrock/README.md](bedrock/README.md),
[design/icon/README.md](design/icon/README.md).

## Tests

`blood test` runs the workspace suite: NBT reader, Anvil/flattening/legacy fixtures, pack/model/tint/emissive
resolution, meshing/AO/overrides, look rigs/Studio UI state, settings/materials/shots persistence, still
layout/branding, overlay/text-edit helpers, CLI parsers, and zero-allocation `@budget` guards. `blood bench`
runs the microbenchmarks; `blood profile app.main --static --release` reports per-function code size/L1I
pressure. GPU/render behaviour is verified separately with headless stills (`--clock 2.0` for deterministic
output), the D3D12 debug layer (`VX_D3D12_DEBUG=1`), and scripted UI runs.

## Performance

Optimized release builds (`--release --opt 3 --lto thin`) on an RTX 3060 Laptop, measured before/after
the optimization pass (full tables, microbenchmarks and static-profile notes in
[benchmarks/README.md](benchmarks/README.md)):

- **DXR path-traced still** (32 spp + denoise, 1280×720): GPU **682 → 343 ms** (−50%); 16 spp
  438 → 260 ms, 64 spp 1292 → 722 ms.
- **Java world stills:** radius-6 1080p wall **1578 → 1191 ms** (−25%); upload phase 359 → 108 ms
  with arena-batched GPU uploads; bake 15 → 8 ms.
- **Live Studio loop:** **129 → 184 fps** (+43%), last CPU frame 0.88 → 0.54 ms (frustum culling,
  parallel decode, cached light/sort, batched uploads).
- **Bedrock worlds:** Cheese wall **1140 → 809 ms**; 66 MB Zelda wall **2460 → 1664 ms**
  (chunk index 839 → 484 ms, region decode 183 → 16 ms via SSTable prefix scans).
- **Greedy meshing:** opaque quads −19% Java r4, −57% Bedrock Cheese; solid terrain collapses
  1536 → 6 quads.
- **Code size/L1I:** `studio_build_rows` 57.5 KiB → 704 B dispatcher, `bedrock.map_block`
  76.9 KiB → 3 KiB, `anvil.flatten_legacy` 34.9 KiB → 726 B; unused `scene` package retired;
  shared `scene_common.hlsli`; zero-copy FFI structs.

Reproduce with `tools\bench\run_bench.ps1 -Tag after`, `blood bench -k bench_`, and
`blood profile app.main --static --release`.

## Known gaps

- **Bedrock Edition worlds:** `.mcworld` files/folders now open and render in the app and CLI via the Bedrock
  decoder, Bedrock→Java state alias/property mapping and the Java client jar's assets; home has an
  **Open .mcworld…** picker, CLI `--world` accepts `.mcworld`, and shots/recents/streaming/remesh work the same
  as Java worlds. Remaining gaps: no Bedrock resource-pack/model baker (`blocks.json`/`models/*.geo.json`), so
  addon blocks without a Java counterpart (e.g. `sf_afm:*`) render as fallback cubes and are reported; old
  LegacyTerrain (`0x30`) chunks/worlds (Metro Industria's 8,678 legacy chunks) are skipped with a clear report;
  runtime-id palettes map to air; only overworld chunks render (Nether/End indexed but not loaded); biomes are
  uniform per chunk from the dominant surface id (classic ids 0..50, others fall back to plains); direction
  mappings are documented approximations. `bedscan --map` reports per-world Java-asset coverage (99.8–100% of
  visible blocks on the sample worlds).
- Entities are not rendered (static blocks, block models and block entities only); block-entity detail is
  limited (no signs/skulls/banners).
- LabPBR resource-pack `_n`/`_s`/`_e` maps are not read; surface relief is derived procedurally.
- Real-time viewport is raster only — DXR path tracing renders stills. Path-traced stills skip 3D FX
  emitters and do not yet do DOF/micro-PBR parity.
- Water is screen-space (no planar mirror pass or wave geometry displacement).
- Watermark/overlay layers are screen-space only (no world-plane placement or multi-layer transform stack);
  the finishing stack is fixed pipeline order with per-layer on/off, not drag-reorderable.
- No EXR/16-bit output, no temporal AA beyond FXAA + accumulation, no AgX tonemap, no dimensions switcher,
  mini-map, camera bookmarks, keymap editor, diagnostics HUD or adapter selector UI (use `--adapter N`).
- No 360° panoramas, distant LOD, or live path-traced viewport; MCP server was deferred.
- No high-level entities/weather simulation, no resource-pack download, no asset bake cache.

## Legal

Voxel is an **unofficial third-party tool**. It is not an official Minecraft product; it is not approved by or
associated with Mojang or Microsoft. It ships no Minecraft assets — worlds, textures, models, sounds and
fonts are read at runtime from your own Minecraft installation or a resource pack you choose. Worlds are
opened read-only; there are no accounts, telemetry, or network calls. Built-in presets, filters, effects and
the app icon are original works. Renders you make are generated from assets on your own machine — you are
responsible for how you use them. "Minecraft" is a trademark of Mojang Synergies AB.
