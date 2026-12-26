# Building & Packaging Voxel

Voxel targets **Windows 10/11 x64** (AVX2 CPU, Direct3D 12 GPU; DXR 1.1 optional for path-traced
stills). It is written in [Blood](https://github.com/anomalyco/blood) with a C23/D3D12 native shim
in `gpu/native/`. HLSL shaders are compiled offline with `dxc.exe` and checked in as DXIL `.inc`
blobs.

## Prerequisites

| Tool | Notes |
|---|---|
| **Blood 0.0.22** | Download `blood-0.0.22-windows-x86_64.zip` from the [Blood releases](https://github.com/anomalyco/blood/releases/tag/v0.0.22), verify its SHA-256 against `SHA256SUMS.txt`, and extract it cleanly (for example to `%LOCALAPPDATA%\Programs\Blood`) with `bin\` on `PATH`. Do not merge over an older Blood install. |
| **Visual Studio 2022 Build Tools** | Desktop development with C++ workload + Windows 10/11 SDK (provides MSVC linker/libs, `d3d12.lib`, `dxgi.lib`, `dwrite.lib`, and `dxc.exe`). |
| **LLVM / Clang 16+** | Used to compile `gpu/native/*.c` during `blood build`. Set `BLOOD_CC` to the path of `clang.exe` if it is not on `PATH`. |
| **PowerShell 7 (`pwsh`)** | Used by `tools/build.ps1`, `tools/package.ps1`, and `gpu/shaders/build.ps1`. |
| **Inno Setup 6** (optional) | Needed only to build the Windows setup installer (`tools/package.ps1`). Install via `winget install --id JRSoftware.InnoSetup`. |
| **ffmpeg** (optional) | Only needed at runtime for `--video` MP4 export (`VOXEL_FFMPEG` or on `PATH`). |

The Blood toolchain version is pinned in `workspace.blood` (`toolchain: "0.0.22"`) and
`package.lock`.

## Environment Setup

Open a PowerShell 7 session with the Visual Studio x64 Developer environment loaded and `blood` +
`clang` on `PATH` (or set `$env:BLOOD_CC = 'C:\path\to\clang.exe'`).

If you keep a git-ignored `.toolchain/env.ps1` helper locally, `tools/build.ps1` and
`tools/package.ps1` will dot-source it automatically when present.

## Build, Lint & Test

```powershell
blood pkg fetch                                                           # download pinned Blood packages (fresh checkout)
blood load .                                                              # resolve packages into the local store
blood check                                                               # type & borrow check all packages
blood lint nbt anvil mcdata mesh gpu app bedrock tools/scan tools/bedscan # static lint (0 findings)
blood test                                                                # run workspace test suite

# One-step release build + PE icon stamp (outputs target\voxel.exe)
pwsh -NoProfile -File tools\build.ps1

# Fast dev build + PE icon stamp
pwsh -NoProfile -File tools\build.ps1 -Dev
```

To build the CLI inspection tools manually:

```powershell
blood build scan.main --release --opt 3 --lto thin -o target\scan.exe
blood build bedscan.main --release --opt 3 --lto thin -o target\bedscan.exe
```

Intermediate files live in `target/` and `.blood/` (both git-ignored).

## Packaging a Windows Release

`tools/package.ps1` builds a release `voxel.exe`, stamps the app icon, and produces release
artifacts in `dist/`:

```powershell
pwsh -NoProfile -File tools\package.ps1 -Version 0.1.0
```

Outputs:
- `dist\Voxel-0.1.0-win64-portable.zip` — portable archive containing `voxel.exe`, sample LUTs,
  sample overlay, sample `.vxshader` cards, `LICENSE`, and `THIRD_PARTY_NOTICES.md`.
- `dist\Voxel-0.1.0-win64-setup.exe` — Inno Setup 6 Windows installer (built automatically when
  `iscc.exe` is installed; pass `-SkipInstaller` to build only the portable zip).

## Rebuilding Shaders & Icons

### HLSL Shaders
Sources live in `gpu/shaders/` and compile offline to `gpu/native/*_dxil.inc`:

```powershell
pwsh -NoProfile -File gpu/shaders/build.ps1
# or specify dxc explicitly:
$env:DXC = 'C:\path\to\dxc.exe'; pwsh -NoProfile -File gpu/shaders/build.ps1
```

Re-run this after editing any `.hlsl` / `.hlsli` file and commit the regenerated `.inc` files.

### App Icon & UI Icons
- **App icon:** `design/icon/voxel.ico` is embedded into the Win32 window via
  `gpu/native/voxel_icon.inc` (`pwsh -NoProfile -File tools\embed_icon.ps1`) and stamped into
  `voxel.exe` PE resources by `tools/stamp_exe_icon.ps1`.
- **UI icons:** `gpu/native/voxel_icons.inc` is generated from a curated Lucide icon subset by
  `tools/icons/gen_icons.mjs` (`cd tools/icons && npm install && npm run gen`).

## Debugging & Environment Variables

| Variable | Effect |
|---|---|
| `VX_D3D12_DEBUG=1` | Enables the D3D12 debug layer (validation errors fail loudly). |
| `VX_NO_DXR=1` | Forces the raster fallback for path-traced stills. |
| `VX_LOG=1` | Prints detailed pipeline, adapter, and timing diagnostics to stderr. |
| `VOXEL_DXC` | Override path to `dxc.exe` for runtime `.vxshader` compilation. |
| `VOXEL_FFMPEG` | Override path to `ffmpeg.exe` for MP4 video export. |
| `VOXEL_SHADERS` | Override directory for custom `.vxshader` cards. |
| `VOXEL_SHOTS_PATH` | Override path for `shots.json`. |
| `VOXEL_TEST_WORLD_PICK` / `VOXEL_TEST_FILE_PICK` | Bypass native folder/file pickers in automated runs. |

For reproducible headless captures, pass `--no-settings --headless --clock 2.0`.
