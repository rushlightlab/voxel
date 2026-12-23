# `gpu` — native D3D12 + Win32 slice (stage 2: depth, meshes, texture array, world PSO)

Blood wrapper (`gpu/abi.blood`, `gpu/gpu.blood`) over a lean C23 shim (`gpu/native/`) that owns
one Win32 window, a DXGI adapter enumerator, a D3D12 device/queue/flip-model swapchain, a
D32_FLOAT depth buffer, uploaded vertex/index meshes, an sRGB `Texture2DArray` with a full mip
chain, and two offline-compiled DXIL pipelines: the original fullscreen gradient and the world
mesh PSO (depth test/write, `N·L` sun + hemisphere ambient, `Texture2DArray` sampling). No
runtime shader compilation and no `d3dcompiler` DLL.

## Layout

| Path | Role |
|---|---|
| `gpu/native/vx_gpu.h` | Public flat C ABI (structs, flags, functions). Hand-written; keep in sync with `gpu/abi.blood`. |
| `gpu/native/vx_internal.h` | Shared `VxApp` state (including the mesh/texarray tables and depth/SRV/upload objects) and Win32/D3D12 includes (not public). |
| `gpu/native/vx_win32.c` | Window class, Per-Monitor-V2 DPI awareness, WndProc → event ring, message pump, `SetWindowTextW`. |
| `gpu/native/vx_gpu.c` | DXGI adapter enumeration, D3D12 device/queue, swapchain/RTVs, depth/DSV, world + gradient root signatures/PSOs, SRV heap, upload path, mesh/texture-array tables, frame loop. |
| `gpu/native/first_light_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_first_light_vs`, `vx_dxil_first_light_ps`). |
| `gpu/native/world_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_world_vs`, `vx_dxil_world_ps`). |
| `gpu/shaders/first_light.hlsl` | Full-screen triangle + animated aurora gradient, driven by root constants `b0` (time, width, height, aspect). |
| `gpu/shaders/world.hlsl` | World mesh shader: camera `b0` root constants, model+tint `b1` root constants, `t0` Texture2DArray SRV, `s0` static sampler. |
| `gpu/shaders/build.ps1` | Recompiles both HLSL files with `dxc` and regenerates `first_light_dxil.inc` and `world_dxil.inc`. |
| `gpu/package.blood` | FFI manifest: `symbols: ["vx_*"]`, Windows C sources/flags/libs, dependency on official `abi`. |
| `gpu/abi.blood` | `@repr(C)` raw records (`AdapterRaw`, `EventRaw`, `StatsRaw`, `WorldVertex`) and `pub extern service Vx`. |
| `gpu/gpu.blood` | Safe Blood API: adapters, `App.create` / `create_with_flags`, events, frame loop, gradient draw, mesh/texture upload, scene draws, stats, destroy. |

`gpu/package.blood` compiles `native/vx_win32.c` + `native/vx_gpu.c` with Clang (`-std=c23`)
and links `d3d12 dxgi dxguid dwmapi user32 gdi32`. `app` depends on `gpu` with
`allow_ffi: true` and its `main` runs `provide { …, gpu.Vx } { run() }`.

## Conventions (camera, matrices, winding, depth)

- **Matrix layout:** all 4×4 matrices crossing the ABI (`view_proj`, `model`) are **column-major**
  flat `float[16]`: element `(row r, col c)` is at index `c*4 + r`, translation at indices
  `12..14`. HLSL's default `column_major float4x4` constant-buffer layout matches, and the
  shader computes `pos' = mul(view_proj, mul(model, float4(pos, 1)))` (column vectors).
- **Coordinates:** right-handed world space, **+Y up**. The camera looks down its local `-Z`.
- **Clip/depth:** Direct3D convention, clip `z` in `[0, 1]` (right-handed perspective:
  `m[10] = far/(near-far)`, `m[11] = -1`, `m[14] = near*far/(near-far)`). Viewport `MinDepth=0,
  MaxDepth=1`. Depth target is `DXGI_FORMAT_D32_FLOAT`, cleared to `1.0`, test `LESS`, write on.
