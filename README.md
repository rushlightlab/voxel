<p align="center">
  <img src="design/icon/voxel-icon-256.png" alt="Voxel icon" width="96" height="96" />
</p>

<h1 align="center">Voxel</h1>

<p align="center">
  A native Windows 3D render studio for <strong>Minecraft: Java Edition</strong> and <strong>Bedrock Edition</strong> worlds.<br />
  Open a world folder or <code>.mcworld</code> archive, explore it in real time on the GPU, art-direct the look, and render stills or camera-path animations — including optional <strong>DXR path-traced stills</strong>.
</p>

<p align="center">
  Written in <a href="https://github.com/anomalyco/blood">Blood</a> with a native C23 / Direct3D 12 backend.
</p>

> **Disclaimer:** NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT. See [Legal & Disclaimer](#legal--disclaimer) below.

---

## Features

### Worlds & Assets
- **Java Edition (1.8 – 26.x):** Reads Anvil saves directly (1.13–1.21.x native, 1.8–1.12 with legacy block flattening, and 26.x snapshot `dimensions/.../region` layouts).
- **Bedrock Edition:** Opens `.mcworld` archives and extracted world folders read-only via a pure-Blood LevelDB + v8/v9 subchunk decoder and Bedrock-to-Java block-state mapping.
- **Zero bundled game assets:** Textures, blockstates, models, and biome colormaps are read at runtime from your own `.minecraft` installation, a resource pack `.zip`, or an extracted folder (including in-memory synthesis for legacy 1.8–1.12 packs).
- **Streaming & editing:** Region streaming around the camera (1–40 chunk radius, parallel chunk decoding and greedy meshing), diorama clip regions (cylinder or box), and per-block or per-zone material overrides (texture swap, water/glass/ice class, emissive lighting, metal, tint).
- **Read-only by design:** Voxel never modifies your world files.

### Real-Time Renderer & DXR Path Tracing
- **Direct3D 12 HDR pipeline:** Procedural sky with sun, moon, stars, and volumetric cloud slab; PCF sun shadows; hemisphere ambient; ACES tone mapping; FXAA.
- **Water, glass & atmosphere:** Screen-space reflections, caustics, shoreline foam, Beer-Lambert absorption, wave profiles, frosted glass, weather particles (snow, dust, embers), god rays, bloom, depth of field / tilt-shift, lens flare, light leaks, star filter, micro-PBR relief, backlit foliage, up to 64 local emissive lights, and 3D world-space FX emitters (sparks, fireflies, orbs, fairy dust).
- **Opt-in DXR 1.1 path-traced stills:** GPU-accumulated path tracing with a 5-pass à-trous edge-avoiding denoiser, BLAS caching, volumetric mist/clouds, and leaf translucency — with automatic raster fallback when DXR is unavailable.

### Looks, Grading & Finishing
- **22 built-in look presets** (12 Featured + 10 Classics), **10 camera filters**, **7 one-click recipes** (cinematic vista, diorama card, close-up portrait, night hub poster, snow postcard, ocean view, vertical story), world-mood suggestions, and **Find-a-shot** automatic camera framing.
- **Finishing stack:** Split toning, sharpen, clarity, `.cube` 3D LUT import, lens dirt, user overlay images (PNG/JPG with blend modes and fit modes), 8 built-in stylised effect cards (Cel, Pixelate, Posterize, Halftone, Dither, CRT, RGB Split, Sketch), and runtime-compiled custom `.vxshader` HLSL cards.
- **Camera paths & animation:** Keyframed Catmull-Rom timeline with linear/smooth easing and per-key FOV, in-app preview, PNG frame sequence export, and optional MP4 encoding via `ffmpeg`.

### Studio Workspace, Branding & Output
- **Quick mode & Studio:** Fast Quick mode with top bar, recipes, and frame guides; full 9-tab Studio workspace (**World**, **Look**, **Camera**, **Finishing**, **Overlay**, **Render**, **Materials**, **Settings**, **Gallery**) with dark, light, and Windows system themes.
- **Interactive minimap (`Studio → World`):** Top-down textured map of the loaded region with biome tints, hillshade, camera view arrow, pivot/spawn markers, and clip outline — pan, zoom, expand to a modal view, or click anywhere to jump the camera and stream that region.
- **Built-in Gallery (`Studio → Gallery`):** Browse rendered images in your output folder, inspect them inline or in a full-screen lightbox, rename files, attach notes, and delete with confirmation.
- **Branding & templates:** Clean, Gallery (1:1), and Cinema (2.39:1) frame templates, inline credits/mark text, custom logo overlay, six aspect ratios (16:9, 1:1, 4:5, 3:2, 9:16, 2.39:1), and transparent PNG alpha matte output.
- **High-res stills & Named Shots:** Export up to 8K in PNG, JPG, or WebP with 1–32× accumulation supersampling; save and re-render named shots from Studio or the CLI.

---

## System Requirements

- **OS:** Windows 10 or Windows 11 (64-bit, x64 with AVX2)
- **GPU:** Direct3D 12 compatible graphics card (DXR 1.1 optional for path-traced stills)
- **Minecraft assets:** An existing local Minecraft: Java Edition installation (`.minecraft/versions/<ver>/<ver>.jar`) or a compatible resource pack
- **Optional:** `ffmpeg` on `PATH` (or `VOXEL_FFMPEG`) for MP4 video export

---

## Installation

### Windows Installer (Recommended)
1. Download `Voxel-<version>-win64-setup.exe` from the [Releases](https://github.com/rushlightlab/voxel/releases) page.
2. Run the installer (installs per-user by default — no administrator privileges required).
3. Launch **Voxel** from the Start Menu or Desktop shortcut.

### Portable Archive
1. Download `Voxel-<version>-win64-portable.zip` from the [Releases](https://github.com/rushlightlab/voxel/releases) page.
2. Extract it anywhere and run `voxel.exe`.

### Build from Source
See [docs/building.md](docs/building.md) for toolchain setup, building, testing, and creating the Windows installer locally.

---

## Usage

```powershell
voxel.exe                                            # Open the Home screen
voxel.exe --world "C:\path\to\world"                 # Open a Java Edition world directly
voxel.exe --world "C:\path\to\world.mcworld"         # Open a Bedrock .mcworld archive or folder
voxel.exe --world "C:\path\to\world" --studio        # Open directly in Studio mode
voxel.exe --help                                     # Print the full CLI reference
```

### CLI Examples

```powershell
# Cinematic raster still (Golden Hour, 2.39:1 Cinema recipe)
voxel --world "C:\path\to\world" --preset golden_hour --recipe cinematic_vista --render out\vista.png

# DXR path-traced still (32 samples + denoiser)
voxel --world "C:\path\to\world" --renderer pathtrace --pt-samples 32 --pt-denoise on `
      --preset golden_hour --elev 14 --render out\pt.png --size 1920x1080

# Branded 1:1 gallery card with credits and logo
voxel --world "C:\path\to\world" --aspect 1:1 --template gallery --size 2048x2048 `
      --credits "TITLE | BY AUTHOR" --logo logo.png --render out\card.png

# Stylised render with LUT, split toning, lens dirt, and overlay image
voxel --world "C:\path\to\world" --style cel --lut app\luts\teal_orange.cube `
      --split-shadow teal --fx all --lens-dirt 0.9 `
      --overlay-image app\overlays\sample_vignette.png,0.8,overlay,fit --render out\graded.png

# Named shots: save, list, and batch re-render
voxel --world "C:\path\to\world" --preset snow_spires --camera orbit --elev 24 --save-shot "Overlook"
voxel --list-shots
voxel --render-all-shots out\shots

# Camera-path animation frames and MP4
voxel --world "C:\path\to\world" --path-keys "0|0,80,40|0,70,0;6|40,85,0|0,70,0" `
      --seconds 6 --fps 24 --anim out\clip --video out\clip.mp4

# Batch-render all 7 built-in recipes
voxel --world "C:\path\to\world" --batch out\batch --format jpg --size 2560x1440
```

### Keyboard Shortcuts
- `Ctrl+1` / `Ctrl+2` — Switch between Quick mode and Studio
- `Ctrl+B` — Collapse / expand the Studio sidebar
- `Tab` / `C` — Cycle camera mode (Orbit / Fly / Isometric)
- `RMB drag` — Orbit / look; `Shift+RMB` or `MMB` — Pan; `Scroll` — Zoom / fly speed
- `W A S D` + `Q E` — Move in Fly mode (`Shift` 4× faster, `Ctrl` 0.25× slower)
- `[` / `]` — Step time of day −/+ 1 hour
- `H` — Hide / show UI; `F9` — Render still; `Ctrl+C` — Copy still to clipboard; `Ctrl+Shift+F` — Find a shot

Settings, material rules, saved shots, and gallery notes are stored under `%LOCALAPPDATA%\Voxel\`. Rendered stills default to `%USERPROFILE%\Pictures\Voxel` (override with `--out DIR`).

---

## Project Layout

| Path | Description |
|---|---|
| `nbt/` | Pure-Blood NBT reader (big-endian tags, gzip/zlib payloads, bounded depth/size) |
| `anvil/` | Java Edition world resolution, `level.dat`, region index, and chunk/section decode (1.8–26.x) |
| `bedrock/` | Bedrock Edition read-only `.mcworld`/folder container, LE-NBT, LevelDB, subchunk decode, and Java state mapping ([bedrock/README.md](bedrock/README.md)) |
| `mcdata/` | Resource-pack loader (jar/zip/folder), block-state registry, model baker, biome tints, emissive tables, legacy asset synthesis ([mcdata/README.md](mcdata/README.md)) |
| `mesh/` | Texture array bank, parallel & greedy chunk meshing, AO, cutouts, translucency, overrides, clip ([mesh/README.md](mesh/README.md)) |
| `gpu/` | Blood wrapper over the native C23/D3D12/Win32 backend and HLSL shaders ([gpu/README.md](gpu/README.md)) |
| `app/` | `voxel.exe`: CLI, streaming runtime, Quick/Studio UI, minimap, gallery, stills, DXR driver, animations ([app/README.md](app/README.md)) |
| `tools/scan/` | CLI inspector for Java Edition worlds |
| `tools/bedscan/` | CLI inspector for Bedrock Edition worlds (with `--map` asset coverage report) |
| `installer/` | Inno Setup Windows installer script (`voxel.iss`) |
| `design/icon/` | Original Voxel app icon assets ([design/icon/README.md](design/icon/README.md)) |
| `docs/` | Build, toolchain, and packaging guide ([docs/building.md](docs/building.md)) |

---

## Legal & Disclaimer

**NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.**

- **No Minecraft assets included:** Voxel does not ship, bundle, or redistribute any Mojang or Microsoft files. All game textures, block models, and colormaps are read locally at runtime from your own legitimate Minecraft installation or resource packs you supply.
- **Read-only & privacy-first:** Worlds are opened strictly read-only. Voxel has no accounts and no telemetry. Interactive runs perform a lightweight check against GitHub Releases (`api.github.com/repos/rushlightlab/voxel/releases/latest`) to notify you of updates (verified by SHA-256 before installing); set `VOXEL_NO_UPDATE_CHECK=1` to disable update checks completely.
- **Original works:** All built-in presets, filters, shaders, sample LUTs/overlays, and the Voxel app icon are original works. UI icons are derived from [Lucide](https://lucide.dev) (ISC / MIT — see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).
- **Your renders:** Renders are generated locally from worlds and resource packs on your own machine. You are responsible for respecting the licenses and permissions of any worlds or resource packs you render.
- "Minecraft" is a trademark of Mojang Synergies AB.

---

## License

Voxel is licensed under the [MIT License](LICENSE). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party icon attributions.
