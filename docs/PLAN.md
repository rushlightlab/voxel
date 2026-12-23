# Voxel — Minecraft World Renderer for Windows

**Status:** Draft plan for review · **Date:** 2026-12-22 · **Platform:** Windows 10/11 x64 · **Language:** Blood (v0.0.19 pinned)

This document is the working plan for a native desktop app that loads a Minecraft Java Edition world, lets you
explore it with a real-time GPU viewer, and renders it with cinematic realism. It records what we found while
researching the machine, the language and the test world, the decisions that follow from that, and a milestone
path to build it.

---

## 1. What we are building

**Voxel** is a "Minecraft render studio" for Windows: the kind of image graphic designers make by exporting a
world into Cinema 4D or Blender and lighting it there — except the world loads directly, the result is live in a
viewport, and the final render happens in the same app.

**The loop we are optimizing for**

1. Pick a world folder. Voxel scans it, shows what is inside, and opens on the player/spawn area.
2. Move the camera (orbit, fly, isometric, later walk) and watch the world render in real time.
3. Shape the look: time of day, sky preset, sun, water, glass, ice, leaves, snow, atmosphere, post-processing.
4. Drop a watermark/logo on the frame (or into the world), place it with a gizmo.
5. Save the look as a preset/shot, then render a still (up to 8K, accumulated for offline quality) or a sequence.

**What makes it different from Chunky / Mineways / jmc2obj**

| | Chunky | Mineways / jmc2obj | **Voxel** |
|---|---|---|---|
| Output | Offline CPU path-traced stills | Export to Blender/C4D | **Real-time GPU viewport + offline-quality stills in one tool** |
| Workflow | CLI / Swing UI, slow preview | Round-trip through another DCC | **Direct: open world folder, look, render** |
| Look | Accurate, vanilla-ish | Depends on the DCC | **Art-directed realism: PBR, water, sky, clouds, DOF, grading, watermark** |

**Explicit non-goals for v1:** world editing, gameplay, hosting, mod loading, mob/entity animation, model
conversion to other formats.

### 1.1 The visual target: the C4D + Octane portfolios (Imagine Creations 2016, Cmelvard Creations 2018)