- **Winding:** front faces are **counter-clockwise when viewed from outside**. The world PSO
  sets `CullMode = BACK`, `FrontCounterClockwise = TRUE` (right-handed CCW world triangles
  appear CCW on the render target, so with `FALSE` they would be culled).
- **Color space:** swapchain RTVs are `B8G8R8A8_UNORM_SRGB`. The world shader samples an
  `R8G8B8A8_UNORM_SRGB` texture (linearized albedo), computes lighting in linear space, and
  outputs linear color; the RTV encodes sRGB. Vertex `tint` and the per-draw tint are linear
  multipliers.
- **Normals / model matrix:** `model` may rotate, translate, or uniformly scale; the VS
  transforms normals by the model's upper-left 3×3 as-is (no inverse-transpose), so non-uniform
  scale is not supported for correct lighting.

## Depth buffer

`D32_FLOAT` texture `width × height` (client/back-buffer size), one-slot DSV heap, created in
`init_gpu` and recreated on every `vx_app_resize` (after waiting for GPU idle, alongside the
RTVs). The depth resource stays in `DEPTH_WRITE` state for its lifetime. Every frame's render
pass clears color (`{0.020, 0.026, 0.045, 1.0}`) and depth (`1.0`).
The gradient PSO has depth disabled, so it is unaffected; the world PSO tests and writes depth.

## World vertex format (`VxWorldVertex`, 32 bytes, align 4)

| Offset | Field | Type | Input semantic / format | Notes |
|---|---|---|---|---|
| 0 | `pos` | `f32[3]` | `POSITION` `R32G32B32_FLOAT` | world-space position |
| 12 | `normal` | `i8[3]` | `NORMAL` `R8G8B8A8_SNORM` | signed bytes `-127..127` (x, y, z); 4th byte is `pad` (0) |
| 15 | `pad` | `u8` | (in `NORMAL`) | always 0 |
| 16 | `uv` | `f32[2]` | `TEXCOORD0` `R32G32_FLOAT` | sampled with wrap, trilinear |
| 24 | `layer` | `u32` | `TEXLAYER0` `R32_UINT` | `Texture2DArray` slice index (0-based) |
| 28 | `tint` | `u32` | `COLOR0` `R8G8B8A8_UNORM` | RGBA8 multiplier: R = bits 0..7, G 8..15, B 16..23, A 24..31; white = `0xFFFFFFFF` |

The `WorldVertex` Blood record in `gpu/abi.blood` mirrors this byte-for-byte (`@repr(C)`) and
adds `WorldVertex.new(pos, normal, uv, layer, tint)`, `gpu.TINT_WHITE` and
`gpu.tint_rgba` / `gpu.tint_rgb` helpers. Indices are `uint32` (`DXGI_FORMAT_R32_UINT`,
triangle list).

## Texture array format

- **Resource:** `Texture2DArray`, `DXGI_FORMAT_R8G8B8A8_UNORM_SRGB`, `width × height`, `layers`
  slices, full mip chain from `max(width, height)` down to 1×1 (`floor(log2(max))+1` levels).
- **Source data:** `layers` tightly packed `width*height*4` RGBA8 slices (layer-major, row-major
  rows, no padding); the length must equal `width*height*4*layers` exactly.
- **Mips:** generated on the CPU with a 2×2 box filter (edge-clamped for odd dimensions), in
  stored sRGB-encoded byte space (not linearized).
- **Upload:** the filled staging layout uses 256-byte row pitch and 512-byte slice pitch; each
  `(mip, layer)` subresource is copied with `CopyTextureRegion` from an UPLOAD-heap buffer to
  the DEFAULT-heap texture, then transitioned `COPY_DEST → PIXEL_SHADER_RESOURCE`.
