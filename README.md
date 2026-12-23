# Voxel

A native Windows renderer for Minecraft worlds — load a world folder, fly around it in real time, and produce
cinematic, "made in Blender/C4D" style stills and renders without ever leaving the app. Written in
[Blood](https://github.com/anomalyco/blood) with a thin D3D12 native shim.

**Status: planning.** Nothing is implemented yet; this repo currently holds the plan and the toolchain research.

## Start here

| Document | What it covers |
|---|---|
| [docs/PLAN.md](docs/PLAN.md) | The full plan: architecture, renderer design, every tool/feature, settings, UI, performance, milestones, risks |
| [docs/art-direction.md](docs/art-direction.md) | The visual target, derived from the [Imagine Creations C4D+Octane portfolio](https://imgur.com/gallery/imagine-creations-portafolio-dK2uY): the seven signatures, what each needs in Voxel, and built-in look presets |
| [docs/blood-windows-setup.md](docs/blood-windows-setup.md) | How to get Blood running on this Windows machine (bootstrap from WSL2 + LLVM; no Windows release ZIP exists yet) |

## The short version

- **Input:** a Minecraft world folder (Java Edition, Anvil format). The test world is
  `CardyCraft_Winter_Wonderland` (Fabric 1.20.1, 64 regions, 65,536 chunks, 4,096 × 4,096 blocks, ~424 MB).
- **Core loop:** pick a world → scan/index it → stream and mesh sections around the camera → light and shade
  them on the GPU (sun + shadows + sky atmosphere, water, glass, ice, leaves, snow, PBR materials) → frame,
  grade, add a watermark → look at it live or render a high-resolution still.
- **Visual target:** the studio look of the old Imagine Creations renders — floating-island dioramas on a white
  backdrop with mist around the base, Octane-style GI, emissive blocks glowing as colored lights, god rays and
  dust motes, macro DOF / tilt-shift, dark starry nights, and a logo lockup in the corner. Real-time uses
  approximations; a DXR path-traced still mode is planned for true Octane-level finals.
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
