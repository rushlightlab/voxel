# `gpu` — native D3D12 + Win32 slice (depth, meshes, texture array, sky, shadows, world PSO, 2D UI)

Blood wrapper (`gpu/abi.blood`, `gpu/gpu.blood`) over a lean C23 shim (`gpu/native/`) that owns
one Win32 window, a DXGI adapter enumerator, a D3D12 device/queue/flip-model swapchain, a
D32_FLOAT depth buffer, a fixed 2048×2048 D32_FLOAT sun shadow map, uploaded vertex/index
meshes, an sRGB `Texture2DArray` with a full mip chain, a 1024×1024 RGBA8 UI glyph/fill atlas
with a DirectWrite text engine (`vx_text.c`), relative-mouse capture, and six offline-compiled
DXIL pipelines: the original fullscreen gradient, the shadow depth-only pass, the procedural
sky, the opaque+cutout world mesh PSO, the translucent world mesh PSO (same root signature and
shaders, alpha blend `SRC_ALPHA`/`INV_SRC_ALPHA`, depth test on, depth write off), and the 2D
UI batch PSO (pixel-space quads + atlas, premultiplied alpha, depth off). The world
shader does depth test/write, linear-space sun with 3×3 PCF shadow map + hemisphere ambient,
per-vertex AO, alpha-cutout clipping, sRGB-decoded vertex tints, distance fog, exposure + ACES
tone mapping, and `Texture2DArray` sampling. No runtime shader compilation and no
`d3dcompiler` DLL.

## Layout

| Path | Role |
|---|---|
| `gpu/native/vx_gpu.h` | Public flat C ABI (structs, flags, functions). Hand-written; keep in sync with `gpu/abi.blood`. |
| `gpu/native/vx_internal.h` | Shared `VxApp` state (including `VxSceneGpu`, mesh/texarray tables, shadow map + sky state, per-frame scene CB, depth/SRV/upload objects) and Win32/D3D12 includes (not public). |
| `gpu/native/vx_win32.c` | Window class, Per-Monitor-V2 DPI awareness, WndProc → event ring, message pump, `SetWindowTextW`, relative mouse capture (hide/clip/recenter + accumulated deltas). |
| `gpu/native/vx_gpu.c` | DXGI adapter enumeration, D3D12 device/queue, swapchain/RTVs, depth/DSV, shadow map, scene constants CB, gradient/sky/shadow/world/UI root signatures + PSOs (opaque, translucent blend, 2D UI), UI atlas/vertex ring, SRV heap, upload path, mesh/texture-array tables, frame loop. |
| `gpu/native/vx_text.c` | DirectWrite text engine: 3 weights of Geist + Segoe UI / Segoe UI Symbol fallbacks, single-line shaper/measurer, grayscale glyph rasterizer with 4 horizontal subpixel bins, 1024×1024 RGBA8 shelf atlas + dirty-row tracking. |
| `gpu/native/vx_dwrite.h` | Pure-C23 DirectWrite COM vtable declarations + IIDs (needed because the SDK `dwrite*.h` headers are C++-only). |
| `gpu/native/first_light_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_first_light_vs`, `vx_dxil_first_light_ps`). |
| `gpu/native/world_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_world_vs`, `vx_dxil_world_ps`; the single PS serves both the opaque/cutout and translucent PSOs). |
| `gpu/native/sky_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_sky_vs`, `vx_dxil_sky_ps`). |
| `gpu/native/shadow_dxil.inc` | Checked-in DXIL byte array (`vx_dxil_shadow_vs`; no pixel shader). |
| `gpu/native/ui2d_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_ui2d_vs`, `vx_dxil_ui2d_ps`) for the 2D UI batch PSO. |
| `gpu/shaders/first_light.hlsl` | Full-screen triangle + animated aurora gradient, driven by root constants `b0` (time, width, height, aspect). |
| `gpu/shaders/world.hlsl` | World mesh shader: camera `b0` + model/tint `b1` root constants, `b2` scene-constants CBV, `t0` Texture2DArray SRV, `t1` shadow map SRV, `s0` trilinear + `s1` comparison sampler; `TEXFLAGS0` AO/cutout/translucent flags, sRGB tint decode, `clip(alpha - 0.5)` on cutout vertices, translucent alpha scaling. |
| `gpu/shaders/sky.hlsl` | Procedural sky: fullscreen triangle, `b0` scene-constants CBV; horizon→zenith gradient, sun-side warm scatter, sun halo + disc, below-horizon haze blend, faint night stars, exposure + ACES. |
| `gpu/shaders/shadow.hlsl` | Depth-only shadow caster VS (`b0` light view-proj + `b1` model root constants); position-only input. |
| `gpu/shaders/ui2d.hlsl` | 2D UI shader: pixel→NDC VS (`b0` = screen size), atlas sample + exact sRGB→linear vertex-color decode + premultiplied alpha output. |
| `gpu/shaders/build.ps1` | Recompiles all HLSL files with `dxc` and regenerates `first_light_dxil.inc`, `world_dxil.inc`, `sky_dxil.inc`, `shadow_dxil.inc`, `ui2d_dxil.inc`. |
| `gpu/package.blood` | FFI manifest: `symbols: ["vx_*"]`, Windows C sources/flags/libs (incl. `dwrite`), dependency on official `abi`. |
| `gpu/abi.blood` | `@repr(C)` raw records (`AdapterRaw`, `EventRaw`, `StatsRaw`, `WorldVertex`, `SceneParamsRaw`, `UiVertexRaw`) and `pub extern service Vx`. |
| `gpu/gpu.blood` | Safe Blood API: adapters, `App.create` / `create_with_flags`, events, frame loop, gradient draw, mesh/texture upload, shadow + scene draws, `SceneParams` + presets (`golden_hour`, `noon`, `overcast`), 2D UI batch (`UiVertex`, `UiBatch`, `App.ui_draw`, `App.text_size`, `App.batch_text`), relative mouse capture, stats, destroy. |

`gpu/package.blood` compiles `native/vx_win32.c` + `native/vx_gpu.c` + `native/vx_text.c` with
Clang (`-std=c23`) and links `d3d12 dxgi dxguid dwmapi user32 gdi32 dwrite`. `app` depends on
`gpu` with `allow_ffi: true` and its `main` runs `provide { …, gpu.Vx } { run() }`.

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
  `R8G8B8A8_UNORM_SRGB` texture (linearized albedo), computes lighting in linear space, blends
  distance fog toward the linear (pre-tonemap) fog/haze color, applies exposure then ACES
  filmic tone mapping, and outputs linear 0..1; the RTV encodes sRGB (no double gamma). The sky
  shader uses the same exposure + ACES and outputs linear 0..1 too. Vertex `tint` RGB is an
  **sRGB-encoded** multiplier (biome colormap bytes, or white): the PS decodes it with
  `pow(saturate(tint.rgb), 2.2)` before multiplying the linear albedo, so the product matches
  sRGB-space color multiplication. The per-draw `b1` tint is a linear multiplier (currently
  always `(1,1,1,1)`). All `SceneParams` colors are linear HDR (pre-exposure).
