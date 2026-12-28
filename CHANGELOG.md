# Changelog

All notable changes to Voxel are documented in this file.

## [0.2.1] - 2026-12-28

### Added

- **Interactive Floating Sanctuary Demo Scene:** Replaced the bare-bones spinning 3-cube demo with a handcrafted **Floating Sanctuary Island** (stone cliffs, crystal pond & waterfall, arch bridge, two-story timber pavilion with glass windows, glowing lanterns, and voxel trees) loaded directly into the full static Quick & Studio editor with camera controls, looks, rendering, and the Home button.
- **Master Overlay Toggle (`Overlay enabled`):** Added an **Overlay enabled** toggle (On by default) in **Studio → Overlay → Frame** so you can toggle frame/credits/logo off and on in one click to render clean and branded variants quickly.
- **Status-Bar Camera Mode Indicator:** Added a clean, clickable `• Camera: Orbit / Fly / Iso` readout centered in the bottom status bar so you can always see and switch camera modes at a glance.

### Fixed

- **Gallery Inline Preview Brightness:** Removed an unintended dark shadow rectangle that drew on top of the Gallery inline preview image, so the inline preview now matches the true rendered image and full-screen viewer.
- **Image-Only Logo Branding:** Removed the legacy text `mark_text` fallback from rendered stills so only an uploaded logo image appears in the logo corner.
- **Studio Rail Polish:** Removed the left-edge indicator bar on active Studio sidebar tabs for a cleaner rail silhouette.

## [0.2.0] - 2026-12-27

### Added

- **Camera & Time Persistence:** Automatically saves and restores your per-world camera position/mode and custom time of day so reopening a world puts you right back where you left off.
- **Home Button & Recent Worlds Management:** Replaced the redundant top-bar Look chip with a **Home** button (with house icon) to return to the fresh Home screen anytime, plus **Clear recent worlds** on both Home and **Studio → World → Open world**.
- **Overlay Placement & Live Viewport Preview:** Added **Credits pos** and **Logo pos** (4 corners) plus a **Preview on viewport** toggle in **Studio → Overlay** that renders aspect crops, Gallery/Cinema frames, credits, and the actual loaded RGBA logo live on the viewport.
- **Gallery Search, Pagination & Lightbox Zoom/Pan:** Added a **Search renders** filter (by filename or note) and 10-per-page pagination (up to 500 renders) to **Studio → Gallery → Renders**, plus `100%–800%` mouse-wheel/button zoom and left-drag panning in the full-screen render viewer.
- **Sonner-Style Stacked Notifications:** Replaced the small status-bar badge with sleek floating notification cards (`Done`, `Info`, `Warning`, `Error`) featuring tinted status icons, automatic 2-line wrapping for longer messages, click-to-dismiss, smooth fade/slide animations, and hover-to-expand stacked depth.
- **GPU Adapter Selector & 1-Click Restart:** Renamed `"Renderer"` to **Graphics GPU** and added a persisted **Preferred GPU** selector (listing discrete and integrated hardware GPUs, excluding software WARP) with a 1-click **Restart to apply GPU** button in **Studio → Settings → Application**.

### Improved

- **Workflow-Ordered Studio Sidebar:** Reordered tabs to **World → Camera → Materials → Look → Finishing → Overlay → Render → Gallery → Settings**.
- **Smarter Find-a-Shot Framing:** Added vertical build-height scoring (penalizing flat ground slabs, favoring tall varied structures) and 8-direction clear-sightline probing with height-fitted elevation and distance.
- **Faster Default Fly Speed:** Raised default Fly camera speed to `45 b/s`.
- **Image-Only Logo Branding:** Removed the legacy `"Mark"` text input from **Studio → Overlay → Branding** and grouped Credits and Logo controls cleanly.
- **Blood Best Practices & Lexicon Lint:** Enabled `blood-lint.json` (`{"lexicon": true}`), removed namespace-stuttering type names (`gpu.Error`, `app.Settings`, `mesh.Buffers`, `mesh.Clip`, `mesh.Table`), standardized explicit `pub`/`priv` visibility and leading-dot `.Some`/`.None` variants, and removed unused helpers.

