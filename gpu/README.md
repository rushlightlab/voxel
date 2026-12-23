# `gpu` — first-light native D3D12 + Win32 slice

Blood wrapper (`gpu/abi.blood`, `gpu/gpu.blood`) over a lean C23 shim (`gpu/native/`) that owns
one Win32 window, a DXGI adapter enumerator, a D3D12 device/queue/flip-model swapchain, and a
single offline-compiled DXIL full-screen gradient shader. First light only: there is no scene,
mesh, texture, or depth yet.

## Layout

| Path | Role |
|---|---|
| `gpu/native/vx_gpu.h` | Public flat C ABI (structs, flags, functions). Hand-written; keep in sync with `gpu/abi.blood`. |
| `gpu/native/vx_internal.h` | Shared `VxApp` state and Win32/D3D12 includes (not public). |
| `gpu/native/vx_win32.c` | Window class, Per-Monitor-V2 DPI awareness, WndProc → event ring, message pump, `SetWindowTextW`. |
| `gpu/native/vx_gpu.c` | DXGI adapter enumeration, D3D12 device/queue, swapchain/RTVs, fences/allocators, root signature + PSO, frame loop. |
| `gpu/native/first_light_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_first_light_vs`, `vx_dxil_first_light_ps`). |
| `gpu/shaders/first_light.hlsl` | Full-screen triangle + animated aurora gradient, driven by root constants `b0` (time, width, height, aspect). |
| `gpu/shaders/build.ps1` | Recompiles the HLSL with `dxc` and regenerates `first_light_dxil.inc`. |
| `gpu/package.blood` | FFI manifest: `symbols: ["vx_*"]`, Windows C sources/flags/libs, dependency on official `abi`. |
| `gpu/abi.blood` | `@repr(C)` raw records (`AdapterRaw`, `EventRaw`, `StatsRaw`) and `pub extern service Vx`. |
| `gpu/gpu.blood` | Safe Blood API: `adapters()`, `App.create` / `create_with_flags`, events, frame loop, stats, destroy. |

`gpu/package.blood` compiles `native/vx_win32.c` + `native/vx_gpu.c` with Clang (`-std=c23`)
and links `d3d12 dxgi dxguid dwmapi user32 gdi32`. `app` depends on `gpu` with
`allow_ffi: true` and its `main` runs `provide { …, gpu.Vx } { run() }`.

## C ABI (`vx_gpu.h`)

All handles are opaque `u64` (0 invalid). Strings are UTF-8 NUL-terminated; `vx_last_error()`
is always non-NULL (empty when none). The shim never writes to stdout.

| Function | Notes |
|---|---|
| `u32 vx_adapters(VxAdapterInfo *out, u32 cap)` | Enumerates via `IDXGIFactory6::EnumAdapterByGpuPreference(HIGH_PERFORMANCE)` then remaining `EnumAdapters1` entries (WARP/software included), de-duplicated by LUID. Fills up to `cap` (shim cap 16) and returns count found. First non-software adapter gets `VX_ADAPTER_DEFAULT`. |
| `u64 vx_app_create(const char *title, u32 w, u32 h, i32 adapter_index, u32 flags)` | Creates hidden window + device/swapchain, then shows it. `adapter_index = -1` picks the default high-performance adapter; `flags = VX_APP_ALLOW_WARP | VX_APP_ALLOW_TEARING` (both optional). On failure returns 0 and sets `vx_last_error()`. |
| `u32 vx_app_poll(u64 h, VxEvent *out, u32 cap)` | Pumps Win32 messages and drains queued events (up to `cap`; leftovers stay queued). |
| `bool vx_app_should_quit(u64 h)` | True after `WM_CLOSE` / `WM_QUIT`; window stays alive until destroy. |
| `bool vx_app_set_title(u64 h, const char *title)` | UTF-8 → `SetWindowTextW`. |
| `bool vx_app_resize(u64 h, u32 w, u32 h)` | Waits GPU idle, releases back buffers, `ResizeBuffers` with the original flags, recreates RTVs. Zero sizes are ignored. |
| `bool vx_frame_begin(u64 h)` | Waits the frame-latency waitable object and the back buffer's fence, resets its allocator, opens the command list. |
| `bool vx_frame_draw(u64 h, f32 time_seconds)` | Records PRESENT→RENDER_TARGET, clear, and (when the PSO exists) the gradient draw with root constants, then RENDER_TARGET→PRESENT. |
| `u64 vx_frame_end(u64 h)` | Close, `ExecuteCommandLists`, fence `Signal`, `Present(sync_interval, flags)`. Returns packed bits: bit 0 `VX_FRAME_OK`, bit 1 `VX_FRAME_DEVICE_REMOVED`, bits 32..63 presented frame count. |
| `bool vx_stats(u64 h, VxStats *out)` | Adapter in use, size, frame count, device-removed count, present mode, gradient-active flag, last frame CPU ms. |
| `void vx_app_destroy(u64 h)` | Waits GPU idle (unless device removed), destroys window, releases everything. Idempotent. |
| `const char *vx_last_error(void)` | Static last-error string. |