- **Normals / model matrix:** `model` may rotate, translate, or uniformly scale; the VS
  transforms normals by the model's upper-left 3×3 as-is (no inverse-transpose), so non-uniform
  scale is not supported for correct lighting.

## Depth buffer & shadow map

- **Main depth:** `D32_FLOAT` texture `width × height` (client/back-buffer size) in DSV heap
  slot 0, created in `init_gpu` and recreated on every `vx_app_resize` (after waiting for GPU
  idle, alongside the RTVs). The depth resource stays in `DEPTH_WRITE` state for its lifetime.
  Every frame's main render pass clears color (`{0.020, 0.026, 0.045, 1.0}`) and depth (`1.0`).
  The sky PSO and gradient PSO have depth disabled; the world PSO tests and writes depth.
- **Shadow map:** fixed `VX_SHADOW_MAP_SIZE = 2048` × 2048 `D32_FLOAT` texture (clear 1.0) in
  DSV heap slot 1 and SRV heap **slot 0** (format `R32_FLOAT` view of the depth buffer, no
  mips). Created once in `init_gpu` (not resized). Initial state `DEPTH_WRITE`; `vx_shadow_begin`
  transitions it to `DEPTH_WRITE` if needed, clears it, and renders casters with the shadow PSO
  (`vx_shadow_draw_mesh`); `vx_shadow_end` transitions it to `PIXEL_SHADER_RESOURCE` so the
  world PSO samples it (`t1`). If no shadow pass completes in a frame, `vx_scene_begin` forces
  `shadow_strength = 0` for that frame, so the sun is simply unshadowed.

## World vertex format (`VxWorldVertex`, 32 bytes, align 4)

| Offset | Field | Type | Input semantic / format | Notes |
|---|---|---|---|---|
| 0 | `pos` | `f32[3]` | `POSITION` `R32G32B32_FLOAT` | world-space position |
| 12 | `normal` | `i8[3]` | `NORMAL` `R8G8B8A8_SNORM` | signed bytes `-127..127` (x, y, z); byte 3 shares `flags` (`NORMAL.w` ignored) |
| 15 | `flags` | `u8` | `TEXFLAGS0` `R8_UINT` | bits 0..1 = AO level (0 darkest .. 3 unoccluded), bit 2 (`0x04`) = alpha cutout, bit 3 (`0x08`) = translucent, bits 4..7 = 0 |
| 16 | `uv` | `f32[2]` | `TEXCOORD0` `R32G32_FLOAT` | sampled with wrap, trilinear |
| 24 | `layer` | `u32` | `TEXLAYER0` `R32_UINT` | `Texture2DArray` slice index (0-based) |
| 28 | `tint` | `u32` | `COLOR0` `R8G8B8A8_UNORM` | RGBA8 multiplier: R = bits 0..7, G 8..15, B 16..23, A 24..31; RGB is sRGB-encoded (white = `0xFFFFFFFF`) |

The `TEXFLAGS0` input element overlaps byte 3 of `NORMAL` at offset 15 (D3D12 allows overlapping
input elements; both read the same byte). `WorldVertex` in `gpu/abi.blood` mirrors this
byte-for-byte (`@repr(C)`) and adds `WorldVertex.new(pos, normal, uv, layer, tint)` (flags =
`VERTEX_AO_MAX`, full-bright opaque), `WorldVertex.with_flags(...)`, `gpu.TINT_WHITE`,
`gpu.tint_rgba` (raw bytes) and `gpu.tint_rgb` (linear 0..1 multipliers encoded to sRGB bytes)
helpers. Vertex flag constants: `VERTEX_AO_MASK = 3`, `VERTEX_AO_MAX = 3`, `VERTEX_CUTOUT = 4`,
`VERTEX_TRANSLUCENT = 8`. Indices are `uint32` (`DXGI_FORMAT_R32_UINT`, triangle list).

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
  `FirstArraySlice = 0`, `ArraySize = layers`) in the app's shader-visible CBV/SRV/UAV heap.
  The heap has **65 slots**: slot 0 is the fixed shadow-map SRV (`VX_SRV_SHADOW_SLOT`), and
  texture-array table slot `i` (0..63) uses SRV slot `1 + i` (`VX_SRV_TEXARRAY_BASE`).
- **Sampler:** static sampler `s0` in the world root signature — `MIN_MAG_MIP_LINEAR`
  (trilinear), `AddressU/V = WRAP`, `AddressW = CLAMP`, `ComparisonFunc = NEVER`, `MinLOD = 0`,
  `MaxLOD = FLT_MAX`, pixel visibility.

## Scene constants (`VxSceneGpu` / `SceneParams`)