The references are your two Imgur portfolios — [Imagine Creations | PORTAFOLIO](https://imgur.com/gallery/imagine-creations-portafolio-dK2uY)
(2016, 23 items) and [Cmelvard Creations — Render Portfolio — 2018](https://imgur.com/a/cmelvard-creations-render-portfolio-2018-yJCP3)
(2018, 23 items): Minecraft builds rendered in Cinema 4D + Octane. Full breakdown in
[art-direction.md](art-direction.md); the short version is that the look is **not** "Minecraft shaders" — it is
**studio product photography of voxel builds, delivered as finished cards**. Ten signatures recur, and each maps
to concrete features:

| Signature in your renders | What Voxel needs | Milestone |
|---|---|---|
| **Diorama on a blown-out white backdrop** (Hub, SkyBlock Lobby, While Time Pass, Lost Island; 2018: *DE1Nc1w* palace, *q43egDl* white palace) — build floating in white/pastel, clouds wrapping the base, soft falloff at the edges | **Backdrop override** (Sky / Studio white / Solid color / Gradient / **Image** / Transparent alpha), **diorama clip region** (box/cylinder cut out of the world), **mist band / cloud sea**, DOF/tilt-shift | M4 |
| **Octane-style global illumination** — soft shadows, bounce light, warm/cool color bleed, crevice AO | Hemisphere sky/ground ambient, AO (GTAO), optional SSGI in real time; **DXR path-traced still mode** for true path-traced fidelity | M4 (approx.) · M7 (path traced) |
| **Emissive as the hero** — neon pillar cores (Scientific Madness), lit windows (Artemis), glowing orb doors (2018 *p6G2aNT*), glowing eyes and magenta blossom branch (*4yKQgPB*), **glowing block signs & billboards** ("MINELEX" *1hx5e66*, "Arcade" *ANaWmxd*, cyberpunk billboard *3SHpOQc*, "MINEPLEX" *eQGIcaI*) | Emissive material class with per-block **colored local lights**, strong bloom, exposure response, "neon boost" | M4 |
| **Atmosphere in the air** — god rays and dust motes (Death Is Coming), snow with big bokeh flakes (2018 *p6G2aNT*, *9CHaKsI*), floating ash/petals/sparkles | Volumetric god rays, **atmosphere/weather particles** (dust motes, embers, petals, sparkles, snow, ash), mist band, volumetric clouds | M4 / M7 |
| **Cinematic lens** — macro wide-angle close-ups with huge foreground bokeh (Scientific Madness, *irJpMR4*, *3SHpOQc*), tilt-shift aerial miniatures (Prision Spawn, *7JMYyXj*, *eQGIcaI*), long-lens dioramas | DOF with close near plane + focal length presets (14–200 mm), tilt-shift, bokeh blades | M4 |
| **Two color worlds** — dark starry indigo night with warm lights (Artemis, *1hx5e66* full-moon hub, *CyNZKap* golden night) vs. high-key pastel daylight (*ANaWmxd*, *q43egDl*) | Night sky with moon size/glow + stars, strong grade/LUT pipeline, look presets for both | M4 |
| **Water as a scene element** — rippling ocean with glints (*Sx1L0Dw*), mirror-calm water reflecting buildings and neon (*FdYstrN*, *NfnmRZK*, *DE1Nc1w*, *78nVPW8*) | Water moods `Ocean` (wave normals) and `Mirror calm` (planar reflections) + SSR; emissives reflect in water | M4 / M7 |
| **Branding in the corner** ("DROOLIE" logo + icon bottom-right, "Necrosys" bottom-left; 2018: **cmelvard** mark + year bottom-right on the black bar, "TITLE \| BY AUTHOR" bottom-left) | Watermark layers (image + text, anchors, opacity, shadow, blend, gizmo, world placement) + **brand lockups + credits slots** | M5 |
| **Presentation frames** — 1:1 "gallery card" with thin white inset border (*irJpMR4*…*Sx1L0Dw*), 2.39:1 letterbox with credits bar (*FdYstrN*, *9CHaKsI*, *CyNZKap*…) | **Output Frame**: aspect presets (1:1, 4:5, 3:2, 16:9, 2.39:1, 9:16), gallery border/mat, letterbox bars, auto-placed credits, safe-area guide in viewport | M5 |
| **Photoshop finishing** — the raw Octane frame was finished in Photoshop: hand-added lights, sparks, light leaks, hue shifts, curves, grain, filter-style grades | **Finishing stack** (§6.7): camera filters (film sims, strength slider), adjustment layers (curves, HSL color mixer, split toning, LUTs), HDR effects (halation, Pro-Mist, lens flare, star filter), procedural light leaks/lens dirt, overlay images, and **3D spark / floating-light emitter layers** placed with a gizmo; non-destructive, rendered at final resolution | M4 (core) · M5 (full UI + FX emitters) |

**Implication for the renderer roadmap:** a rasterizer with good approximations (sky ambient + local emissive
lights + AO + bloom + SSR) gets close in motion, but true Octane parity for stills needs path tracing. The plan
therefore keeps the real-time GPU renderer as the interactive workhorse and adds a **DXR 1.1 path-traced still
mode** (RTX 3060 Laptop supports it) as the flagship fidelity tier for final renders — see §6.2, §7.5 and M7.
The portfolio builds were isolated lobby builds (often shown as square cards or letterboxed banners); the test
world is a full 4,096 × 4,096 survival world with snowy taiga, frozen water and ocean, so the diorama clip region
plus the backdrop and frame templates are what let us turn any corner of it into the same kind of image.

### 1.2 Product principles: effortless by default, deep on demand

Making these renders used to be a whole pipeline — export the world → model/import in C4D → hunt materials → light →
render → finish in Photoshop. Every decision below serves one rule: **a finished-looking image arrives in seconds,
and depth only appears when asked for.**

**The first 30 seconds (default flow)**

1. Launch → **Open a world** (folder picker, drag-drop, or recent). Assets auto-detected from `.minecraft`.
2. The scanner runs; the camera lands on the player position with the **default look already applied** — a clean,
   modern golden-hour image, not a raw unlit viewport. A small chip may suggest a look/recipe based on the world's
   palette (see below).
3. A **Quick bar** offers only what matters: **Style** cards (Recipes), **Light** (time dial + sky/weather),
   **Filter** (camera filter cards), **Camera** (mode + lens), **FX +** (one-click sparks / orbs / flare / leak /
   glow layers), **Frame** (aspect + template), **Branding**, and **Render**. Hovering a card previews it live;
   clicking commits; "Reset to preset" is always one click away.
4. Press **Render Still** → a 4K image comes out with the chosen frame, credits and logo. Done.

**Depth without clutter — three tiers**

| Tier | What you see | For whom |
|---|---|---|
| **Quick mode (default)** | Style/Recipe cards, light dial, camera chips, Frame (aspect + template), branding, Render button | Anyone who just wants a great image |
| **Studio mode** (toggle in the top bar) | The full World · Look · Camera · **Finishing** · Overlay · Render · Settings tabs; each section shows the essentials with an **Advanced** expander for the rest | People who want to shape the look |
| **Advanced / debug** | Every numeric parameter, debug views, GPU timings, render-graph toggles, CLI render | Tuning, diagnosing, automation |

Quick mode is a *view* over the same scene state, not a separate renderer: every Quick control writes the same
values Studio edits, and nothing is ever locked away. Quick is on by default; Studio is one click (or `Ctrl+2`).

**"Better defaults" is a deliverable, not an accident**

- **Default look = `Golden Hour` (Modern)** — our own curated 2026 baseline, not a 2018 recreation: late-afternoon
  sun, physical sky, AgX tonemapping, restrained *selective* bloom, natural color, PBR water, micro-PBR texture
  detail, TAA on, no gimmicks. The 2016–2018 Octane looks are preserved and featured as **Classics**, one click
  away, never forced as the default.
- **Smart start** — initial time/weather come from the world (`DayTime`, `raining`, snowy biomes); water mood
  follows context (frozen → ice, open ocean → `Ocean`); quality preset and resolution scale are auto-benchmarked per
  GPU adapter on first run and remembered.
- **Recipes replace configuration** — a Recipe is a one-click bundle of *look + camera framing + clip region +
  output frame*. Starter set: `Diorama Card`, `Cinematic Vista`, `Close-up Portrait`, `Night Hub Poster`,
  `Snow Postcard`, `Ocean View`, `Vertical Story` (9:16). Pick one and you already have a finished shot; tweak only
  what you want.
- **Find a shot (auto scout)** — the inventory scan already knows every block in the world. A scout scores clusters
  of player-placed/interesting blocks (concrete, glass, quartz, planks, bricks, lanterns, copper, …) and offers the
  best 3–5 as thumbnail chips ("Castle · 412 blocks", "Ice spires · …"). Click → camera, clip region and a suggested
  look/recipe are set up automatically. This is what turns a 4,096 × 4,096 survival world into a portfolio shot
  without hunting coordinates.
- **World-mood suggestion** — block palette + biome mix imply a starting look (snow/ice-heavy → winter looks; dark
  with many emissives → night/neon; water-heavy → ocean/mirror), shown as a suggested card that can be ignored.
- **Never a dead end** — every control resets (double-click a slider → preset value); every error (assets missing,
  GPU lacks DXR, unsupported world format) names the next step; scenes autosave and recover after a crash.
- **Human units first, numbers second** — "Sun height: Afternoon (38°)", "Water: Clear / Murky", "Quality: Good /
  Better / Best"; the raw float lives behind **Advanced**.
- **Presets never drift** — saved presets and shots store resolved values, so later app updates can't silently change
  someone's look. "Restore recommended defaults" lives in Settings.

### 1.3 Modernizing the look: what changed since 2018

The old renders define the *language* — studio dioramas, emissive storytelling, dramatic light, finished framing —
but several 2018-era Octane habits read dated in 2026. We keep the soul and modernize the craft:

| 2016–2018 habit | 2026 default in Voxel |
|---|---|
| Heavy global bloom/haze, lifted blacks, pastel wash over everything (especially the 2018 cards) | Clean AgX/neutral tonemapping with good highlight rolloff; **selective** bloom only on real HDR emitters (sun, emissives, neon); natural contrast. Pastel/haze looks remain as explicit presets |
| Soft focus / strong tilt-shift everywhere | Crisp focal plane by default; DOF only with intent (portraits, macro, aerials); tilt-shift is a deliberate look |
| One sun + HDRI + plain specular materials | Physical sky (Rayleigh/Mie/ozone) + sun color temperature + soft sun penumbra; GI feel from sky/ground hemisphere, AO and SSGI in real time — true path tracing in stills; emissives act like area lights |
| Flat reflective water | Two moods: `Ocean` (wave normals, specular glints) and `Mirror calm` (planar reflections); SSR, refraction with absorption, caustics, shoreline fade, underwater fog; rain ripples later |
| Basic materials | Micro-PBR normals/roughness derived from the 16×16 textures **by default** (kills the plastic sheen), plus LabPBR resource-pack support; per-family metal / roughness / emissive / subsurface |
| 2018 block palette | Modern material families: copper + oxidation patina (metal), amethyst (crystal), tinted glass (dark glass), candles / campfires / soul fire (flickering warm lights), lantern chains, sculk & froglights (cyan/orange emissives), cherry grove petals (particles), pale oak + resin, tuff / deepslate / calcite gradient palettes, copper bulbs — whatever the user's jar or pack contains; the asset pipeline never hardcodes a block list |
| Square 1:1 and 2.39:1 banners | Full format set: 1:1, 4:5, 3:2, 16:9, 2.39:1, 9:16; 4K standard, 8K tiled, optional HDR/EXR |
| Finishing in Photoshop — hand-painted glows/sparks/leaks, hue sliders, curves, grain | **In-app Finishing stack** (§6.7): camera filters as real film-style grades (halation, Pro-Mist, grain, split tone), Curves / HSL color mixer / LUTs, procedural light leaks & lens dirt, overlay images, and true 3D **spark / floating-light emitter layers** that bloom, occlude and blur with DOF — non-destructive, rendered at final resolution |
| Flat digital grade, one "hue" slider | Filmic camera filters (`Portrait 400`, `Tungsten 800`, `Vivid`, `Mono Classic`, `Pastel Dream`, `Vintage 90s`, …) with strength; per-color-range HSL mixer, curves, split toning; everything editable and stackable |
| Hours: export → C4D → materials → render | Open world → Recipe → tweak → Render: minutes, with the result live the whole time |

**What we keep on purpose (and make one click):** the diorama-on-white product shot, neon emissives as
storytelling, the huge-moon night hub, mirror water, snow with warm windows, pastel portrait close-ups, gallery
frames and letterbox credits. They become **Classics** and **Recipes**, not the default aesthetic.

**Build styles moved on too:** more organic terraforming, gradient palettes (tuff/deepslate/calcite), cherry groves,
copper roofs, candle clusters, realistic cliffs and forests — not just geometric lobbies. So the default look must
flatter *terrain* as much as builds: a strong sun/sky relationship, readable depth through aerial fog, and
materials that separate stone, dirt, foliage and snow instead of smoothing everything into clay.

---

## 2. Research findings

Everything in this section was checked on this machine or against the live repositories on 2026-12-22.

### 2.1 The machine

| Item | Finding |
|---|---|
| OS | Windows 11 Home 10.0.26300, 64-bit |
| CPU | AMD Ryzen 9 5900HS — 8 cores / 16 threads (AVX2 capable, satisfies Blood's requirement) |
| RAM | 15.4 GB |
| GPU 0 | **NVIDIA GeForce RTX 3060 Laptop GPU** (discrete, the one we want to render on) |
| GPU 1 | **AMD Radeon(TM) Graphics** (integrated, shared memory) |
| Disk | 282 GB free on `C:` |
| Already installed | Git 2.55, Visual Studio 2022 Build Tools (C++ x64 tools), VS 2019 Community, Windows SDK 10.0.26100.0 (includes `dxc.exe` x64), PowerShell 7, winget 1.30, WSL2 with Ubuntu 24.04.3 (glibc 2.39, network OK, ~941 GB free inside WSL) |
| Missing | **LLVM / Clang / lld-link**, **Blood** |

Consequences: the adapter selector is not a nice-to-have — this is an Optimus laptop with two real GPUs.
Any renderer that blindly picks the default or low-power adapter will run on the iGPU. We must enumerate
adapters ourselves.

### 2.2 Blood today (v0.0.19, released 2026-12-22)

- **Pre-alpha.** The project explicitly warns there is no backward compatibility before 1.0, that the ownership
  checker has known gaps, and that crypto/TLS are unaudited. Fine for us: pin the compiler version, keep the
  code ours, expect to fix small things.
- **Windows x86-64 is experimental.** Per `docs/windows-bootstrap.md`: on 2026-12-22 CI built the compiler on
  Windows, installed the packaged archive, and built/tested/ran a new program. Desktop apps with `pkg/ui` passed
  on an earlier compiler and have not been re-run since the store rewrite. ARM64 is cross-compile only.
- **No Windows download.** The latest release has `linux-x86_64`, `linux-arm64`, `macos-arm64` archives only.
  On Windows we must **bootstrap from source**; the first compiler's LLVM IR has to be produced on a machine
  that already runs Blood (WSL2 Ubuntu counts), then `bootstrap.ps1` turns that IR into `blood0.exe` on Windows
  with Clang + `lld-link` + MSVC. Full steps: [blood-windows-setup.md](blood-windows-setup.md).
- **What Blood gives us that we want:** no GC, zero-refcount buffers (`buf<T>`, inline `str`), zero-cost views,
  arenas, `@budget(max_heap_allocs: 0)` on hot paths, SIMD (`std.simd`), structured concurrency (`std.tasks`,
  scopes, forks, cancellation), effect-typed I/O (`needs`/`provides`, easy to fake in tests), `@derive`,
  property-based tests and model checking, fast incremental `blood test`/`blood check`, `blood bench`,
  `blood profile`, and a real package manager.
- **Relevant first-party packages:**
  - `std.compress` — deflate/gzip/zstd (we need zlib/gzip for Anvil chunks and `level.dat`).
  - `std.json`, `std.simd`, `std.math`, `std.tasks`, `std.time`, `std.path`, `std.sys.Fs`.
  - `pkg/image` — PNG/JPEG/WebP/BMP/QOI/PPM decode, PNG/JPEG/WebP encode. Covers block textures, resource
    pack PNGs, watermark images and our own PNG/JPG/WebP export.
  - `pkg/color`, `pkg/noise`, `pkg/math` — helpers for grading, noise, math.
  - `pkg/ui` — native retained UI with a **Windows backend written in C23: Win32 + DirectComposition + Direct3D 12 +
    DirectWrite + IMM32 + UIA**, offline-compiled signed DXIL shaders, waitable swapchain, device-removed recovery.
  - `pkg/gpu` — pure-Blood GPU *core primitives* (handles, layouts, frame ring, lease tracker, LRU cache, a `Sim`
    test layer). It has **no D3D12 backend**; drivers "stay outside this package". A Metal backend is in an open PR.
  - `pkg/shader` — WGSL-as-data shaders with a CPU interpreter, meant for 2D/effect shaders, not scene rendering.
  - `pkg/materials` — a 20-material OpenPBR catalog, unrelated to Minecraft blocks.
- **What this means for us:** there is no ready-made path to a real-time 3D scene in Blood on Windows today.
  We write the renderer. Blood's own `pkg/ui/win` is the reference for how to drive D3D12/DXGI/Win32 from a Blood
  project: a `package.blood` with `ffi: .Some { value: Ffi { symbols: [...], windows: Link { c_sources, c_flags, libs } } }`,
  C compiled by Clang during `blood build`, DXIL compiled offline by `dxc`.

### 2.3 The test world

`C:\Users\Abraham\Downloads\CardyCraft_Winter_Wonderland`

```
CardyCraft_Winter_Wonderland/
└── CardyCraft - Winter Wonderland x/     ← the actual world folder (level.dat lives here)
    ├── level.dat, session.lock
    ├── region/   64 × .mca   424.1 MB
    ├── entities/ 52 × .mca    21.2 MB
    ├── poi/      61 × .mca
    ├── DIM1/data, DIM-1/data  (no region folders → overworld only)
    ├── advancements, stats, playerdata, data, datapacks (empty)
```

A selected folder may be the world itself or a folder containing exactly one world — the loader should
auto-descend. This test world does the latter.

**`level.dat` (gzip NBT)**

| Key | Value |
|---|---|
| `Data.Version` | `1.20.1` (DataVersion **3465**) |
| `Data.ServerBrands` / `WasModded` | `["fabric"]` / 1 |
| `Data.WorldGenSettings.seed` | 27594263 |
| `Data.SpawnX/Y/Z` | 600, 69, 600 |
| `Data.Player.Pos` / SpawnDimension | ≈ (499.3, 68.4, 899.8) / `minecraft:overworld` |
| `Data.Time` / `DayTime` | 81843 / 8995 (≈ early morning) |
| `Data.raining` | 0 |

**World geometry**

- 64 region files `r.-4.-4` … `r.3.3` → **4,096 × 4,096 blocks** (x, z ∈ [−2048, 2047]).
- **65,536 chunks, all present** (1024 per region), avg ~6.8 KB compressed per chunk, zlib-compressed.
- Section Y range −4 … 19 (world Y −64 … 319). Sample: ~10 non-empty sections per chunk, max 19 →
  extrapolated **≈ 650,000 non-empty 16³ sections** in the world. Meshing the whole world up front is not viable;
  see §5.4.

**Contents (random sample of 320 chunks, 5 per region)**

- **99 unique block names, all in the `minecraft:` namespace** — this is a vanilla 1.20.1 palette, no modded blocks.
- Volume leaders: air, deepslate, stone, **water (910k)**, dirt, gravel, tuff, diorite, granite, andesite, bedrock,
  sand, cave_air, coal_ore, **packed_ice (26.8k)**, moss_block, **snow (23.1k)**, ores, grass_block, clay,
  spruce_leaves, white/red concrete, dripstone, **ice (2.3k)**, **blue_ice (1.8k)**, spruce_log, grass, moss_carpet,
  pointed_dripstone, glow_lichen, terracotta, quartz, cave_vines, azalea…
- Builders' palette: **white/blue/yellow/red/light_blue stained glass** (163 + 128 + panes), concrete, quartz block/slab,
  dark_oak planks/slab/fence/gate/trapdoor, end_rod, sea_lantern, lantern, soul_lantern, glowstone, prismarine,
  red_nether_bricks, wool, gold/diamond blocks, skeleton skulls, signs, buttons, pressure plate, cobweb, mushrooms.
- **Materials that matter most in this world:** water + ice variants, snow (layers, blocks, powder), leaves,
  stained glass & panes, emissive lights, metals. Perfect stress test for the realism pass.
- **Mixed DataVersions:** 134 of 320 chunks are DataVersion 2860 (**1.18.2**), 186 are 3465 (1.20.1). A full pass read
  27,797 chunks of the 2860 set without error. The reader must handle both (same 1.18+ section layout, different
  chunk NBT keys) and tolerate older formats gracefully.
- **Per-section data:** every section has `block_states` (palette + packed `data`) and `biomes` (palette + data).
  `BlockLight` is present on 212/1536 sampled sections and `SkyLight` on 214/1536 — absent light arrays mean
  "uniform default", so the renderer must not depend on stored light (we compute our own lighting anyway; stored
  light is a useful fallback/overlay).
- **Biome palette:** ocean, snowy_plains, snowy_taiga, river, frozen_ocean, deep_ocean, lush_caves, frozen_river,
  dripstone_caves, plains, … → biome tints (grass, foliage, water) needed.
- **Block entities (sample):** `minecraft:sign` ×28, `minecraft:skull` ×32. Entities list is empty in the sample
  (`entities/` folder exists with 52 region files, so entity data exists in places).

### 2.4 Vanilla assets available locally

`%APPDATA%\.minecraft` exists. Client jars available include **1.20.4, 1.21, 1.21.1, 1.21.3, 1.21.5, 1.21.6,
1.21.11, 1.8.9** (no 1.20.1 jar). The 1.20.4 jar (23.3 MB) contains:

| Asset | Count |
|---|---|
| `assets/minecraft/blockstates/*.json` | 1,060 |
| `assets/minecraft/models/block/*.json` | 2,124 |
| `assets/minecraft/models/item/*.json` | 1,732 |
| `assets/minecraft/textures/block/*.png` | 990 |
| `assets/minecraft/textures/environment/` | `sun.png`, `moon_phases.png`, `clouds.png`, `snow.png`, `rain.png`, `end_sky.png` |
| `assets/minecraft/textures/colormap/` | `grass.png`, `foliage.png` |
| `data/minecraft/worldgen/biome/*.json` | 64 (temperature/downfall for biome tints) |

1.20.4 is close enough to 1.20.1 for the great majority of blocks (1.20.2–1.20.4 added a handful of blocks and
changed signs/particles). For testing we read the local 1.20.4 jar; the app supports pointing at any jar, resource
pack or extracted folder, and warns when the asset version differs from the world's DataVersion.

**Legal:** Mojang assets are never committed to this repo and never shipped with the app. They are read at runtime
from the user's own installation or a resource pack they supply. Voxel is an unofficial third-party tool (not a
clone, no game code/assets bundled, no accounts, worlds opened read-only, original icon/presets/shader effects) —
the full guardrails, naming rules and release checklist are in [legal-notes.md](legal-notes.md).

---

## 3. Key technical decisions

**D1 — Blood for everything, one thin C23 shim at the D3D12 boundary.**
World parsing, decoding, asset baking, meshing, culling, scene state, editor UI logic, presets and render planning
are Blood packages. The shim (`gpu/native/*.c`, compiled by Clang as part of `blood build` via `Ffi`) owns D3D12,
DXGI, Win32 and DirectWrite and exposes a flat C ABI. Shaders are HLSL → DXIL, compiled offline with the Windows
SDK's `dxc.exe`.
*Why:* Blood has no D3D12 backend and no HLSL story; `pkg/ui/win` proves the FFI + C23 + offline-DXIL pattern works
with `blood build`. Calling COM vtables directly from Blood is possible but would be far more code for no speed win;
the shim is deliberately "dumb" (resource upload + command execution) so the interesting logic stays in Blood.
*Contingency:* if Blood on Windows hits a blocker, the C ABI is narrow enough to keep the shim and swap the host.

**D2 — Own window, own device, own swapchain (not `pkg/ui` as the shell).**
`pkg/ui`'s Windows backend picks the adapter with `DXGI_GPU_PREFERENCE_MINIMUM_POWER` (it deliberately avoids
waking the dGPU on Optimus laptops) and its "external texture" slots only accept CPU-uploaded pixels — there is no
zero-copy path for a live D3D12 viewport. So Voxel creates its own Win32 window, enumerates adapters, creates a
D3D12 device on the chosen GPU and presents through a flip-model swapchain. UI chrome (panels, sliders, text) is
rendered by our own compact 2D batcher on the same device and swapchain, so the world, gizmos, HUD and watermark
share one frame and one HDR pipeline. We borrow design ideas (and the C technique) from `pkg/ui/win`: waitable
swapchain, descriptor layout, DirectWrite glyph atlas, device-removed recovery, UIA-friendly Win32 shell.
*Why:* adapter choice is a product requirement here; single-device composition keeps watermarks and UI identical
between the live view and 8K stills; it also removes a dependency on Blood's most experimental package surface.

**D3 — Deferred G-buffer for opaques, forward pass for translucents, analytic atmosphere, TAA, accumulation for stills.**
Opaque geometry writes albedo/normal/material/light/AO/depth; lighting combines sun with cascaded shadow maps,
sky ambient from an atmosphere LUT, and Minecraft's block light / emissive blocks. Translucents (water, glass, ice)
are drawn forward, sorted back-to-front, with screen-space reflections, refraction/absorption, fresnel. Post is
TAA → bloom → god rays → DOF → tonemap/grade. A "Still / Progressive" mode jitters and accumulates frames for
offline-quality images.

**D4 — On-demand streaming around the camera, not whole-world meshing.**
The world is indexed completely (chunks, block palette, block entities) but geometry is decoded, meshed and
uploaded for a configurable render region around the camera/frustum, with background prefetch in the camera's
direction. Priority: camera target first, then surrounding rings; or "Region" mode for a fixed box for
reproducible shots. A distant-LOD mode is a later milestone.

**D5 — Assets at runtime, never bundled.** Resource pack manager reads jar/zip/folder sources (auto-detecting
`.minecraft`), resolves blockstates/models/textures, bakes them into our own binary cache keyed by a content hash.
Also supports PBR resource packs (LabPBR-style `_n` / `_s` maps) and derives micro-normal/roughness from vanilla
16×16 textures when no pack is present.

**D6 — Everything saveable is a versioned JSON document.** Look presets, camera bookmarks, watermark layers, shots
and whole scene files (`.voxel`) are plain JSON in Blood (`@derive(std.Json)`). A headless CLI entry
(`voxel render scene.voxel --out shot.png`) uses the same renderer for automation later.

---

## 4. Architecture

### 4.1 Layers

```
┌─────────────────────────────────────────────────────────────────────────────┐
│ app          entry, app state machine, keybindings, settings, recents       │
├─────────────────────────────────────────────────────────────────────────────┤
│ ui           our immediate-mode editor toolkit: layout, widgets, hit-test,  │
│              gizmos (watermark/camera), drawn through gpu's 2D batch        │
├─────────────────────────────────────────────────────────────────────────────┤
│ scene        camera, sun/sky/time/weather, materials, post, watermark       │
│              layers, presets, shots, .voxel JSON                            │
├─────────────────────────────────────────────────────────────────────────────┤
│ render       frame planning: visibility, priority, uniform packing, render  │
│              graph commands, still accumulation driver                      │
├─────────────────────────────────────────────────────────────────────────────┤
│ mesh         section mesher: culling, AO, smooth light, greedy pass,        │
│              special renderers, packed vertices                             │
├─────────────────────────────────────────────────────────────────────────────┤
│ anvil        world scan/index, level.dat, region/chunk decode, sections,    │
│              dimensions, block entities                                     │
├───────────────────────────────┬─────────────────────────────────────────────┤
│ mcdata                        │ nbt                                         │
│ block-state registry, pack    │ binary NBT reader/writer (gzip, zlib, raw)  │
│ reader, blockstate/model JSON │                                             │
│ baker, biome tints, PBR       │                                             │
├───────────────────────────────┴─────────────────────────────────────────────┤
│ gpu          Blood wrapper over the native ABI + shader/PSO constants       │
├─────────────────────────────────────────────────────────────────────────────┤
│ gpu/native   C23 shim: vx_win32.c · vx_gpu.c (D3D12/DXGI) · vx_text.c       │
│              (DirectWrite atlas) · vx_dialog.c (Win32 pickers/clipboard)    │
│ gpu/shaders  HLSL (SM 6.x) → dxc offline → DXIL + embedded .inc             │
└─────────────────────────────────────────────────────────────────────────────┘
   std.* + pkg/image (PNG/JPEG/WebP), pkg/noise, pkg/color      [Blood std + first-party]
```

### 4.2 Packages (proposed workspace members)

| Package | Responsibility | Key deps |
|---|---|---|
| `nbt` | NBT tags, streaming reader/writer, gzip/zlib/raw, network-LE variant (entities, later), malformed-input errors, no panics | `std.compress` |
| `anvil` | World folder resolution, `level.dat`, region header index, parallel region scan, chunk decode, section store, dimension discovery, block-entity records | `nbt` |
| `mcdata` | Resource pack sources (jar/zip/folder), `pack.mcmeta` versions, block-state registry (name + sorted properties → dense id), blockstate JSON (`variants`/`multipart`), model JSON (elements, parents, textures, uv, rotation, tintindex, cullface), texture array layout, animation metadata, biome tint tables, block tags, PBR map discovery | `pkg/zip`, `pkg/image`, `std.json` |
| `mesh` | Section mesher: neighbor-aware face culling, per-vertex AO + smooth light, biome tint, cutout flagging, cross/plant/liquid/snow-layer/pane/fence/wall/vine/ladder etc. special renderers, vertex packing, optional greedy merge pass | `anvil`, `mcdata` |
| `scene` | Camera, sun/sky/atmosphere params, weather, material rules, post settings, watermark layers, presets, shots, scene JSON, validation/clamping | `std.json` |
| `render` | Stream scheduler, visibility & priority (frustum, later HZB occlusion), draw-item packing, per-pass uniform blocks, render-graph command list for the shim, still accumulation | `mesh`, `scene`, `gpu` |
| `gpu` | Safe Blood API over the C shim: adapter list, device, texture array, mesh uploads, frame submit, stills, stats, input events, dialogs. Also hosts `native/` C sources and `shaders/` | FFI |
| `ui` | Editor toolkit: immediate-mode layout, widgets (button, slider, dropdown, color, checkbox, vector, tab, scroll, tooltip, modal), 2D draw-list builder, text measurement, gizmo hit-testing | `gpu`, `scene` |
| `app` | Entry `app.main`, state machine (Boot → PickWorld → Scanning → Ready → Rendering), background job orchestration, settings persistence, keymap, crash/log plumbing | all of the above |
| `tools/scan` | CLI: scan a world, print stats, benchmark decode/mesh; used for tests and profiling | `anvil`, `mesh` |

Each package gets sibling `*_tests.blood` files. `workspace.blood` pins `toolchain: "0.0.19"`.

### 4.3 Native shim and shaders

`gpu/package.blood` follows the `pkg/ui` pattern:

```blood
Package {
    name: "gpu"
    entry: "gpu.main"          // not really an entry; library package
    deps: [ ... ]
    ffi: .Some { value: Ffi {
        symbols: ["vx_*"]
        windows: Link {
            c_sources: ["native/vx_win32.c", "native/vx_gpu.c", "native/vx_text.c", "native/vx_dialog.c"]
            include_dirs: ["native"]
            c_flags: ["-std=c23", "-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX", "-DUNICODE", "-D_UNICODE", "-DCOBJMACROS"]
            libs: ["d3d12", "dxgi", "dxguid", "dwrite", "dwmapi", "ole32", "oleaut32", "user32", "gdi32", "shell32"]
        }
    } }
}
```

(Exact manifest syntax will be validated when the toolchain is up; `d3dcompiler` is added only for dev shader hot-reload.)

**C ABI surface (flat, versioned, no callbacks from C into Blood during render):**

| Group | Functions (indicative) | Notes |
|---|---|---|
| Adapters | `vx_adapters(out, cap) -> n` | name, vendor/device id, dedicated VRAM, shared memory, integrated/discrete/software flag, `is_default` |
| Lifecycle | `vx_create(hwnd, cfg) -> gpu`, `vx_destroy`, `vx_resize(w,h)`, `vx_set_present_mode(mode)` | `cfg`: adapter index or −1 = auto (high-performance), validation, WARP, feature flags |
| Resources | `vx_tex_array_create/upload/free`, `vx_tex2d_upload/free` (watermark, LUT, env), `vx_mesh_upload(items, n)`, `vx_mesh_free(ids)` | uploads are batched per frame into a persistent-mapped ring |
| Frame | `vx_frame_begin() -> frame`, `vx_cmd(frame, cmd)` (typed pass/draw commands), `vx_frame_end(frame) -> stats` | commands built by Blood: culling results, uniform blocks, pass toggles, draw lists |
| Stills | `vx_still_begin(desc)`, `vx_still_submit(cmd)`, `vx_still_readback(dst) -> bytes`, `vx_still_end` | offscreen render targets, tiled for big sizes |
| Input | `vx_pump_events(out, cap) -> n` | resize, mouse (raw deltas), keyboard, text, focus, DPI, close, drag-drop files |
| Dialogs | `vx_dialog_open_folder`, `vx_dialog_open_file(filter)`, `vx_dialog_save_file`, `vx_clipboard_set_image` | `IFileOpenDialog` / `IFileSaveDialog`; clipboard via Win32 |
| Diagnostics | `vx_stats(out)` | GPU timestamps per pass, VRAM usage (`IDXGIAdapter3::QueryVideoMemoryInfo`), frame latency, device-removed count |

Key native behaviors (modelled on `pkg/ui/win`):
- Flip-model swapchain (`DXGI_SWAP_EFFECT_FLIP_DISCARD`), 3 buffers, `ALLOW_TEARING` + waitable object, max frame
  latency 1 for low-latency presentation; VSync on/off/adaptive.
- Shared adapter enumerator (DXGI 1.6 `EnumAdapterByGpuPreference(HIGH_PERFORMANCE)` for Auto; full list for the selector).
- Persistent-mapped upload ring (triple-buffered) and fence tracking; no per-frame descriptor churn; PSOs created once.
- `DXGI_ERROR_DEVICE_REMOVED` detection and recovery; debug layer + info queue behind a flag.
- Raw mouse input (`WM_INPUT`) for 1:1 look without hitting screen edges; DPI awareness; drag-and-drop folders.

**Shader list (initial):** `gbuffer_opaque`, `shadow_depth` (opaque + alpha-test variants), `sky_atmosphere`
(sky-view + transmittance/aerial LUT bake), `lighting` (deferred resolve + SSAO optional), `translucent_forward`
(glass/ice/water share one uber-shader with material flags, or split `water`, `glass`, `ice`), `water_underwater`
(caustics projection), `clouds_volumetric`, `stars`, `snow_particles`, `bloom`, `godrays`, `dof`, `taa`, `tonemap_grade`,
`fxaa/smaa` (optional), `ui_2d` (quads, rounded rects, text glyphs, images, watermark), `debug_views`.
Compiled with `dxc -T vs_6_x/ps_6_x/cs_6_x -O3 -WX -Qstrip_debug -Qstrip_reflect` by `tools/build-shaders.ps1`
(Windows SDK `dxc.exe` is present). Shader model floor: **SM 6.0** (FL 12.0 covers all D3D12 hardware); optional
paths guarded by caps.

### 4.4 Threading and scheduling

```
Main thread (UI + input)        Worker pool (std.tasks, N = cores-1)          GPU (D3D12)
────────────────────────────    ───────────────────────────────────────       ───────────────────────────
pump events, update UI state    scan/index regions (parallel, cancellable)     upload ring → resources
handle gizmos & shortcuts       decode chunks → section store (priority)       shadow → gbuffer → light
build frame command list   ──▶  mesh sections → vertex/index staging      ──▶  sky → translucent → post
submit, present, show stats     prefetch ring around camera                   → 2D overlay → present
```

- Blood structured concurrency (`scope { fork { … } }`) gives clean cancellation when the camera jumps or the
  world changes; decode/mesh jobs are keyed by chunk coordinates with generation stamps instead of locks.
- Memory between stages is bounded (arena per job, explicit caps); hot loops are `@budget(max_heap_allocs: 0)`.
- Uploads happen on the main thread's command list at the start of a frame (batched), so there is no cross-thread
  D3D12 queue complexity in v1.
- Frame pacing: render thread = main thread; present via waitable swapchain; jobs never block the frame.

### 4.5 End-to-end walkthrough

1. **Open world** — user picks a folder (or recent). `anvil` validates `level.dat`, descends into a single nested
   world folder if needed, reads world info (name, version, seed, spawn, player pos, DayTime, weather, dimensions).
2. **Scan** — for each dimension, map region files, read 4 KiB headers, build a chunk index (coords, offset, length,
   timestamp, presence bitset). This is header-only and takes ~tens of ms; the world is usable immediately.
3. **Deep scan** (background) — decode every chunk's section palettes and block entities in parallel to compute
   the block inventory, biome list, Y extent and world statistics. Feeds the "World info" panel and the unknown-block
   report. Results cached in `index.bin` keyed by world fingerprint.
4. **Assets** — resolve resource pack sources; bake block-state registry, model meshes, texture array, biome tints.
   Show progress; failures are collected per block state, never fatal.
5. **First frame** — camera placed at player position looking along player rotation (or spawn); render region around
   it is decoded → meshed → uploaded by priority; frame drawn.
6. **Interaction loop** — camera moves → prefetch ring updates → new sections appear; look parameters change →
   uniforms update instantly (no re-mesh); material/asset changes → affected meshes rebuilt (usually none, since
   material class lives in vertex data and PBR params live in a material table indexed by block-state id).
7. **Render** — still mode accumulates N jittered frames at target resolution (tiles if needed), reads back,
   encodes PNG/JPG/WebP via `pkg/image`, writes to disk.
8. **Save** — `.voxel` scene JSON stores world path + fingerprint, camera, look settings, watermark layers, shots.

### 4.6 On-disk layout

```
%LOCALAPPDATA%\Voxel\
  settings.json                 global settings (adapter, vsync, threads, caches, keymap)
  presets\*.json                user look presets
  logs\voxel-YYYYMMDD-HHMMSS.log
  cache\
    <world-fingerprint>\
      index.bin                 chunk index + palette inventory
      assets-<pack-hash>.bin    baked block-state meshes, material table, texture array
      meshes-<pack-hash>.bin    optional cached section meshes
  backups\                      (safety copies before overwriting user presets/scenes)
```

Worlds and resource packs are read-only to us; nothing is ever written into a world folder.

---

## 5. World pipeline

### 5.1 Selecting and validating a world

- Folder picker (Win32 `IFileOpenDialog`) + drag-and-drop onto the window + recent list.
- Resolution order: chosen folder has `level.dat` → use it; else if it has exactly one child folder with `level.dat`
  → descend (our test world); else search one more level and show candidates if ambiguous.
- Validation: readable `level.dat`, at least one dimension region folder, Java Edition Anvil. Clear error messages
  for Bedrock worlds (`leveldb/`, `db/`), zip files, or empty folders.

### 5.2 Formats and versions

| Format | Support |
|---|---|
| 1.18+ sections (`sections[].block_states{palette,data}`, `biomes{palette,data}`, Y −4…19, DataVersion ≥ 2860) | **Primary** — covers 100% of the test world (1.18.2 + 1.20.1 chunks); forward-compatible with newer releases while the section layout holds |
| 1.13–1.17 (`sections[].Palette`/`BlockStates`, Y 0…15) | Planned second decoder path; same block-state registry (cheap) + version-matched assets |
| **1.8–1.12.2 legacy** (`sections[].Blocks` bytes + `Data` metadata nibbles + optional `Add` nibble for IDs ≥ 256; chunk-root `Biomes`; Y 0…15; pre-flattening assets) | **Planned compatibility track (after the core renders).** Same Anvil container, so it's an *input adapter*, not a rewrite: (1) legacy section decoder → (block id, metadata) pairs; (2) a generated **legacy flattening table** `(id, meta) → modern block name + properties` (validated against a vetted dataset, committed as a compact generated Blood table, one per legacy era — 1.8 and 1.9–1.12.2); (3) a **legacy asset-pack layout mode** in `mcdata` (`textures/blocks/*`, metadata-keyed blockstate variants; liquids/cross plants/etc. already handled by the mesher's special renderers). The local `.minecraft` has a 1.8.9 jar for asset validation; worlds are unit-tested with synthetic 1.8 chunk fixtures |
| Bedrock Edition (LevelDB, `db/`) | Out of scope; detected and explained in the picker |
| Compression | zlib (2) and gzip (1) required; uncompressed (3) trivial; LZ4 (4, newer versions) if available in `std.compress`/`pkg/lz4` |
| Dimensions | overworld `region/`, `DIM-1/`, `DIM1/`, and 1.19+ `dimensions/<ns>/<path>/region/`; dimension switcher in UI |
| Chunks | full chunks only (`Status` complete) for rendering; partial chunks counted in scan stats |
| Block entities | signs (text, color, glowing, waxed), skulls (type, rotation, wall variant), banners, chests/barrels/shulker boxes, beds, bells, heads; decoded into a record list per chunk |
| Entities | parsed in the background scan for counts only in v1; rendering is a stretch goal |