- **SRV:** one `Texture2DArray` SRV (sRGB, `MostDetailedMip = 0`, `MipLevels = mip_count`,
  `FirstArraySlice = 0`, `ArraySize = layers`) in the app's shader-visible CBV/SRV/UAV heap
  (64 slots; one slot per texture-array table entry, room for future SRVs).
- **Sampler:** static sampler `s0` in the world root signature — `MIN_MAG_MIP_LINEAR`
  (trilinear), `AddressU/V = WRAP`, `AddressW = CLAMP`, `ComparisonFunc = NEVER`, `MinLOD = 0`,
  `MaxLOD = FLT_MAX`, pixel visibility.

## World PSO / root signature (`world.hlsl`)

- Parameter 0: root constants `b0`, **20 dwords**: `float4x4 view_proj` (columns) + `float4
  camera` (`xyz` = world-space eye position, `w` = reserved/time).
- Parameter 1: root constants `b1`, **20 dwords**: `float4x4 model` (columns) + `float4 tint`
  (per-draw linear RGBA, currently always `(1,1,1,1)` from the shim, multiplied with the vertex
  tint).
- Parameter 2: descriptor table with **1 SRV** (`t0`), pixel visibility — the active texture
  array.
- Static sampler `s0` (pixel visibility), see above.
- Flags: `ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT`.
- Shading: `albedo = Texture2DArray.Sample(uv, layer)`, `N·L` sun from
  `normalize(0.4, 0.8, 0.3)` with warm color `(1.00, 0.90, 0.74) * 1.15`, hemisphere ambient
  (cool sky `(0.27, 0.34, 0.47)` to warm ground `(0.15, 0.13, 0.12)`), and a low cool fill light
  from `normalize(-0.5, 0.25, -0.6)` (`(0.30, 0.38, 0.55) * 0.30`).
- Rasterizer: solid fill, back-face cull, CCW front (`FrontCounterClockwise = TRUE`), depth clip
  on. Depth/stencil: depth enable, write all, `LESS`, stencil off. Blend off, `SampleDesc(1, 0)`,
  RTV `B8G8R8A8_UNORM_SRGB`, DSV `D32_FLOAT`.

## Render pass ordering

`vx_frame_begin` only opens the command list. The render pass starts lazily on the first draw
call of the frame (`vx_frame_draw`, `vx_scene_begin`, or `vx_frame_end` if nothing was drawn):
transition the back buffer `PRESENT → RENDER_TARGET`, clear color + depth, `OMSetRenderTargets`
with the RTV + DSV, set viewport/scissor. Draws in the same frame reuse it, so nothing is cleared
over the world. `vx_frame_end` transitions `RENDER_TARGET → PRESENT` before closing/executing.

Supported frame shapes:

- **gradient only:** `frame_begin` → `draw(time)` → `frame_end`.
- **world only:** `frame_begin` → `begin_scene` → `draw_mesh`* → `end_scene` → `frame_end`.
- **background + world:** `frame_begin` → `draw(time)` (gradient, no depth) →
  `begin_scene`/`draw_mesh`/`end_scene` (world on top, depth-tested) → `frame_end`. Call
  `draw` before `begin_scene`; the gradient PSO has depth off and would overwrite the world if
  drawn after.

## C ABI (`vx_gpu.h`)

All handles are opaque `u64` (0 invalid). Strings are UTF-8 NUL-terminated; `vx_last_error()`
is always non-NULL (empty when none). The shim never writes to stdout. Slice parameters in the
Blood `extern service` pass `(ptr, size_t count)`; fixed-size pointer params use `@ptr`.