## [0.1.1] - 2026-12-26

### Bug Fixes

- **Windows Taskbar & Start Menu launch fix:** Removed a fatal early exit when diagnostic stdout writes fail in GUI mode (`app/app.blood`) and tightened `vx_ensure_stdio_handles` (`gpu/native/vx_win32.c`) so `FILE_TYPE_UNKNOWN` standard handles inherited from Windows Start Menu / Search / Taskbar are always redirected to `NUL`.

## [0.1.0] - 2026-12-26

First public Windows x64 release of **Voxel** — a native 3D render studio for Minecraft: Java Edition and Bedrock Edition worlds, built in Blood with a native C23 / Direct3D 12 backend.

### Highlights

- **Worlds & Assets (Read-Only):**
  - Opens **Java Edition** saves (1.8–26.x, including legacy block flattening and 26.x snapshot layouts) and **Bedrock Edition** `.mcworld` archives / extracted folders.
  - Reads textures, blockstates, models, and biome colormaps directly from your local `.minecraft` installation or resource packs — zero bundled game assets.
  - Camera-centered region streaming (1–40 chunk radius), diorama clip regions (cylinder/box), and per-block or per-zone material overrides.
- **Direct3D 12 HDR Renderer & DXR Path Tracing:**
  - Procedural sky with sun, moon, stars, and volumetric cloud slab; PCF sun shadows; water & glass with SSR, caustics, foam, and absorption; weather particles, god rays, bloom, DOF / tilt-shift, lens flare, light leaks, star filter, micro-PBR relief, backlit foliage, up to 64 local emissive lights, and 3D FX emitters.
  - Opt-in **DXR 1.1 path-traced stills** with a 5-pass à-trous denoiser and automatic raster fallback.
- **Looks, Grading & Animation:**
  - 22 built-in look presets, 10 camera filters, 7 one-click recipes, world-mood suggestions, and Find-a-shot framing.
  - Finishing stack: split toning, sharpen, clarity, `.cube` 3D LUTs, lens dirt, overlay images, 8 stylised effect cards, and runtime-compiled custom `.vxshader` HLSL cards.
  - Keyframed Catmull-Rom camera paths with PNG sequence export and optional MP4 encoding (`ffmpeg`).
- **Studio Workspace, Minimap, Gallery & Output:**
  - Quick mode and 9-tab Studio workspace with dark, light, and Windows system themes.
  - Interactive top-down **Minimap** (`Studio → World`) with pan, zoom, expanded modal, and click-to-jump streaming.
  - Built-in **Gallery** (`Studio → Gallery`) with inline preview, full-screen lightbox (supporting up to 8K PNG/JPG/WebP), rename, notes, and delete.
  - Stills up to **8K** (PNG, JPG, WebP) with 1–32× accumulation supersampling, Clean / Gallery / Cinema templates, custom branding/logos, transparent PNG matte, Named Shots, and a render-lock overlay while exporting.
- **Windows Setup & In-App Updates:**
  - Native per-user Windows x64 installer (`Voxel-0.1.0-win64-setup.exe`) and portable archive (`Voxel-0.1.0-win64-portable.zip`) with `SHA256SUMS.txt`.
  - Built-in GitHub Releases update checker (`Studio → Settings → About` + top-bar notification pill) with mandatory SHA-256 verification and one-click silent install & restart.

### Requirements

- Windows 10 or Windows 11 (64-bit x64 with AVX2)
- Direct3D 12 GPU (DXR 1.1 optional for path-traced stills)
- Local Minecraft: Java Edition installation or compatible resource pack

> **Disclaimer:** NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.
