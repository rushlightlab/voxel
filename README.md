# Voxel

A native Windows renderer for Minecraft worlds — load a world folder, fly around it in real time, and produce
cinematic, "made in Blender/C4D" style stills and renders without ever leaving the app. Written in
[Blood](https://github.com/anomalyco/blood) with a thin D3D12 native shim.

**Status: planning.** Nothing is implemented yet; this repo currently holds the plan and the toolchain research.

## Start here

| Document | What it covers |
|---|---|
| [docs/PLAN.md](docs/PLAN.md) | The full plan: architecture, renderer design, every tool/feature, settings, UI, performance, milestones, risks |
| [docs/art-direction.md](docs/art-direction.md) | The visual target, derived from the two C4D+Octane portfolios ([Imagine Creations 2016](https://imgur.com/gallery/imagine-creations-portafolio-dK2uY), [Cmelvard Creations 2018](https://imgur.com/a/cmelvard-creations-render-portfolio-2018-yJCP3)): the ten signatures, what each needs in Voxel, camera-filter/FX recipes, frame templates and 22 built-in look presets |
| [docs/ui-drafts.md](docs/ui-drafts.md) | ASCII rough drafts of the UI: Quick mode, Studio (Finishing / Look), style picker, add-layer palette, first-run state, dark + light color tokens (System default), and the design rules applied |
| [design/palette.html](design/palette.html) · [design/palette.png](design/palette.png) | Visual color-token sheet for dark and light themes (swatches, hex values, components in use) |
| [design/icon/](design/icon/) | App icon: white viewfinder brackets framing an amber cube on a charcoal tile — `voxel.ico` (16→256), `voxel-icon.svg`, PNG exports, tile-less marks, [preview](design/icon/preview.png) |
| [docs/blood-windows-setup.md](docs/blood-windows-setup.md) | How to get Blood running on this Windows machine (bootstrap from WSL2 + LLVM; no Windows release ZIP exists yet) |
| [docs/legal-notes.md](docs/legal-notes.md) | Practical legal, brand & compliance guardrails: no Mojang assets bundled (read at runtime from your own install/packs), naming rules, shader-effect originality, release checklist |

## The short version

- **Input:** a Minecraft world folder (Java Edition, Anvil format). The test world is
  `CardyCraft_Winter_Wonderland` (Fabric 1.20.1, 64 regions, 65,536 chunks, 4,096 × 4,096 blocks, ~424 MB).
- **Easy by default, deep on demand:** open a world → the modern `Golden Hour` default look is already applied →
  pick a **Recipe** card (`Diorama Card`, `Cinematic Vista`, `Close-up Portrait`, `Night Hub Poster`, `Snow
  Postcard`, `Ocean View`, `Vertical Story`) or tweak the compact **Quick bar** → Render Still. **Studio** and
  **Advanced** modes expose every knob; old 2016–2018 looks live on as **Classics**.
- **Core loop:** pick a world → scan/index it → stream and mesh sections around the camera → light and shade
  them on the GPU (sun + shadows + sky atmosphere, water, glass, ice, leaves, snow, PBR materials) → frame,
  grade, add a watermark → look at it live or render a high-resolution still.
- **Visual target:** the studio look of the old Imagine Creations (2016) and Cmelvard Creations (2018) renders —
  floating-island dioramas on white backdrops with mist around the base, Octane-style GI, emissive blocks and neon
  block signs glowing as colored lights, snow with big soft bokeh flakes, rippling ocean vs. mirror-calm water,
  god rays and dust motes, macro DOF / tilt-shift, huge full-moon nights, and finished-card framing (1:1 gallery
  border or 2.39:1 letterbox with credits and a corner logo lockup). The old "finish it in Photoshop" step is
  replaced by an in-app non-destructive **Finishing stack**: camera filters (film looks), curves / HSL color mixer
  / LUTs, halation, Pro-Mist, lens flare, star filter, procedural light leaks, overlay images, and real 3D **spark
  / floating-light emitter layers** placed with a gizmo. Real-time uses approximations; a DXR path-traced still
  mode is planned for true Octane-level finals.
- **Stack:** Blood for everything above the GPU API boundary (NBT/Anvil, assets, meshing, culling, scene,
  editor UI, render planning); a small C23 shim (`gpu/native/`) owns D3D12, DXGI, Win32 and DirectWrite;
  shaders are HLSL compiled offline with `dxc` to DXIL. This mirrors how Blood's own `pkg/ui` works on Windows.
- **GPU choice:** the app enumerates adapters with DXGI so you can pick the discrete GPU (RTX 3060 Laptop) or
  the integrated one (Radeon iGPU) in Settings. Blood's stock `pkg/ui` always picks the low-power adapter, which
  is one reason the renderer owns its own device and window.
- **Assets:** never bundled. Loaded at runtime from your `.minecraft` install (a 1.20.4 jar is present locally),
  a resource pack zip/folder, or an extracted assets folder.

## Working title

`Voxel` / `voxel.exe` — placeholder until a real name is picked.

Voxel is an unofficial third-party tool. It is not an official Minecraft product; it is not approved by or
associated with Mojang or Microsoft. It ships no Minecraft assets — it reads them from your own installation or a
resource pack you choose.