| Function | Notes |
|---|---|
| `u32 vx_adapters(VxAdapterInfo *out, u32 cap)` | Enumerates via `IDXGIFactory6::EnumAdapterByGpuPreference(HIGH_PERFORMANCE)` then remaining `EnumAdapters1` entries (WARP/software included), de-duplicated by LUID. Fills up to `cap` (shim cap 16) and returns count found. First non-software adapter gets `VX_ADAPTER_DEFAULT`. |
| `u64 vx_app_create(const char *title, u32 w, u32 h, i32 adapter_index, u32 flags)` | Creates hidden window + device/swapchain + depth, then shows it. `adapter_index = -1` picks the default high-performance adapter; `flags = VX_APP_ALLOW_WARP | VX_APP_ALLOW_TEARING` (both optional). On failure returns 0 and sets `vx_last_error()`. |
| `u32 vx_app_poll(u64 h, VxEvent *out, u32 cap)` | Pumps Win32 messages and drains queued events (up to `cap`; leftovers stay queued). |
| `bool vx_app_should_quit(u64 h)` | True after `WM_CLOSE` / `WM_QUIT`; window stays alive until destroy. |
| `bool vx_app_set_title(u64 h, const char *title)` | UTF-8 → `SetWindowTextW`. |
| `bool vx_app_resize(u64 h, u32 w, u32 h)` | Waits GPU idle, releases back buffers, `ResizeBuffers` with the original flags, recreates RTVs **and the D32_FLOAT depth buffer + DSV**. Zero sizes are ignored. |
| `bool vx_frame_begin(u64 h)` | Waits the frame-latency waitable object and the back buffer's fence, resets its allocator, opens the command list. |
| `bool vx_frame_draw(u64 h, f32 time_seconds)` | Starts the render pass if needed, then draws the fullscreen gradient with root constants `b0` (time, width, height, aspect). Should be called before `vx_scene_begin`. |
| `bool vx_scene_begin(u64 h, u64 tex_id, const f32 *view_proj16, const f32 *camera_pos3)` | Starts the render pass if needed; binds the world PSO/root signature, SRV heap + the texture array's SRV table, camera root constants (`view_proj` + eye), triangle-list topology, depth test/write. Returns false on invalid/stale `tex_id` or a missing world PSO. |
| `bool vx_draw_mesh(u64 h, u64 mesh_id, const f32 *model16)` | Inside a scene: sets model root constants (model matrix + white tint), binds the mesh's VB/IB, issues `DrawIndexedInstanced`. |
| `bool vx_scene_end(u64 h)` | Ends the active scene (false if none was active). |
| `u64 vx_frame_end(u64 h)` | Starts an empty pass if nothing was drawn, transitions the back buffer to `PRESENT`, closes, `ExecuteCommandLists`, fence `Signal`, `Present(sync_interval, flags)`. Returns packed bits: bit 0 `VX_FRAME_OK`, bit 1 `VX_FRAME_DEVICE_REMOVED`, bits 32..63 presented frame count. |
| `u64 vx_mesh_upload(u64 h, const VxWorldVertex *verts, size_t vertex_count, const u32 *indices, size_t index_count)` | Copies into DEFAULT-heap VB/IB via UPLOAD-heap staging + fence wait (VB left in `VERTEX_AND_CONSTANT_BUFFER`, IB in `INDEX_BUFFER`). `vertex_count > 0`, `index_count > 0` and a multiple of 3, every index `< vertex_count`. Must be called between frames. Returns a non-zero id (slot in low 16 bits, 16-bit generation above) or 0 (error set). Table capacity: `VX_MAX_MESHES = 4096`. |
| `bool vx_mesh_destroy(u64 h, u64 mesh_id)` | Waits GPU idle, releases VB/IB, invalidates the id (generation bump on next reuse). Between frames only. |
| `u64 vx_texarray_create(u64 h, u32 width, u32 height, u32 layers, const u8 *rgba, size_t rgba_len)` | Creates the sRGB `Texture2DArray` + CPU mip chain + SRV (see above). `1 <= width,height <= 16384`, `1 <= layers <= 2048`, `rgba_len == width*height*4*layers`. Between frames only. Returns a non-zero id or 0. Table capacity: `VX_MAX_TEXARRAYS = 64` (also the SRV slot index). |
| `bool vx_texarray_destroy(u64 h, u64 tex_id)` | Waits GPU idle, releases the texture (its SRV slot becomes reusable). Between frames only. |
| `bool vx_stats(u64 h, VxStats *out)` | Adapter in use, size, frame count, device-removed count, present mode, flags, last frame CPU ms. |
| `void vx_app_destroy(u64 h)` | Waits GPU idle (unless device removed), destroys window, releases every resource (meshes, texture arrays, depth, heaps, pipelines). Idempotent. |
| `const char *vx_last_error(void)` | Static last-error string. |