### Structs (size/alignment checked by `_Static_assert` and matching `@repr(C)` records)

| Struct | Layout |
|---|---|
| `VxAdapterInfo` (144 B, align 8) | `index: u32`, `flags: u32`, `dedicated_vram: u64`, `name: [u8; 128]` at offset 16. Flags: `INTEGRATED=1`, `SOFTWARE=2`, `DEFAULT=4`. Integrated is inferred from `DedicatedVideoMemory <= 1 GiB && SharedSystemMemory > DedicatedVideoMemory`; software covers `DXGI_ADAPTER_FLAG_SOFTWARE` and vendor `0x1414` device `0x008C`. |
| `VxEvent` (32 B, align 4) | `kind`, `flags`, `a`, `b`, `x`, `y`, `w`, `h`. Kinds: `CLOSE=1`, `RESIZE=2`, `KEY_DOWN=3`, `KEY_UP=4`, `MOUSE_MOVE=5`, `MOUSE_DOWN=6`, `MOUSE_UP=7`, `FOCUS=8`, `MOUSE_WHEEL=9`. Key flags bit 0 = repeat. Mouse button `a`: 1 left, 2 right, 3 middle. |
| `VxStats` (160 B, align 4) | `adapter_name[128]`, `width`, `height`, `frame_count`, `device_removed_count`, `present_mode` (0 vsync, 1 tearing), `flags` (bit 0 = gradient PSO active), `last_frame_cpu_ms: f32`, `last_frame_gpu_ms: f32` (reserved 0). |

### Native behavior

- **Window:** `WS_OVERLAPPEDWINDOW`, resizable, Per-Monitor-V2 DPI aware (`AdjustWindowRectExForDpi`
  via `GetProcAddress`), centered on the primary work area, initial client size derived from
  `WM_SIZE`/`GetClientRect`. `WM_CLOSE` only raises `quit_requested` + event; Blood calls
  `vx_app_destroy` to `DestroyWindow`.
- **Device:** `D3D12CreateDevice` at FL 12.0 with FL 11.0 fallback, chosen from the adapter list.
  Explicit adapter indices are honored; hardware failure falls back to WARP only with
  `VX_APP_ALLOW_WARP`; auto mode walks non-software adapters in high-performance order first.
- **Swapchain:** `DXGI_SWAP_EFFECT_FLIP_DISCARD`, 3 buffers, `B8G8R8A8_UNORM` with
  `B8G8R8A8_UNORM_SRGB` RTVs, `FRAME_LATENCY_WAITABLE_OBJECT` + `SetMaximumFrameLatency(1)`,
  `ALLOW_TEARING` added at creation only when `VX_APP_ALLOW_TEARING` was requested and
  `CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING)` succeeded. Vsync is
  `Present(1, 0)`; tearing is `Present(0, DXGI_PRESENT_ALLOW_TEARING)`.
- **Frames:** per-back-buffer command allocators + fence values; one shared graphics command list
  reset per frame; waitable-object wait before acquiring the back buffer.
- **Errors / device removal:** every failure sets `vx_last_error()`; Present/Resize/Reset failure
  with `DXGI_ERROR_DEVICE_REMOVED`/`DEVICE_RESET` or a non-`S_OK` `GetDeviceRemovedReason` sets the
  device-removed bit/count. Recovery (recreating device/swapchain) is not implemented yet.
- **Diagnostics:** set `VX_LOG=1` for stderr logs (adapter chosen, waitable status, first Presents,
  pipeline status); set `VX_D3D12_DEBUG=1` to enable the D3D12 debug layer once per process.
  Neither is on by default and stdout stays clean.

## Blood API (`namespace gpu`)

```blood
pub fn adapters() -> Vec<Adapter> needs { Vx }

pub fn App.create(title: str, width: u32, height: u32, adapter_index: i32)
    -> Result<App, GpuError> needs { std.mem.Arena, Vx }
pub fn App.create_with_flags(title: str, width: u32, height: u32, adapter_index: i32, flags: u32)
    -> Result<App, GpuError> needs { std.mem.Arena, Vx }
pub fn App.raw_handle(a: App) -> u64
pub fn App.poll(a: App) -> Vec<Event> needs { Vx }
pub fn App.should_quit(a: App) -> bool needs { Vx }
pub fn App.set_title(a: App, title: str) -> bool needs { std.mem.Arena, Vx }
pub fn App.resize(a: App, width: u32, height: u32) -> bool needs { Vx }
pub fn App.frame_begin(a: App) -> bool needs { Vx }
pub fn App.draw(a: App, time_seconds: f32) -> bool needs { Vx }
pub fn App.frame_end(a: App) -> FrameEnd needs { Vx }
pub fn App.stats(a: App) -> Stats needs { Vx }
pub fn App.destroy(mut a: App) needs { Vx }
pub fn last_error() -> str needs { Vx }
```