Per-frame look parameters travel in one 256-byte `VxSceneGpu` struct written to a mapped
UPLOAD-heap constant buffer (3 slots of 256 B, one per back buffer; `vx_frame_begin` already
waited on that slot's fence, so overwriting it is safe). It is bound as a **root CBV**: `b2` in
the world root signature and `b0` in the sky root signature. Layout (float4-aligned, matches
the HLSL cbuffers byte-for-byte):

| Offset | Field | HLSL | Meaning |
|---|---|---|---|
| 0 | `light_view_proj[16]` | `float4x4` | sun orthographic world → light clip (D3D z 0..1) |
| 64 | `inv_view_proj[16]` | `float4x4` | inverse camera view-proj, computed in C (Gauss-Jordan) for sky rays |
| 128 | `camera_pos[4]` | `float4` | xyz = eye position (world) |
| 144 | `sun_dir[4]` | `float4` | xyz = unit vector **toward** the sun |
| 160 | `sun_color[4]` | `float4` | rgb = linear sun radiance (color × intensity) |
| 176 | `sky_zenith[4]` | `float4` | rgb = linear zenith radiance |
| 192 | `sky_horizon[4]` | `float4` | rgb = linear horizon radiance |
| 208 | `ground_color[4]` | `float4` | rgb = linear ground-bounce ambient |
| 224 | `fog[4]` | `float4` | rgb = linear fog/haze color (pre-tonemap), w = fog start (blocks) |
| 240 | `params[4]` | `float4` | x = exposure, y = ambient_strength, z = shadow_strength, w = fog end |

The ABI record `VxSceneParams` (232 B) is the caller-facing input: `view_proj[16]`,
`camera_pos[3]`, `sun_dir[3]`, `sun_color[3]`, `sky_zenith[3]`, `sky_horizon[3]`,
`ground_color[3]`, `fog_color[3]`, `fog_start`, `fog_end`, `exposure`, `ambient_strength`,
`shadow_strength`, `light_view_proj[16]`. `vx_scene_begin` copies it into the CB slot and fixes
up `inv_view_proj` and `shadow_strength` (0 when no shadow pass ran this frame).

## Shadow pass (`shadow.hlsl`)

- Root signature: `b0` root constants, 16 dwords = `light_view_proj`; `b1` root constants, 16
  dwords = `model`; flag `ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT`; no samplers, no descriptors.
- PSO: VS only (`shadow_vs`), **no pixel shader**, no render targets (`NumRenderTargets = 0`),
  DSV `D32_FLOAT`; input layout = `POSITION` only (`R32G32B32_FLOAT` at offset 0 of
  `VxWorldVertex`); rasterizer solid, `CULL_NONE` (single-sided leaf/plant quads still cast),
  `DepthClipEnable = TRUE`; depth enable, write all, `LESS`.
- `vx_shadow_begin` clears the shadow map to 1.0, binds it as DSV-only (viewport/scissor
  2048×2048) and sets `b0`; `vx_shadow_draw_mesh` sets `b1` + VB/IB and draws;
  `vx_shadow_end` transitions the map `DEPTH_WRITE → PIXEL_SHADER_RESOURCE`. The shadow pass
  must run before the main pass (`vx_shadow_begin` rejects a started main pass; `ensure_pass`
  auto-closes a left-open shadow pass).
- Light matrix (computed in Blood, `app`): orthographic half-extent = `radius*16*1.25` around
  the pivot (+4 Y), light eye 260 blocks toward the sun, near 1 / far 520, up `+Y`.

## Sky pass (`sky.hlsl`)

- Root signature: one root CBV `b0` (the scene constants), no samplers/descriptors, no input
  layout; fullscreen triangle from `SV_VertexID`. PSO: depth test off, depth write zero,
  `CULL_NONE`, `DepthClipEnable = FALSE`, RTV `B8G8R8A8_UNORM_SRGB`, DSV `D32_FLOAT`.
- The VS passes NDC; the PS reconstructs the world view ray with `inv_view_proj` + camera
  position, then shades: horizon→zenith gradient (`pow(saturate(dir.y), 0.32)`), blend below the
  horizon into the fog/haze color, sun-azimuth warm scatter along the horizon band, broad halo
  + tight core + soft sun disc, faint hash stars gated to `sun_dir.y < ~0`, then exposure + ACES.
- `vx_scene_begin` draws the sky first in the main pass (depth off), so it sits behind the world
  and the old dark clear color no longer shows. If the sky PSO failed to create, the clear color
  stays visible (`Stats.sky = false`).

## World PSO / root signature (`world.hlsl`)

- Parameter 0: root constants `b0`, **20 dwords**: `float4x4 view_proj` (columns) + `float4
  camera` (`xyz` = world-space eye position, `w` = reserved/time).
- Parameter 1: root constants `b1`, **20 dwords**: `float4x4 model` (columns) + `float4 tint`
  (per-draw linear RGBA, currently always `(1,1,1,1)` from the shim, multiplied with the vertex
  tint).
- Parameter 2: root CBV `b2` (pixel visibility) — `VxSceneGpu` scene constants.
- Parameter 3: descriptor table with **1 SRV** (`t0`), pixel visibility — the active texture
  array (heap slot `1 + i`).
- Parameter 4: descriptor table with **1 SRV** (`t1`), pixel visibility — the shadow map (heap
  slot 0). Two separate 1-SRV tables because the slots are not adjacent.
- Static sampler `s0` (pixel visibility): albedo trilinear, wrap UV, clamp W, as above.
- Static sampler `s1` (pixel visibility): shadow comparison — `COMPARISON_MIN_MAG_MIP_LINEAR`,
  address `BORDER`, `ComparisonFunc = LESS_EQUAL`, border `OPAQUE_WHITE` (taps outside the map
  compare 1.0 and return lit), `MinLOD = MaxLOD = 0`.
- Flags: `ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT`. Root signature cost: 20 + 20 + 2 + 1 + 1 = 44
  DWORDs (≤ 64).
- Shading: `tex = Texture2DArray.Sample(uv, layer)`; if `(flags & 0x04)` (cutout) then
  `clip(tex.a - 0.5)`; `albedo = tex.rgb * pow(saturate(vertex tint.rgb), 2.2) * draw tint`;
  `ndl = saturate(dot(N, sun_dir))`; shadow = 3×3 PCF (`SampleCmpLevelZero` at ±1 texel around
  the light-space lookup, normal-offset lookup + constant/slope depth bias), outside-frustum =
  1.0, `vis = lerp(1, shadow, shadow_strength)`; `sun = sun_color * ndl * vis`;
  `ambient = lerp(ground_color, lerp(sky_horizon, sky_zenith, 0.85), N.y*0.5+0.5) *
  ambient_strength`; `ao = lerp(0.55, 1.0, (flags & 3) / 3.0)`; `color = albedo * (sun +
  ambient) * ao`; distance fog toward linear `fog_color` by smoothstepped
  `(length(world_pos - camera_pos) - fog_start) / (fog_end - fog_start)`; `color =
  ACES_Narkowicz(color * exposure)`. Output alpha is `tex.a`, or `saturate(tex.a) * 0.72` when
  `(flags & 0x08)` (translucent). Output linear 0..1.
- Rasterizer: solid fill, back-face cull, CCW front (`FrontCounterClockwise = TRUE`), depth clip
  on. Depth/stencil: depth enable, write all, `LESS`, stencil off. Blend off, `SampleDesc(1, 0)`,
  RTV `B8G8R8A8_UNORM_SRGB`, DSV `D32_FLOAT`.
- **Translucent world PSO** (`world_blend_pso`, same root signature/input layout/shaders):
  blend enabled with `SrcBlend = SRC_ALPHA`, `DestBlend = INV_SRC_ALPHA`,
  `SrcBlendAlpha = ONE`, `DestBlendAlpha = INV_SRC_ALPHA`, `BlendOp/BlendOpAlpha = ADD`; depth
  test still `LESS` but `DepthWriteMask = ZERO`; back-face cull/CCW front unchanged. Cutout
  vertices are not used in this pass, so the PS's `clip` branch is skipped for translucent
  vertices (water/ice/glass blend by alpha instead). `vx_draw_mesh_blend` selects this PSO
  (falling back to the opaque PSO if blend creation failed; `Stats.world_blend` reports it).
  The mesher routes translucent blocks (names containing water/ice/glass/pane/slime/honey) into
  a second per-chunk mesh buffer with the `VERTEX_TRANSLUCENT` flag and full-bright AO.

## Render pass ordering

`vx_frame_begin` only opens the command list. The main render pass starts lazily on the first
main-pass call of the frame (`vx_frame_draw`, `vx_scene_begin`, or `vx_frame_end` if nothing was
drawn): transition the back buffer `PRESENT → RENDER_TARGET`, clear color + depth,
`OMSetRenderTargets` with the RTV + DSV, set viewport/scissor. Draws in the same frame reuse it,
so nothing is cleared over the world. `vx_frame_end` transitions `RENDER_TARGET → PRESENT`
before closing/executing.

Supported frame shapes:

- **gradient only:** `frame_begin` → `draw(time)` → `frame_end`.
- **sky + world, with shadows (world mode / demo mesh):** `frame_begin` →
  `shadow_begin(light_vp)` → `shadow_draw_mesh`* (opaque + translucent casters) →
  `shadow_end` → `begin_scene(tex, params)` (main pass clear → sky fullscreen triangle → bind
  world PSO/CBV/SRVs) → `draw_mesh`* (opaque + cutout, any order) → `draw_mesh_blend`*
  (translucent, sorted back-to-front by the caller) → `end_scene` → `frame_end`.
  In world mode the app sorts translucent chunk meshes back-to-front by chunk-center distance
  to the camera each frame (per-chunk granularity); the shadow pass runs first.
- **sky + world without shadows:** skip the shadow calls; `shadow_strength` is forced to 0.
- **gradient + world:** `draw(time)` then `begin_scene` still works, but the sky pass in
  `begin_scene` overwrites the gradient background (sky is the background now).
- **sky + world + 2D UI (world mode):** the world frame above, then `vx_ui_draw(handle, verts,
  n)` after `vx_scene_end` and before `vx_frame_end`. `vx_ui_draw` reuses the open main render
  pass (starts it if nothing was drawn), so the UI is alpha-blended on top of the world with no
  clear in between.

## 2D UI pipeline (`ui2d.hlsl`, `vx_text.c`)

The UI is one flat vertex batch drawn in a single call, plus a CPU-side text emitter that
writes glyph quads into the same batch.

- **Vertex (`VxUiVertex`, 20 B, align 4):** `x, y` f32×2 pixel coordinates (origin top-left,
  +y down) → `POSITION R32G32_FLOAT` @0; `u, v` f32×2 atlas uv → `TEXCOORD0 R32G32_FLOAT` @8;
  `rgba` u32 → `COLOR0 R8G8B8A8_UNORM` @16 (R bits 0..7, A bits 24..31; RGB is sRGB-encoded,
  A is linear coverage). Quads are 4 consecutive vertices in order TL, TR, BR, BL; the shim owns
  a shared index buffer with the pattern `0,1,2, 0,2,3` repeated for up to
  `VX_MAX_UI_VERTICES / 4` quads. A triangle is emitted as a quad slot with its 4th vertex
  duplicated from the 3rd (degenerate second triangle). Paint order = vertex order.
- **Draw call:** `vx_ui_draw(handle, verts, n)` copies the batch into the current back
  buffer's slot of a mapped UPLOAD vertex ring (`3 × 16384 × 20 B`), copies any dirty atlas rows
  (see below), binds the UI PSO/root signature, SRV heap + UI atlas descriptor, root constants
  `b0 = (screen_w, screen_h, 0, 0)`, the full-client viewport/scissor, and issues
  `DrawIndexedInstanced((n/4)*6, 1, 0, 0, 0)`. `n` must be a non-zero multiple of 4 and
  ≤ `VX_MAX_UI_VERTICES` (16384). There is **no scissor/clipping per quad** — callers keep
  geometry on screen.
- **Root signature / PSO:** param 0 = root constants `b0` (4 dwords: screen size); param 1 =
  descriptor table with one SRV (`t0`, pixel visibility); static sampler `s0` (linear, clamp,
  pixel visibility). Blend: `SrcBlend = ONE`, `DestBlend = INV_SRC_ALPHA`, `SrcBlendAlpha = ONE`,
  `DestBlendAlpha = INV_SRC_ALPHA` (the PS outputs premultiplied alpha). Depth test/write off,
  `CULL_NONE`, `DepthClipEnable = FALSE`, RTV `B8G8R8A8_UNORM_SRGB`, DSV format `D32_FLOAT`
  (unused). Root signature cost 4 + 1 = 5 DWORDs.
- **Shader color:** the PS samples the atlas (`RGBA8 UNORM`: white RGB, coverage in A), decodes
  the vertex RGB with the exact sRGB→linear curve, multiplies by `color.a * atlas.a`, and
  returns `(linear_rgb * a, a)`; the sRGB RTV re-encodes, so token bytes like `#141414` appear
  exactly as designed.
- **Atlas:** one `1024×1024` `R8G8B8A8_UNORM` texture (`VX_UI_ATLAS_DIM`), heap DEFAULT,
  initial state `PIXEL_SHADER_RESOURCE`, SRV in the fixed heap slot `VX_SRV_UI_SLOT = 65`
  (heap cap is now 66). Texel `(0,0)` is opaque white `(255,255,255,255)` and is what solid
  fills sample (`uv = 0.5/1024 = UI_WHITE_UV`). A mapped 4 MB UPLOAD buffer mirrors the atlas
  on the CPU; glyph rasterization only writes the alpha byte, so RGB stays white everywhere.
  Dirty row range `[y0, y1)` is tracked (`vx_text_take_dirty`); `vx_ui_draw` transitions the
  atlas `PIXEL_SHADER_RESOURCE → COPY_DEST`, copies those full-width rows from the UPLOAD
  mirror, and transitions back.
- **Text pipeline (`vx_text.c`):** per app one `IDWriteFactory3` (shared) + system font
  collection. Faces: weights 400/500/600 of `Geist` (fallbacks `Segoe UI Variable Text`,
  `Segoe UI`), matching weights of `Segoe UI` (fallback) and `Segoe UI Symbol` (symbols such as
  `▾` U+25BE and `⋯` U+22EF). Per code point the primary face is used if
  `IDWriteFont::HasCharacter` is true, else the matching fallback / symbol face. Advances come
  from `GetDesignGlyphMetrics` scaled by `size_px / designUnitsPerEm` (1:1 logical pixels, no
  96/72 scaling, no kerning pairs). Glyphs are rasterized with
  `IDWriteFactory3::CreateGlyphRunAnalysis` (`NATURAL_SYMMETRIC`, `GRID_FIT_MODE_ENABLED`,
  `GRAYSCALE`, `CreateAlphaTexture(ALIASED_1x1)`) with 4 horizontal subpixel bins
  (`baselineX = subbin * 0.25`, integer baseline y) into a 4-vertex quad per glyph, shelf-packed
  into the atlas and cached by `(face, em_q4, glyph id, subbin)` (8192-entry open-addressed
  table). `vx_text_measure` returns `round(width*64) | round(height*64) << 32` (line height =
  ascent + descent); `y` in `vx_text_emit` is the top of that line box. One call emits up to
  `cap/4` glyphs (Blood's `App.batch_text` uses a 64-glyph scratch buffer).
- **Input / relative mouse capture:** `vx_set_mouse_capture(handle, on)` (Win32:
  `ShowCursor(FALSE)`, `SetCapture`, `ClipCursor` to the client rect, `SetCursorPos` to the
  client center, `WM_SETCURSOR → NULL`). While captured, `WM_MOUSEMOVE` accumulates the offset
  from the client center into `cap_dx/cap_dy`, recenters the cursor and suppresses absolute
  `VX_EV_MOUSE_MOVE` events; `vx_mouse_delta(handle, out2)` reads + clears the accumulated
  `(dx, dy)` in pixels. `vx_set_mouse_capture(handle, false)` (or focus loss / window destroy)
  releases clip + capture, shows the cursor again and restores it to the client center.
- **Stats:** `VX_STATS_FLAG_UI = 0x20` (`Stats.ui`) is set when the UI PSO + atlas + text engine
  initialized. If UI PSO/resource creation fails the app still runs and `vx_ui_draw` returns
  false with an error; `vx_text_emit`/`vx_text_measure` return 0.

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
| `u64 vx_frame_end(u64 h)` | Auto-closes a left-open shadow pass, starts an empty pass if nothing was drawn, transitions the back buffer to `PRESENT`, closes, `ExecuteCommandLists`, fence `Signal`, `Present(sync_interval, flags)`. Returns packed bits: bit 0 `VX_FRAME_OK`, bit 1 `VX_FRAME_DEVICE_REMOVED`, bits 32..63 presented frame count. |
| `bool vx_shadow_begin(u64 h, const f32 *light_view_proj16)` | Starts the depth-only shadow pass: must run after `frame_begin` and before the main pass; transitions the 2048² shadow map to `DEPTH_WRITE`, clears to 1.0, binds shadow PSO/root sig + light view-proj root constants, sets 2048² viewport/scissor. |
| `bool vx_shadow_draw_mesh(u64 h, u64 mesh_id, const f32 *model16)` | Inside the shadow pass: sets the model root constants and draws the mesh's indices with the position-only shadow VS. |
| `bool vx_shadow_end(u64 h)` | Ends the shadow pass: transitions the shadow map to `PIXEL_SHADER_RESOURCE`, marks this frame's shadow map valid for `vx_scene_begin`. |
| `bool vx_scene_begin(u64 h, u64 tex_id, const VxSceneParams *params)` | Starts the main render pass if needed (clear color + depth), fills the per-frame scene CB slot, draws the sky fullscreen triangle (depth off, `Stats.sky`), then binds the world PSO/root signature, SRV heap, camera root constants, scene CBV, texture-array SRV table, shadow-map SRV table, triangle-list topology, depth test/write. Returns false on invalid/stale `tex_id`, null params, or a missing world PSO. |
| `bool vx_draw_mesh(u64 h, u64 mesh_id, const f32 *model16)` | Inside a scene: sets the opaque/cutout world PSO, model root constants (model matrix + white tint), binds the mesh's VB/IB, issues `DrawIndexedInstanced`. |
| `bool vx_draw_mesh_blend(u64 h, u64 mesh_id, const f32 *model16)` | Inside a scene: same as `vx_draw_mesh` but binds the translucent world blend PSO (alpha blend, depth write off; falls back to the opaque PSO if blend creation failed). Call after opaque draws, sorted back-to-front. |
| `bool vx_scene_end(u64 h)` | Ends the active scene (false if none was active). |
| `u64 vx_mesh_upload(u64 h, const VxWorldVertex *verts, size_t vertex_count, const u32 *indices, size_t index_count)` | Copies into DEFAULT-heap VB/IB via UPLOAD-heap staging + fence wait (VB left in `VERTEX_AND_CONSTANT_BUFFER`, IB in `INDEX_BUFFER`). `vertex_count > 0`, `index_count > 0` and a multiple of 3, every index `< vertex_count`. Must be called between frames. Returns a non-zero id (slot in low 16 bits, 16-bit generation above) or 0 (error set). Table capacity: `VX_MAX_MESHES = 4096`. |
| `bool vx_mesh_destroy(u64 h, u64 mesh_id)` | Waits GPU idle, releases VB/IB, invalidates the id (generation bump on next reuse). Between frames only. |
| `u64 vx_texarray_create(u64 h, u32 width, u32 height, u32 layers, const u8 *rgba, size_t rgba_len)` | Creates the sRGB `Texture2DArray` + CPU mip chain + SRV (see above). `1 <= width,height <= 16384`, `1 <= layers <= 2048`, `rgba_len == width*height*4*layers`. Between frames only. Returns a non-zero id or 0. Table capacity: `VX_MAX_TEXARRAYS = 64` (also the SRV slot index). |
| `bool vx_texarray_destroy(u64 h, u64 tex_id)` | Waits GPU idle, releases the texture (its SRV slot becomes reusable). Between frames only. |
| `bool vx_ui_draw(u64 h, const VxUiVertex *verts, size_t count)` | Draws one 2D UI batch on top of the current frame (non-zero multiple of 4, ≤ 16384): copies verts to the per-back-buffer UPLOAD ring, uploads dirty atlas rows, binds the UI PSO and draws in vertex order. Starts the render pass if nothing was drawn yet. Call between `vx_frame_begin` and `vx_frame_end`, after `vx_scene_end` when a scene was drawn. |
| `u32 vx_text_emit(u64 h, f32 x, f32 y, const char *text, f32 size_px, u32 weight, u32 rgba, VxUiVertex *out, u32 cap)` | Shapes + rasterizes one line (top-left `(x, y)`, weights 400/500/600) and writes 4 vertices per visible glyph into `out` (up to `cap/4` glyphs). New glyphs are rasterized into the atlas and uploaded at the next `vx_ui_draw`. Returns vertices written. |
| `u64 vx_text_measure(u64 h, const char *text, f32 size_px, u32 weight)` | Returns `round(width*64) | round(height*64) << 32` (width and ascent+descent line height in 1/64 px). |
| `bool vx_set_mouse_capture(u64 h, bool on)` | Enables/disables relative mouse mode (cursor hidden/clipped/recentered; movement accumulates into `vx_mouse_delta`). Focus loss releases capture. |
| `bool vx_mouse_delta(u64 h, f32 *out2)` | Reads and clears the accumulated relative mouse delta `(dx, dy)` in pixels. |
| `bool vx_stats(u64 h, VxStats *out)` | Adapter in use, size, frame count, device-removed count, present mode, flags (incl. `VX_STATS_FLAG_UI = 0x20`), last frame CPU ms. |
| `void vx_app_destroy(u64 h)` | Waits GPU idle (unless device removed), destroys window, releases every resource (meshes, texture arrays, depth, heaps, pipelines). Idempotent. |
| `const char *vx_last_error(void)` | Static last-error string. |

### Structs (size/alignment checked by `_Static_assert` and matching `@repr(C)` records)

| Struct | Layout |
|---|---|
| `VxAdapterInfo` (144 B, align 8) | `index: u32`, `flags: u32`, `dedicated_vram: u64`, `name: [u8; 128]` at offset 16. Flags: `INTEGRATED=1`, `SOFTWARE=2`, `DEFAULT=4`. Integrated is inferred from `DedicatedVideoMemory <= 1 GiB && SharedSystemMemory > DedicatedVideoMemory`; software covers `DXGI_ADAPTER_FLAG_SOFTWARE` and vendor `0x1414` device `0x008C`. |
| `VxEvent` (32 B, align 4) | `kind`, `flags`, `a`, `b`, `x`, `y`, `w`, `h`. Kinds: `CLOSE=1`, `RESIZE=2`, `KEY_DOWN=3`, `KEY_UP=4`, `MOUSE_MOVE=5`, `MOUSE_DOWN=6`, `MOUSE_UP=7`, `FOCUS=8`, `MOUSE_WHEEL=9`. Key flags bit 0 = repeat. Mouse button `a`: 1 left, 2 right, 3 middle. |
| `VxStats` (160 B, align 4) | `adapter_name[128]`, `width`, `height`, `frame_count`, `device_removed_count`, `present_mode` (0 vsync, 1 tearing), `flags` (bit 0 `VX_STATS_FLAG_GRADIENT`, bit 1 `VX_STATS_FLAG_WORLD`, bit 2 `VX_STATS_FLAG_SKY`, bit 3 `VX_STATS_FLAG_SHADOWS`, bit 4 `VX_STATS_FLAG_WORLD_BLEND` = translucent world blend PSO active, bit 5 `VX_STATS_FLAG_UI` = 2D UI PSO + atlas active), `last_frame_cpu_ms: f32`, `last_frame_gpu_ms: f32` (reserved 0). |
| `VxUiVertex` (20 B, align 4) | `x, y: f32` @0, `u, v: f32` @8, `rgba: u32` @16 (R low byte, A high byte; RGB sRGB-encoded, A linear). See the UI section above. |
| `VxWorldVertex` (32 B, align 4) | `pos: f32[3]` @0, `normal: i8[3]` @12, `flags: u8` @15, `uv: f32[2]` @16, `layer: u32` @24, `tint: u32` @28. See the vertex format table above. |
| `VxSceneParams` (232 B, align 4) | `view_proj[16]` @0, `camera_pos[3]` @64, `sun_dir[3]` @76, `sun_color[3]` @88, `sky_zenith[3]` @100, `sky_horizon[3]` @112, `ground_color[3]` @124, `fog_color[3]` @136, `fog_start` @148, `fog_end` @152, `exposure` @156, `ambient_strength` @160, `shadow_strength` @164, `light_view_proj[16]` @168. Linear HDR RGB colors; column-major matrices. |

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
- **Pipelines:** gradient, world, sky, shadow, and 2D UI PSOs are created at startup (plus the
  shadow map resource, the mapped 3×256 B scene constant buffer, and the UI atlas + mapped
  vertex ring + shared quad index buffer + DirectWrite text engine). If the gradient pipeline
  fails the app keeps a clear-only fallback (`Stats.gradient = false`); if the world pipeline
  fails the app still runs (`Stats.world = false`, `vx_scene_begin` fails with an error); a
  failed sky, shadow, or UI pipeline degrades to the clear background / unshadowed sun / no UI
  (`Stats.sky`, `Stats.shadows`, `Stats.ui`; `vx_ui_draw` fails with an error).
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
// Shadow pass (depth-only sun map; call between frame_begin and begin_scene).
pub fn App.shadow_begin(a: App, light_view_proj: [f32; 16]) -> bool needs { Vx }
pub fn App.shadow_draw_mesh(a: App, id: MeshId, model: [f32; 16]) -> bool needs { Vx }
pub fn App.shadow_end(a: App) -> bool needs { Vx }
// Main pass: sky (fullscreen, depth off) then world meshes.
pub fn App.begin_scene(a: App, tex: TexArrayId, params: SceneParams) -> bool needs { Vx }
pub fn App.draw_mesh(a: App, id: MeshId, model: [f32; 16]) -> bool needs { Vx }
pub fn App.draw_mesh_blend(a: App, id: MeshId, model: [f32; 16]) -> bool needs { Vx }
pub fn App.end_scene(a: App) -> bool needs { Vx }

// Stage 3: 2D UI batch, DirectWrite text, relative mouse capture.
@derive(Eq, Show, Copy)
pub struct UiVertex { x: f32, y: f32, u: f32, v: f32, rgba: u32 }       // 20 B, mirrors VxUiVertex
pub fn UiVertex.new(x, y, u, v, rgba: u32) -> UiVertex
pub struct UiBatch { verts: Vec<UiVertex> }
pub fn UiBatch.new() -> UiBatch
pub fn UiBatch.clear(mut b: UiBatch)
pub fn UiBatch.quad(mut b, x, y, w, h, u0, v0, u1, v1, rgba: u32)    // 4 verts TL,TR,BR,BL
pub fn UiBatch.rect(mut b, x, y, w, h, rgba: u32)                     // white texel
pub fn UiBatch.tri(mut b, ax, ay, bx, by, cx, cy, rgba: u32)          // 4-vert quad slot (4th = 3rd)
pub fn App.ui_draw(a: App, batch: UiBatch) -> bool needs { Vx }       // one draw call, on top
pub fn App.text_size(a: App, text: str, size_px: f32, weight: u32) -> (f32, f32) needs { std.mem.Arena, Vx }
pub fn App.batch_text(a: App, mut batch: UiBatch, x, y, text: str, size_px: f32, weight: u32, rgba: u32)
    needs { std.mem.Arena, Vx }                                       // up to 64 glyphs / call
pub fn App.set_mouse_capture(a: App, on: bool) -> bool needs { Vx }
pub fn App.mouse_delta(a: App) -> (f32, f32) needs { Vx }             // reads + clears (dx, dy)
pub const UI_MAX_VERTICES: u32 = 16384u32
pub const UI_ATLAS_DIM: u32 = 1024u32
pub const UI_WHITE_UV: f32 = 0.00048828125f32
pub const TEXT_REGULAR: u32 = 400u32
pub const TEXT_MEDIUM: u32 = 500u32
pub const TEXT_SEMIBOLD: u32 = 600u32
pub const MOUSE_LEFT: u8 = 1u8
pub const MOUSE_RIGHT: u8 = 2u8
pub const MOUSE_MIDDLE: u8 = 3u8

// Scene look record + presets (pass radius * 16 as scene_radius).
pub struct SceneParams {
    view_proj: [f32; 16], camera_pos: [f32; 3], sun_dir: [f32; 3], sun_color: [f32; 3],
    sky_zenith: [f32; 3], sky_horizon: [f32; 3], ground_color: [f32; 3], fog_color: [f32; 3],
    fog_start: f32, fog_end: f32, exposure: f32, ambient_strength: f32, shadow_strength: f32,
    light_view_proj: [f32; 16],
}
pub fn SceneParams.golden_hour(view_proj, camera_pos, light_view_proj, scene_radius: f32) -> SceneParams
pub fn SceneParams.noon(view_proj, camera_pos, light_view_proj, scene_radius: f32) -> SceneParams
pub fn SceneParams.overcast(view_proj, camera_pos, light_view_proj, scene_radius: f32) -> SceneParams
pub fn golden_hour_sun_dir() -> [f32; 3]  // elevation ~28°, toward +X / -Z (front-right)
pub fn noon_sun_dir() -> [f32; 3]         // elevation ~57°
pub fn overcast_sun_dir() -> [f32; 3]     // high, diffuse

// Typed vertex record + helpers.
pub fn WorldVertex.new(pos: [f32; 3], normal: [i8; 3], uv: [f32; 2], layer: u32, tint: u32) -> WorldVertex
pub fn WorldVertex.with_flags(pos: [f32; 3], normal: [i8; 3], flags: u8, uv: [f32; 2], layer: u32, tint: u32) -> WorldVertex
pub fn tint_rgba(r: u8, g: u8, b: u8, a: u8) -> u32     // raw bytes
pub fn tint_rgb(r: f32, g: f32, b: f32) -> u32          // linear 0..1 -> sRGB bytes
pub const TINT_WHITE: u32 = 0xFFFFFFFFu32
pub const VERTEX_AO_MASK: u8 = 3u8
pub const VERTEX_AO_MAX: u8 = 3u8
pub const VERTEX_CUTOUT: u8 = 4u8
pub const VERTEX_TRANSLUCENT: u8 = 8u8
```

Presets: `golden_hour` (warm sun `(3.10, 2.15, 1.35)` at ~28°, zenith `(0.14, 0.32, 0.70)`,
horizon `(1.30, 0.78, 0.38)`, ground bounce `(0.46, 0.37, 0.28)`, fog `(1.16, 0.68, 0.32)` from
`0.65×` to `1.55×` the scene radius, exposure `0.56`, ambient `1.0`, shadow strength `1.0`);
`noon` (high neutral-warm sun, pale blue sky, exposure `0.50`); `overcast` (cool grey sky,
dim diffuse sun, shadow strength `0.55`, ambient `1.15`, exposure `0.58`). All colors are
linear HDR (pre-exposure).

Types: `Adapter { index, flags, dedicated_vram, name }` with `is_integrated()`, `is_software()`,
`is_default()`; `Event` (`Close`, `Resize`, `KeyDown`, `KeyUp`, `MouseMove`, `MouseDown`,
`MouseUp`, `MouseWheel`, `Focus`); `FrameEnd { ok, device_removed, frame_count }`;
`Stats { adapter_name, width, height, frame_count, device_removed_count, present_tearing,
gradient, world, sky, shadows, world_blend, ui, last_frame_cpu_ms }`; `MeshId { raw: u64 }`,
`TexArrayId { raw: u64 }`; `WorldVertex { pos, normal, pad, uv, layer, tint }`;
`SceneParams`; `GpuError.CreateFailed(str)` / `GpuError.UploadFailed(str)` (messages come from
`vx_last_error()`). Constants mirror the C header (`ADAPTER_*`, `APP_*`, `EV_*`, `KEY_REPEAT`,
`KEY_ESCAPE`, `FRAME_*`, `STATS_FLAG_GRADIENT/WORLD/SKY/SHADOWS/WORLD_BLEND/UI`,
`SHADOW_MAP_SIZE = 2048`, `TINT_WHITE`, `UI_MAX_VERTICES`, `UI_ATLAS_DIM`, `UI_WHITE_UV`,
`TEXT_REGULAR/MEDIUM/SEMIBOLD`, `MOUSE_LEFT/RIGHT/MIDDLE`, `TEXT_CALL_MAX_GLYPHS`).

`app` (`app/app.blood`) is the demo exe: `voxel [--demo mesh|gradient] [--adapter N] [--w N]
[--h N] [--frames N] [--tearing] [--help]`. It prints the adapter list, opens "Voxel", polls
events, resizes the swapchain, closes on `WM_CLOSE`/ESC or after `--frames N`, refreshes the
title bar (`Voxel · <short adapter> · <fps> fps`) ~2×/s, and prints a summary (frames, elapsed,
average fps, adapter, size, demo mode, layer/mesh info, present mode, last CPU frame ms).

- **World mode (`--world DIR`):** loads chunks around the player/spawn pivot, builds
  `mcdata.Tints.from_pack(pack)` once and meshes chunks in parallel with
  `std.tasks.par_map` (`TintLookup.from_tints` precomputed biome colors; `ChunkSet`,
  `MeshTable` and `TintLookup` captured as cheap `view`s), then uploads opaque+cutout meshes
  and (when present) separate translucent meshes. From M5 on, world mode also renders the
  **Quick mode UI shell** (`app/quick_mode.blood`, `app/ui.blood`, `app/theme.blood`): a 48px
  top bar (mark, "Voxel", world chip, look preset chip, Quick/Studio, amber Render 4K, ⋯),
  two quiet canvas chips, the 1:1 frame guide with dimmed surroundings + gallery hairline +
  credits/logo placeholders, the centered bottom dock (recipe, Light slider, filter, aspect,
  + Effect, Logo) and a 28px status bar (adapter, client size, measured fps, "Auto quality:
  High"). The camera is a static Golden Hour orbit at start (azimuth 0.72 rad, elevation 38°,
  distance 40 blocks) driven by `QuickState`: RMB drag orbits (`vx_set_mouse_capture` +
  `App.mouse_delta`, elevation clamped −5°..85°), the wheel zooms 12..120 blocks, the Light
  slider drags time 0..24h (continuous warm-dawn → white-noon → blue-night rig), and clicks
  cycle looks (Golden Hour → Clean Daylight → Blue Hour → Starry Night), recipe/filter labels
  and the 16:9 ↔ 1:1 aspect. `--theme dark|light`, `--aspect 16:9|1:1` and `--preset ID`
  choose the initial state (used for screenshots). Each frame: `q.tick` (relative deltas) →
  shadow pass (light view-projection from the current rig's sun direction, half-extent
  `radius*16*1.25`, centered at pivot + 4 Y, eye 260 blocks toward the sun, near 1 / far 520)
  → `begin_scene(tex, params)` (rig mapped onto `gpu.SceneParams` with `radius*16` as the fog
  radius) → `draw_mesh` for every opaque chunk → translucent chunks sorted back-to-front via
  `draw_mesh_blend` → `end_scene` → build `gpu.UiBatch` + `draw_quick` → `App.ui_draw(batch)`
  → `frame_end`. The load report adds `states:` counts, a `translucent:` geometry line, and
  `post: golden hour, exposure 0.56, ACES, sky on, shadows: on 2048, translucent blend on`;
  the summary appends `, UI` when the UI pipeline is active. `--frames N` still renders the UI
  and exits cleanly; `--demo mesh` / `--demo gradient` are unchanged (no UI).
- **`--demo mesh` (default):** uploads a procedural 4-layer 16×16 RGBA texture array (layer 0
  grass-green 4×4 checker, layer 1 stone-grey noise with cracks, layer 2 warm amber 2×2 tiles,
  layer 3 dark slate with grid lines) and two meshes: a 5×5 platform of unit cubes (grass top,
  stone sides/bottom; 600 verts / 900 indices) and three 0.7-unit props sitting on it (two
  amber, one dark slate with a cool tint; 72 verts / 108 indices). Per frame it builds a
  45°-FOV right-handed perspective camera (`near 0.1`, `far 100`) slowly orbiting the platform
  (radius 7.8, height 5.6, eye ≈ `(5.8, 5.6, 9.6)` a few seconds in, target `(2.5, 0.9, 2.5)`,
  angular speed 0.12 rad/s), runs a shadow pass for the platform + props (light frustum around
  the platform, half-extent 14) and draws them with `SceneParams.golden_hour(..., 24.0)`; the
  props bob vertically (`0.08·sin(1.6t)`) to exercise the model root constants in both passes.
- **`--demo gradient`:** the original first-light fullscreen aurora gradient (unchanged path:
  `frame_begin` → `draw` → `frame_end`).

## Shader rebuild

The shaders are compiled offline; runtime compiles 0 shaders and loads no `d3dcompiler` DLL.
To change `first_light.hlsl`, `world.hlsl`, `sky.hlsl`, `shadow.hlsl`, or `ui2d.hlsl`:

```powershell
pwsh -File gpu/shaders/build.ps1
# or: DXC=C:\path\to\dxc.exe pwsh -File gpu/shaders/build.ps1
```

The script finds `dxc.exe` via `DXC`, `PATH`, or `%ProgramFiles(x86)%\Windows Kits\10\bin\*\x64`,
compiles `first_light_vs`/`first_light_ps`, `world_vs`/`world_ps`, `sky_vs`/`sky_ps`,
`shadow_vs`, and `ui2d_vs`/`ui2d_ps` (`vs_6_0`/`ps_6_0`) with `-O3 -WX -Qstrip_debug
-Qstrip_reflect`, verifies each DXBC container header, and rewrites
`gpu/native/first_light_dxil.inc`, `world_dxil.inc`, `sky_dxil.inc`, `shadow_dxil.inc`, and
`ui2d_dxil.inc` (LF line endings, source SHA-256 in the manifest comment).
If a pipeline fails at startup the shim logs it (with `VX_LOG=1`) and degrades gracefully:
gradient → clear-only fallback; world → `vx_scene_begin` fails; sky → clear color behind the
world; shadow → sun unshadowed. `Stats.gradient`, `Stats.world`, `Stats.sky`, and
`Stats.shadows` report which PSOs are active.

## Known gaps / next steps

- **Uploads are create-per-mesh with a synchronous fence wait:** each `vx_mesh_upload` /
  `vx_texarray_create` allocates new DEFAULT + UPLOAD buffers, copies, executes on the graphics
  queue and blocks until the fence signals. There is no persistent ring buffer, no batched
  per-frame upload list, no suballocation, and no async upload queue; chunk-streaming meshes need
  a persistent-mapped triple-buffered upload ring and per-frame fence tracking next. Buffers do
  not grow in place (each mesh owns its exact-size buffers). With parallel meshing, 81-chunk
  meshing is now tens of ms while the synchronous per-chunk upload loop (~290 ms for 81 + 37
  meshes) is the dominant load cost.
- **No MSAA, no mip/anisotropic filtering control:** 1× sample count everywhere; static
  trilinear sampler with WRAP UV / CLAMP W. CPU mips are filtered in sRGB-encoded space.
- **No per-frame CBV ring / descriptor churn:** camera and model data go through root constants
  (40 of the 64 allowed root-constant dwords across both parameters), scene data through one
  per-back-buffer 256-byte mapped constant buffer (root CBV), so per-draw size stays capped at
  model (64 B) + tint (16 B) plus the two fixed SRV tables. The SRV heap is fixed at 65 slots
  (slot 0 shadow map, slots 1..64 one per texture array), single main depth buffer, single
  render target. `vx_scene_begin` waits for nothing itself; the per-frame CB slot is only safe
  because `vx_frame_begin` waits on the fence for that back buffer.
- **Material/shader scope:** single directional sun with one 2048² cascade (3×3 PCF, fixed
  normal-offset + constant/slope depth bias, no PCSS/variance/cascades), simple hemisphere
  sky/ground ambient, analytic sky gradient with sun halo/disc (not a physical Rayleigh/Mie
  atmosphere, no clouds, no moon), linear distance fog (no height fog or aerial perspective
  LUT), exposure + ACES. Alpha cutout is binary `clip(alpha - 0.5)` (no alpha-to-coverage), so
  leaves/plants have hard edges and shadow-caster silhouettes are full quads (the shadow PSO has
  no pixel shader, so cutout geometry casts solid-quad shadows). Translucency is a single
  blended forward pass with a constant 0.72 alpha scale (water/ice/glass share it; no
  refraction/reflection/fresnel/Beer-Lambert water shader, no per-block opacity, translucent
  meshes sorted per chunk not per quad), and translucent geometry casts shadows. Per-vertex AO
  comes from the mesher (no SSAO/smooth block light). Biome tints cover grass/foliage/water
  colormaps from `mcdata.Tints` (no emissive blocks/local lights). No normal maps,
  specular/PBR, clouds, or particles. Normals assume rigid or uniform-scale model matrices.
  The shadow pass draws every mesh as a caster (no culling or caster filtering) into one map
  covering the orbit pivot only.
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
- **Input:** keyboard/mouse/wheel/focus/close/resize events plus relative mouse mode
  (`vx_set_mouse_capture` / `vx_mouse_delta`, implemented with cursor hide + `ClipCursor` +
  recenter deltas, not `WM_INPUT` raw input). No text/IME/char events, no cursor-shape API
  (`SetCursor` kind), no drag-and-drop, no touchpad precision scroll, no key repeat filtering
  beyond the repeat flag.
- **2D UI gaps:** one 1024×1024 RGBA8 atlas per app (no growth/eviction; when full, new glyphs
  are skipped), one texture and one PSO for all UI, **no scissor/clipping per quad** (callers
  must keep geometry on screen; text is truncated by the 64-glyph per-call cap), no rotation or
  gradients, rounded corners are CPU triangle fans (6 segments per corner, no analytic AA), no
  kerning and no complex-script shaping / bidi (per-code-point face selection with Geist →
  Segoe UI → Segoe UI Symbol fallback; BMP only), physical pixels only (no DPI scaling of the
  UI itself; `UI scale` is 1:1 pixels), the UI batch is capped at 16,384 vertices per draw, and
  the font family is resolved by name from the system collection (a machine without Geist falls
  back to Segoe UI Variable Text / Segoe UI).
- **GPU stats:** `last_frame_gpu_ms` is reserved (0); no timestamp queries, no VRAM query
  (`IDXGIAdapter3::QueryVideoMemoryInfo`), no fence-latency histograms.
- **Multi-window / multi-adapter:** one app per device; adapter switching requires destroy +
  create; `VX_MAX_APPS` is 8.
- **Adapter classification:** integrated detection is heuristic (VRAM/shared-memory comparison)
  because `DXGI_ADAPTER_DESC1` has no UMA flag; verify on other Optimus/hybrid machines.
- **Presentation format/HDR:** fixed `B8G8R8A8_UNORM` + `_SRGB` RTV; no HDR10/scRGB, no screenshot
  readback, no offscreen/still targets.