Mixed DataVersions in one world are normal (chunks upgrade lazily); decode per chunk with its own version.

### 5.3 Scan and index

- Region header: 1024 big-endian entries `[offset(3B) | sector_count(1B)]`, chunk data at `offset × 4096`:
  `length(4B BE) | compression(1B) | payload`, `length` includes the compression byte.
- Parallel over regions (worker pool). Two passes:
  1. **Index pass** (~instant): chunk coordinates, sector ranges, timestamps, counts. Powers the world map/bounds
     and lets rendering start.
  2. **Inventory pass** (background, cancellable): decode each chunk's palettes → global block-state registry
     (block name + property key/values), block-entity list, biome set, Y range, per-region summaries. Output cached.
- Expected scale: 65,536 chunks, 27 MB+ of palette data; target scan under 1.5 s on 16 threads in Blood.

### 5.4 Chunk decode → section store

- Per chunk: NBT root → `sections[]`, `block_entities[]` (ignored: heightmaps, lighting arrays beyond optional use).
- Section block states: 1.18+ paletted storage. Palette length `P`: `bits = max(4, ceil(log2(P)))`; if `P == 1`,
  no `data` array (uniform section); otherwise 4096 indices packed LSB-first into 64-bit longs, `floor(64/bits)`
  entries per long, values never straddle longs. (Note: `bits = 4` when `P ≤ 16`; values 0–15.)
- In-memory section representation (planned):
  - Global **block-state id** (`u32`): interned (name + sorted properties) → enables per-id lookups for mesh
    template, material class, tint, emissive, light opacity, cull behavior.
  - Section store: `palette: [u32 block-state id]` + `indices` (4/5/6/8-bit or `u16` when dense) + non-air count
    + optional `biomes` (4×4×4 cells, palette of biome ids) + `block_entities` list + empty flag.
  - Sections with a single air state collapse to a bit; all-air sections cost nothing.
- Light: stored `BlockLight`/`SkyLight` nibble arrays are optional inputs (absent = default). The renderer's
  lighting is computed from geometry and emissive blocks; stored light can feed a "vanilla lighting" mode and
  helps locate torches/glowstone without scanning for them.
- World-wide numbers: ~655k non-empty sections. A decoded section is roughly 2–10 KB dense; an LRU cache (default
  256 MB, configurable) holds ~50k sections; meshed data lives on the GPU and in an optional disk cache.

### 5.5 Block-state registry and resource packs

- **Sources** (stacked, later overrides earlier): auto-detected `.minecraft` client jar (highest version ≤ world
  version preferred, nearest otherwise), user-added jars/zips/folders, extracted assets folder. Each source reports
  its `pack_format`/version and is flagged when it does not match the world.
- **Registry:** every block state referenced by the world gets a dense id. A state is
  `(block name, properties: sorted (key,value)[])`. Unique states in this world will be a few thousand (99 blocks ×
  their property combinations).
- **Blockstate resolution:** JSON `variants` (key = sorted `prop=value,prop=value` string, or `""` default) or
  `multipart` (list of `{when, apply}`; apply can be an array for weighted variants — take first). Missing
  fallback: `variants[""]`, else the block-named model `block/<name>`, else missing model.
- **Model baking:** walk `parent` chain (cycle-safe, depth-limited), merge `textures` (with `#var` substitution),
  `elements` (cubes with `from`/`to`, per-face `uv`, `rotation` with `origin`/`axis`/`angle`/`rescale`, `cullface`,
  `tintindex`), face UV defaults derived from element coordinates, element rotation applied to vertices and
  normals. Output = immutable **mesh template** (quads with section-local positions, normals, UVs, tint index,
  cull-face direction, texture name, material class, cutout/translucent flags). `display` transforms ignored.
- **Textures:** every referenced `textures/block/...png` is decoded (16×16 or animated strips), stitched into a
  **2D texture array** (one layer per frame of each texture, mips generated, anisotropic filtering). Animated
  textures: `.mcmeta` `animation{framerate, interpolate, frames}`; shader picks the frame from a per-layer metadata
  buffer (`first_frame`, `frame_count`, `fps`, `interpolate`).
- **Tints:** `tintindex ≥ 0` → grass/foliage/water colormaps by biome (from per-section biome palette); biome
  temperature/downfall table extracted from vanilla biome JSONs (or the jar data); fixed tints from
  `textures/colormap`; special cases (spruce/birch leaves are fixed colors — via colormap lookup by biome).
- **Special render types** override JSON models (see §5.7).
- **PBR maps (optional):** if a resource pack provides `_n` (normal) and `_s` (specular/roughness/metal/emissive,
  LabPBR-style or simple conventions) plus `_e` emission, they join the texture array; otherwise **derived
  micro-PBR**: height from luminance, Sobel normals, roughness from local contrast, constant metallic for known
  block families (gold, iron, diamond, copper, quartz, etc. in the material table).
