# Building Voxel

Voxel targets **Windows 10/11 x64** (AVX2 CPU, Direct3D 12 GPU; DXR 1.1 optional for path-traced
stills). The app is written in [Blood](https://github.com/anomalyco/blood) with a C23/D3D12 native
shim in `gpu/native/`; HLSL shaders are compiled offline with `dxc` and checked in as DXIL `.inc`
blobs.

## Prerequisites

| Tool | Notes |
|---|---|
| Blood **0.0.22** | Installed at `%LOCALAPPDATA%\Programs\Blood` (`blood 0.0.22`). Release archives include a Windows x86-64 zip; extract it cleanly into the install folder. Do not merge over an older install — leftover `std-store-0.0.19-*` files make `blood load` fail with "K2 sysroot manifest does not authenticate". |
| Visual Studio 2022 Build Tools | C++ desktop workload + Windows SDK 10.0.26100 (provides MSVC linker/libs, `d3d12.lib`, `dxgi.lib`, `dwrite.lib`, and `dxc.exe`). |
| LLVM / Clang 16+ | Needed to compile `gpu/native/*.c` during `blood build`. Set `BLOOD_CC` to `clang.exe` if it is not on `PATH`. |
| `dxc.exe` | Only to recompile shaders (`gpu/shaders/build.ps1`, set `DXC` to override; runtime `.vxshader` cards use `VOXEL_DXC`). Found via `DXC`, `PATH`, or the Windows SDK default path. |
| ffmpeg (optional) | Only for `--video` MP4 encoding. `VOXEL_FFMPEG` or `ffmpeg.exe` on `PATH`. |
| PowerShell 7 | For `gpu/shaders/build.ps1` and helper scripts. |

The toolchain is pinned in `workspace.blood` (`toolchain: "0.0.22"`) and `package.lock` (first-party
deps `abi`, `image`, `zip` at `refs/tags/v0.0.22`).

### Toolchain upgrade (0.0.19 → 0.0.22)

1. Verify the release zip's SHA-256 against the release notes.
2. Replace `%LOCALAPPDATA%\Programs\Blood` cleanly with the extracted archive.
3. Bump `toolchain` in `workspace.blood`, then run `blood pkg update` to re-pin `package.lock`.
4. `blood load .` rebuilds the local store (currently vintage `#97d9c993`, cache format 34). If the
   cache looks stale after a compiler bump, delete `.blood/` and re-run `blood load .`.

## Local environment

On this machine `.toolchain/env.ps1` (git-ignored) loads the VS x64 environment, prepends the local
LLVM and installed Blood to `PATH`, sets `BLOOD_CC`, and clears `BLOOD_STD_STORE`. Dot-source it in
every PowerShell session that builds native code:

```powershell
. .\.toolchain\env.ps1
```

The `.toolchain/` folder also holds the bootstrap artifacts from when Blood 0.0.19 was built from
source (LLVM, Blood source checkout, IR, old install backup). Only `.toolchain/llvm/` and
`.toolchain/env.ps1` are still needed now that Blood is installed from the Windows release zip.

## Build & test

```powershell
. .\.toolchain\env.ps1
blood load .                           # resolve packages into the local store (first run / after lock changes)
blood check                            # type/borrow check every package
blood lint nbt anvil mcdata mesh gpu app bedrock tools/scan tools/bedscan
blood test                             # workspace tests
blood bench                            # public bench_* microbenchmarks (filter with -k SUBSTR)
blood profile app.main --static --release   # static code-size/L1I profile
blood build app.main -o target\voxel.exe          # fast dev build

# Optimized release build (what benchmarks/shipping use)
blood build app.main --release --opt 3 --lto thin -o target\voxel.exe
blood build bedscan.main --release --opt 3 --lto thin -o target\bedscan.exe
```

`tools/bench/run_bench.ps1 -Tag after` runs the repeatable benchmark suite (Java/Bedrock stills, 60-frame
loop, DXR path-traced still, `bedscan`) into `target\bench\<tag>\summary.json`.

`blood` writes intermediate files to `target/` and `.blood/`; both are git-ignored, as is
`captures/`.

### Shaders

The HLSL sources live in `gpu/shaders/` (`post.hlsl`, `world.hlsl`, `water.hlsl`, `sky.hlsl`,
`shadow.hlsl`, `fx.hlsl`, `pathtrace.hlsl`, `pt_denoise.hlsl`, `pathtrace_resolve.hlsl`,
`first_light.hlsl`, `ui2d.hlsl`). They are compiled offline to DXIL and embedded as
`gpu/native/*_dxil.inc`:

```powershell
pwsh -File gpu/shaders/build.ps1
# or: $env:DXC = 'C:\path\to\dxc.exe'; pwsh -File gpu/shaders/build.ps1
```

Re-run this after editing any `.hlsl` file and commit the regenerated `.inc` blobs.

## Running

```powershell
target\voxel.exe                                   # home screen
target\voxel.exe --world "C:\path\to\world"        # open a world directly
target\voxel.exe --help                            # full flag reference
```

With no arguments the app opens on the home screen (Open folder… / Try the demo scene), unless
`settings.json` has a `last_world` that still exists. Settings, material rules, look state and named
shots are stored under `%LOCALAPPDATA%\Voxel\`. Stills go to `%USERPROFILE%\Pictures\Voxel` by
default (`--out DIR` to change it).

For reproducible automated runs use `--no-settings`, `--headless`, and `--clock 2.0`.

## Debugging

- `VX_D3D12_DEBUG=1` enables the D3D12 debug layer (expect a few pre-existing
  `ClearRenderTargetView` value warnings; there should be no errors).
- `VX_NO_DXR=1` forces the raster fallback for path-traced stills.
- `VX_LOG=1` prints extra pipeline/load logging.
- Test hooks: `VOXEL_TEST_WORLD_PICK=<folder>` and `VOXEL_TEST_FILE_PICK=<path>` script the native
  folder/file pickers without showing a dialog.

## Measured baseline

RTX 3060 Laptop (8 GB), Ryzen 9 5900HS, 1280×720: Golden Hour real-time ~100+ fps; path-traced
32 spp with the à-trous denoiser ≈ 0.75–0.85 s per 720p still.