### Structs (size/alignment checked by `_Static_assert` and matching `@repr(C)` records)

| Struct | Layout |
|---|---|
| `VxAdapterInfo` (144 B, align 8) | `index: u32`, `flags: u32`, `dedicated_vram: u64`, `name: [u8; 128]` at offset 16. Flags: `INTEGRATED=1`, `SOFTWARE=2`, `DEFAULT=4`. Integrated is inferred from `DedicatedVideoMemory <= 1 GiB && SharedSystemMemory > DedicatedVideoMemory`; software covers `DXGI_ADAPTER_FLAG_SOFTWARE` and vendor `0x1414` device `0x008C`. |
| `VxEvent` (32 B, align 4) | `kind`, `flags`, `a`, `b`, `x`, `y`, `w`, `h`. Kinds: `CLOSE=1`, `RESIZE=2`, `KEY_DOWN=3`, `KEY_UP=4`, `MOUSE_MOVE=5`, `MOUSE_DOWN=6`, `MOUSE_UP=7`, `FOCUS=8`, `MOUSE_WHEEL=9`. Key flags bit 0 = repeat. Mouse button `a`: 1 left, 2 right, 3 middle. |
| `VxStats` (160 B, align 4) | `adapter_name[128]`, `width`, `height`, `frame_count`, `device_removed_count`, `present_mode` (0 vsync, 1 tearing), `flags` (bit 0 `VX_STATS_FLAG_GRADIENT` = gradient PSO active, bit 1 `VX_STATS_FLAG_WORLD` = world PSO active), `last_frame_cpu_ms: f32`, `last_frame_gpu_ms: f32` (reserved 0). |
| `VxWorldVertex` (32 B, align 4) | `pos: f32[3]` @0, `normal: i8[3]` @12, `pad: u8` @15, `uv: f32[2]` @16, `layer: u32` @24, `tint: u32` @28. See the vertex format table above. |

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
- **Uploads:** one dedicated upload command allocator + command list (`upload_alloc`/`upload_cmd`)
  and a shared monotonic fence; each upload resets the upload list, records copy/barrier
  commands, executes on the shared graphics queue, signals the fence and waits. The caller's
  memory is copied before returning. Uploads and destroys are rejected while a frame is open;
  destroys wait for GPU idle. Mesh ids and texture-array ids carry a 16-bit generation so stale
  ids are rejected after destroy.
- **Pipelines:** gradient and world PSOs are created at startup. If the gradient pipeline fails
  the app keeps a clear-only fallback (`Stats.gradient = false`); if the world pipeline fails
  the app still runs (`Stats.world = false`, `vx_scene_begin` fails with an error).
- **Errors / device removal:** every failure sets `vx_last_error()`; Present/Resize/Reset/upload
  failure with `DXGI_ERROR_DEVICE_REMOVED`/`DEVICE_RESET` or a non-`S_OK` `GetDeviceRemovedReason`
  sets the device-removed bit/count. Recovery (recreating device/swapchain) is not implemented.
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
pub fn App.draw(a: App, time_seconds: f32) -> bool needs { Vx }             // gradient background
pub fn App.frame_end(a: App) -> FrameEnd needs { Vx }
pub fn App.stats(a: App) -> Stats needs { Vx }
pub fn App.destroy(mut a: App) needs { Vx }
pub fn last_error() -> str needs { Vx }