- **Resource packs are first-class:** any vanilla-format pack (zip or folder) stacks onto the base jar and can
  override blockstates, models, block/item textures, colormaps, biome data and environment textures; **HD packs**
  work unchanged (32× / 64× / 128× / 256× / 512× PNGs — texture-array layers are sized to the pack's max, mips +
  anisotropic filtering, optional VRAM guard that downsamples 512× on small GPUs); animated `.mcmeta` strips work in
  any resolution. OptiFine-only features (CEM custom entity models, CIT custom item textures, custom sky
  `sky.properties`, emissive-via-`_e` handled but OF's per-item emissive rules are not) are out of scope and listed in
  the pack report. The same pack can supply modded blocks (§5.2 legacy/version notes).
- **Shader packs (OptiFine / Iris GLSL `.zip`) — position:** not loaded as-is. They are GLSL programs written against
  Iris's deferred pipeline and OptiFine's uniform/buffer conventions, so running them would need a GLSL→DXIL front end
  plus a re-implementation of that host pipeline — a project of its own, not v1. What those packs are famous for
  (soft sun shadows, waving water, SSR, volumetric light, fog, PBR textures, bloom, DOF, grading, stylised looks) is
  built into our renderer instead, plus **shaderpack-inspired looks**, **stylised camera filters/FX** and
  **user-authored HLSL effect cards** (§6.7/§7.8). A partial GLSL compatibility experiment stays on the stretch list
  (§7.11) without a promise.
- **Bake cache:** the whole baked set (state → template id, material table, texture array bytes) hashed by pack
  content + version and cached in `%LOCALAPPDATA%\Voxel\cache`.

### 5.6 Meshing

- **Unit:** 16×16×16 section, meshed in a padded 18×18×18 neighborhood (neighbors fetched from adjacent sections
  or, at region edges, decoded on demand) so border faces, AO and smooth light are correct.
- **Opaque pass:** for each non-air block, emit each template face not hidden by the neighbor (neighbor opaque, or
  same-liquid, or cullface match). Leaves use "fancy" (all faces, alpha-test) by default; "fast" optional.
- **Vertex data (target ≤ 20–24 bytes/vertex or ≤ 12 bytes + quad record):** section-local position (packed),
  face normal/direction, UV (u16 ×2), texture layer (u16), tint RGB or biome/tint class, AO (2 bits ×4), smooth
  light or light class, flags (cutout, emissive, translucency, water surface, animation class), material class.
  Quads kept as 4 vertices + 6 indices (0xFFFF-restart or per-quad index generation on GPU).
- **Ambient occlusion / smooth lighting:** classic voxel vertex AO (side1, side2, corner) plus smooth light/AO
  later; produces the soft Minecraft look that makes renders read as "Minecraft" even under realistic lighting.
- **Output streams per section:** opaque, cutout (alpha-tested: leaves, plants, glass-like cutouts), translucent
  (water, glass, ice, stained glass, panes), emissive flagged in-vertex. Bounding box + counts for culling.
- **Greedy merging (optional pass):** merge coplanar faces sharing template face, layer, tint, AO pattern and
  light — big wins on deepslate/stone/snow layers. Implement after the base path is correct; compare triangle
  counts and frame time in the benchmark suite.
- **Priority & footprint:** meshing triggered by the stream scheduler; default render region: 24×24 chunks
  (384×384 blocks) around the camera target / orbit pivot + fog beyond; configurable "Region (box)" for shots and
  "Follow camera" for exploration. Only non-empty sections inside the region are decoded and meshed.

### 5.7 Special block renderers

JSON models alone do not cover everything. Tiers (each tier verified by the block gallery and the test world):

| Tier | Covers | Needs |
|---|---|---|
| **T1 JSON models** | Most cubes, stairs, slabs, fences, fence gates, walls, panes, doors, trapdoors, buttons, pressure plates, carpets, ladders, torches, lanterns, end rods, signs (post/wall shapes), skulls, quartz/stonecutter etc. — everything vanilla ships as JSON blockstate+model | blockstate+model baker; multipart support |
| **T2 Simple specials** | Liquids (water/lava: source height 8/9, falling, flow level, surface slope), cross/plants (grass, flowers, saplings, crops, mushrooms, dead bush), snow layers (1–8), ice variants, fire, cobweb | dedicated mesh emitters; no JSON |
| **T3 Connectivity** | Connected glass panes / iron bars / fences / walls (state properties already carry connections — mostly T1 once blockstate multipart works), vines/ladders (face attachment), double plants (upper/lower halves), tall seagrass/kelp | neighbor-aware state resolution |
| **T4 Block entities** | Signs (text + wood texture, glowing), skulls (skeleton/wither/player, wall vs floor), banners (patterns), chests/barrels (lid), beds, bells, shulker boxes, mob heads | NBT fields + extra templates/textures; optional "simple vs detailed" |
| **T5 Out of v1** | Rails (curved geometry), tripwire, redstone dust/wire, entity models (mobs, players, armor stands, item frames), piston extensions, decorated pots, chiseled bookshelf | later |

Missing/unknown block states never crash: they render as a clearly-marked fallback cube (magenta/black) and appear
in the "Unresolved blocks" report with counts.

### 5.8 Supporting a new Minecraft version and new blocks — the workflow

Nothing about blocks is hardcoded: the block-state registry, blockstate/model baker, textures, biome tints and
material classes are driven by the resource pack at runtime and keyed by the world's `DataVersion`. That makes the
common case — a new drop that adds blocks/biomes — **zero-touch**, and the rare cases a short, repeatable checklist.

**Zero-touch fast path (new version, same chunk format — every release since 1.18 so far)**
1. User updates Minecraft; Voxel auto-detects the new client jar in `.minecraft\versions\<ver>\<ver>.jar` (or the
   user drops a jar/pack). Pack choice rule: exact `DataVersion` match if present, else nearest older jar.
2. The asset bake re-runs automatically (cache key = pack content hash + world DataVersion + our baker schema
   version): all `blockstates/*.json` are parsed, new block names enter the registry, models bake into mesh
   templates, new textures join the array, new biome JSONs give their temperature/downfall for tint lookup.
3. Chunks already decode (same `sections[].block_states` palette layout); new block names resolve to their new JSON
   models. **New cubes, stairs, slabs, fences, walls, panes, doors, trapdoors, signs, buttons, pressure plates,
   candles, flower pots, etc. render with no code change** — those are all JSON-driven (T1).
4. Material class for new blocks comes from name-family heuristics (`*_leaves` → foliage, `*_glass*` → glass,
   `*_log`/`*_planks` → wood, `*_ore` → stone, copper/iron/gold/diamond/quartz → metal, etc.) until an explicit rule
   in the material table says otherwise. New blocks simply work; they just look "default" until classified.

**What still needs a human for a new version (small, budgeted)**
| Step | What | Typical effort |
|---|---|---|
| Coverage probe | `voxel-assets probe <jar>` (mcdata CLI): count blockstates parsed / variants resolved / models baked / missing textures / malformed JSON; diff new & changed files against the previous supported jar | run it; seconds |
| Block gallery review | The block-gallery mode renders every block state in a grid; eyeball new blocks for wrong materials (e.g. a new glowing block, a new translucent crystal, a new plant) and add rules to the material table (`block name/pattern → class + params`) | minutes; only if something looks off |
| Special render types | If the release adds a block that isn't JSON-driven (new hardcoded render type like liquids/cross plants/rails/fluid-logged…), add one mesh emitter in `mesh` + tests. Check: any blockstate whose model is only a placeholder (`block/cube_all` with a missing texture or no elements) or whose name matches MC's special render list | rare; ~half a day with tests |
| Emissive / light colors | New glowing blocks (like copper bulbs, resin, froglights) get added to the emissive → colored-light table so they actually illuminate | minutes |
| World probe | Run `scan` on a fresh world saved by the new version + the unresolved-blocks report | minutes |
| Format change (rare) | If `DataVersion` introduces a new chunk/section schema: add a decoder branch in `anvil` gated on the DataVersion range, a synthetic fixture per era, and keep the old branch. `level.dat`/NBT fields are already version-tolerant (missing → defaults, unknown fields ignored) | 1–2 days with fixtures |
| Snapshots / experiments | Worlds with experimental datapack blocks whose names aren't in the jar show those blocks in the unresolved report as the fallback cube; everything else renders | zero work |

**Why this stays cheap**
- One runtime registry for every block state `(name, properties)`; models, textures, tints and materials are all looked
  up from it.
- Three-tier compatibility matrix (§5.2): 1.18+ native (all current versions), 1.13–1.17 branch, 1.8–1.12.2 legacy
  adapter (numeric ID + metadata → flattening table → same registry). Each tier is an *input adapter*; the renderer
  never knows which era a block came from.
- Graceful degradation everywhere: unknown state → magenta fallback cube + counted/sorted in the "Unresolved blocks"
  panel; failed model → fallback; missing texture → checker; never a crash, and the report tells you exactly what to
  add.
- The asset bake cache is content-addressed, so switching jars/packs or upgrading Voxel re-bakes only what changed.
- Automated guardrails for maintainers: the coverage probe, gallery render, synthetic per-era chunk fixtures and a
  "scan a world" integration test run on every supported jar we keep around, so regressions surface before release.

**Maintainer checklist for a new release** (kept as `docs/versions.md` once the tooling exists):
1. Drop the new jar next to the old one; run the coverage probe + diff.
2. Run the block gallery and world scan; review new blocks and unresolved list.
3. Patch material rules / emissive table / any new special renderer; add the jar to the fixture matrix.
4. Update the supported-versions table (`DataVersion` range ↔ decoder branch ↔ validated jars) and release.

---

## 6. Renderer

### 6.1 Goals and budgets

| Target | Value |
|---|---|
| Real-time, RTX 3060 Laptop, 2560×1440, High preset | **60+ fps** (stretch 75–90), 1080p High 90+ |
| Real-time, Radeon iGPU, 1920×1080, Draft/Low preset | 30–60 fps (reduced features, resolution scale) |
| First usable frame after opening a world | < 1.5 s after header scan |
| VRAM at 1440p High | ≤ 2.5 GB |
| Still render, 4K, Ultra + accumulation (e.g. 64 samples) | < 15 s |
| Device floor | D3D12 Feature Level 12.0 / Shader Model 6.0 (WARP fallback for headless tests) |

### 6.2 Frame graph

Passes in order; each can be disabled by quality preset or debug view.

1. **Visibility & command build (CPU, Blood)** — filter by the active **clip region** (diorama box/cylinder), then
   frustum cull opaque/cutout/translucent section bounds, sort translucent back-to-front, choose shadow casters,
   pack per-frame uniforms, select uploads. Later: GPU HZB occlusion culling.
2. **Upload** — batched mesh/index uploads into the persistent-mapped ring; texture array updates only on asset change.
3. **Shadow pass** — sun/moon directional light; 1–4 cascades around the camera frustum (texel-snapped, depth-only
   PSO + alpha-test variant for leaves/plants/glass), resolution 2K–4K per cascade, optional soft PCF/PCSS;
   distance/behind-camera coverage settings.
4. **Opaque G-buffer** — depth + albedo/emissive + packed normal + material attributes (roughness, metal, flags,
   subsurface/translucency) + smooth AO/light + texture layer. Alpha-tested cutouts render here (alpha-to-coverage
   or hashed alpha + TAA).
5. **Lighting resolve** — full-screen deferred pass: sun radiance × shadow visibility × N·L × BRDF + sky ambient
   (from atmosphere LUT, hemispherical) + Minecraft block-light contribution (stored light field blended with
   emissive-block local lights, intensity setting) + SSAO/GTAO + distance fog/aerial perspective → HDR color.
6. **Sky, backdrop & atmosphere** — either the analytic scattering sky (Rayleigh/Mie, ozone; transmittance +
   sky-view + aerial-perspective LUTs baked at startup / when params change): gradient, sun disk with limb
   darkening, moon with phase, stars (density, twinkle), optional volumetric clouds (ray-marched 3D noise with sun
   shadows), optional vanilla cloud layer, horizon haze; **or a backdrop override** for studio-style shots:
   `Studio white` (blown-out white with bloom spill, like the portfolio's cut-out dioramas), `Solid color`,
   `Gradient` (two colors + angle), `Image` (graphic plate fit/fill, e.g. a flat color card behind the subject),
   or `Transparent` (alpha 0, for cut-out PNG export). A **mist band / cloud sea**
   (noise-modulated volumetric layer at a chosen base height with sun scattering) can wrap the base of a floating
   build independently of the sky. Depth-aware so sky/backdrop only fills background (or is matted out in alpha mode).
7. **Translucent forward pass** (sorted back-to-front, per-pixel material branch):
   - **Water** — animated wave normals (procedural + optional pack normal map), fresnel, screen-space reflections
     + sky reflection, depth-aware refraction with Beer–Lambert absorption (clarity/color), shoreline depth fade,
     optional planar reflection for mirror-still cinematics, optional surface displacement waves, caustics projected
     onto submerged surfaces, underwater volumetric fog + blue tint when the camera is submerged.
   - **Glass / stained glass / panes** — smooth dielectric: fresnel reflection (SSR + sky), tinted transmission
     (multiply by texture color, alpha as opacity), roughness, optional refraction offset.
   - **Ice / packed ice / blue ice** — frosted translucency, subsurface blue scattering, clearcoat-like specular,
     roughness per variant; slime/honey blocks optional.
   - **Others** — nether portal swirl, waterlogged blocks, future translucents.
8. **Particles, weather & atmosphere motes** — falling snow (camera-volume GPU particles, wind, depth-tested),
   optional rain/splash, and **atmosphere particles** for cinematics: dust motes / embers / snow bokeh floating in
   the camera volume (density, size, color, drift, turbulence, brightness, "glow when backlit"; depth-of-field
   affected so they become the soft bokeh specks seen in the portfolio).
9. **Post chain (HDR)** — TAA (jitter, motion vectors, history clamp) or FXAA/SMAA when TAA off; bloom (threshold,
   intensity, radius); god rays / volumetric sun shafts (radial blur or half-res raymarch, optional); optional
   lens flare / sun streak; depth of field
   (auto-focus from depth pick, aperture, focal length, blades, max blur; scatter-as-gather with bokeh); motion blur
   (camera-only, shutter angle); exposure & tonemap (AgX default; ACES, Filmic, Reinhard, Neutral); color grade
   (temperature, tint, contrast, saturation, shadows/highlights, lift/gamma/gain, 3D LUT `.cube`); vignette, film
   grain, chromatic aberration, sharpen/Lanczos.
10. **Overlay** — watermark layers (screen-space and world-space), text overlays, editor gizmos, HUD (FPS, stats,
    debug views), in one 2D batch after tonemap so colors match screen sRGB; world-space watermarks get their own
    depth-tested pass before post so DOF/bloom/occlusion affect them naturally.
11. **Present** — flip-model swapchain (tearing allowed when VSync off), waitable object frame pacing, stats via
    timestamp queries.

**Still / Progressive mode:** same graph rendered offscreen. Camera sub-pixel jitter (Halton) + stochastic samples
for shadow softness, SSR, AO, DOF and AA are accumulated across N frames (exposure locked), then resolved. Tiles
(overlap + blend) allow 8K/16K outputs beyond the swapchain/VRAM single-target limit. Output is 16-bit float
internally, tone-mapped on CPU or GPU for PNG (8-bit sRGB) or JPG/WebP; EXR/HDR output is a later addition.

### 6.3 Materials and realism

A **material class** is attached per block state (default by block family, overridable in a "Materials" panel):

| Class | Members (examples) | Behaviour |
|---|---|---|
| `stone` | stone, deepslate, cobble, ores, concrete, terracotta, brick, dirt, gravel | rough dielectric; derived normal map from texture luminance/edges |
| `wood` | planks, logs, hyphae, bamboo | anisotropic-ish roughness via derived map; planks slightly smoother |
| `foliage` | leaves (spruce, birch, azalea, …) | alpha cutout, translucent back-light (subsurface), optional wind sway, biome tint |
| `plant` | grass, tall grass, flowers, ferns, crops, vines | cutout cross quads, double-sided, wind sway, translucent |
| `snow` | snow, snow_block, powder_snow | soft diffuse, subtle sparkle + subsurface, derived bumps |
| `water` | water (still/flowing), waterlogged | full water shader (§6.2.7) |
| `ice` | ice, packed_ice, blue_ice, frosted_ice | frosted translucency; blue_ice clearest/smoothest |
| `glass` | glass, stained glass, panes, tinted glass | dielectric fresnel + tinted transmission |
| `emissive` | glowstone, sea_lantern, lantern, soul_lantern, end_rod, lava, shroomlight, torch, fire | emits its texture as emission + registers a local light; bloom picks it up |
| `metal` | gold/iron/diamond/copper blocks, quartz, prismarine, amethyst | metallic/high-F0 or low-roughness dielectric overrides |
| `fabric` | wool, carpet | high roughness, soft sheen |
| `crystal` | amethyst buds/clusters, budding amethyst | high specular + tinted translucency |
| `portal` | nether_portal, end_portal_frame | swirl/emissive |
| `fallback` | unresolved states | magenta/black checker; listed in report |

**Emissive blocks are lights, not just bright textures.** Each emissive block state maps to a color and power
(`nether_portal` magenta-violet high, `sea_lantern` cool cyan, `lantern` warm amber, `soul_lantern` cyan-blue,
`glowstone` warm, `end_rod` white, `lava` orange, `shroomlight` orange, `torch`/`fire` warm with flicker). The
mesher marks emissive surface patches; the renderer turns them into a compact per-frame list of **colored local
lights** (position, color × power, radius, flicker) that light neighbouring blocks and cast glow — the magenta
pillar cores, green accents and warm lit windows of the portfolio pieces. Light list size is capped by priority
(nearest/most powerful) with per-light intensity and range settings.

Additional realism controls:
- **Bounce / indirect light.** Hemisphere ambient from sky + ground color (ground tint derived from the scanned
  world palette or set manually), optional screen-space GI for colored bounce, emissive local lights (above).
  DXR path-traced still mode (§7.5) is the reference-quality path for final renders.
- **Micro-PBR derived maps** (normal strength, roughness contrast, height source) applied automatically, with a
  global strength slider and per-class override. This is what gives 16×16 textures "rendered in C4D" depth when
  no PBR pack is installed.
- **PBR resource packs** (LabPBR `_n`/`_s`/`_e`) replace derived maps when present — toggleable.
- **Wetness / rain / snow accumulation** (later): darken + gloss surfaces during rain; snow dusting on top faces.
- **Tint & color sources:** biome colormaps for grass/foliage/water; emissive from texture or block rules.
- **Texture filtering:** "Pixel crisp" (nearest + mips + anisotropic) default, "Smooth" (sharp bilinear) optional.

### 6.4 Sky, sun, time, weather

- **Time model:** Minecraft day ticks 0–24000 (0 sunrise, 6000 noon, 12000 sunset, 18000 midnight). Initial time
  from `level.dat`'s `DayTime` (8995 here ≈ morning). Controls: time-of-day slider (24 h clock), time-lapse
  play/pause + speed (ticks/s or "1 game day per N seconds"), hold-time key. `P` pauses time-lapse.
- **Sun path:** default Minecraft-like east→west arc; optional advanced overrides: azimuth offset, elevation
  override, "compass" dial widget showing sun/moon position and shadow direction.
- **Sun/Moon:** sun intensity (lux-like exposure-aware units), color temperature, softness; moon intensity, color,
  **size** (up to a huge "harvest moon" like *1hx5e66*), glow/halo, phase texture (from `moon_phases.png`), moon
  as night key light with shadows.
- **Atmosphere model:** single-scattering Rayleigh + Mie + ozone with LUTs (sky view, transmittance, aerial
  perspective); exposed artistic controls: haze/aerosol, turbidity, ozone, sun size, exposure compensation.
- **Backdrop (studio mode):** `Sky` (the atmosphere above), `Studio white` (blown-out white page, optional bloom
  spill, for cut-out dioramas like the portfolio's SkyBlock/Hub renders), `Solid color`, `Gradient` (top/bottom
  colors + angle), `Image` (graphic plate: fit/fill/position/opacity — e.g. a flat color card behind a building,
  like the yellow-backdrop piece in the 2018 album), `Transparent` (matted alpha for PNG export). Backdrop replaces
  step 6 above and disables aerial-perspective tinting; fog still applies to geometry if wanted. Independent
  "backdrop exposure" so the sky can blow out to pure white while the build stays correctly exposed.
- **Mist band / cloud sea:** base height (e.g. world Y of the build's bottom), thickness, density, noise scale,
  speed, brightness, color, sun scattering on/off — the soft cloud layer that wraps floating islands.
- **Default look — `Golden Hour` (Modern):** 17:20 late-afternoon sun (~20° elevation, ~4200 K, soft penumbra,
  3 shadow cascades); physical sky + light aerial haze; AgX tonemap, slightly warm natural grade, no crushed blacks;
  selective bloom only above the HDR threshold; micro-PBR detail 0.6; PBR water (SSR + depth absorption + subtle
  caustics); backlit leaf translucency; TAA on; motion blur / grain / vignette off in real time (stills add grain
  0.08 + vignette 0.12); DOF off while moving, gentle auto-focus f/4 for stills; particles follow weather only.
- **Presets** (22 built in, editable, each sets time, sun/moon, atmosphere, backdrop, clouds, mist, fog, exposure,
  grade, weather, particles and water/effect toggles). The picker shows two rows plus the user's own:
  - **Featured (modern defaults):** `Golden Hour` *(default)*, `Clean Daylight`, `Blue Hour`, `Starry Night`,
    `Snowfall` (falling snow + mist), `Snow Spires` (cold sky, big soft snow bokeh, warm glowing windows/doorways),
    `Ocean Aerial` (ocean waves + glints), `Mirror Palace` (mirror-calm water, warm emissive windows, high-key),
    `Diorama White` (studio backdrop + mist band + tilt-shift, modern clean whites), `Golden Aerial` (warm top-down
    tilt-shift), `Pastel Dream` (high-key pastel close-up, blossom/sparkle particles, macro bokeh), `Moonlit Hub`
    (huge full moon, dense stars, neon signs, teal/purple night).
  - **Classics (2016–2018 recreations):** `Vanilla Morning`, `Clear Noon`, `Sunset Drama`, `Artemis Night` (indigo
    sky + warm emissive windows), `Aurora Night`, `Dark Peaks` (moody high-contrast daylight), `Winter Overcast`,
    `Neon Night` (dark starry backdrop, strong emissive lights + bloom), `Neon City` (dusk billboard glow, ash
    bokeh, wide low angle), `Noir` (desaturated high-contrast with god rays and dust motes), plus a `Retro Bloom`
    modifier (heavy 2018-style bloom/pastel) that can be stacked on any of them. Save user presets.
- **Clouds:** `None`, `Vanilla` (2D layer from `clouds.png`/procedural, height, speed, opacity), `Volumetric`
  (ray-marched density field: coverage, density, altitude/thickness, shape scale, detail/octaves, wind, lighting
  approximation, quality). Clouds cast soft shadows on the scene when volumetric shadows are on.
- **Fog:** distance fog start/end, height fog (density, falloff, height), aerial perspective strength, fog color
  tint; separate underwater fog.
- **Weather:** `Clear`, `Snow` (default for winter worlds — GPU snow particles, wind, slight mist, reduced
  contrast), `Rain` (streaks, wetness), all with intensity; lightning/flash is out of scope.

### 6.5 Camera model

- **Perspective** (FOV in degrees or focal length in mm on a 36 mm sensor, 8–170°, with quick focal presets
  14 / 18 / 24 / 35 / 50 / 85 / 135 / 200 mm — wide dramatic close-ups vs. long-lens dioramas), **Orthographic**
  (size in blocks; isometric presets: 45°/45° dimetric, 30° isometric, front/top/side), near/far auto-managed.
- **Macro close-up support:** near plane down to 0.05 blocks and DOF focus down to 0.2 blocks so the camera can sit
  inside a build with foreground bokeh, as in the Scientific Madness render.
- **Modes:** Orbit (pivot), Fly (free 6-DOF), Isometric (ortho orbit), Walk (later: gravity + voxel collision,
  eye height 1.62). Smooth interpolation on mode switch.
- **Tilt-shift / miniature:** blur gradient strength/position/angle (classic for Minecraft dioramas).
- **DOF:** auto focus from center pick or manual distance, f-stop, focal length coupling, bokeh blades, max blur.
- **Bookmarks & paths (P1):** save named camera positions, later keyframe spline paths with easing and timing.
- **Presets for framing:** "Spawn", "Player", "Focus selection", "Top-down map".

### 6.6 Watermark, frame, credits & overlay system (detailed)

- **Output frame (presentation, non-destructive):** separate from the 3D image, applied at the output stage and
  shown as a guide in the viewport. **Aspect presets** (1:1, 4:5, 3:2, 16:9, 2.39:1, 9:16) crop/pad the render;
  **Gallery border** (inset line: thickness, inset, color, opacity; optional outer mat with soft blur/edge frame —
  the 2018 square-card look); **Letterbox bars** (top/bottom or pillarbox, bar color, bar height auto from aspect);
  **Credits slots** (left: `TITLE | BY AUTHOR`; right: brand mark + year, auto-placed on the bar or safe area, with
  the text layer styling below). Presets: `Clean Full-bleed`, `Gallery Square`, `Cinema Letterbox`.
- **Layer types:** `Image` (PNG/JPG/WebP/BMP via `pkg/image`, alpha preserved), `Text` (system font, size, weight,
  color, letter spacing, outline/shadow), `Solid panel` (rounded rect behind text — later).
- **Image layer properties:** source file, natural size, **size (%)** or explicit pixel height, **anchor**
  (9-point grid + free offset), **position X/Y** (px or % of frame, relative to anchor), **rotation** (deg),
  **opacity** (0–100%), **blend mode** (Normal, Screen, Multiply, Overlay, Soft Light, Additive), **tint** (optional
  colorize), **flip H/V**, **shadow/glow** (radius, opacity, offset — for legibility on busy backgrounds),
  **corner radius/mask** (optional).
- **Placement modes:**
  - *Screen overlay* — fixed to the frame (survives camera moves; safe margin guides).
  - *World plane* — a quad placed at a 3D position (x, y, z in world coordinates, snapped to block grid optional),
    with size in blocks, rotation (yaw/pitch/roll), `Billboard` (always faces camera) toggle, `Depth test` (occluded
    by terrain vs always visible), `Emission` (unlit/glowing or lit by scene light). Rendered in the 3D pipeline
    before post so DOF/bloom/shadow/occlusion apply naturally; ideal for logos on builds, credits on a wall, or a
    floating badge in a scene.
- **Gizmos:** select a layer → outline + handles in the viewport. Screen layers: drag to move, corner handles to
  scale uniformly (Shift = non-uniform, Alt = from center), top handle to rotate (Shift snaps 15°), arrow keys nudge
  1 px (Shift = 10 px). World layers: translate axis handles on the ground plane, scale handle, rotation ring;
  camera-facing billboard icon when too small.
- **Layer stack panel:** add/duplicate/delete/reorder, per-layer visibility and lock, rename; multiple layers allowed
  (e.g., logo + © text). Preset-level "Watermarks" master toggle; per-shot enable.
- **Brand lockups (presets):** one-click layer groups in the style of the portfolio credits —
  `Corner logo + wordmark` (icon + text, bottom-right with margin), `Wordmark only` (bottom-left), `Centered title`.
  A lockup is just a saved group of layers, so it stays fully editable.
- **Export policy:** `Include overlays/watermark in export` (default on), `Include HUD` (always off for stills).
  Still renders composite the overlay at target resolution (not upscaled from the viewport). With a `Transparent`
  backdrop, overlays are composited over alpha exactly as they appear on screen.
- **Assets:** watermark images are referenced by path and optionally embedded/copied beside `.voxel` files so
  scenes stay portable (relative path).

### 6.7 Finishing stack: camera filters, light & spark FX, overlays

Back then the render stopped at the raw Octane frame and the rest happened in Photoshop: painted glows, sparks, light
leaks, hue shifts, curves, grain. Voxel turns that "Photoshop layer" into a **non-destructive Finishing stack**
stored in the scene — rendered at final resolution in stills, live in the viewport, and as easy to use as the rest
of the tool.

**Where it runs.** At the end of the frame graph:

```
scene → HDR post (bloom, god rays, DOF, motion blur) → tonemap → grade & filters → display effects → frame/credits/watermarks → output
```

Each stack item is one of four kinds:

| Kind | When it runs | Examples |
|---|---|---|
| **Camera filter** (preset pack of adjustments) | display-referred, after tonemap | `Natural` (no-op default), `Golden Warm`, `Portrait 400`, `Tungsten 800`, `Vivid`, `Mono Classic`, `Pastel Dream`, `Teal & Orange`, `Noir`, `Pro-Mist`, `Vintage 90s` — one strength slider; applies as editable adjustment layers, not a black box |
| **Adjustment layer** | display-referred (exposure also HDR-aware) | Exposure & Contrast, White Balance (temp/tint), Curves (RGB + R/G/B), **Color Mixer (HSL × 8 ranges: hue / saturation / luminance)**, Split Toning / Lift-Gamma-Gain, Vibrance/Saturation + B&W mix, LUT `.cube` import + intensity, Clarity / Dehaze / Sharpen |
| **HDR effect** | before tonemap (so bloom/flares react) | Bloom/glare, **Halation** (red-orange film halo around highlights), **Pro-Mist / diffusion**, god rays, **lens flare** (sun ghosts/streaks), **star filter** (4/6/8-point sparkle on bright points), anamorphic streak, chromatic aberration, lens distortion |
| **Overlay & FX layer** | mixed | procedural **light leaks**, **lens dirt / dust & scratches**, **bokeh overlay**, rain streaks; user-loaded PNG overlays; and **3D FX emitters** (below) |

**3D FX emitter layers — the painted sparks and lights, made real.** Placed in the world with a gizmo (click to drop,
drag radius/direction; point / sphere / box / line / cone shapes; optional snap to block), depth-tested, DOF-aware and
HDR so bloom and lenses pick them up:

- **Sparks** — burst or continuous emitter: count/rate, lifetime, speed + spread, gravity, drag, turbulence, size,
  `streak` (motion-stretched sparks), color ramp over life (white-hot → orange → ember), twinkle, brightness.
  Presets: `Ember burst`, `Campfire sparks`, `Magic sparkle`, `Welding spray`.
- **Floating lights / fireflies / orbs** — slow drifting glowing points that blur into bokeh discs: count, size,
  color, drift speed, wander, blink. Presets: `Fireflies`, `Floating orbs`, `Fairy dust`.
- **Ambient particles** (§7.3) — dust motes, embers, petals/sparkles, snow bokeh, ash — share the same layer UI.
- Optional: high-power FX particles feed the colored local-light list so sparks/orbs glint in water and on glass
  (capped at N lights) — P2.

**Stack rules — Photoshop-simple, not Photoshop-deep:**

- Top-to-bottom list; drag to reorder; per-item toggle, opacity/strength, duplicate, delete; full undo/redo
  (`Ctrl+Z`); "Reset to filter default".
- **Lightweight masks (P1):** per-layer soft masks for display effects — radial (glow/spotlight around a point),
  linear gradient, invert. Enough to paint focus without a brush engine. Freehand painting, clone stamp, liquefy and
  text-on-path are explicitly out of scope.
- **Quick additions:** the Quick bar gets a `Filter ▾` chip (camera-filter cards with hover preview) and an `FX +`
  menu of one-click layers (`Sparks`, `Floating orbs`, `Lens flare`, `Light leak`, `Pro-Mist glow`, `Star sparkle`,
  `Film grain`, `Vignette`) that drop in at sensible defaults.
- **Output:** every still renders the full stack at target resolution (never upscaled from the viewport);
  a transparent backdrop keeps its alpha except where additive effects (leaks, flares) explicitly paint into it.
  The stack lives in `.voxel` scenes/shots and works identically in the DXR path-traced still mode.

---

## 7. Tools and features — full catalog

Priority: **P0** = v1 must have, **P1** = should have, **P2** = nice later, **P3** = stretch/explore.

### 7.1 World & assets
- Open world folder (picker, drag-drop, recent list, auto-descend single nested world) — P0
- World Info card: name, version, seed, spawn/player position, time, weather, dimensions, bounds, chunk/region
  counts, block inventory top-N, biome list, DataVersion mix, unknown/unresolved blocks — P0
- Scan progress with cancellation and per-phase timing — P0
- Region/chunk bounds overlay in viewport (debug) + world mini-map (P1: 2D top-down height/biome/region map with
  camera marker and click-to-teleport) — P1
- **Diorama clip region:** render only a box / cylinder / column of the world (min/max in blocks or "centered on
  pivot, radius R", optional Y range), hard cut edges, live outline preview. This is what turns a full survival
  world into an isolated floating build for portfolio-style dioramas. — P0
- Frame helpers: "frame clip region", "fit clip region to frame", "copy region from selected bounds" — P1
- Resource pack manager: sources list, auto-detect `.minecraft`, add jar/zip/folder, reorder stack, enable/disable,
  version mismatch warnings, reload/rebake with progress, unresolved block report, PBR pack detection — P0
- Dimensions switcher (overworld / nether / end / custom) — P1
- Cache manager (size, clear index/asset/mesh caches), reopen world quickly — P1
- World explorer tree? (regions → chunks → sections debug) — P2

### 7.2 Camera
- Orbit / Fly / Isometric modes (+ Walk later) — P0 (Walk P2)
- Perspective FOV / focal length, ortho size, roll — P0
- Speed control, invert Y, mouse sensitivity, smooth drag — P0
- Pick/focus on block under cursor (`F`), jump to spawn/player (`Home`), teleport to coordinates dialog — P0
- **Find a shot (auto scout):** score clusters of player-placed/interesting blocks (concrete, glass, quartz, planks,
  bricks, lanterns, copper, …) from the inventory scan; show the best 3–5 as candidate chips with block counts;
  click → camera placed at a composed 3/4 angle, clip region fitted, suggested look/recipe applied — P1 (M4/M5)
- **Frame helpers:** "frame clip region", "fit clip region to frame", "auto-frame pivot" — P1
- Camera bookmarks (named, saved in scene) — P1
- Camera paths & timeline (keyframes, spline, easing, preview playback, render along path) — P2
- Tilt-shift, handheld shake noise, auto-orbit (turntable) mode — P2
- 360° equirectangular panorama render — P3

### 7.3 Sun, sky, time, weather
- Time-of-day slider + clock readout; time-lapse play/pause/speed; initial time from world — P0
- Sun: azimuth/elevation (auto from time, manual override), intensity, color temperature, softness, disk size — P0
- Moon: intensity, color, **size**, glow/halo, phase, shadows — P0
- Look/sky presets (22 built-ins: `Clear Noon`, `Vanilla Morning`, `Clean Daylight`, `Golden Hour`, `Golden Aerial`,
  `Sunset Drama`, `Blue Hour`, `Starry Night`, `Artemis Night`, `Moonlit Hub`, `Aurora Night`, `Dark Peaks`,
  `Winter Overcast`, `Snowfall`, `Snow Spires`, `Ocean Aerial`, `Mirror Palace`, `Diorama White`, `Neon Night`,
  `Neon City`, `Noir`, `Pastel Dream`) + save/load user presets — P0
- **Backdrop override:** `Sky` / `Studio white` / `Solid color` / `Gradient` (2 colors + angle) / `Image` (graphic
  plate: fit/fill/opacity) / `Transparent` (alpha), with independent backdrop exposure and optional bloom spill — P0
- Atmosphere: haze/aerosol, turbidity, ozone, aerial perspective strength — P1
- Stars (density, twinkle), sun/moon glow, horizon tint — P1
- Clouds: None / Vanilla / Volumetric (coverage, density, altitude, thickness, scale, detail, wind, shadow) — P0
  (volumetric may land in M4/M7 depending on time)
- **Mist band / cloud sea:** base height, thickness, density, noise scale, speed, color, brightness, sun
  scattering — P0 (the cloud layer that hugs floating islands)
- Fog: distance, height fog, color tint, underwater fog — P0
- Weather: Clear / Snow / Rain, intensity, wind direction/speed; snow flake size range for big soft bokeh flakes — P1
- **Atmosphere particles:** 5 presets / types — `dust motes`, `embers`, `petals/sparkles`, `snow bokeh`, `ash` —
  density, size range, color, brightness, drift, turbulence, fall speed, "glow when backlit", camera-volume box
  size, depth-of-field coupling — P1
- Lens flare / sun streak (intensity, ghosts, streak length) — P2
- Aurora (night sky ribbon effect) — P3

### 7.4 Materials
- Global: texture filtering mode, micro-PBR strength, PBR pack on/off, derived normal/roughness detail — P0
- Water: **mood presets `Ocean` (procedural wave normals + specular glints + optional vertex swell) and `Mirror
  calm` (planar reflection for water blocks, near-zero waves)**, enabled, wave height/scale/speed/direction, normal
  map (procedural/pack), reflection strength, SSR quality, refraction strength, clarity/absorption color, depth
  fade, foam, caustics intensity/speed, planar reflections, vertex displacement, water tint override — P0/P1
- Glass: IOR, tint, reflection, roughness, refraction offset, pane support — P0
- Ice: roughness, translucency, subsurface color, clearcoat — P0
- Leaves: fancy/fast, translucency, wind sway, tint — P0
- Snow/plants/emissive/metal/fabric/crystal per-class overrides (roughness, metalness, emissive gain, subsurface) — P1
- Per-block material rule editor (search block, override class/params) — P2
- Wetness/rain gloss, snow accumulation — P3

### 7.5 Lighting & shadows
- Shadow cascades (count 1–4), resolution (1K–4K), max distance, split weighting, softness (PCF radius / PCSS),
  bias/normal bias, foliage alpha-test shadows — P0
- Sun/moon shadow toggles, ambient sky intensity, ambient occlusion (SSAO/GTAO strength, radius, quality) — P0
- **Emissive → colored local lights:** per-block/state color × power table (editable), global intensity, radius,
  flicker amount, max lights; emissive surfaces glow via bloom — P0
- Minecraft block light: intensity, radius/falloff blend, stored-light usage — P1
- Bounce/indirect: sky + ground hemisphere fill (ground tint auto from world palette or manual), optional SSGI
  colored bounce — P1
- **DXR 1.1 path-traced still mode ("Octane-class")** — physically based path tracing for final renders: BVH
  over loaded sections, sun + atmosphere sky + emissive area lights, GGX dielectrics/metals, alpha-tested cutouts,
  glass/water transmission approximations, GGX/next-event estimation, accumulation with denoising; sample count or
  time budget; falls back to raster accumulation when DXR is unavailable — **P2, flagship fidelity (M7)**
- Real-time RT effects (RT shadows / RTAO / RT reflections alongside the raster path) — P3

### 7.6 Post & Look
- Quality preset (Draft / Balanced / High / Ultra / Cinematic) — P0
- Resolution scale (50–200%), render resolution readout — P0
- Anti-aliasing: TAA on/off + sharpness; FXAA/SMAA fallback — P0
- Bloom / glare (threshold, intensity, radius), god rays / volumetric shafts (intensity, length, samples),
  optional anamorphic streak — P0 (god rays & streak P1)
- Exposure, tonemapper (AgX/ACES/Filmic/Reinhard/Neutral), white balance (temp/tint) — P0
- Contrast, saturation, shadows/highlights, lift/gamma/gain, vibrance — P0
- 3D LUT (`.cube`) import + intensity — P1; curves / HSL mixer / filter stack live in §7.8
- Depth of field (auto/manual focus, aperture/f-stop, max blur, bokeh blades) — P0
- Motion blur (camera shutter), vignette, film grain, chromatic aberration, sharpen — P1
- Before/after compare (hold `V` shows vanilla/no-post reference or previous preset) — P1
- Save/load look presets; **Featured / Classics rows; hover = live preview, click = commit, `Esc` = revert;
  "Reset to preset"; "Restore recommended defaults"** — P0
- **Recipes (style cards):** one-click bundles of look + camera framing + clip region + output frame —
  `Diorama Card`, `Cinematic Vista`, `Close-up Portrait`, `Night Hub Poster`, `Snow Postcard`, `Ocean View`,
  `Vertical Story` — P0 (Quick-mode core, M5)
- `Retro Bloom` modifier (optional 2018-style heavy bloom/pastel stack) — P1

### 7.7 Overlays: watermark, frame, letterbox, credits
- (Full detail in §6.6.) Image/text layers, screen-space and world-space placement, gizmos, blend modes, shadows,
  layer stack, per-shot enable, export compositing — P0
- **Output frame:** aspect presets (1:1, 4:5, 3:2, 16:9, 2.39:1, 9:16) + output size presets (1080×1080,
  1920×1080, 2560×1080, 3840×2160, 2160×3840, …) — P0 (in Render tab)
- **Gallery border / mat:** inset line (thickness, inset, color, opacity, corner radius), optional outer mat with
  soft blur/vignette frame; safe-area guides in viewport — P1
- **Letterbox / pillarbox bars:** auto from aspect, bar color — P1
- **Credits slots:** left `TITLE | BY AUTHOR`, right brand mark + year, auto-placed on bar/safe area, editable text
  + optional logo image — P1
- Frame templates: `Clean Full-bleed`, `Gallery Square`, `Cinema Letterbox`; per-shot saved; preview toggle — P1

### 7.8 Finishing: camera filters, light & spark FX, overlays
- (Full detail in §6.7.) Non-destructive **Finishing stack** at the end of the frame graph: reorder, toggle,
  duplicate, delete, per-layer opacity/strength, undo/redo, saved in scenes/shots, rendered at final resolution — P0
- **Camera filters** (one strength slider, editable after applying): `Natural` (default), `Golden Warm`,
  `Portrait 400`, `Tungsten 800`, `Vivid`, `Mono Classic` (+ B&W color filter), `Pastel Dream`, `Teal & Orange`,
  `Noir`, `Pro-Mist`, `Vintage 90s` — P0 (core filters in M4, full set + cards in M5)
- **Adjustment layers:** Exposure & Contrast, White Balance (temp/tint), Curves (RGB + R/G/B), **Color Mixer HSL**
  (8 ranges × hue/sat/lum), Split Toning / Lift-Gamma-Gain (with color wheels), Vibrance/Saturation + B&W mix,
  Clarity / Dehaze / Sharpen, LUT `.cube` import + intensity — P0 core / P1 curves editor & color wheels
- **HDR effects (pre-tonemap):** bloom/glare, **halation** (red-orange film halo), **Pro-Mist / diffusion**, god
  rays, **lens flare** (ghosts, streaks; sun position from the sun/moon), **star filter** (4/6/8-point on bright
  points), anamorphic streak, chromatic aberration, lens distortion — P0/P1
- **Display-space effects:** vignette (amount, midpoint, roundness, feather), film grain (amount, size, roughness,
  color), **light leaks** (procedural: position, angle, color, intensity, Screen blend; multiple), lens dirt,
  dust & scratches, bokeh overlay, rain streaks — P1
- **Overlay image layer:** user PNG/JPG with blend mode (Normal, Screen, Add, Multiply, Overlay, Soft Light, Hard
  Light, Difference), opacity, transform — same layer system as light leaks — P1
- **Stylised filters / effect cards** (beyond film looks): cel shading + edge outline (ink/neon), pixelate/downsample,
  posterize, halftone, dither, CRT scanline/curvature, watercolour/paper, sketch edges, glass-tile mosaic, RGB split —
  each a stack layer with 1–3 sliders, works on any look — P2
- **Custom effect shader (advanced):** user-authored single-pass HLSL post-effect card (`*.vxshader` with annotated
  params, giving the same reflected controls; fixed uniform block: resolution, time, depth, previous-pass colour,
  scene colour; compiled at runtime via dxc, errors shown in the layer), drop-in folder for sharing — P3
- **Hydra/ReShade-style external hooks** are not required: everything above runs in-app at final resolution
- **3D FX emitter layers** (in-scene, HDR, depth-tested, DOF-aware; gizmo placement: point / sphere / box / line /
  cone; snap to block optional):
  - `Sparks` — burst/continuous; count, rate, lifetime, speed, spread, gravity, drag, turbulence, size, streak,
    color ramp over life, twinkle, brightness; presets `Ember burst`, `Campfire sparks`, `Magic sparkle`,
    `Welding spray` — P1
  - `Floating lights / fireflies / orbs` — drift, wander, blink, bokeh; presets `Fireflies`, `Floating orbs`,
    `Fairy dust` — P1
  - ambient particles (dust motes, embers, petals/sparkles, snow bokeh, ash) share the same layer UI — P1
  - high-power FX particles optionally feed the colored local-light list (glints in water/glass) — P2
- **Lightweight layer masks:** radial, linear gradient, invert (for per-layer glow/tint/vignette shaping); no
  freehand painting, clone stamp or liquefy — P1
- **Quick access:** Quick bar `Filter ▾` chip (hover-preview cards) and `FX +` menu of one-click layers (`Sparks`,
  `Floating orbs`, `Lens flare`, `Light leak`, `Pro-Mist glow`, `Star sparkle`, `Film grain`, `Vignette`) — P0 (M5)
- Compare per layer or whole stack (`V`), copy/paste the stack between scenes, save filter/FX presets — P1

### 7.9 Render & export
- Snapshot render: current view, 1× viewport to 8K (tiled), supersampling, PNG/JPG/WebP, quality slider, target
  folder — P0
- Still / Progressive accumulation mode (samples count or time budget, converge on UI thread, cancel) — P0
- **Path-traced still mode (DXR 1.1, "Octane-class")**: same scene/look pipeline, BVH-accelerated path tracing with
  sun/sky/emissive lights and physically based materials; samples or time budget; output identical file formats;
  disabled with a clear message on adapters without DXR — P2 (M7, flagship)
- Transparent-background PNG (alpha matte) for any still, for compositing over custom backgrounds — P1
- Clipboard copy of last still; "open output folder" — P1
- Shots list: save named camera+look+output size+watermark state, re-render one/all, batch queue with progress — P1
- CLI/headless render (`voxel render scene.voxel --shot "Golden Hour" --out out.png --width 3840 --height 2160`) — P1
- Image sequence along camera path / time-lapse, export to folder; video encode (MP4 via Media Foundation or bundled
  ffmpeg detection) — P2
- EXR/HDR/16-bit output; layered exports (beauty/alpha/depth) — P2
- Export world slice to glTF/OBJ (for DCC users) — P3

### 7.10 HUD, diagnostics & debug
- FPS / frame time graph, frame-time percentiles, GPU timings per pass, VRAM usage (budget/used), draw calls,
  triangles, sections (resident/visible/meshing queue), worker counts — P0 (basic) / P1 (detailed)
- Debug view modes: Final, Albedo, Normal, Roughness/Metal, Emissive, Depth, AO, Shadow cascades, Bloom, Overlay,
  Wireframe, Bounds (chunk/section/region) — P1
- Pause culling / freeze streaming toggles, "reload assets", "rebuild shaders" (dev) — P1
- Log viewer + open log folder; crash report with adapter/driver info — P1
- Toggle UI (`H`), toggle HUD (`Tab`?), fullscreen (`F11`), hide cursor during mouselook — P0

### 7.11 Stretch / not v1
Entity rendering (mobs, players, armor stands, item frames, paintings), block-entity text/banners details,
Distant-Horizons-style LOD for far views, VR/360 video, multiplayer/collaboration, cloud preset sharing, audio
soundscape, world diffing, freehand paint/clone/liquify style image editing, **OptiFine/Iris shaderpack (GLSL)
compatibility** (would need a GLSL→DXIL path + an Iris-compatible deferred pipeline; experiment only), Linux/macOS
ports (the Blood core should already be portable; only `gpu/native` is Windows-specific, and C sources for other
platforms would sit beside it). Path-traced stills, real-time RT effects and the in-app Finishing stack are no
longer on this list — they were promoted to planned milestones because of the portfolio reference.

---

## 8. Settings reference

### 8.1 Quality presets

| Setting | Draft | Balanced | High (default) | Ultra | Cinematic / Still |
|---|---|---|---|---|---|
| Resolution scale | 67% | 85% | 100% | 100% | 100%+ (or 200% SSAA) |
| Shadow cascades / res | 1 / 1K | 2 / 2K | 3 / 2K | 4 / 4K | 4 / 4K + PCSS |
| Shadow distance | 128 | 192 | 256 | 384 | 512 |
| TAA | off (FXAA) | on | on | on | accumulate (jittered) |
| SSAO/GTAO | off | medium | high | high | high + more samples |
| SSR | off | medium | high | high | high + accumulation |
| Water refraction/caustics | off | refraction | + caustics | + planar option | full |
| Volumetric clouds | off | low | medium | high | ultra |
| Bloom / DOF | off / off | on / on | on / on | on / on | on / on |
| God rays | off | off | low | medium | high |
| Texture aniso | 1× | 4× | 8× | 16× | 16× |
| Render region | 12×12 chunks | 16×16 | 24×24 | 32×32 | region box |
| Accumulation samples | – | – | – | – | 64 (or time budget) |

### 8.2 Global settings (app-level, `settings.json`)

| Group | Settings (defaults) |
|---|---|
| **Graphics** | Adapter: `Auto (High performance)` ▾ / per-adapter entries (`NVIDIA GeForce RTX 3060 Laptop GPU — Discrete`; `AMD Radeon(TM) Graphics — Integrated`; `Microsoft Basic Render Driver — Software`); Present mode: `VSync on` / `Off (tearing)` / `Adaptive` (default on); FPS cap: `Off/30/60/75/120/144/240`; Max frame latency: `1`; Quality preset: `High`; Background/occluded FPS limit: `15`; HDR output: `Off` (later) |
| **Performance** | Worker threads: `Auto (cores−1)` (15 on this machine); Chunk cache: `512 MB`; Section cache: `256 MB`; Upload ring: `64 MB`; VRAM budget hint: `Auto`; Mesh uploads per frame: `16 MB`; Prefetch ring: `2` chunks; Occlusion culling: `On` (when available); Texture streaming: `On` |
| **World & assets** | Auto-detect `.minecraft`: `On`; Preferred asset version: `Match world (nearest available)`; Resource packs: list + order; Bake cache: `On`; World scan on open: `Index now, inventory in background` |
| **App** | **Appearance: `System` (follows Windows dark/light, default) / `Dark` / `Light`** — applies instantly; Start in Quick mode: `On`; Auto-suggest look from world mood: `On`; Coach marks on first world: `On`; Reopen last world on start: `On`; Recent worlds: list (max 10); Autosave scene recovery: `On`; Language: `English`; Check for updates: `Off`; Telemetry: none |
| **Keybindings** | Rebindable table (defaults in §9.2) |
| **Advanced** | **Restore recommended defaults**; Auto-tune quality on first launch: `On`; D3D12 debug layer: `Off`; Shader hot reload (dev): `Off`; Headless WARP: `Off`; Log level: `Info`; Reset all settings; Open data folder |

Adapter switching: changing the adapter recreates the device and uploads (scene state survives; ~0.3–1 s pause),
then shows the new adapter in the status bar. Auto picks `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE` (the RTX 3060 here).

### 8.3 Scene settings (per scene / shot, saved in `.voxel`)

Camera (mode, position, target, FOV/focal/ortho, roll, near/far, DOF, tilt-shift), sun & moon, sky/atmosphere,
**backdrop**, clouds, **mist band**, weather, **atmosphere particles**, fog, post, water/glass/ice/leaves/material
overrides, emissive light settings, **diorama clip region**, **finishing stack (camera filter, adjustment layers,
HDR/display effects, light leaks, overlay images, 3D FX emitter layers with their transforms)**, watermarks
(layers), **output frame (aspect, gallery border, letterbox, credits)**, stream/render region, quality overrides,
output (resolution, format, samples, alpha). HUD/debug toggles are **not** saved in scenes.

### 8.4 Defaults for iGPU vs dGPU

When the selected adapter is integrated (or VRAM < 2 GB), first-run defaults drop to `Draft`/`Balanced` and cap
the render region (12×12 chunks), disable SSR/planar reflections/volumetric clouds and set resolution scale 75%.
The user can override anything; a status chip shows "Running on AMD Radeon Graphics (integrated)".

On first launch (and whenever the adapter changes) Voxel runs a short hidden benchmark scene (≈1 s) and picks the
highest quality preset + resolution scale that holds the frame-time target on that GPU, then remembers it per
adapter. The result is shown in Settings → Graphics as "Auto-tuned for RTX 3060 Laptop: High". The default look
(`Golden Hour`) never changes with hardware — only render quality does.

---

## 9. UI / UX

### 9.1 Layout

**Quick mode — the default.** Same top bar, viewport and status bar as Studio; instead of the left rail + panel, a
floating **Quick bar** sits along the bottom of the viewport (one or two compact rows, collapsible):

```
┌───────────────────────────────────────────────────────────────────────────────────────────┐
│ ◆ Voxel   [ Winter Wonderland ▾ ]   [ Golden Hour ▾ ]   [ Quick | Studio ]   [⟳ Render  F9] │  top bar (48 px)
├───────────────────────────────────────────────────────────────────────────────────────────┤
│                                                                                           │
│                                   3D VIEWPORT (fills)                                      │
│              overlays: frame guide (crop · border · credits) · gizmo · HUD chip           │
│                                                                                           │
│ ┌───────────────────────────────────────────────────────────────────────────────────────┐ │
│ │ Style  [Diorama Card] [Cinematic Vista] [Close-up] [Night Hub] [Snow] [Ocean]  …  ⌄    │ │  Quick bar
│ │ Light  (sun/moon dial 17:20 ▶)  Sky [Clear][Snow][Studio]  Filter [Natural ▾]          │ │  (floats over
│ │ Camera [Orbit][Fly][Iso] 35mm  Frame [1:1][4:5][16:9][2.39:1] [Gallery]  FX +  Logo ●  │ │   the viewport)
│ └───────────────────────────────────────────────────────────────────────────────────────┘ │
├───────────────────────────────────────────────────────────────────────────────────────────┤
│ RTX 3060 Laptop · 2560×1440 · 74 fps (13.5 ms) · GPU 9.8 ms · VRAM 1.8/6.0 GB · 1,204 sections │
└───────────────────────────────────────────────────────────────────────────────────────────┘
```

- **Style cards** are Recipes (or single Look presets via the `…` drawer). Hover = live preview, click = commit,
  `Esc` = revert; the active card has a dot; a **"Suggested for this world"** chip may appear first. `Reset`
  returns to the active card's values.
- **Light:** draggable 24 h sun/moon dial with a play/pause button for time-lapse. Sky/weather chips are shortcuts
  to preset values (Clear / Overcast / Snow / Rain / Studio White / Night); they display derived state, nothing is
  locked.
- **Filter:** camera-filter cards (`Natural`, `Golden Warm`, `Portrait 400`, `Tungsten 800`, `Vivid`, `Mono
  Classic`, `Pastel Dream`, `Noir`, `Pro-Mist`, `Vintage 90s`, …) with hover preview and a strength slider in the
  popover — the same stack as Studio → Finishing.
- **Camera:** mode chips (Orbit / Fly / Isometric), focal chips (Wide 18 · Natural 35 · Portrait 85 · Macro 135 ·
  Ortho), **Find a shot** (scout) button, reset-to-follow.
- **FX +:** one-click effect layers that drop in at sensible defaults and can be moved with a gizmo: `Sparks`,
  `Floating orbs`, `Lens flare`, `Light leak`, `Pro-Mist glow`, `Star sparkle`, `Film grain`, `Vignette`. Active FX
  show as small removable chips.
- **Frame:** aspect chips, frame template chips, `Credits…` popover (title / byline / mark) — the same state as
  Studio's Overlay tab.
- **Logo:** adds a watermark image/text layer (same layers as Studio → Overlay) with quick size/opacity.
- **Render Still:** uses the Render tab's output preset; the button shows the resulting pixel size.
- The Quick bar folds to a small "Quick ▴" pill during clean view (`H` hides everything) so nothing covers the image.

**Studio mode** (`Quick | Studio` toggle in the top bar or `Ctrl+2`) adds the full editor:

```
┌───────────────────────────────────────────────────────────────────────────────────────────┐
│ ◆ Voxel   [ Winter Wonderland ▾ ]   [ Golden Hour ▾ ]   [ Quick | Studio ]  [⟳ Render  F9] │  top bar
├────────────┬──────────────────────────────────────────────────────────────────────────────┤
│ ◧ World    │                                                                              │
│ ◑ Look     │                        3D VIEWPORT  (fills)                                 │
│ ◉ Camera   │             overlay: gizmo handles · frame guide · HUD chip                  │
│ ✦ Finish   │                                                                              │
│ ▣ Overlay  │                                                                              │
│ ⤓ Render   │                                                                              │
│ ⚙ Settings │  (left icon rail 48 px + panel 320 px, collapsible with [ )                  │
├────────────┴──────────────────────────────────────────────────────────────────────────────┤
│ RTX 3060 Laptop · 2560×1440 · 74 fps (13.5 ms) · GPU 9.8 ms · VRAM 1.8/6.0 GB · 1,204 sections │
└───────────────────────────────────────────────────────────────────────────────────────────┘
```

- **Studio left rail + panel** with tabbed sections; every control is a compact row (label left, slider/number/
  dropdown right); collapsible groups with an **Advanced** expander per group; search box in Look/Settings (P1);
  tooltips with descriptions; double-click a slider to reset it to the active preset's value. Panel scrolls; the
  viewport never scrolls.
- **Top bar:** world chip (click to switch/recent), look preset dropdown (Featured / Classics / My presets, Save,
  "Save as…", Reset to preset), `Quick | Studio` toggle, Live/Still toggle, Render Still button (shows target
  size), overflow menu (Save scene, Load scene, Screenshot, Find a shot, About).
- **Look tab groups** (collapsible): `Sky & Sun` · `Backdrop` · `Clouds & Mist` · `Particles` · `Water` ·
  `Materials` · `Lighting & Shadows` · `Post & Grade` (tonemap, exposure, DOF, motion blur). `Camera` tab:
  lens/framing · camera mode · DOF · tilt-shift · bookmarks. `World` tab: info · clip region · assets/resource
  packs · scan & caches. **`Finishing` tab:** the layer stack — `+ Filter`, `+ Adjustment`, `+ HDR effect`,
  `+ Overlay`, `+ FX emitter`; stack list with visibility/strength/drag-reorder; selected-layer parameters; preset
  cards for camera filters; FX emitter placement gizmo in the viewport. `Overlay` tab: watermark layers + brand
  lockups · Frame (aspect, gallery border/mat, letterbox, credits). `Render` tab: aspect + output size presets,
  format, accumulation samples, shots, batch queue. The viewport draws the frame guide (crop dimming, border line,
  credits placeholders) as a non-destructive overlay. **In Quick mode the area outside the crop is dimmed by
  default**; the Frame popover has a `Dim outside frame` toggle. The bottom dock is centered above the status bar
  (confirmed direction, see [ui-drafts.md](ui-drafts.md)).
- **Viewport overlays:** top-left small HUD chip (camera mode + hint line: "RMB look · WASD move · Tab cycle mode"),
  bottom-left watermark gizmo hint when a layer is selected, transient toasts ("Saved preset", "Copied to clipboard").
- **Empty state:** centered card "Open a Minecraft world" with [Choose folder…] [Use .minecraft save (P1)] and
  recent worlds list; drag-and-drop highlight.
- **First-run / assets wizard:** detected `.minecraft` path and jar version vs world version; [Use this] [Choose
  resource pack…] [Skip]; progress for bake.

### 9.2 Default controls and shortcuts

| Input | Action |
|---|---|
| RMB drag (Orbit) | Rotate camera around pivot |
| MMB drag | Orbit (alias) |
| Shift + MMB / Shift + RMB drag | Pan pivot |
| Mouse wheel | Zoom / dolly (Fly: adjust speed; Ctrl: FOV) |
| RMB hold (Fly) | Mouse look; `W A S D` move, `Q/E` down/up, `Shift` boost ×4, `Ctrl` slow |
| `C` / `Tab` | Cycle camera mode (Orbit → Fly → Isometric) |
| `Ctrl+1` / `Ctrl+2` | Quick mode / Studio mode |
| `Ctrl+Shift+F` | Find a shot (auto scout) — cycles candidate chips |
| `Ctrl+R` | Reset current section/layer to the active preset's value |
| `F` | Focus pivot/camera on the block under the cursor |
| `Home` | Jump to spawn (first press) / player position (second press) |
| `Space` (Fly) | Toggle vertical up (or hold) — keep `Q/E` primary to avoid conflicts |
| `H` | Hide/show UI + overlays |
| `F11` | Fullscreen |
| `P` | Pause/resume time-lapse |
| `[` / `]` | Time −/+ 1 hour (Shift: 10 min) |
| `T` | Toggle time-lapse |
| `F9` | Render still (current output settings, no dialog) |
| `Ctrl+Shift+S` | Save still with dialog |
| `V` (hold) | Compare: toggle post-processing/grade off |
| `1`–`9` | Debug view modes when HUD debug enabled |
| `Ctrl+S` / `Ctrl+O` | Save / load scene |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo layer, camera bookmark & look edits |
| `Delete` | Delete selected watermark layer / bookmark |
| Arrow keys (+Shift) | Nudge selected watermark (1 px / 10 px) |
| Esc | Clear selection → close modal → exit mouselook |

### 9.3 Look and feel

Dark, dense, professional (Blender/C4D/Houdini territory), not a generic web dashboard: neutral surfaces (dark
`#0C0C0C`/`#141414`/`#1C1C1C`, light `#F0F0F0`/`#FAFAFA`/`#FFFFFF`), one restrained amber accent (`#E6A23C`,
`#9A5B00` ink on light), tabular numerals for all values, hairlines only at panel edges instead of boxes, 12–13 px
UI text (**Geist**, open-source variable, installed; fallback Segoe UI Variable), crisp custom 20 px icons, subtle
state fills (lighter in dark, darker in light), no decorative gradients, no emoji in chrome, no all-caps helper
micro-labels. **Both themes are supported; `System` (follow the OS) is the default**, with Dark/Light overrides in
Settings → Appearance. Full tokens: [ui-drafts.md § Colors](ui-drafts.md) and [design/palette.html](../design/palette.html)
(render: [design/palette.png](../design/palette.png); ASCII drafts: [ui-drafts.md](ui-drafts.md)). **App icon:** white
viewfinder brackets framing one amber cube on a charcoal tile — [design/icon/](../design/icon/) (`voxel.ico` 16→256,
`voxel-icon.svg`, PNG exports, tile-less `voxel-mark.svg` / `voxel-mark-ink.svg`; [preview](../design/icon/preview.png)).
Viewport is the hero:
panels collapse, nothing competes with the image. The
immediate-mode toolkit gives us: panels, sections, sliders with numeric entry, dropdowns, checkboxes, radio,
segmented controls, color swatches with picker popover, vector fields, text fields, tooltips, modal dialogs,
context menus, scroll views, layer stacks (drag-reorder), toasts. We write the layout/hit-test/state in Blood; the
shim only batches quads/text.

**Design pass (M5 prep).** Before the full editor UI is built, we run a dedicated product-design pass with the
`product-design-rules` workflow: study the reference library, design the two screens that matter (the Quick-mode
viewport and the Studio Look/Finishing workspace) in code first, render them at 1600×900, compare against the
references and check every control state — real content only, no placeholder lorem. The Quick-bar, Finishing stack
and Studio panel mock-ups in this plan are information architecture, not the final visual design.

**Rough visual direction (ASCII, v0.1):** [ui-drafts.md](ui-drafts.md) — Quick mode (default), the Style picker, the
Add-layer palette, Studio Finishing, Studio Look, and the first-run state, plus proposed tokens (neutral charcoal
surfaces, single amber accent, Geist + tabular numerals, custom 20 px icons, flat borderless controls, no dock
shadows, sentence-case labels) and the list of `avoid/` patterns we are steering clear of.

---

## 10. Performance plan

"Optimized as possible" is a design constraint in every layer, and is measured, not assumed.

### 10.1 Targets

| Metric | Target (this machine) |
|---|---|
| Window cold start | < 1.0 s |
| Header-only world index (65,536 chunks) | < 150 ms |
| Full world inventory scan (424 MB compressed) | < 1.5 s (16 threads) |
| First frame at spawn after world pick | < 1.5 s (index → decode → mesh → upload → present) |
| 2560×1440 High, RTX 3060 Laptop | 60+ fps sustained, frame CPU ≤ 4 ms main thread |
| 1920×1080 High / 4K Balanced | 90+ fps / 30+ fps |
| 1080p Draft, Radeon iGPU | 30+ fps |
| Peak VRAM 1440p High | ≤ 2.5 GB of 6 GB |
| Peak RAM | ≤ 3 GB |
| 4K Ultra still + 64-sample accumulation | < 15 s |
| Hot-path allocations | 0 heap allocs per frame in `render`/`ui` (budget-tested) |

### 10.2 CPU (Blood)

- **Zero-copy parsing:** `nbt` reads from the decompressed buffer via views/slices, never clones strings; strings
  interned in arenas per chunk; block-state ids interned in a registry map keyed by hashed (name, properties).
- **Parallelism by default:** region scan, chunk decode, palette resolution, model baking and meshing are
  independent jobs in a work queue (`std.tasks`), N = cores−1; counted/arena allocators per job; cancellation
  propagated by generation stamp. SIMD (`std.simd`) for palette unpacking (bit-extract 4096 indices),
  non-air checks, AO passes and NBT scans where profitable; `@budget(max_heap_allocs: 0)` on the inner loops.
- **Meshing:** cull faces before emitting, skip uniform air sections, cache 18³ neighbor sample arrays, reuse
  template quads straight into a pre-sized staging buffer (no per-face heap objects), optional greedy merge.
  Prioritized: winners are the sections in the view cone nearest the camera first.
- **Index-first startup:** header pass is tiny; the inventory pass runs in the background while the first region
  already decodes/meshes.
- **Benchmarks as code:** a `blood bench` suite (NBT parse, section decode, palette unpack, meshing faces/s,
  full CardyCraft scan) with recorded baselines; regressions flagged per milestone.

### 10.3 GPU (D3D12)

- **Batching:** all sections live in one or a few large vertex/index buffers (ring of big allocation blocks);
  one `ExecuteIndirect` multi-draw for opaque/cutout/shadow, one for translucent sorted list — not one draw call
  per section. Per-draw constants in a single root CBV (chunk origin, layer/light data).
- **Static PSOs**, created once at startup from offline DXIL; root signature with root constants + one SRV table
  (texture array, material buffer, light lists, per-frame CBV ring); zero sampler heap (static samplers).
- **Memory:** texture array + mips, no atlas bleeding; small, packed vertex/index formats; freed section buffers
  returned to a GPU-side free list; LRU + budgeted VRAM; upload ring 64 MB persistent-mapped (memcpy + fence).
- **Passes that scale:** cascades skip when sun below horizon & use tighter near cascades; SSR/SSAO at half-res
  with depth-aware upsample; clouds at half/quarter res; bloom mip chain; DOF half-res; god rays quarter-res.
  Culling removes shadow casters outside cascades; translucent sorted per section.
- **Frame pacing:** flip-model + waitable swapchain, max frame latency 1, tearing allowed when VSync off, no
  CPU waits on GPU mid-frame, uploads before first pass; UI only re-renders on input/animation.
- **Occlusion & LOD (later):** HZB two-phase occlusion culling in compute; distant LOD chunks for views that
  exceed the render region (skip for v1, designed for in the index).

### 10.4 Memory & caches

- Decoded section cache (LRU by bytes), baked asset cache (disk, hashed), optional meshed section disk cache
  (keyed by world + pack hash + chunk + version) for instant re-opens, GPU free lists, staging arenas.
- All caches have hard byte budgets exposed in Settings → Performance with live usage readouts.

### 10.5 Measuring

- In-app stats: CPU frame breakdown (UI, cull, decode/mesh queue, upload), GPU timestamps per pass, VRAM usage via
  `QueryVideoMemoryInfo`, triangle/section counters, FPS percentiles, frame-time graph.
- `blood profile` / `blood bench` for Blood code; PIX/RenderDoc captures when needed (debug layer flag).
- A fixed benchmark scene ("spawn view, High, 1440p") rendered for N frames and logged, so every milestone has
  comparable numbers.

---

## 11. Repository, git and testing

### 11.1 Proposed tree

```
voxel/
├── README.md
├── docs/
│   ├── PLAN.md                    ← this document
│   └── blood-windows-setup.md     ← toolchain bootstrap (WSL2 + LLVM + Blood)
├── workspace.blood                ← members + toolchain pin ("0.0.19")
├── app/                           ← entry `app.main`, state machine, settings, keymap
├── ui/                            ← editor toolkit (layout, widgets, draw-list, gizmos)
├── scene/                         ← camera, look, sky, materials, watermarks, presets, .voxel JSON
├── render/                        ← stream scheduler, culling, uniforms, frame commands, still driver
├── mesh/                          ← section mesher, special renderers, vertex packing
├── mcdata/                        ← resource packs, block-state registry, model baker, textures, tints
├── anvil/                         ← world/level/region/chunk decode, scan, section store
├── nbt/                           ← NBT reader/writer
├── gpu/
│   ├── package.blood              ← ffi manifest
│   ├── *.blood                    ← safe Blood wrapper + ABI structs
│   ├── native/                    ← vx_*.h, vx_win32.c, vx_gpu.c, vx_text.c, vx_dialog.c
│   └── shaders/                   ← *.hlsl + generated DXIL (.inc / .dxil)
├── tools/
│   ├── scan/                      ← CLI world scanner + benchmarks (workspace member)
│   ├── build-shaders.ps1          ← dxc → DXIL/.inc
│   └── blood-*.ps1                ← bootstrap helpers (once validated)
├── testdata/
│   ├── fixtures/                  ← tiny synthetic world/region/NBT fixtures (committed)
│   └── worlds/, assets/, packs/   ← local only, git-ignored (CardyCraft world, jars)
└── .gitignore
```

### 11.2 Git workflow

- Local git repo on `main` (no remote yet, as requested). Commit style: short imperative subject lines, one topic
  per commit; feature branches optional (`feat/...`) when work spans milestones.
- Never commit: Mojang assets, worlds, jars, build outputs, caches, logs, toolchain downloads. `testdata/fixtures`
  holds only our own tiny generated fixtures. Large binary test images: keep small (< 300 KB) or generate at test time.
- Pin the Blood compiler in `workspace.blood` (`toolchain: "0.0.19"`) and commit `package.lock` if Blood creates one.

### 11.3 Test strategy

| Level | What | How |
|---|---|---|
| Unit | NBT all tag types + gzip/zlib/raw, truncation/corruption, region header parsing, packed-long palette unpack (all bit widths, single-value sections, spanned longs), blockstate variant/multipart matching, model parent resolution + UV/rotation math, registry interning, biome tint lookup, vertex packing, scene JSON round-trip & clamping | `*_tests.blood`, `blood test` after every edit |
| Property | NBT encode/decode round-trip; arbitrary bytes never panic the decoders (return errors); mesher: face count never exceeds 6 × volume, culling symmetry | Blood property tests with shrinking |
| Fixtures | Script-generated tiny world (2×2 regions, few chunks, all special block classes) + golden chunk; asset fixture pack with a handful of synthetic models/textures | `testdata/fixtures` (committed) |
| Integration | Scan the real CardyCraft world (path from `VOXEL_TEST_WORLD` env var; skipped if unset): expect 65,536 chunks, dimensions overworld, DataVersion set {2860, 3465}, ≥ 99 block names, known level.dat fields; timings logged | `app` / `tools/scan` tests |
| Golden renders | Headless WARP (or chosen GPU) offscreen render at 640×360 of the fixture scene with fixed camera/time; compare to committed reference PNG with perceptual tolerance; regenerate on demand | test harness in `gpu`/`render`; mirrors `pkg/ui`'s `--headless-render` idea |
| Performance | Scans, decode chunks/s, mesh faces/s, benchmark frame | `blood bench`, numbers recorded per milestone |
| Manual QA | Real world: scan, open at spawn, fly around, toggle every panel, watermark drag, render 4K still | checklist per milestone |

The finish gate for every milestone: `blood check`, `blood lint`, `blood test`, `blood build`, plus the world
benchmark and a rendered still.

---

## 12. Milestones

Estimates assume full-time agent work with the user available for decisions and visual review; each milestone
ends with a working, demoable artifact.

| # | Name | Scope | Exit criteria |
|---|---|---|---|
| **M0** | Toolchain + window | Bootstrap Blood on Windows (WSL2 IR → LLVM → `blood.exe` → install); repo skeleton + workspace; `gpu/native` skeleton with Win32 window, DXGI adapter enumeration, D3D12 device + flip swapchain, clear color, event pump, stats; first `dxc` shader build script; "hello" Blood tests | `voxel.exe` opens a window on the chosen GPU (RTX listed and selectable), shows adapter name + FPS, survives resize; `blood check/lint/test/build` green |
| **M1** | World pipeline | `nbt`, `anvil`: folder resolution, `level.dat`, region index, parallel chunk decode, section store, inventory scan, block-entity records; World tab: info cards, scan progress, top blocks; `tools/scan` CLI + benchmarks; integration tests on CardyCraft | CardyCraft world opens: 65,536 chunks, 4,096×4,096 bounds, 1.20.1/fabric info, 99+ block names, scan < 1.5 s, zero panics on all 65,536 chunks |
| **M2** | Assets + block gallery | `mcdata`: pack sources (jar/zip/folder + `.minecraft` detect), registry, blockstate/model baker (variants, multipart, parents, rotations, uv, tintindex, cullface), texture array + mips + animation meta, biome colormaps; GPU gallery mode rendering every resolved block state in a grid | All 99 world block types + glass/ice/water/snow/plants resolve; gallery renders on RTX and WARP; unknown-state report works; asset bake cached |
| **M3** | First world view | `mesh` + `render` core: section mesher (opaque + cutout, culling, vertex AO, biome tint, T1/T2 specials), stream scheduler/priority ring, render region, orbit + fly camera + picking, shadow map, basic sun + sky, first UI panels (World/Look minimal); **camera opens on the player with the `Golden Hour` default look already applied; product-style first-run flow (open world → image)** | Open world → fly around spawn/park area in real time at 1440p 60+ fps on RTX 3060; water/ice/snow/leaves/glass at least shape- and texture-correct; the first frame already looks like a deliberate golden-hour image, not a raw viewport |
| **M4** | Realism + core finishing pass | Deferred lighting resolve, sky atmosphere + LUTs + time of day + sun/moon (size, glow, phase) + stars, CSM shadows (soft), fog/aerial perspective, clean water (**`Ocean` and `Mirror calm` moods**, SSR/refraction/absorption/caustics), glass, ice, snow, foliage translucency, derived + pack PBR, SSAO, TAA, bloom, DOF (macro close-up + focal presets), tilt-shift, tonemap/grade; emissive colored local lights + neon boost; backdrop modes (studio white / solid / gradient / image / transparent); diorama clip region; mist band; atmosphere particles (dust motes, embers, petals/sparkles, snow bokeh, ash); **camera filters + core Finishing stack** (Exposure/Contrast, White Balance, Curves, HSL Color Mixer, Split Toning, LUT `.cube` import; HDR halation, Pro-Mist, lens flare, star filter, chromatic aberration, lens distortion; light leaks, lens dirt, vignette, grain; filters `Natural`, `Golden Warm`, `Portrait 400`, `Tungsten 800`, `Vivid`, `Mono Classic`, `Noir`, `Pro-Mist`); **modern default look `Golden Hour`** (AgX, selective bloom, natural grade); 22 look presets in Featured + Classics rows; `Retro Bloom` modifier; 5 quality presets; world-mood look suggestion; Find-a-shot scout v0 (candidate chips); auto-tune benchmark per GPU | The default `Golden Hour` view at spawn looks like a modern 2026 render — clean, crisp, natural — and `Snowfall` / `Snow Spires` fit the winter world; four archetype stills (**Diorama White**, **Neon Night**, **Noir**, **Pastel Dream**) look render-quality; a still finished in-app with a camera filter + light leak + halation/flare needs no Photoshop; time-lapse scrubs smoothly; preset switching is instant |
| **M5** | Editor + Quick mode + Finishing UI + watermark + frames | Full `ui` toolkit; **Quick mode (default): Style/Recipe cards with hover previews, light dial, `Filter ▾` cards, camera chips, `FX +` menu, Frame chips, Logo, Render**; Studio mode with all panels (World, Look, Camera, **Finishing**, Overlay, Render, Settings) and every P0 setting + Advanced expanders; **Finishing tab:** layer stack with drag-reorder/visibility/strength, `+ Filter / + Adjustment / + HDR effect / + Overlay / + FX emitter`, curves + HSL + color-wheel editors, full camera-filter card set, light-leak/lens-dirt/overlay-image layers, lightweight masks (radial, gradient, invert), **3D FX emitter layers (`Sparks` with presets, `Floating lights / fireflies / orbs`) placed with viewport gizmos**; **Recipes (`Diorama Card`, `Cinematic Vista`, `Close-up Portrait`, `Night Hub Poster`, `Snow Postcard`, `Ocean View`, `Vertical Story`)**; Find-a-shot chips; adapter selector + persistence; watermark layers (image/text, screen + world, gizmos, blend modes) + brand lockups; **output frame: aspect presets, gallery border/mat, letterbox bars, credits slots, frame templates, viewport frame guide**; presets (Featured/Classics/My presets, reset to preset), `.voxel` scene JSON; diagnostics HUD; keymap; coach marks | Open world → click `Diorama Card` → Render gives a finished square card with logo in under a minute without opening Studio; drop a `Sparks` emitter at a lantern, add a `Light leak` + `Portrait 400` filter and render — the whole Photoshop step happens in-app; a corner logo lockup and a world-space logo dragged in the viewport appear identically in a still; one scene exported as an Instagram square card (gallery border) and a 2.39:1 letterboxed banner (credits + cmelvard-style mark) without touching the scene; settings survive restart |
| **M6** | Output | Still render (viewport→8K tiled, output aspect/size presets, formats PNG/JPG/WebP, transparent-background PNG), accumulation mode, **full Finishing stack + frame/credits rendered at final resolution**, shots list + batch, clipboard, CLI render, output folder handling | 4K Ultra accumulated still < 15 s; scene saved and re-rendered from CLI bit-comparable; 8K still succeeds; transparent PNG composites cleanly; framing, overlays and finishing effects are pixel-exact at output resolution |
| **M7** | Octane-class + native effects + extras | **DXR 1.1 path-traced still mode** (BVH, PBR, sun/sky/emissives, glass/water transmission, accumulation + denoise, raster fallback; same Finishing stack applied); **native "shader-grade" effects: shaderpack-inspired looks, stylised effect cards (cel/outline, pixelate, halftone, dither, CRT, watercolour, sketch, RGB split), custom HLSL effect cards (`.vxshader`)**, volumetric sun shadows/clouds, weather (snow/rain + wetness), camera paths/timeline + image sequence/video, FX particles feeding local lights, bookmarks UI, mini-map, dimensions switcher, Walk mode, HDR/EXR, real-time RT experiments, LOD | A **Neon Night** / **Noir** / **Diorama White** / **Mirror Palace** / **Snow Spires** still in path-traced mode + finishing stack reaches or beats the old C4D+Octane+Photoshop reference look on GI, emissive glow, water reflections, soft shadows and finishing; raster benchmark stays within budget |

**Suggested order of attack after approval:** M0 → M1 → M2 → M3, then review the first real image before M4.

---

## 13. Risks and mitigations

| Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|
| Blood on Windows is experimental; compiler bugs or missing std APIs block a step | Medium | High | Install and smoke-test the full toolchain first (M0); pin `0.0.19`; keep the C shim ABI narrow so the Blood↔native boundary is stable; report/fix upstream issues; fall back to fewer Blood packages if needed while keeping the design |
| Blood language changes (pre-1.0) | High over time | Medium | Pin compiler version in `workspace.blood`; upgrade deliberately and re-run tests/benchmarks |
| D3D12 renderer is a large surface to build in C | High | Medium | Keep shim "dumb" (resources + command execution), model on `pkg/ui/win` patterns (waitable swapchain, descriptors, DXIL), ship pass by pass behind toggles; WARP headless tests from the start |
| Assets version mismatch (world 1.20.1 vs local 1.20.4 jar) | High | Low | Runtime sources, version warnings, unresolved-block report, fixture pack for tests; accept 1.20.1 jar/pack if user supplies one |
| Incomplete block coverage (special models, signs, block entities, modded worlds) | Medium | Medium | Tiered renderer plan (§5.7); magenta fallback + report; gallery test over all blockstates; T5 explicitly deferred |
| World size overwhelms memory/meshing (≈650k non-empty sections) | High if naive | High | Streaming render region + priority ring + LRU + optional LOD; never mesh the whole world; benchmark with the real world |
| Laptop thermals / 6 GB VRAM cap | Medium | Medium | Budgeted VRAM/LRU, half-res effects, quality presets, live VRAM display, adapter-specific defaults |
| iGPU path too slow | Medium | Low | Draft defaults + feature gating; it's a secondary target |
| Legal / brand misuse (assets, naming, marketing) | Low if disciplined | High | [legal-notes.md](legal-notes.md): never commit/ship Mojang assets or worlds; runtime loading from the user's install/packs only; no auto-download; no Mojang marks in name/icon/store; unofficial-product disclaimer in About/README/store; generic names for shaderpack-inspired looks; third-party packs/LUTs not bundled; release checklist before going public |
| Rasterizer cannot fully match Octane's path-traced GI (bounce light, emissive fill, soft shadows) | High | Medium | Set expectations: real-time = approximations (sky shear ambient, AO, emissive local lights, SSR); final stills = DXR path-traced mode (M7); compare against the portfolio archetypes at M4 and M7 |
| DXR path tracer scope creep (water/glass/foliage in path tracing is hard) | Medium | Medium | Stage it: opaque + cutout + emissive + sun/sky first; glass/water as roughness/transmission approximations; denoise + accumulate; always keep raster accumulation as fallback and ship behind a toggle |
| Finishing stack grows into a full image editor (brushes, hundreds of filters, masking) | Medium | Medium | Curated library only (≈11 camera filters, ≈15 adjustment/effect types, 2 FX emitter families, light leaks, overlays); lightweight radial/gradient masks; freehand paint/clone/liquify explicitly out of scope; non-destructive stack keeps it bounded |
| Scope creep (entities, video, etc.) | High | Medium | Explicit P0/P1/P2/P3 catalog and milestone gates; extras only after M6 |
| `pkg/ui`-style UI toolkit effort underestimated | Medium | Medium | Keep editor UI to a compact widget set; shader + text via DirectWrite; fall back to fewer widgets if needed |

---

## 14. Open questions for you

**Settled by your feedback:** the tool is easy-first (Quick mode + Recipes + smart defaults, Studio/Advanced on
demand), the default look is our own modern `Golden Hour` rather than a 2018 recreation, and the 2016–2018 looks
live on as **Classics**. Realtime-first remains the assumption (GPU viewer at 60+ fps, offline-quality stills on
top) with the DXR path-traced still mode at M7. Visual direction: dark + light themes with **System** default, amber
accent, Geist type, dock centered above the status bar, frame guide dims outside the crop by default
([ui-drafts.md](ui-drafts.md), [design/palette.html](../design/palette.html)).

Still open:

1. **Name:** keep `Voxel` / `voxel.exe` as the working title, or pick something else now so it does not bake into paths?
2. **Bootstrap now?** Ready to install Blood on this machine (WSL2 Ubuntu step, portable LLVM in `.toolchain/`, VS 2022
   Build Tools already present; ~30–45 min, ~5 GB disk) as the first implementation step (M0)?
3. **Assets for testing:** OK to use the local `1.20.4` jar (closest available to the 1.20.1 world) while building the
   asset pipeline, with the app also accepting any resource pack/jar you provide?
4. **Entities:** mobs/players/item frames are explicitly deferred to stretch. Is that acceptable for v1?

---

## Appendix A — World scan numbers (CardyCraft_Winter_Wonderland)

```
world dir      CardyCraft_Winter_Wonderland/CardyCraft - Winter Wonderland x
level.dat      1.20.1 (DataVersion 3465), fabric, seed 27594263, spawn (600, 69, 600)
player         (499.3, 68.4, 899.8), Time 81843, DayTime 8995
regions        64 files r.-4.-4 … r.3.3  → blocks x,z ∈ [-2048, 2047]
chunks         65,536 present of 65,536 (1024 per region), 424.1 MB, avg 6.8 KB/chunk, all zlib
other dirs     entities 52 mca (21.2 MB), poi 61 mca; DIM1/DIM-1 have data/ only
sample (320 chunks, 5 per region):
  DataVersion  134 × 2860 (1.18.2) + 186 × 3465 (1.20.1)
  sections     Y -4..19; avg 10 non-empty per chunk (max 19) → ~655k non-empty world-wide (extrapolated)
  blocks       99 unique names, all minecraft:* (vanilla palette; no modded namespaces)
  top volume   air, deepslate, stone, water 910,627, dirt, gravel, tuff, diorite, granite, andesite,
               bedrock, sand, cave_air, coal_ore, packed_ice 26,840, moss_block, snow 23,133, ores,
               grass_block, clay, spruce_leaves, white_concrete, red_concrete, dripstone, ice 2,278,
               blue_ice 1,768, spruce_log, …, white/blue stained glass + panes, lanterns, sea_lantern, …
  section data every section has block_states + biomes; BlockLight 212/1536, SkyLight 214/1536
  biomes       ocean, snowy_plains, snowy_taiga, river, frozen_ocean, deep_ocean, lush_caves,
               frozen_river, dripstone_caves, plains (+ more)
  block ents   sign ×28, skull ×32 (sample)
full inventory pass: 27,797 chunks read as DataVersion 2860 (the 1.18.2 set); no errors recorded
```

Tooling note: the numbers above come from throwaway Python probes run during planning (kept out of the repo).
M1's Blood scanner will produce the authoritative full-world inventory and timings.

## Appendix B — Asset inventory (local .minecraft, 1.20.4 jar)

```
blockstates 1,060 · block models 2,124 · item models 1,732 · block textures 990 PNG
environment sun.png moon_phases.png clouds.png snow.png rain.png end_sky.png
colormaps   grass.png foliage.png
biomes      64 JSON (temperature/downfall)
```

## Appendix C — Blood on Windows in one paragraph

Latest release (v0.0.19) has no Windows archive. On Windows, Blood is built from source: a Linux/macOS/WSL2
machine that already runs Blood emits LLVM IR for the compiler (`blood load .` then
`blood build blood.drive.main --emit-ir --target x86_64-pc-windows-msvc -o ir-win`); on Windows,
`bootstrap.ps1` (shipped in `ir-win`) builds `blood0.exe` with Clang 16+ / `lld-link` / MSVC Build Tools + Windows
SDK; `blood0.exe` then builds the real `blood.exe`, the standard-library store and `bdev.exe`; `package-windows.ps1`
+ `install.ps1` install it per-user to `%LOCALAPPDATA%\Programs\Blood`. Details, prerequisites and the exact
command list: [blood-windows-setup.md](blood-windows-setup.md).

## Appendix D — Portfolio references (art direction)

**Album 1 —** `https://imgur.com/gallery/imagine-creations-portafolio-dK2uY` — "Imagine Creations | PORTAFOLIO",
23 items (2016), Minecraft commissions/projects rendered in Cinema 4D + Octane (14 Minecraft pieces + logo, covers,
5 drawings). Signatures: floating-island dioramas on a blown-out white backdrop with a mist band around the base
(Hub, SkyBlock, SkyBlock Lobby, While Time Pass, Survival Games Lobby, Lost Island, Render1); Octane-style global
illumination with soft shadows, bounce and crevice AO; emissive blocks as colored lights (magenta/green pillar
cores in Scientific Madness, warm windows in Artemis, glowing doorway in SkyBlock); volumetric god rays, dust motes
and cloud banks (Death Is Coming, Scientific Madness); macro DOF with foreground bokeh and tilt-shift aerial
miniatures; dark starry indigo night vs. high-key white daylight grades; corner logo + wordmark watermarks
("DROOLIE" bottom-right, "Antreial" bottom-right, "Necrosys" bottom-left).

**Album 2 —** `https://imgur.com/a/cmelvard-creations-render-portfolio-2018-yJCP3` — "Cmelvard Creations — Render
Portfolio — 2018", 23 items (2017–2018). Adds: finished-card presentation — 1:1 squares with a thin white inset
"gallery" border, and 2.39:1 letterboxed banners with credits ("TITLE | BY AUTHOR" bottom-left, **cmelvard** mark +
year bottom-right); glowing block signs and billboards as hero emissives ("MINELEX", "Arcade", "MINEPLEX", cyberpunk
billboard); winter pieces (Snow Spires, Sumadha Monastery) with falling snow bokeh and warm windows; water as a
scene element (rippling ocean glints in the island aerial; mirror-calm water reflecting buildings and neon in the
palace/rotunda pieces); a huge full-moon night hub; high-key pastel portrait close-ups with petal/sparkle bokeh;
tilt-shift aerials; a graphic color-block backdrop with a cutaway ocean section; grand white high-key architecture.

Implications folded into this plan: **backdrop override** (incl. Image plate), **diorama clip region**, **mist
band / cloud sea**, **atmosphere particles** (dust, embers, petals/sparkles, snow bokeh, ash), **emissive → colored
local lights + neon boost**, **water moods (`Ocean`, `Mirror calm`)**, **output frame** (aspect presets, gallery
border/mat, letterbox, credits slots, frame templates), **brand lockups**, **22 look presets** modeled on the
archetypes, and a **DXR 1.1 path-traced still mode** for true Octane-level fidelity.

**And the Photoshop half:** the raw renders in both albums were finished outside the 3D program — lights, sparks,
glows and light leaks painted in, hue/curves tweaks, grain and film-style grades. Voxel's **Finishing stack**
(§6.7) brings that in-app as camera filters, adjustment layers (curves, HSL color mixer, split toning, LUTs), HDR
effects (halation, Pro-Mist, lens flare, star filter), procedural light leaks/lens dirt, overlay images, and true
3D **spark / floating-light emitter layers** placed with a gizmo. Details and preset recipes:
[art-direction.md](art-direction.md). Images are not committed to the repo; both albums stay on Imgur.