Types: `Adapter { index, flags, dedicated_vram, name }` with `is_integrated()`, `is_software()`,
`is_default()`; `Event` (`Close`, `Resize`, `KeyDown`, `KeyUp`, `MouseMove`, `MouseDown`,
`MouseUp`, `MouseWheel`, `Focus`); `FrameEnd { ok, device_removed, frame_count }`;
`Stats { adapter_name, width, height, frame_count, device_removed_count, present_tearing,
gradient, last_frame_cpu_ms }`; `GpuError.CreateFailed(str)`. Constants mirror the C header
(`ADAPTER_*`, `APP_*`, `EV_*`, `KEY_REPEAT`, `KEY_ESCAPE`, `FRAME_*`, `STATS_FLAG_GRADIENT`).

`app` (`app/app.blood`) is the first-light exe: `voxel [--adapter N] [--w N] [--h N]
[--frames N] [--tearing] [--help]`. It prints the adapter list, opens "Voxel", polls events,
resizes the swapchain, renders the animated gradient, closes on `WM_CLOSE`/ESC or after
`--frames N`, refreshes the title bar (`Voxel · <short adapter> · <fps> fps`) ~2×/s, and prints
a summary (frames, elapsed, average fps, adapter, size, gradient/vsync mode, last CPU frame ms).

## Shader rebuild

The gradient shader is compiled offline; runtime compiles 0 shaders and loads no
`d3dcompiler` DLL. To change `gpu/shaders/first_light.hlsl`:

```powershell
pwsh -File gpu/shaders/build.ps1
# or: DXC=C:\path\to\dxc.exe pwsh -File gpu/shaders/build.ps1
```

The script finds `dxc.exe` via `DXC`, `PATH`, or `%ProgramFiles(x86)%\Windows Kits\10\bin\*\x64`,
compiles `first_light_vs` (`vs_6_0`) and `first_light_ps` (`ps_6_0`) with
`-O3 -WX -Qstrip_debug -Qstrip_reflect`, verifies the DXBC container header, and rewrites
`gpu/native/first_light_dxil.inc` (LF line endings, source SHA-256 in the manifest comment).
If pipeline creation fails at runtime the shim logs it (with `VX_LOG=1`) and keeps rendering the
cleared back buffer; `Stats.gradient` reports whether the gradient PSO is active.

## Known gaps / next steps

- **Depth + rendering pipeline:** no depth buffer, no vertex/index buffers, no mesh upload/ring,
  no SRV/CBV descriptor tables, no texture array/upload, no samplers, no MSAA. The root signature
  is a single 4-dword root-constants parameter.
- **Device-removed recovery:** detected and reported (`VX_FRAME_DEVICE_REMOVED`,
  `Stats.device_removed_count`); the app exits with an error instead of recreating the device and
  swapchain. No D3D12 info-queue drain yet (debug layer behind `VX_D3D12_DEBUG=1`).
- **Settings wiring:** present mode/tearing is chosen at `create` time via flags; there is no
  runtime `set_present_mode`, no FPS cap, no adaptive vsync, no max-latency setting, and no
  settings.json integration. Vsync is delegated to DXGI (`Present(1, 0)` + waitable object);
  occluded/background windows may present faster than the display refresh because DXGI does not
  throttle them.
- **Input:** keyboard/mouse/wheel/focus/close/resize events only. No raw mouse input (`WM_INPUT`),
  no text/IME/char events, no cursor confinement, no drag-and-drop, no touchpad precision scroll,
  no key repeat filtering beyond the repeat flag.
- **GPU stats:** `last_frame_gpu_ms` is reserved (0); no timestamp queries, no VRAM query
  (`IDXGIAdapter3::QueryVideoMemoryInfo`), no fence-latency histograms.
- **Multi-window / multi-adapter:** one app per device; adapter switching requires destroy +
  create; `VX_MAX_APPS` is 8.
- **Adapter classification:** integrated detection is heuristic (VRAM/shared-memory comparison)
  because `DXGI_ADAPTER_DESC1` has no UMA flag; verify on other Optimus/hybrid machines.
- **Presentation format/HDR:** fixed `B8G8R8A8_UNORM` + `_SRGB` RTV; no HDR10/scRGB, no screenshot
  readback, no offscreen/still targets.