// Stage 2: meshes, texture arrays, scene draws (call uploads/destroys between frames).
pub fn App.mesh_upload(a: App, vertices: [WorldVertex], indices: [u32]) -> Result<MeshId, GpuError> needs { Vx }
pub fn App.mesh_destroy(a: App, id: MeshId) -> bool needs { Vx }
pub fn App.texarray_create(a: App, width: u32, height: u32, layers: u32, rgba: [u8])
    -> Result<TexArrayId, GpuError> needs { Vx }
pub fn App.texarray_destroy(a: App, id: TexArrayId) -> bool needs { Vx }
pub fn App.begin_scene(a: App, tex: TexArrayId, view_proj: [f32; 16], camera_pos: [f32; 3]) -> bool needs { Vx }
pub fn App.draw_mesh(a: App, id: MeshId, model: [f32; 16]) -> bool needs { Vx }
pub fn App.end_scene(a: App) -> bool needs { Vx }

// Typed vertex record + helpers.
pub fn WorldVertex.new(pos: [f32; 3], normal: [i8; 3], uv: [f32; 2], layer: u32, tint: u32) -> WorldVertex
pub fn tint_rgba(r: u8, g: u8, b: u8, a: u8) -> u32
pub fn tint_rgb(r: f32, g: f32, b: f32) -> u32
pub const TINT_WHITE: u32 = 0xFFFFFFFFu32
```

Types: `Adapter { index, flags, dedicated_vram, name }` with `is_integrated()`, `is_software()`,
`is_default()`; `Event` (`Close`, `Resize`, `KeyDown`, `KeyUp`, `MouseMove`, `MouseDown`,
`MouseUp`, `MouseWheel`, `Focus`); `FrameEnd { ok, device_removed, frame_count }`;
`Stats { adapter_name, width, height, frame_count, device_removed_count, present_tearing,
gradient, world, last_frame_cpu_ms }`; `MeshId { raw: u64 }`, `TexArrayId { raw: u64 }`;
`WorldVertex { pos, normal, pad, uv, layer, tint }`; `GpuError.CreateFailed(str)` /
`GpuError.UploadFailed(str)` (messages come from `vx_last_error()`). Constants mirror the C header
(`ADAPTER_*`, `APP_*`, `EV_*`, `KEY_REPEAT`, `KEY_ESCAPE`, `FRAME_*`, `STATS_FLAG_*`,
`TINT_WHITE`).

`app` (`app/app.blood`) is the demo exe: `voxel [--demo mesh|gradient] [--adapter N] [--w N]
[--h N] [--frames N] [--tearing] [--help]`. It prints the adapter list, opens "Voxel", polls
events, resizes the swapchain, closes on `WM_CLOSE`/ESC or after `--frames N`, refreshes the
title bar (`Voxel · <short adapter> · <fps> fps`) ~2×/s, and prints a summary (frames, elapsed,
average fps, adapter, size, demo mode, layer/mesh info, present mode, last CPU frame ms).

- **`--demo mesh` (default):** uploads a procedural 4-layer 16×16 RGBA texture array (layer 0
  grass-green 4×4 checker, layer 1 stone-grey noise with cracks, layer 2 warm amber 2×2 tiles,
  layer 3 dark slate with grid lines) and two meshes: a 5×5 platform of unit cubes (grass top,
  stone sides/bottom; 600 verts / 900 indices) and three 0.7-unit props sitting on it (two
  amber, one dark slate with a cool tint; 72 verts / 108 indices). Per frame it builds a
  45°-FOV right-handed perspective camera (`near 0.1`, `far 100`) slowly orbiting the platform
  (radius 7.8, height 5.6, eye ≈ `(5.8, 5.6, 9.6)` a few seconds in, target `(2.5, 0.9, 2.5)`,
  angular speed 0.12 rad/s), draws the platform with an identity model and the props with a
  small vertical bob (`0.08·sin(1.6t)`) to exercise the model root constants.
- **`--demo gradient`:** the original first-light fullscreen aurora gradient.
- Frame ordering: `frame_begin` → (gradient or `begin_scene` + `draw_mesh` + `end_scene`) →
  `frame_end`. Reference capture: `captures/stage2-mesh.png`.

## Shader rebuild

The shaders are compiled offline; runtime compiles 0 shaders and loads no `d3dcompiler` DLL.
To change `first_light.hlsl` or `world.hlsl`:

```powershell
pwsh -File gpu/shaders/build.ps1
# or: DXC=C:\path\to\dxc.exe pwsh -File gpu/shaders/build.ps1
```

The script finds `dxc.exe` via `DXC`, `PATH`, or `%ProgramFiles(x86)%\Windows Kits\10\bin\*\x64`,
compiles `first_light_vs`/`first_light_ps` and `world_vs`/`world_ps` (`vs_6_0`/`ps_6_0`) with
`-O3 -WX -Qstrip_debug -Qstrip_reflect`, verifies each DXBC container header, and rewrites
`gpu/native/first_light_dxil.inc` and `gpu/native/world_dxil.inc` (LF line endings, source
SHA-256 in the manifest comment). If the gradient pipeline fails at runtime the shim logs it
(with `VX_LOG=1`) and keeps rendering the cleared back buffer; `Stats.gradient` reports whether
the gradient PSO is active (`Stats.world` does the same for the world PSO).

## Known gaps / next steps

- **Uploads are create-per-mesh with a synchronous fence wait:** each `vx_mesh_upload` /
  `vx_texarray_create` allocates new DEFAULT + UPLOAD buffers, copies, executes on the graphics
  queue and blocks until the fence signals. There is no persistent ring buffer, no batched
  per-frame upload list, no suballocation, and no async upload queue; chunk-streaming meshes need
  a persistent-mapped triple-buffered upload ring and per-frame fence tracking next. Buffers do
  not grow in place (each mesh owns its exact-size buffers).
- **No MSAA, no mip/anisotropic filtering control:** 1× sample count everywhere; static
  trilinear sampler with WRAP UV / CLAMP W. CPU mips are filtered in sRGB-encoded space.
- **No per-frame CBV ring / descriptor churn:** camera and model data go through root constants
  (40 of the 64 allowed root-constant dwords across both parameters), so per-draw size is capped
  at model (64 B) + tint (16 B); larger per-object data will need a root CBV + upload ring.
  Descriptor heaps are fixed at 64 SRV slots (one per texture-array table entry), single depth
  buffer, single render target.
- **Material/shader scope:** one world PSO — single directional sun + hemisphere ambient + fill
  (no shadows, no sky/atmosphere, no fog, no translucency, no alpha test, no normals maps, no
  per-block AO/light). Normals assume rigid or uniform-scale model matrices.
- **Resource lifetime:** `mesh_destroy` / `texarray_destroy` wait for GPU idle and are rejected
  during a frame; there is no deferred-delete queue, so destroying many meshes per frame would
  stall. Mesh/texarray tables are fixed-capacity (4096 / 64) with linear free-slot scan.
- **Depth buffer** is a single D32_FLOAT target recreated on resize after waiting for GPU idle;
  no depth prepass, no reversed-Z, no depth readback.
- **Device-removed recovery:** detected and reported (`VX_FRAME_DEVICE_REMOVED`,
  `Stats.device_removed_count`); the app exits with an error instead of recreating the device,
  swapchain, depth, and resource tables. No D3D12 info-queue drain yet (debug layer behind
  `VX_D3D12_DEBUG=1`).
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
