# `gpu` — native D3D12 + Win32 slice (HDR scene, post chain, water/glass, sky, shadows, 2D UI)

Blood wrapper (`gpu/abi.blood`, `gpu/gpu.blood`) over a lean C23 shim (`gpu/native/`) that owns
one Win32 window, a DXGI adapter enumerator, a D3D12 device/queue/flip-model swapchain, an HDR
scene pipeline (`RGBA16F` scene target + `RGBA16F` scene copy + `D32_FLOAT` scene depth with
DSV/SRV, recreated on resize), a fixed 2048×2048 D32_FLOAT sun shadow map, uploaded
vertex/index meshes, an sRGB `Texture2DArray` with a full mip chain, a 1024×1024 RGBA8 UI
glyph/fill atlas with a DirectWrite text engine (`vx_text.c`), relative-mouse capture, and
offline-compiled DXIL pipelines: the original fullscreen gradient, the shadow depth-only pass,
the sky (gradient, sun, moon, stars, ray-marched volumetric cloud slab), the opaque+cutout world PSO, the water/glass
translucent PSO (fresnel sky reflection, screen-space refraction with depth-based beer-law
absorption, animated ripples, shadowed sun glint), the translucent world blend PSO fallback,
the HDR post chain (bright-pass + downsample, separable blur at 1/2 and 1/4 res,
quarter-res screen-space god rays, composite with DOF/tilt-shift + procedural snow/dust/ember
particles + finishing FX [lens flare, star filter, display-space light leaks] + bloom + god
rays + exposure, ACES, contrast/saturation/warmth/vignette, FXAA 3.11-lite to the swapchain
sRGB RTV), a
stylised effect-card pass (`style_ps`: cel/toon + ink outline, pixelate, posterize, halftone,
ordered dither, CRT, RGB split, sketch/crosshatch in display sRGB space between the composite
LDR intermediate and FXAA / the swapchain sRGB RTV; skipped entirely when the card is None),
user-authored custom `.vxshader` HLSL effect cards (runtime dxc -> ps_6_0 DXIL PSO per slot,
own root signature, writing the styled LDR target via a raw UNORM view; M23), a 3D `.cube` LUT
strip (SRV 77, composite `t5`, display-referred trilinear in the composite), split toning and
sharpen/clarity in the composite (M23), a
per-back-buffer 2048 B local
light buffer for up to 64 world-space coloured point lights (root CBV `b3` in the world and
water PSOs), and the 2D UI batch PSO (pixel-space quads + atlas, premultiplied alpha, depth
off), and a **3D FX emitter particle PSO** (`fx.hlsl`: procedural HDR spark streaks + floating
orb/firefly billboards drawn into the HDR scene pass with additive ONE/ONE blending, depth test
LESS + depth write off; up to 16 emitters / 4096 particles from `vx_set_fx_emitters` +
`vx_fx_draw`, so bloom, DOF bokeh and the finishing lens effects pick them up). World, sky and water shaders render linear HDR; the post pass owns exposure, bloom, god
rays, ACES and grading; the 2D UI draws on top of the graded swapchain image. Emissive vertex
flags add HDR surface emission, foliage flags add backlit translucency, and local lights add
coloured diffuse pools (+ water glints). It also owns a synchronous **offscreen
still renderer** (`vx_still_render`) with an opt-in **DXR 1.1 path-traced still path**
(`VxSceneParams.pt_samples >= 1`; `pathtrace.hlsl` + `pt_denoise.hlsl` + `pathtrace_resolve.hlsl`, DXR state object, cached per-mesh BLAS + per-still TLAS, **à-trous edge-avoiding denoiser with primary-hit normal/depth/albedo/coverage/cloud guides**, volumetric cloud slab + mist band in PT, accumulation buffer and the same post/overlay tail; raster remains the default and fallback): one complete frame at any `W×H` up to 8192 per side
through the same pass chain on temporary targets, an overlay-only UI batch + optional logo
image, and a readback to tightly packed RGBA8 (with a real alpha channel for the **Transparent**
backdrop kind 4: sky writes alpha 0, world/water coverage alpha 1, composite/FXAA carry coverage
alpha to the readback). `VX_APP_HIDDEN` creates the window hidden for headless CLI renders, and
the Win32 shim also exposes `vx_open_folder` (ShellExecuteW) and `vx_clipboard_copy_png`
(registered "PNG" clipboard format). App UX helpers (M22): `vx_open_folder_dialog` (modal
`IFileOpenDialog` folder picker with the `VOXEL_TEST_WORLD_PICK` test hook),
`vx_system_light_theme` (`AppsUseLightTheme` registry read for Appearance → System),
`vx_take_dropped_path` + `WM_DROPFILES`/`DragAcceptFiles` (drag & drop a world folder on the
window). No runtime shader compilation and no `d3dcompiler` DLL.

## Layout

| Path | Role |
|---|---|
| `gpu/native/vx_gpu.h` | Public flat C ABI (structs, flags, functions). Hand-written; keep in sync with `gpu/abi.blood`. |
| `gpu/native/vx_internal.h` | Shared `VxApp` state (including `VxSceneGpu`, mesh/texarray tables, shadow map + sky state, per-frame scene CB, scene depth + HDR scene/copy/bloom targets, SRV/RTV/DSV slot maps, upload objects) and Win32/D3D12 includes (not public). |
| `gpu/native/vx_win32.c` | Window class, Per-Monitor-V2 DPI awareness, WndProc → event ring, message pump, `SetWindowTextW`, relative mouse capture (hide/clip/recenter + accumulated deltas), `WM_DROPFILES` first-path queue (`DragAcceptFiles`), `vx_open_folder_dialog` (modal `IFileOpenDialog`, `FOS_PICKFOLDERS \| FOS_FORCEFILESYSTEM \| FOS_PATHMUSTEXIST \| FOS_NOCHANGEDIR`, STA COM init/uninit balanced, owner = app hwnd, UTF-8 path out safely truncated; env hook `VOXEL_TEST_WORLD_PICK`), `vx_system_light_theme` (`RegGetValueW` on `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme`: 1 light / 0 dark / -1 unknown), `vx_take_dropped_path`. |
| `gpu/native/vx_gpu.c` | DXGI adapter enumeration, D3D12 device/queue, swapchain/RTVs, scene depth (writable + read-only DSV + SRV), HDR scene/copy/bloom targets, shadow map, scene constants CB, gradient/sky/shadow/world/water/fx (lazy)/post/UI root signatures + PSOs, UI atlas/vertex ring, SRV heap, upload path, mesh/texture-array tables, frame loop (HDR scene pass → copy → translucent → post → overlay UI), and the synchronous offscreen still renderer (`vx_still_render`). |
| `gpu/native/vx_text.c` | DirectWrite text engine: 3 weights of Geist + Segoe UI / Segoe UI Symbol fallbacks, single-line shaper/measurer, grayscale glyph rasterizer with 4 horizontal subpixel bins, 1024×1024 RGBA8 shelf atlas + dirty-row tracking. |
| `gpu/native/vx_dwrite.h` | Pure-C23 DirectWrite COM vtable declarations + IIDs (needed because the SDK `dwrite*.h` headers are C++-only). |
| `gpu/native/first_light_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_first_light_vs`, `vx_dxil_first_light_ps`). |
| `gpu/native/world_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_world_vs`, `vx_dxil_world_ps`; the single PS serves both the opaque/cutout and translucent PSOs). |
| `gpu/native/sky_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_sky_vs`, `vx_dxil_sky_ps`). |
| `gpu/native/shadow_dxil.inc` | Checked-in DXIL byte array (`vx_dxil_shadow_vs`; no pixel shader). |
| `gpu/native/ui2d_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_ui2d_vs`, `vx_dxil_ui2d_ps`) for the 2D UI batch PSO. |
| `gpu/native/water_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_water_vs`, `vx_dxil_water_ps`) for the water/glass translucent PSO. |
| `gpu/native/fx_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_fx_vs`, `vx_dxil_fx_ps`) for the 3D FX emitter particle PSO. |
| `gpu/native/post_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_post_vs`, `vx_dxil_custom_vs`, `vx_dxil_bright_ps`, `vx_dxil_down_ps`, `vx_dxil_blur_ps`, `vx_dxil_godray_ps`, `vx_dxil_composite_ps`, `vx_dxil_fxaa_ps`, `vx_dxil_style_ps`) for the HDR post chain, stylised effect-card pass and custom-card fullscreen VS. |
| `gpu/native/pathtrace_dxil.inc` | Checked-in DXIL library byte array (`vx_dxil_pathtrace_lib`, `dxc -T lib_6_3`) for the DXR path tracer: exports RayGen/Miss/ClosestHit/AnyHit. |
| `gpu/native/pathtrace_resolve_dxil.inc` | Checked-in DXIL byte arrays (`vx_dxil_resolve_vs`, `vx_dxil_resolve_ps`) for the accumulation/denoise resolve pass. |
| `gpu/native/pt_denoise_dxil.inc` | Checked-in DXIL byte array (`vx_dxil_pt_denoise_cs`, `dxc -T cs_6_0`) for the 5-pass à-trous edge-avoiding path-trace denoiser. |
| `gpu/shaders/first_light.hlsl` | Full-screen triangle + animated aurora gradient, driven by root constants `b0` (time, width, height, aspect). |
| `gpu/shaders/world.hlsl` | World mesh shader: camera `b0` + model/tint `b1` root constants, `b2` scene-constants CBV, `b3` local-light CBV (64 lights), `t0` Texture2DArray SRV, `t1` shadow map SRV, `s0` trilinear + `s1` comparison sampler; `TEXFLAGS0` AO/cutout/translucent/emissive/leaf flags, sRGB tint decode, `clip(alpha - 0.5)` on cutout vertices, emissive surface emission, 64-light coloured diffuse loop, backlit foliage translucency + ambient floor, distance fog, linear HDR output (no exposure/tonemap). |
| `gpu/shaders/sky.hlsl` | Procedural sky: fullscreen triangle, `b0` scene-constants CBV; horizon→zenith gradient, sun-side warm scatter, sun halo + disc, below-horizon haze blend, moon disc + glow, two-tier hash starfield with twinkle, and a **ray-marched volumetric cloud slab** (3D value-noise fbm density shaped by cover/height, wind drift `time * cloud_speed`, 20 jittered steps, 3 sun-transmittance taps per sample with Beer-Lambert + powder + ambient + silver lining, front-to-back transmittance; fast path for cover ≤ 0.01 / thickness ≤ 1); linear HDR output. |
| `gpu/shaders/water.hlsl` | Translucent water/glass shader: `WATER` flag selects animated ripple normals, fresnel sky reflection, shadowed sun glint/specular, screen-space refraction of `scene_copy` + depth-reconstructed Beer-Lambert absorption, plus coloured local-light specular glints/diffuse lift from the `b3` light buffer; other translucents use fresnel reflection + tinted/frosted transmission. Linear HDR output. |
| `gpu/shaders/fx.hlsl` | 3D FX emitter particle shader: procedural quads from `SV_VertexID` (0..5) + `SV_InstanceID` (particle), `b0` root constants (52 dwords: emitter pos/spread, colour/intensity, kind/seed/speed/gravity, lifetime/size/spread/wander, twinkle/streak/time, camera right/aspect/up/height/pos/fwd, view_proj). Kind 0 sparks: closed-form ballistic arcs with air drag, turbulence, shrink, white-hot → colour → ember ramp, twinkle flicker, velocity-aligned streak quad projected to the camera plane; kind 1 orbs: slow wander drift + bob + breathe + squared-sine blink; PS radial falloff (tight spark core / broad orb disc + hot centre), additive premultiplied HDR `colour * alpha` with alpha 0 (coverage untouched). |
| `gpu/shaders/post.hlsl` | HDR post chain: bright-pass + half downsample, separable gaussian blur, quarter downsample/blur, quarter-res god-ray pass (`godray_ps`: 28-tap radial march from each pixel toward the sun's screen position through the selective quarter bright source, decay + radial falloff, zero when sun below horizon/behind camera), composite (DOF/tilt-shift scatter blur, procedural camera-volume atmosphere particles after DOF and pre-exposure via `particles_at`: snow flakes + big soft bokeh discs, dust motes/sparkles, embers; finishing HDR FX via `lens_flare_at` [warm core glow, chromatic halo ring, 6-ray burst, cool anamorphic streak, ghost disc chain along the sun→centre axis, 5-tap depth occlusion at the sun pixel] and `star_filter_at` [soft half-bloom base + 6-point streaks from selective HDR highlight taps along 0/60/120°]; halation-tinted bloom add, god-ray add, exposure, ACES, contrast, lift/gamma, saturation/mono, warmth/tint; display-space `light_leak_at` [3 edge-anchored fbm-warped colour blobs, screen-weighted add] after vignette; animated grain) to the swapchain sRGB RTV. `style_ps` (M19 stylised effect cards) reads the graded LDR intermediate as raw sRGB bytes (UNORM SRV) with pixel `Load()` taps, applies one card in encoded space (g_style = kind/amount/param/param2, g_style_rgb = ink colour) and decodes to linear for the sRGB target: 0 none, 1 cel/toon (3–6 luma bands preserving hue + 3×3 Sobel ink outline), 2 pixelate (4–48 px blocks), 3 posterize (2–16 levels/channel), 4 halftone (45° round dots, 4–24 px cell, ink+paper), 5 dither (4×4 ordered Bayer, 2–8 levels/channel), 6 CRT (barrel curvature + black border, 3 px scanlines, tri-phosphor mask, compose 0.6 px shift, vignette), 7 RGB split (radial 2–16 px channel offset), 8 sketch/crosshatch (pencil Sobel edges + paper tone + 45° hatching). Output goes to the styled LDR target (RTV 11) when FXAA is on, else straight to the swapchain/still sRGB RTV. |
| `gpu/shaders/shadow.hlsl` | Depth-only shadow caster VS (`b0` light view-proj + `b1` model root constants); position-only input. |
| `gpu/shaders/ui2d.hlsl` | 2D UI shader: pixel→NDC VS (`b0` = screen size), texture sample + exact sRGB→linear vertex-color decode, multiplies the sampled RGB (white in the glyph/fill atlas; linear logo color when bound to a still's sRGB image texture) and outputs premultiplied alpha. |
| `gpu/shaders/pathtrace.hlsl` | DXR 1.1 path-tracing library (`lib_6_3`): RayGen, Miss (analytic sky + volumetric cloud slab march + horizon mist march), AnyHit (cutout alpha + shadow pass-through for translucents), ClosestHit (sun/local NEE, GGX, emissive, leaf translucency, water/glass dielectric approximation, cosine hemisphere bounce, primary-hit guide writes), PtScene/PtLights cbuffers and root SRV/UAV bindings (accumulation + guide0/guide1). |
| `gpu/shaders/pt_denoise.hlsl` | À-trous edge-avoiding wavelet denoiser (`cs_6_0`, `pt_denoise_cs`): 5×5 B3-spline kernel with normal/depth/albedo/coverage edge-stopping weights, 5 passes at steps 1/2/4/8/16 ping-ponging RGBA32F buffers; sky/miss pixels filter only with steps ≤ 4. |
| `gpu/shaders/pathtrace_resolve.hlsl` | Resolve pass: fullscreen VS/PS reading either the summed accumulation buffer / sample count or the denoised buffer (`r0.w` flag, `t1` root SRV) into the still RGBA16F target (post chain then grades it). |
| `gpu/shaders/build.ps1` | Recompiles all HLSL files with `dxc` and regenerates `first_light_dxil.inc`, `world_dxil.inc`, `sky_dxil.inc`, `shadow_dxil.inc`, `ui2d_dxil.inc`, `water_dxil.inc`, `fx_dxil.inc`, `post_dxil.inc`, `pathtrace_resolve_dxil.inc`, `pt_denoise_dxil.inc`, `pathtrace_dxil.inc`. |
| `gpu/package.blood` | FFI manifest: `symbols: ["vx_*"]`, Windows C sources/flags/libs (incl. `dwrite`), dependency on official `abi`. |
| `gpu/abi.blood` | `@repr(C)` raw records (`AdapterRaw`, `EventRaw`, `StatsRaw` 164 B, `WorldVertex`, `SceneParamsRaw` 656 B, `UiVertexRaw`, `LightRaw` 32 B, `FxEmitterRaw` 80 B) and `pub extern service Vx` (incl. `style_register_custom`, `style_clear_custom`, `set_lut`, `clear_lut`, `set_fx_emitters`, `fx_draw`). |
| `gpu/gpu.blood` | Safe Blood API: adapters, `App.create` / `create_with_flags`, events, frame loop, gradient draw, mesh/texture upload, shadow + scene draws, `App.open_folder_dialog` / `App.take_dropped_path` / `system_light_theme`, `App.register_custom_style` / `clear_custom_styles` / `set_lut` / `clear_lut`, `FxEmitter` + `App.set_fx_emitters` / `App.draw_fx` (3D FX emitters, `MAX_FX_EMITTERS`/`MAX_FX_PARTICLES`/`STATS_FLAG_FX`), `SceneParams` (incl. HDR post/cloud slab altitude/thickness/cover/speed, particle kind/amount/size/speed/bokeh, finishing FX `lens_flare`/`leak`/`leak_phase`/`star_filter`, moon/star, backdrop/mist, camera-filter, DOF/tilt-shift, stylised effect-card fields `style_kind`/`style_amount`/`style_param`/`style_param2`/`style_rgb`, custom-card `style_param3`/`style_param4`/`style_custom_slot`, LUT `lut_strength` and grade tail `split_strength`/`split_balance`/`shadow_tint`/`highlight_tint`/`sharpen`/`clarity`) + presets (`golden_hour`, `noon`, `overcast`), `BACKDROP_*` / `PARTICLE_*` / `STYLE_*` / `SPLIT_NEUTRAL` / `CUSTOM_STYLE_MAX_SLOTS` / `LUT_MIN_SIZE` / `LUT_MAX_SIZE` / `STUDIO_WHITE_RGB` / `LEAK_PHASE_DEFAULT` constants, 2D UI batch (`UiVertex`, `UiBatch`, `App.ui_draw`, `App.text_size`, `App.batch_text`), relative mouse capture, stats, destroy. |

`gpu/package.blood` compiles `native/vx_win32.c` + `native/vx_gpu.c` + `native/vx_text.c` with
Clang (`-std=c23`) and links `d3d12 dxgi dxguid dwmapi user32 gdi32 dwrite shell32 ole32 oleaut32 advapi32 uuid`
(`ole32`/`oleaut32` for the `IFileOpenDialog` COM calls + `CoTaskMemFree`, `advapi32` for `RegGetValueW`,
`uuid` for the Windows SDK GUIDs). `app` depends on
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
- **Color space:** swapchain RTVs are `B8G8R8A8_UNORM_SRGB`; the offscreen **HDR scene target**
  and the scene copy/bloom targets are `R16G16B16A16_FLOAT` (linear, no sRGB encode). World, sky
  and water/glass shaders sample `R8G8B8A8_UNORM_SRGB` albedo (hardware-decoded to linear),
  light in linear space, blend distance fog toward the linear fog/haze color, and output
  **linear HDR** (pre-exposure, pre-tonemap). The post composite samples the HDR scene, bloom
  and scene depth, applies DOF/tilt-shift, bloom (tinted by halation), exposure, ACES tone
  mapping, contrast, shadow lift/gamma, saturation/mono, warmth/tint, vignette and animated film
  grain, and outputs display-linear 0..1 to the swapchain `_SRGB` RTV (hardware encodes sRGB, no
  double gamma). `ui2d` draws afterwards on the same sRGB RTV, unaffected by bloom/grade. Vertex `tint`
  RGB is an **sRGB-encoded** multiplier (biome colormap bytes, or white): the PS decodes it with
  `pow(saturate(tint.rgb), 2.2)` before multiplying the linear albedo, so the product matches
  sRGB-space color multiplication. The per-draw `b1` tint is a linear multiplier (currently
  always `(1,1,1,1)`). All `SceneParams` colors are linear HDR (pre-exposure).
- **Normals / model matrix:** `model` may rotate, translate, or uniformly scale; the VS
  transforms normals by the model's upper-left 3×3 as-is (no inverse-transpose), so non-uniform
  scale is not supported for correct lighting.

## Depth buffer, HDR targets & shadow map

- **Scene depth:** `D32_FLOAT` texture `width × height` (client/back-buffer size), created in
  `init_gpu` and recreated on every `vx_app_resize` (after waiting for GPU idle, alongside the
  RTVs and HDR targets). It has a writable DSV (DSV heap slot 0), a **read-only** DSV
  (`D3D12_DSV_FLAG_READ_ONLY_DEPTH`, DSV heap slot 2) and an `R32_FLOAT` SRV (SRV heap slot 67).
  During the opaque pass it is in `DEPTH_WRITE` with the writable DSV. Right before the first
  translucent draw it transitions `DEPTH_WRITE → DEPTH_READ | PIXEL_SHADER_RESOURCE`, the HDR
  RTV is re-bound with the read-only DSV, and the water/glass shader samples the depth as `t3`
  while depth-testing (write off). At the end of the scene (`finish_scene`) the depth is put in
  `DEPTH_READ | PIXEL_SHADER_RESOURCE` (transitioned from `DEPTH_WRITE` when no translucent draw
  ran) so the post composite can read it for depth of field, then restored to `DEPTH_WRITE` for
  the next frame. Cleared to `1.0` in the HDR scene pass; sky has depth off, world/water test
  depth (world writes, water write off).
- **HDR scene targets** (all `R16G16B16A16_FLOAT`, `ALLOW_RENDER_TARGET`, idle in
  `PIXEL_SHADER_RESOURCE`, created by `create_scene_targets` and recreated on resize):
  - `hdr_scene` (client size) — linear HDR scene color; RTV heap slot 3, SRV slot 68. Scene
    pass: `PIXEL_SHADER_RESOURCE → RENDER_TARGET`, cleared to linear `{0.020, 0.026, 0.045, 1}`;
    at post `RENDER_TARGET → PIXEL_SHADER_RESOURCE` (tracked by `hdr_is_psr`).
  - `scene_copy` (client size) — opaque-scene copy for water/glass refraction; SRV slot 66. At
    the first translucent draw `hdr_scene` goes `RENDER_TARGET → COPY_SOURCE`, `scene_copy`
    `PIXEL_SHADER_RESOURCE → COPY_DEST`, `CopyTextureRegion`, then both flip back.
  - `bloom_half[0..1]` (client/2) and `bloom_quarter[0..1]` (client/4) — bloom ping-pong
    targets; RTV slots 4..7, SRV slots 69..72. Each bloom pass transitions its target
    `PIXEL_SHADER_RESOURCE → RENDER_TARGET → PIXEL_SHADER_RESOURCE`.
- **Shadow map:** fixed `VX_SHADOW_MAP_SIZE = 2048` × 2048 `D32_FLOAT` texture (clear 1.0) in
  DSV heap slot 1 and SRV heap **slot 0** (format `R32_FLOAT` view of the depth buffer, no
  mips). Created once in `init_gpu` (not resized). Initial state `DEPTH_WRITE`; `vx_shadow_begin`
  transitions it to `DEPTH_WRITE` if needed, clears it, and renders casters with the shadow PSO
  (`vx_shadow_draw_mesh`); `vx_shadow_end` transitions it to `PIXEL_SHADER_RESOURCE` so the
  world and water PSOs sample it (`t1`). If no shadow pass completes in a frame, `vx_scene_begin`
  forces `shadow_strength = 0` for that frame, so the sun is simply unshadowed.

## World vertex format (`VxWorldVertex`, 32 bytes, align 4)

| Offset | Field | Type | Input semantic / format | Notes |
|---|---|---|---|---|
| 0 | `pos` | `f32[3]` | `POSITION` `R32G32B32_FLOAT` | world-space position |
| 12 | `normal` | `i8[3]` | `NORMAL` `R8G8B8A8_SNORM` | signed bytes `-127..127` (x, y, z); byte 3 shares `flags` (`NORMAL.w` ignored) |
| 15 | `flags` | `u8` | `TEXFLAGS0` `R8_UINT` | bits 0..1 = AO level (0 darkest .. 3 unoccluded), bit 2 (`0x04`) = alpha cutout, bit 3 (`0x08`) = translucent, bit 4 (`0x10`) = water (water shader branch), bit 5 (`0x20`) = emissive block (HDR surface emission), bit 6 (`0x40`) = foliage/plant (backlit translucency + ambient floor), bit 7 = 0 |
| 16 | `uv` | `f32[2]` | `TEXCOORD0` `R32G32_FLOAT` | sampled with wrap, trilinear |
| 24 | `layer` | `u32` | `TEXLAYER0` `R32_UINT` | `Texture2DArray` slice index (0-based) |
| 28 | `tint` | `u32` | `COLOR0` `R8G8B8A8_UNORM` | RGBA8 multiplier: R = bits 0..7, G 8..15, B 16..23, A 24..31; RGB is sRGB-encoded (white = `0xFFFFFFFF`) |

The `TEXFLAGS0` input element overlaps byte 3 of `NORMAL` at offset 15 (D3D12 allows overlapping
input elements; both read the same byte). `WorldVertex` in `gpu/abi.blood` mirrors this
byte-for-byte (`@repr(C)`) and adds `WorldVertex.new(pos, normal, uv, layer, tint)` (flags =
`VERTEX_AO_MAX`, full-bright opaque), `WorldVertex.with_flags(...)`, `gpu.TINT_WHITE`,
`gpu.tint_rgba` (raw bytes) and `gpu.tint_rgb` (linear 0..1 multipliers encoded to sRGB bytes)
helpers. Vertex flag constants: `VERTEX_AO_MASK = 3`, `VERTEX_AO_MAX = 3`, `VERTEX_CUTOUT = 4`,
`VERTEX_TRANSLUCENT = 8`, `VERTEX_WATER = 16` (set by the mesher for water / waterlogged states
alongside `VERTEX_TRANSLUCENT`), `VERTEX_EMISSIVE = 32` (state name in `mcdata.emissive_for`,
non-translucent quads), `VERTEX_LEAF = 64` (state name passes `mesh.name_is_foliage`, non-
translucent quads). Indices are `uint32` (`DXGI_FORMAT_R32_UINT`, triangle list).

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
  The heap has **79 slots** (`VX_SRV_HEAP_CAP`): slot 0 is the fixed shadow-map SRV
  (`VX_SRV_SHADOW_SLOT`), texture-array table slot `i` (0..63) uses SRV slot `1 + i`
  (`VX_SRV_TEXARRAY_BASE`), slot 65 is the UI atlas, slots 66..72 are the fixed HDR/post SRVs
  (`66` scene copy, `67` scene depth, `68` hdr_scene, `69/70` bloom half A/B, `71/72` bloom
  quarter A/B), slot 73 (`VX_SRV_UI_IMAGE_SLOT`) holds a still render's temporary logo image,
  slot 74 (`VX_SRV_GODRAY_SLOT`) is the quarter-res god-ray target, slot 75
  (`VX_SRV_LDR_COLOR_SLOT`) is the graded LDR intermediate (UNORM view, raw sRGB bytes) and
  slot 76 (`VX_SRV_LDR_STYLED_SLOT`) is the post-style LDR target (UNORM view, read by FXAA
  when a built-in or custom style card is active), slot 77 (`VX_SRV_LUT_SLOT`, M23) is
  the 3D LUT strip (post composite `t5`; a 1x1 white dummy texel until `vx_set_lut`, created
  at init and restored by `vx_clear_lut`), and slot 78 (`VX_SRV_OVERLAY_SLOT`, M26) is the
  user overlay image (`R8G8B8A8_UNORM`, raw display-sRGB bytes sampled by composite `t6`; a
  1x1 **transparent** dummy `(0,0,0,0)` texel until `vx_set_overlay_image`, created at init
  and restored by `vx_clear_overlay_image`). The RTV heap has **13 slots**: `0..2` swapchain back
  buffers, `3` HDR scene, `4..7` bloom ping-pong, `8` the temporary still output target
  (`VX_RTV_STILL_SLOT`), `9` the god-ray target (`VX_RTV_GODRAY_SLOT`), `10` the LDR
  intermediate (`VX_RTV_LDR_SLOT`, `B8G8R8A8_UNORM_SRGB` view of the `B8G8R8A8_UNORM`
  resource), `11` the styled LDR target (`VX_RTV_LDR_STYLED_SLOT`, same format; built-in
  `style_ps` writes it) and `12` a second, **plain UNORM** RTV view of the same styled LDR
  resource (`VX_RTV_LDR_STYLED_UNORM_SLOT`; custom `.vxshader` cards write sRGB-encoded bytes
  through it with no hardware encode/decode).
- **Sampler:** static sampler `s0` in the world root signature — `MIN_MAG_MIP_LINEAR`
  (trilinear), `AddressU/V = WRAP`, `AddressW = CLAMP`, `ComparisonFunc = NEVER`, `MinLOD = 0`,
  `MaxLOD = FLT_MAX`, pixel visibility.

## Scene constants (`VxSceneGpu` / `SceneParams`)

Per-frame look parameters travel in one **720-byte** `VxSceneGpu` struct written to a mapped
UPLOAD-heap constant buffer (3 slots of **768 B**, 256-byte aligned, one per back buffer; the
struct is zero-padded into the slot; `vx_frame_begin` already waited on that slot's fence, so
overwriting it is safe). It is bound as a **root CBV**: `b2` in the world and water root
signatures, `b0` in the sky root signature and `b1` in the post root signature (composite reads
`inv_view_proj`, `camera_pos`, filter/DOF/atmosphere fields, particle kind/params and screen size).
Layout (float4-aligned, matches the HLSL cbuffers byte-for-byte):

| Offset | Field | HLSL | Meaning |
|---|---|---|---|
| 0 | `light_view_proj[16]` | `float4x4` | sun orthographic world → light clip (D3D z 0..1) |
| 64 | `inv_view_proj[16]` | `float4x4` | inverse camera view-proj, computed in C (Gauss-Jordan); sky rays + water depth reconstruction |
| 128 | `camera_pos[4]` | `float4` | xyz = eye position (world) |
| 144 | `sun_dir[4]` | `float4` | xyz = unit vector **toward** the sun |
| 160 | `sun_color[4]` | `float4` | rgb = linear sun radiance (color × intensity) |
| 176 | `sky_zenith[4]` | `float4` | rgb = linear zenith radiance |
| 192 | `sky_horizon[4]` | `float4` | rgb = linear horizon radiance |
| 208 | `ground_color[4]` | `float4` | rgb = linear ground-bounce ambient |
| 224 | `fog[4]` | `float4` | rgb = linear fog/haze color (pre-tonemap), w = fog start (blocks) |
| 240 | `params[4]` | `float4` | x = exposure, y = ambient_strength, z = shadow_strength, w = fog end |
| 256 | `post[4]` | `float4` | x = bloom_threshold, y = bloom_intensity, z = saturation, w = contrast |
| 272 | `post2[4]` | `float4` | x = warmth, y = vignette, z = cloud_cover, w = cloud_speed |
| 288 | `moon[4]` | `float4` | xyz = unit vector toward the moon, w = moon_intensity |
| 304 | `sky_extra[4]` | `float4` | x = stars, y = time_seconds, z = screen_w, w = screen_h |
| 320 | `backdrop_a[4]` | `float4` | rgb = linear HDR backdrop colour A (Solid fill / Gradient top) |
| 336 | `backdrop_b[4]` | `float4` | rgb = linear HDR backdrop colour B (Gradient bottom) |
| 352 | `mist_color[4]` | `float4` | rgb = linear HDR mist colour, w = mist_density (0 off) |
| 368 | `mist[4]` | `float4` | x = mist_base_y, y = mist_falloff, z = backdrop_kind (0..4; 4 = Transparent), w reserved |
| 384 | `filters[4]` | `float4` | x = mono, y = lift, z = gamma, w = halation |
| 400 | `grade_tint[4]` | `float4` | rgb = tint_rgb multiplier, w = grain |
| 416 | `dof[4]` | `float4` | x = dof_enabled, y = dof_focus, z = dof_aperture, w = dof_max_blur (px @720p) |
| 432 | `tilt[4]` | `float4` | x = tilt_shift, yzw reserved |
| 448 | `extra[4]` | `float4` | x = emissive_gain, y = leaf_translucency, z = godray_intensity, w = godray_decay |
| 464 | `light_info[4]` | `float4` | x = active local light count (0..64), yzw reserved |
| 480 | `water[4]` | `float4` | x = micro_pbr (0..1.5), y = water_wave (wave normal strength x), z = water_reflection (SSR/reflection strength x), w = caustics (0..1.5) |
| 496 | `water2[4]` | `float4` | x = foam (0..1), y = water_level_y (world Y of the water surface, for caustics + underwater tint), z = fxaa (1 on, 0 off), w reserved |
| 512 | `clouds[4]` | `float4` | x = cloud_altitude (slab base world Y), y = cloud_thickness (blocks), z = particle_kind (0 none, 1 snow, 2 dust motes/sparkles, 3 embers), w = particle_amount (0..1) |
| 528 | `particles[4]` | `float4` | x = particle_size (scale), y = particle_speed (scale), z = particle_bokeh (0..1), w reserved |
| 544 | `lens_sun[4]` | `float4` | x = sun_uv.x, y = sun_uv.y, z = sun_visible (sun above horizon, in front of camera, uv in [-0.8, 1.8]), w = screen_aspect (lens flare gate/position) |
| 560 | `fx[4]` | `float4` | x = lens_flare (0..1.5), y = leak (0..1.5), z = leak_phase (0..1), w = star_filter (0..1.5) |
| 576 | `pt[4]` | `float4` | x = pt_samples (0..512), y = pt_bounces (1..4), z = path_traced flag (1 = DXR path-traced still), w = pt_denoise flag (1 = à-trous denoise on; `post.hlsl` declares `g_pt` as a layout spacer without reading it) |
| 592 | `style[4]` | `float4` | x = style_kind (rounded + clamped 0..8: 0 none, 1 cel/toon, 2 pixelate, 3 posterize, 4 halftone, 5 dither, 6 CRT, 7 RGB split, 8 sketch), y = style_amount (0..1), z = style_param (built-in 0..1; custom card param 0, clamped -64..64), w = style_param2 (built-in 0..1; custom card param 1, clamped -64..64) |
| 608 | `style_rgb[4]` | `float4` | rgb = outline/tint ink colour (display sRGB 0..1, default black), w = custom-card flag (1 when `style2.z > 0`, else 0) |
| 624 | `style2[4]` | `float4` | x = style_param3 (custom card param 2, -64..64), y = style_param4 (custom card param 3, -64..64), z = custom style slot + 1 (rounded + clamped 0..16; 0 = none; takes precedence over `style_kind`), w = lut_strength (0..1, 0 = LUT off) |
| 640 | `grade2[4]` | `float4` | x = split_strength (0..1), y = split_balance (0.05..0.95, default 0.5), z = sharpen (0..1), w = clarity (0..1) |
| 656 | `split_sh[4]` | `float4` | rgb = shadow tint colour (0..1, 0.5 = neutral; multiplicative gain 2*c), w reserved |
| 672 | `split_hi[4]` | `float4` | rgb = highlight tint colour (0..1, 0.5 = neutral), w reserved |
| 688 | `overlay[4]` | `float4` | x overlay image opacity 0..1, y blend 0 normal / 1 screen / 2 add / 3 multiply / 4 overlay / 5 soft light, z fit 0 fit (contain) / 1 fill (cover) / 2 stretch, w enabled (1 = sample `t_overlay`) |
| 704 | `lens_dirt[4]` | `float4` | x lens dirt strength 0..1.2 (0 = off), y overlay source aspect (width / height), z/w reserved - struct 720 B, fits the 768 B slot |

Local lights travel in a separate **2048-byte** per-back-buffer buffer (`VX_LIGHT_CB_BYTES` =
64 × `VxLight` 32 B, 3 mapped UPLOAD slots, root CBV `b3` in world + water PSOs). `vx_set_lights`
stores a CPU-side pending list on the app (persists across frames and stills); `vx_scene_begin`
copies it into the current back buffer's slot (`frame_begin` already waited on that slot's
fence), zero-pads the rest and sets `light_info.x` to the active count (`params.light_count`,
when > 0, caps it). Each light is two `float4`s: `(pos.xyz, radius)` then `(color.rgb,
intensity)`; world.hlsl reads them as `float4 g_lights[128]`.

The ABI record `VxSceneParams` (**688 B**) is the caller-facing input. The original 232 B:
`view_proj[16]`, `camera_pos[3]`, `sun_dir[3]`, `sun_color[3]`, `sky_zenith[3]`,
`sky_horizon[3]`, `ground_color[3]`, `fog_color[3]`, `fog_start`, `fog_end`, `exposure`,
`ambient_strength`, `shadow_strength`, `light_view_proj[16]`; followed by the realism-pass
tail: `time_seconds`, `bloom_threshold`, `bloom_intensity`, `saturation`, `contrast`, `warmth`,
`vignette`, `cloud_cover`, `cloud_speed`, `moon_dir[3]`, `moon_intensity`, `stars`; followed by
the portfolio-pass tail (offsets): `backdrop_kind` u32 @288, `backdrop_a[3]` @292,
`backdrop_b[3]` @304, `mist_color[3]` @316, `mist_density` @328, `mist_base_y` @332,
`mist_falloff` @336, `mono` @340, `lift` @344, `gamma` @348, `tint_rgb[3]` @352, `halation` @364,
`grain` @368, `dof_enabled` @372, `dof_focus` @376, `dof_aperture` @380, `dof_max_blur` @384,
`tilt_shift` @388, `pad[2]` @392..399 (16-byte multiple); then the realism-pass-4 tail:
`light_count` @400 (active-light cap, 0 = all set lights), `emissive_gain` @404 (0..8),
`leaf_translucency` @408 (0..2), `godray_intensity` @412 (0..1), `godray_decay` @416
(0.5..0.995), `pad2[3]` @420..431; then the realism-pass-5 tail: `micro_pbr` @432 (0..1.5),
`water_wave` @436 (0..3, 1.0 = base ripples), `water_reflection` @440 (0..3, 1.0 = base SSR /
reflection weight), `caustics` @444 (0..1.5), `foam` @448 (0..1), `water_level` @452 (world Y,
0 = off), `fxaa` @456 (>0.5 on), `pad3` @460..463; then the atmosphere-pass tail:
`cloud_altitude` @464 (world Y of cloud slab base, e.g. 110..140), `cloud_thickness` @468
(blocks, e.g. 40..90), `particle_kind` @472 (0 none, 1 snow, 2 dust motes/sparkles, 3 embers),
`particle_amount` @476 (0..1), `particle_size` @480 (scale), `particle_speed` @484 (scale),
`particle_bokeh` @488 (0..1), `pad4` @492..495 (496 B at the start of the FX tail); then the
finishing-FX tail: `lens_flare` @496 (0..1.5), `leak` @500 (0..1.5), `leak_phase` @504 (0..1,
default 0.37), `star_filter` @508 (0..1.5); then the DXR path-traced still tail:
`pt_samples` @512 (0 = raster default, 1..512 = DXR path traced; clamped), `pt_bounces` @516
(1..4, default 2; clamped); then the stylised effect-card tail: `style_kind` @520 (0 none,
1 cel, 2 pixelate, 3 posterize, 4 halftone, 5 dither, 6 CRT, 7 RGB split, 8 sketch; rounded +
clamped 0..8), `style_amount` @524 (0..1; 0 disables the style pass), `style_param` @528
(0..1), `style_param2` @532 (0..1; custom cards reuse it as param 1), `style_rgb[3]` @536..547
(outline/tint ink colour, display sRGB 0..1, default black), `pad5[3]` @548..559; then the
denoiser tail: `pt_denoise` @560 (1 = à-trous edge-avoiding denoiser on, default; 0 = raw
accumulation; stored as 1/0 in `VxSceneGpu.pt.w` and `VxPtGpu.clouds.w`), `pad6[3]` @564..575
(576 B total); then the M23 effect-card / grade tail (656 B total): `style_param3` @576 (custom
card param 2), `style_param4` @580 (custom card param 3), `style_custom_slot` @584 (custom
`.vxshader` slot + 1, 0 = none; rounded + clamped 0..16), `lut_strength` @588 (0..1, 0 = off),
`split_strength` @592 (0..1), `split_balance` @596 (0.05..0.95), `shadow_tint[3]` @600..611
(0.5 = neutral), `highlight_tint[3]` @612..623 (0.5 = neutral), `sharpen` @624 (0..1),
`clarity` @628 (0..1); then the M26 branding / display-effects tail (656 B -> 688 B total):
`overlay_opacity` @632 (0..1, 0 = off), `overlay_blend` @636 (0 normal, 1 screen, 2 add,
3 multiply, 4 overlay, 5 soft light; rounded + clamped 0..5), `overlay_fit` @640 (0 fit /
contain, 1 fill / cover, 2 stretch; rounded + clamped 0..2), `overlay_enabled` @644 (> 0.5 =
sample `t_overlay`), `overlay_aspect` @648 (source width / height, default 1.0, clamped
0.01..100), `lens_dirt` @652 (0..1.2, 0 = off), `pad9[2]` @656..663, `pad10[6]` @664..687.
`vx_scene_begin` ignores `pt_samples`/`pt_denoise` (live viewport always raster); `vx_still_render`
uses them for the PT path. The style + grade tails apply to both live frames and stills (raster + DXR PT).
`vx_scene_begin` copies it into the 768 B CB slot (struct zero-padded), fixes up
`inv_view_proj`, `shadow_strength` (0 when no shadow pass ran this frame), screen size
(`sky_extra.zw`), and clamps the post/sky/backdrop/mist/filter/DOF ranges (vignette ≤ 0.9,
cloud cover 0..1, cloud_speed ±4, cloud_altitude/thickness 0..512, particle_kind rounded and
clamped 0..3, particle_amount/bokeh 0..1, particle_size 0.25..4, particle_speed 0.05..4,
warmth ±0.5, backdrop_kind 0..4, mist_density 0..1.2, mist_falloff 0.01..512, mono 0..1,
lift 0..0.5, gamma 0.25..4, halation/grain 0..1, tint_rgb 0.25..4 with an all-zero triple
treated as neutral (1,1,1), dof_aperture 0..4, dof_max_blur 0..64, tilt_shift 0..1,
emissive_gain 0..8, leaf_translucency 0..2, godray_intensity 0..1, godray_decay 0.5..0.995,
micro_pbr 0..1.5, water_wave 0..3, water_reflection 0..3, caustics 0..1.5, foam 0..1,
lens_flare 0..1.5, leak 0..1.5, leak_phase 0..1, star_filter 0..1.5, style_kind rounded and
clamped 0..8, style_amount 0..1, built-in style_param/param2 0..1 (custom cards: all four
style_param..style_param4 clamped -64..64 actual values), style_custom_slot rounded 0..16,
style_rgb 0..1, lut_strength/split_strength/sharpen/clarity 0..1, split_balance 0.05..0.95,
shadow_tint/highlight_tint 0..1, pt_denoise > 0.5 → 1 else 0, non-negative bloom/moon/stars,
overlay_opacity 0..1, overlay_blend rounded + clamped 0..5, overlay_fit rounded + clamped 0..2,
overlay_enabled -> 1/0, overlay_aspect 0.01..100, lens_dirt 0..1.2,
etc.). `scene_style` (kind ≥ 1, amount > 0.0005, **no active custom slot**) gates the built-in
`style_ps` draw in `run_post`; `scene_custom_slot` (0-based PSO slot, -1 = none) is active when
`style_custom_slot` names a slot with a registered PSO (`custom_pso[slot]`) and amount > 0.0005 —
it takes precedence over `style_kind` and gates the custom card pass. With no card/LUT/split/
sharpen/clarity active the post chain is byte-identical to pre-M23 (all new composite branches
are skipped when their strength is ≤ 0.0005).
It also projects a far point along `sun_dir` through `view_proj` into `g.lens_sun` (`sun_uv
x/y`, `sun_visible`, aspect) for the lens flare, and copies it into `scene_godray` for the
god-ray pass (`p2`): `sun_visible` is 0 when `sun_dir.y <= 0.005` (sun below horizon), the sun
is behind the camera, or its screen uv is outside [-0.8, 1.8]; `scene_godray[2]` is additionally
zeroed when `godray_intensity <= 0.0005` (god rays can be off while the flare still follows the
sun).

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
  must run before the main pass (`vx_shadow_begin` rejects a started HDR scene or overlay pass;
  an open shadow pass auto-closes when another pass starts).
- Light matrix (computed in Blood, `app`): orthographic half-extent = `radius*16*1.25` around
  the pivot (+4 Y), light eye 260 blocks toward the sun, near 1 / far 520, up `+Y`.

## Sky pass (`sky.hlsl`)

- Root signature: one root CBV `b0` (the scene constants), no samplers/descriptors, no input
  layout; fullscreen triangle from `SV_VertexID`. PSO: depth test off, depth write zero,
  `CULL_NONE`, `DepthClipEnable = FALSE`, RTV `R16G16B16A16_FLOAT` (linear HDR scene), DSV
  `D32_FLOAT`.
- The VS passes NDC; the PS reconstructs the world view ray with `inv_view_proj` + camera
  position, then emits **linear HDR** (no exposure/ACES here):
  - **backdrop override** (`g_mist.z = backdrop_kind`): when non-zero, atmosphere/sun/moon/
    stars/clouds are skipped and the PS returns `StudioWhite` = (2.05, 2.05, 2.10) linear
    (after exposure/ACES it reads as clean near-white), `Solid` = `backdrop_a.rgb`,
    `Gradient` = smoothstep mix of `backdrop_b` (bottom, `dir.y = -1`) → `backdrop_a` (top,
    `dir.y = +1`), or `Transparent` (kind 4) = `(0, 0, 0, 0)` (black RGB + alpha 0 so the RGBA
    still composites without a fringe; the HDR scene clear also uses alpha 0 and world/water
    fragments write coverage alpha 1). `0` = the procedural sky below;
  - horizon→zenith gradient (`pow(saturate(dir.y), 0.32)`), blend below the horizon into the
    fog/haze color, sun-azimuth warm scatter along the horizon band, broad halo + tight core +
    soft sun disc;
  - **moon** (when `moon_intensity > 0`, `g_moon.xyz` points toward it): pale blue-white disc
    with subtle maria shading + tight/broad glow, faded near/below the horizon;
  - **stars** (night = smoothstep on `sun_dir.y`, scaled by `stars`): two brightness tiers of
    hashed 3D cells with a round sub-cell falloff (small points, not squares), warm/cool colour
    variation and a gentle twinkle driven by `time_seconds`;
  - **volumetric clouds** (fast path when `cloud_cover <= 0.01` or `cloud_thickness <= 1`,
    skipped for backdrop overrides): the view ray is intersected with a horizontal cloud slab
    `[cloud_altitude, cloud_altitude + cloud_thickness]` (world Y), clamped to t ≤ 720 blocks;
    `20` primary steps with per-pixel hash jitter (`sin(dot(floor(px), ...))`) march world-space
    positions `cam + dir * t`. Density = 3-octave 3D value-noise fbm (`value_noise3`, 8 corner
    hashes per octave, scale `0.024`, vertical squash `0.78`, wind drift `time * cloud_speed *
    12` blocks along `(0.90, 0.40)`) shaped by `smoothstep(thr, thr + spread, n)` with
    `thr = lerp(0.74, 0.24, cover)` and `spread = lerp(0.26, 0.10, cover)`, times a rounded slab
    height profile `smoothstep(0.0, 0.18, h) * (1 - smoothstep(0.50, 0.96, h))`. Each sample with
    density > 0.002 lights with 3 secondary 2-octave density taps toward the key light
    (sun, or moon when the sun is below ~2° and `moon_intensity > 0`), spaced `max(thickness *
    0.16, 5)` blocks: optical depth `tau = sum(density) * step`, Beer-Lambert sun transmittance
    `exp(-tau * 0.075)`, powder `1 - exp(-4 * density)`, ambient = `lerp(horizon, zenith, 0.70)
    * 0.62 + ground * 0.09` scaled by `0.58 + 0.42 * h` (darker bases), direct `Lcol * sun_t *
    (0.45 + 0.55 * powder) * 1.05`, plus a forward-scattered silver lining `sun_tint *
    pow(dot(dir, sun_dir), 3) * 0.55 * (1 - sun_t) * (0.35 + 0.65 * powder) * day_gate` (day_gate
    = smoothstep(-0.04, 0.05, sun_dir.y)). Front-to-back integration: step alpha `1 - exp(-density
    * dt * 0.048)`, accumulate `trans * a * lit`, `trans *= 1 - a`, early-out at `trans < 0.015`;
    final `col = col * (1 - cloud_a) + acc`, `cloud_a = (1 - trans) * horizon_fade * dist_fade`
    (`horizon_fade = smoothstep(0, 0.075, |dir.y|)`, `dist_fade = 1 - smoothstep(0.74 * 720,
    720, t0)`). Drawn after moon/stars so clouds occlude them; at night clouds are dim moonlit
    (ambient sky + `sun_col * 0.8 + moon tint * 0.35 * moon_intensity`).
- `vx_scene_begin` draws the sky first in the HDR scene pass (depth off), so it sits behind the
  world. If the sky PSO failed to create, the linear clear color shows behind the world
  (`Stats.sky = false`).

## World PSO / root signature (`world.hlsl`)

- Parameter 0: root constants `b0`, **20 dwords**: `float4x4 view_proj` (columns) + `float4
  camera` (`xyz` = world-space eye position, `w` = reserved).
- Parameter 1: root constants `b1`, **20 dwords**: `float4x4 model` (columns) + `float4 tint`
  (per-draw linear RGBA, currently always `(1,1,1,1)` from the shim, multiplied with the vertex
  tint).
- Parameter 2: root CBV `b2` (pixel visibility) - `VxSceneGpu` scene constants (624 B struct in a 768 B slot).
- Parameter 3: descriptor table with **1 SRV** (`t0`), pixel visibility — the active texture
  array (heap slot `1 + i`).
- Parameter 4: descriptor table with **1 SRV** (`t1`), pixel visibility — the shadow map (heap
  slot 0). Two separate 1-SRV tables because the slots are not adjacent.
- Parameter 5: root CBV `b3` (pixel visibility) — the 2048 B local light buffer (`float4
  g_lights[128]`: 64 × pos+radius / color+intensity).
- Static sampler `s0` (pixel visibility): albedo trilinear, wrap UV, clamp W, as above.
- Static sampler `s1` (pixel visibility): shadow comparison — `COMPARISON_MIN_MAG_MIP_LINEAR`,
  address `BORDER`, `ComparisonFunc = LESS_EQUAL`, border `OPAQUE_WHITE` (taps outside the map
  compare 1.0 and return lit), `MinLOD = MaxLOD = 0`.
- Flags: `ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT`. Root signature cost: 20 + 20 + 2 + 1 + 1 + 2 =
  46 DWORDs (≤ 64).
- Shading: `tex = Texture2DArray.Sample(uv, layer)`; if `(flags & 0x04)` (cutout) then
  `clip(tex.a - 0.5)`; `albedo = tex.rgb * pow(saturate(vertex tint.rgb), 2.2) * draw tint`;
  `ndl = saturate(dot(N, sun_dir))`; shadow = 3×3 PCF (`SampleCmpLevelZero` at ±1 texel around
  the light-space lookup, normal-offset lookup + constant/slope depth bias), outside-frustum =
  1.0, `vis = lerp(1, shadow, shadow_strength)`; `sun = sun_color * ndl * vis`;
  `ambient = lerp(ground_color, lerp(sky_horizon, sky_zenith, 0.85), N.y*0.5+0.5) *
  ambient_strength`; `ao = lerp(0.55, 1.0, (flags & 3) / 3.0)`; `color = albedo * (sun +
  ambient) * ao`;
  - **emissive** (`flags & 0x20`): `color += albedo * (emissive_gain * 3.0)` (`EMISSIVE_SURFACE_
    GAIN = 3.0`, rig `emissive_gain` ~0.8..1.4) — HDR glow on top of the normal lit result;
  - **local lights**: `[loop]` over `min(light_count, 64)` lights, `att = saturate(1 - d²/r²)²`,
    `color += albedo * light.color * (intensity * att * saturate(dot(N, L)) * ao)`;
  - **foliage** (`flags & 0x40`): `leaf_t = leaf_translucency * 2.4` (`LEAF_TRANSLUCENCY_GAIN`),
    `back = saturate(dot(-N, sun_dir) * 0.8 + 0.2)`, `trans_shadow = lerp(1, vis, 0.5)` (half
    transmission through self-shadowing canopy), `color += albedo * sun_color * (leaf_t * back
    * trans_shadow)`, plus a small `albedo * sky_horizon * 0.08 * (0.5 + 0.5*back)` ambient
    floor so shadowed leaves stay readable;
  - **micro-PBR** (`g_water.x` = `micro_pbr`, pass 5, skipped for leaf/translucent): samples the
    albedo luminance at ±1 texel (texel size from the texture dimensions) to build a tangent
    basis from the axis-aligned face normal, perturbs it (`MICRO_BUMP = 2.2`: `N' = normalize(N -
    micro * 2.2 * (hU*T + hV*B))`) for the sun diffuse + ambient, and adds a texture-contrast
    gated Blinn-Phong micro specular (F0 0.04, lobe 44..110);
  - **metal family** (`flags & 0x80` = `VERTEX_METAL`, pass 5): diffuse scaled to 0.35,
    `F0 = albedo`, stronger specular + albedo-tinted sky/env reflection — gold/iron/copper/quartz
    blocks read as metal;
  - **caustics** (`g_water.w`, pass 5): below `water_level` the animated shared
    `caustic_pattern(xz, time)` modulates `albedo * sun_color * shadow * 0.8`, fading with depth
    below the surface; the water PS boosts the same pattern in its transmitted colour;
  - distance fog toward linear `fog_color` by smoothstepped
  `(length(world_pos - camera_pos) - fog_start) / (fog_end - fog_start)`; then the **mist band**
  (below). **Linear HDR output**
  (exposure/ACES/bloom/grade moved to the post pass). Output alpha is `tex.a`, or
  `saturate(tex.a) * 0.72` when `(flags & 0x08)` (translucent).
- **Mist band / cloud sea** (shared formula in `world.hlsl` and `water.hlsl`, applied to opaque/
  cutout and water/glass after fog, pre-exposure; never to the sky/backdrop): with
  `h = max(world_pos.y - mist_base_y, 0)`, `f = mist_density * exp(-h / max(mist_falloff, 0.01))`,
  a subtle drifting 2D value-noise wisp `w = 0.78 + 0.44 * noise(xz * 0.11 + time * (0.05, -0.035))`,
  `f = clamp(f * w, 0, 0.97)`, `color = lerp(color, mist_color, f)`. Density 0 disables it (fast
  path); below `mist_base_y` the factor is `min(density, 0.97)` so a studio build can sit on a
  solid white cloud sea.
- Rasterizer: solid fill, back-face cull, CCW front (`FrontCounterClockwise = TRUE`), depth clip
  on. Depth/stencil: depth enable, write all, `LESS`, stencil off. Blend off, `SampleDesc(1, 0)`,
  RTV `R16G16B16A16_FLOAT`, DSV `D32_FLOAT`.
- **Fallback translucent PSO** (`world_blend_pso`, same root signature/input layout/shaders):
  alpha blend `SRC_ALPHA`/`INV_SRC_ALPHA`, depth test `LESS`, `DepthWriteMask = ZERO`. Used by
  `vx_draw_mesh_blend` only when the water/glass pipeline is unavailable (it is tried first);
  `Stats.world_blend` reports either translucent PSO being active. The mesher routes translucent
  blocks (names containing water/ice/glass/pane/slime/honey) into a second per-chunk mesh
  buffer with the `VERTEX_TRANSLUCENT` flag (and `VERTEX_WATER` for names containing water) and
  full-bright AO.

## Water / glass PSO (`water.hlsl`)

- Root signature: 8 params — `b0` camera root constants (20 dw), `b1` model/tint root constants
  (20 dw), `b2` scene CBV (pixel), four 1-SRV tables: `t0` texture array, `t1` shadow map
  (slot 0), `t2` scene_copy (slot 66), `t3` scene depth (slot 67), and `b3` local-light CBV
  (pixel); static samplers `s0` (albedo trilinear wrap) and `s1` (shadow comparison). Cost
  20 + 20 + 2 + 4 + 2 = 48 DWORDs.
- PSO: VS `water_vs` / PS `water_ps`, same 6-element input layout as the world PSO, blend
  `SRC_ALPHA`/`INV_SRC_ALPHA`, depth test `LESS`, depth write off, back-face cull / CCW front,
  RTV `R16G16B16A16_FLOAT`, DSV `D32_FLOAT`. The first blend draw of a scene triggers the
  scene copy and binds the HDR RTV with the **read-only** DSV while the depth buffer is in
  `DEPTH_READ | PIXEL_SHADER_RESOURCE`.
- **Water branch** (`flags & 0x10`):
  - Top faces (`N0.y > 0.55`, smoothstepped) get a perturbed normal: three scrolling sine wave
    trains in world `xz` + `time_seconds` (gradients combined, strength ~0.135); side faces keep
    the geometric normal.
  - View `V = normalize(camera - world_pos)`. Fresnel `F0 = 0.03`,
    `F = F0 + (1 - F0) * pow(1 - ndv, 4)`.
  - Reflection: analytic sky gradient + sun-side scatter + haze along `reflect(-V, N)` (clamped
    above the horizon, same formula as `sky.hlsl` without clouds/moon/stars), plus shadowed
    sun glint (`pow(dot(R, sun_dir), 90/12) + sun disc`) and Blinn specular
    (`pow(nh, 420) * 3.2 + pow(nh, 56) * 0.12`), multiplied by the 3×3 PCF shadow factor.
  - Refraction: screen uv (`SV_Position.xy / screen`, from `sky_extra.zw`) offset by
    `N.xz * 0.032 * clamp(26 / dist, 0.35, 1.8)` (clamped to [0.002, 0.998]), samples
    `scene_copy`; the scene depth at that pixel is reconstructed to world space with
    `inv_view_proj`, `delta = max(scene_dist - surface_dist, 0)` (48 blocks for sky hits), and
    absorption `exp(-(1.15, 0.36, 0.22) * delta)` (red fastest) * water/biome tint from the
    albedo sample gives blue-teal depth while shallow edges stay clear.
  - Local lights (same `b3` buffer, `min(light_count, 64)` loop): `att = saturate(1 - d²/r²)²`,
    tight Blinn specular `pow(ndh, 160) * 2.2 + pow(ndh, 24) * 0.18` plus a soft diffuse lift
    `saturate(dot(N, L)) * 0.20`, added to `reflection` before the fresnel lerp — lanterns and
    glowstone sparkle on ponds at night.
  - **SSR** (pass 5): the rippled reflection vector is marched in screen space through the
    `t3` scene depth (24 steps with a grow step + linear/binary refine), sampling `scene_copy`
    on hit; hits in front of the water surface are rejected. `reflection = lerp(analytic_sky,
    ssr, hit_weight * water_reflection)` — trees/buildings/lanterns reflect in ponds. Wave
    normal strength scales with `water_wave` (0.135 base at 1.0; calm moods use ~0.3–0.5).
  - **Caustics + foam** (pass 5): submerged geometry (world Y below `water_level`) gets an
    animated procedural caustic modulation (`caustics`), and the transmitted colour is boosted
    with it; where `delta` (scene distance − surface distance) is small the water edge gets an
    animated white-ish foam rim scaled by `foam`. Turbidity/absorption uses the same
    Beer–Lambert depth term.
  - **Underwater tint** (pass 5): when the camera Y is below `water_level`, the composite applies
    a blue-green tint/fog so a submerged camera reads as underwater.
  - `color = lerp(transmitted, reflection, F)` (+ fog toward `fog_color`, then mist band), output alpha 1.
- **Glass / ice / other translucent branch** (no `WATER` flag): fresnel `F0 = 0.04` sky
  reflection + shadowed specular, screen-space refraction of `scene_copy` offset by the normal
  tinted by the texture/biome colour, blended with a frosted lit-albedo term from
  `saturate(tex.a) * 0.32` (ice/slime/honey/stained glass borders); fog; mist band; alpha 1.
- The mesher marks water blocks (names containing `water`) with `VERTEX_WATER`; all translucent
  blocks still carry `VERTEX_TRANSLUCENT`.

## 3D FX emitter PSO (`fx.hlsl`)

World-space HDR particle layers: **Sparks** (rising gravity-arced ember/welding streaks) and
**Orbs** (slow drifting glowing points / fireflies / bokeh discs) placed by the app and drawn
into the open HDR scene pass, before `vx_scene_end` / `run_post`.

- **Root signature:** one parameter — `b0` root constants of `VX_FX_CONST_DWORDS` = 52 dwords
  (`VX_FX_CONST_DWORDS` in `vx_internal.h`), no SRVs, no samplers, no CBVs:
  ```
   0..3   pos.xyz + radius (spark spawn sphere radius / orb orbit radius)
   4..7   colour.rgb (linear) + intensity (HDR multiplier, pre-exposure)
   8..11  kind (0 sparks, 1 orbs), seed, speed, gravity
  12..15  lifetime, size (world half-size), spread, wander
  16..19  twinkle, streak, turbulence (reserved 0), time_seconds
  20..23  camera right.xyz, aspect (width / height)
  24..27  camera up.xyz, viewport height px
  28..31  camera position.xyz, reserved
  32..35  camera forward.xyz, reserved
  36..51  view_proj (column-major 4x4, D3D clip z in [0,1])
  ```
  The camera basis is derived once per scene in `pack_scene_state` from the upper 3×3 of
  `inv_view_proj` (`right = normalize(col0)`, `up = normalize(col1)`, `forward = up × right`,
  fallback (1,0,0)/(0,1,0)/(0,0,-1)), so it works for perspective and orthographic cameras alike.
- **PSO (`create_fx_pipeline`, created lazily by the first `vx_fx_draw` that has pending
  emitters):** no input layout, `fx_vs`/`fx_ps`, topology triangle list, render target
  `R16G16B16A16_FLOAT` (HDR scene), DSV `D32_FLOAT`, **blend enabled ONE/ONE** for colour and
  alpha (additive; the PS writes alpha 0 so the transparent-backdrop coverage alpha is
  untouched), **depth test LESS, depth write off**, cull none, `DepthClipEnable`. It therefore
  works both right after opaque draws (writable depth in `DEPTH_WRITE`, DSV slot 0) and after
  translucent water draws (`ensure_scene_copy` flipped depth to
  `DEPTH_READ | PIXEL_SHADER_RESOURCE`, read-only DSV slot 2) without touching render targets or
  barriers.
- **Geometry / motion:** no vertex or index buffers. Each emitter is one
  `DrawInstanced(6, count)`; `SV_VertexID` 0..5 forms the quad, `SV_InstanceID` is the particle
  index. Motion is closed-form and deterministic from `time_seconds` + `fx_hash11` of the
  particle index / emitter seed (no CPU simulation state, so stills at a given clock and live
  frames agree):
  - *Sparks:* `a = frac(time / lifetime + h0)`, `age = a * lifetime`; spawn inside the spread
    sphere (`spread * cbrt(h3)`), initial velocity along a random sphere direction biased upward
    (`normalize(rdir + (0, 0.85, 0))`) scaled by `speed * (0.45 + 0.55 h4)`; closed-form motion
    with fixed air drag `k = 0.5` (`d = (1-e^-k age)/k`, gravity term `(age - d)/k`) plus a small
    sinusoidal turbulence wobble scaled by `wander * 0.45 * age`; size shrinks `1 - 0.55 a`;
    colour ramp white-hot `(1, 0.95, 0.85)` at `a < 0.18` → emitter colour → `colour * 0.35`
    ember at `a → 1`; alpha `smoothstep(0, 0.05, a) * (1 - smoothstep(0.70, 1, a))`; twinkle
    flicker `1 - twinkle * 0.55 * (0.5 + 0.5 sin(time * (17 + 13 h1) + idx * 3.7 + seed))`.
    Streak: the velocity projected into the camera plane (`dot(vel, cam_right/up)`) gives the
    quad's long axis; half-length `clamp(|v2| * streak * 0.16, size, size * 6)`, half-width
    `size * lerp(0.85, 0.5, streak)`; round sprite when `streak <= 0.02` or velocity is tiny.
  - *Orbs:* static random distribution in the orbit sphere (`spread * (0.25 + 0.75 cbrt(h3))`)
    plus a 3-axis two-harmonic wander drift scaled by `spread * wander * 0.30` and `speed`;
    size breathes ±15%; blink `lerp(1, 0.30 + 0.70 * pulse, twinkle)` where
    `pulse = (0.5 + 0.5 sin(time * (1.4 + 2.2 h1) + h3 * 6.28))²`; gravity/lifetime/streak are
    unused (the app maps them to 0 / 1 / 0).
  - *Projection:* centre and the two billboard axes are transformed through `g_view_proj`; the
    NDC offsets of the quad corners are clamped to ±8, then expanded so the quad's half-extent
    is at least 1.4 px in both NDC axes (tiny/distant particles never vanish between pixels);
    behind-camera centres emit a degenerate vertex outside clip space.
- **Pixel shader:** `d = length(uv)`; discards `d >= 1`; `edge = 1 - d`. Sparks: tight falloff
  `edge^2.4 + 0.55 edge^6`; orbs: broad soft disc `(edge (0.55 + 0.45 edge))^1.35 * 1.15 + 0.35 edge^5`
  so out-of-focus orbs read as bokeh when DOF blurs the HDR scene. Output `float4(colour * alpha * fall, 0)`.
- **API (`vx_set_fx_emitters` / `vx_fx_draw`):**
  - `VxFxEmitter` (80 B, align 4): `kind u32`, `count u32`, `pos f32[3]`, `spread`, `size`,
    `speed`, `gravity`, `lifetime`, `wander`, `twinkle`, `color f32[3]`, `intensity`, `seed`,
    `streak`, `pad[2]`. `VX_MAX_FX_EMITTERS = 16`, `VX_FX_MAX_PARTICLES = 4096`,
    `VX_FX_MAX_PER_EMITTER = 1024`.
  - `vx_set_fx_emitters(handle, emitters, count)` copies the CPU-side pending list (sanitizing:
    kind 0..1, count-0 emitters dropped, per-emitter count clamped to 1024, running total capped
    at 4096; count > 16 or NULL with count > 0 returns false). No GPU work; the list persists
    across frames and `vx_still_render` calls. `vx_fx_draw` with no pending emitters is a no-op
    returning true (no PSO creation, no draw call, no state change).
  - `vx_fx_draw(handle, time_seconds)` must be called between `vx_scene_begin` and
    `vx_scene_end` (after the opaque / translucent draws). With pending emitters it lazily
    creates the root signature + PSO (`VX_STATS_FLAG_FX = 0x400` / `Stats.fx`), binds them, sets
    the 52 root constants per emitter (time comes from the argument — the live loop passes the
    elapsed clock, stills pass `params->time_seconds`) and issues `DrawInstanced(6, count)` per
    emitter. Returns false on a bad handle, outside a scene, or PSO creation failure.
- **Placement in the frame:** after `draw_mesh_blend`* and before `vx_scene_end` in the live
  loop, and in `vx_still_render`'s raster branch after the sorted translucent draws at
  `params->time_seconds` (step 3b below). Because particles land in the HDR scene target before
  the post chain, bloom, DOF, tilt-shift, clarity/sharpen, lens flare, star filter, exposure and
  ACES all treat them like any other HDR scene content; the depth test occludes them behind
  world geometry. **DXR path-traced stills skip the FX emitter pass** (no emitter geometry in
  the ray-tracing BLAS/TLAS).
- **Cost when unused:** zero. `vx_set_fx_emitters` only copies a CPU list, the PSO is created on
  the first draw with emitters, and with an empty list `vx_fx_draw` returns before any state
  change.

## HDR post chain (`post.hlsl`)

- Root signature: `b0` root constants 12 dwords (`p0 = threshold, intensity, saturation,
  contrast`; `p1 = warmth, vignette, aspect, exposure`; `p2 = blur dir x/y, source texel x/y`
  for bloom, or `(sun_uv.x, sun_uv.y, sun_visible, screen_aspect)` for `godray_ps`),
  `b1` root CBV = the 720 B scene constants (composite reads `inv_view_proj`, `camera_pos`,
  `filters`, `grade_tint`, `dof`, `tilt`, `extra`, `sky_extra.zw` = screen size, `g_clouds`/
  `g_particles` = particle kind/amount/size/speed/bokeh, `g_lens_sun` = sun_uv/visible/aspect,
  `g_fx` = lens_flare/leak/leak_phase/star_filter, `g_style2` = style_param3/4 + custom slot+1 +
  lut_strength, `g_grade2` = split strength/balance + sharpen + clarity, `g_split_sh`/`g_split_hi`
  = tint colours, `g_overlay` = opacity/blend/fit/enabled, `g_lens_dirt` = strength + overlay
  source aspect; `style_ps` reads `g_style` = kind/amount/param/param2, `g_style_rgb` = ink
  colour and `g_sky_extra.zw` = screen size, with `g_pt` declared as a layout spacer), seven
  1-SRV tables `t0` (source), `t1` (half bloom), `t2` (quarter bloom), `t3` (scene depth, SRV
  heap slot 67), `t4` (god-ray target, SRV heap slot 74), `t5` (LUT strip, SRV heap slot 77;
  always bound - dummy 1x1 texel for non-composite passes), `t6` (user overlay image, SRV heap
  slot 78; always bound - 1x1 transparent dummy until `vx_set_overlay_image`), static sampler
  `s0` linear clamp. No input layout; fullscreen `SV_VertexID` triangle. Root params: 1
  constants + 7 tables + 1 CBV = 9 (M26 extended the shared signature; all post PSOs use it).
- PSOs: `post_bright_pso`, `post_down_pso`, `post_blur_pso`, `post_godray_pso` (RTV
  `R16G16B16A16_FLOAT`), `post_composite_pso` (RTV `B8G8R8A8_UNORM_SRGB`), `post_fxaa_pso`
  (RTV `B8G8R8A8_UNORM_SRGB`), `post_style_pso` (`vx_dxil_style_ps`, RTV
  `B8G8R8A8_UNORM_SRGB`, reuses the same root signature — so the style pass is just one more
  `post_draw_fullscreen` draw), all blend off / depth off. Custom `.vxshader` cards use their
  own root signature + one PSO per slot (see "Custom `.vxshader` effect cards" below).
- Passes per scene (`run_post`: 8 fullscreen draws with FXAA off and no style card, 9 with
  FXAA or a built-in style card alone, 10 with both FXAA and a style card; with a custom card
  active: composite -> custom pass -> `fxaa_ps` = 10 draws, the FXAA draw always runs even when
  the FXAA setting is off; the bright/blur/down god-ray passes are unchanged):
  1. `bright_ps`: `hdr_scene` → half-res bloom A: 4-tap downsample, firefly clamp 16, soft-knee
     threshold (`threshold`, knee = 50 %).
  2. `blur_ps` horizontal + vertical: half A → half B → half A (5-tap linear-sampled gaussian,
     σ ≈ 2.2 texels).
  3. `down_ps`: half A → quarter A (4-tap box at ±1 source texel).
  4. `blur_ps` horizontal + vertical at quarter res: quarter A → quarter B → quarter A.
  5. `godray_ps`: quarter A (blurred bright quarter source) → `godray_target` (quarter res).
     Returns 0 immediately when `godray_intensity <= 0.0005` or `sun_visible <= 0.0005`.
     Otherwise computes `delta = (sun_uv - uv) / 28`, offsets the start by a per-quarter-pixel
     hash jitter, and takes 28 chained taps with weights `w = decay^k` (`decay` clamped
     0.5..0.995): each tap samples the source, gates it with a selective highlight mask
     `sel = saturate((lum - 1.8) / 3.0)` so only the sun/sunlit hot spots (not generic bright
     sky) feed shafts, and accumulates `s * sel * w` while `wsum += w`. The normalized integral
     `acc / wsum` is clamped to 3.0, multiplied by `exp(-|uv - sun_uv|_aspect² * 0.65)` radial
     falloff and `godray_intensity`, and written as linear HDR.
  6. `composite_ps` (in order):
     - **DOF + tilt-shift**: `max_blur_px = dof_max_blur * screen_h / 720`. If `dof_enabled >
       0.5`, loads scene depth at the pixel, reconstructs the view-ray distance with
       `inv_view_proj` + `camera_pos`, `coc = clamp(|dist - dof_focus| * dof_aperture, 0,
       max_blur_px)`. Tilt-shift adds `smoothstep(0.18, 0.50, |uv.y - 0.5|) * max_blur_px *
       tilt_shift` (sharp horizontal band around the center, ramping to the top/bottom edge).
       If the max CoC > 0.35 px, the HDR scene colour is replaced by a 12-tap golden-angle
       scatter disc (`radius = min(coc, 64)` px, clamped UVs, equal weights). Fast path skips
       the taps when both DOF and tilt-shift are off.
     - **Sharpen + clarity** (linear HDR, after DOF/tilt-shift and before particles; skipped when
       both are ≤ 0.0005): **sharpen** = 9-tap unsharp mask — 8 neighbour taps of `hdr_scene` at
       ±1 px plus the centre, `avg = sum/9`, `hdr = max(hdr + (hdr - avg) * (sharpen * 0.55), 0)`;
       **clarity** = 8-tap ring local contrast at radius `10 px * screen_h/720`
       (`ring = mean of 8 taps at radius`), `hdr = max(hdr + (hdr - ring) * (clarity * 0.30), 0)`.
     - **Atmosphere particles** (`particles_at`, linear HDR, after DOF and before bloom/exposure;
       skipped iff `g_clouds.z <= 0.5 || g_clouds.w <= 0.001`): 5–6 screen-space hashed layers
       driven by `particle_kind` / `amount` / `size` / `speed` / `bokeh`. Each layer maps the
       view ray's yaw/pitch angles `q = (atan2(dir.x, -dir.z), asin(dir.y))` plus camera parallax
       `(dot(cam.xz, right2), cam.y) / depth` into cells (`p = (q + par) / cell + seed`), hashes
       the cell (`fmod(cell, 64)` + 4 seeds → activation/size/pos/phase), keeps one particle
       inside each cell (`margin = rc + 0.01`, `sway` clamped, no neighbor search/clipping), and
       evaluates `rr = length((frac(p) - center) / rc)`: snow layers fall with a life wrap
       (`frac(seed - t * rate)`, fade at 0/0.1/0.9/1 edges) and sinusoidal sway; dust motes
       drift on slow sines and twinkle (`0.22 + 0.78 * tw²`, brighter toward the sun
       `1 + 1.9 * pow(saturate(dot(dir, sun_dir)), 3) * sun_up`); embers rise and flicker. Depth
       culling per layer: `vis = smoothstep(depth * 0.82, depth * 1.05, scene_dist)` from the
       scene depth SRV (sky depth = 1e6). Shape kinds: 0 small soft flake (`pow(1 - rr, 1.6)`),
       1 big bright-rimmed bokeh disc (`1 - smoothstep(0.70, 1.0, rr)` × body, coarse cell
       0.17/0.23 rad, radii 0.032/0.048 rad, alpha 0.14–0.20), 2 dust/sparkle (halo `pow(1-rr,
       1.8)` + core `pow(1-rr, 6)`, warm tint; on gradient/studio backdrops pink tint
       `(0.78, 0.26, 0.56)` + 2.4× bokeh alpha so it reads on pastel white), 3 ember (orange
       `(1, 0.34, 0.07) * 1.3`, halo `pow(1-rr, 2)` + core `pow(1-rr, 7)`). Layers composite
       premultiplied-over (`acc.rgb += (1 - acc.a) * layer.rgb`, `acc.a += (1 - acc.a) *
       layer.a`) and the result blends over the linear HDR scene `hdr = hdr * (1 - a) + rgb`
       (pre-exposure, pre-tonemap). Layer tables: snow 4 flake layers (cells 0.045/0.068/0.095/
       0.130 rad, radii 0.0019/0.0030/0.0050/0.0085 rad, depths 5/9/15/22, densities amount ×
       0.16/0.14/0.13/0.11) + 2 bokeh layers (depths 2.6/1.9, density amount × bokeh × 0.64/
       0.48); dust 3 speck layers (cells 0.040/0.062/0.095, radii 0.0020/0.0032/0.0060, depths
       6/10/15, densities amount × 0.42/0.36/0.24) + 2 glow layers (cells 0.15/0.21, radii
       0.018/0.030, depth 3.5/2.5, density amount × bokeh × 0.80/0.66); embers 3 speck layers
       (cells 0.050/0.080/0.120, depths 6/10/15, densities amount × 0.22/0.20/0.14, rising) +
       2 glow layers (cells 0.16/0.23, density amount × bokeh × 0.50/0.42).
     - **Finishing HDR FX** (linear HDR, pre-exposure, after particles; the whole block is skipped
       when `g_fx.x <= 0.0005 && g_fx.w <= 0.0005`, so an FX-off frame runs no extra taps):
       - **Lens flare** (`lens_flare_at`, strength `g_fx.x`, gated by `g_lens_sun.z`): depth
         occlusion takes 5 scene-distance taps at the sun pixel (centre + ±3 px @720p in x/y,
         reconstructed with `inv_view_proj` + `camera_pos`), averages them and maps
         `vis = smoothstep(110, 420, dist_avg)` (sky/far terrain = 1, near terrain = 0, soft
         silhouette fade). With `d = (uv - sun_uv) * float2(aspect, 1)`, `r = length(d)`:
         (1) warm core glow `(1, 0.80, 0.52) * (exp(-r²*140) + 0.34*exp(-r²*14) + 0.08*exp(-r²*2.6))`;
         (2) faint chromatic halo ring `exp(-((r - 0.295..0.306)/0.034)²)` × 0.045;
         (3) 6-ray burst `(1, 0.88, 0.66) * (|cos 3θ|^44 * exp(-r*22) * 0.75 + |cos 3θ|^8 *
         exp(-r*9) * 0.11)`;
         (4) cool anamorphic streak `(0.72, 0.84, 1) * (exp(-(dy/0.007)²) * exp(-|dx|*5.5) * 0.75
         + exp(-(dy/0.021)²) * exp(-|dx|*3.0) * 0.20)`;
         (5) 6 soft ghost discs at `c = 0.5 + (0.5 - sun_uv) * t` for `t = -0.22, -0.48, -0.86,
         0.36, 0.62, 0.94` (between the sun and centre / mirrored beyond the centre), radii
         0.052/0.100/0.038/0.080/0.128/0.056, amber/teal/warm-white/rose/amber/blue tints,
         layered rim + body (`lens_ghost`), weights 0.34/0.22/0.36/0.22/0.15/0.24. The sum is
         multiplied by `lens_flare * vis` and clamped to 6.
       - **Star filter** (`star_filter_at`, strength `g_fx.w`): soft base from the bright-pass
         half bloom (`t1 * 0.55` + centre tap `* 0.5`, warm-white) plus 6-point ray taps from
         `star_tap` along 3 axes at 0°/60°/120° (`(1,0)`, `(0.5, ±0.866)`), 16 taps per side at
         `3.2 px @720p * height/720` spacing with weights `exp(-k * 0.24)`; axis 0 is warm-white
         `(1, 0.93, 0.80)`, the diagonal axes cool `(0.80, 0.90, 1.0)`. `star_tap` samples the
         crisp HDR scene (`t0`) with a selective highlight gate in exposure-normalized units:
         `thr = clamp(1.3 / exposure, 0.9, 6.0)`, `g = smoothstep(thr, thr * 1.7, maxc)`, sample
         clamped to `4 * thr` — lit snow/flat sky and bright clouds stay below the gate while
         lanterns, the moon, the sun disc and specular glints feed thin rays. Not averaged
         across taps (many taps hit the highlight at the core, one/few taps hit along a ray);
         scaled by `star_filter * 0.105`, clamped to 8. (The half-bloom source alone is too
         blurred — σ ≈ 3.3 px — to trace thin rays beyond a few pixels, so it supplies the soft
         core while the ray taps read crisp HDR highlights.)
     - **Bloom + halation**: `bloom = (0.5 * half + 0.7 * quarter) * lerp(white,
       (1.0, 0.35, 0.12), halation)`; `c = hdr + intensity * bloom + godray` (`godray` = `t4`
       linear sample, already scaled by intensity/radial mask).
     - **Exposure + ACES** Narkowicz: `aces(c * exposure)`.
     - **Contrast** around 0.5: `max((c - 0.5) * contrast + 0.5, 0)`.
     - **Lift + gamma**: `c += lift * (1 - c)`; `c = pow(max(c, 1e-5), 1 / gamma)` (clamped
       gamma 0.25..4).
     - **Saturation + mono**: saturation around luma (`0.2126/0.7152/0.0722`), then
       `lerp(c, luma, mono)`.
     - **Split toning** (after mono, before warmth; skipped when `split_strength <= 0.0005`):
       `l = saturate(luma(c))`, `sb = clamp(split_balance, 0.05, 0.95)`, shadow weight
       `w_sh = 1 - smoothstep(0, sb, l)`, highlight weight `w_hi = smoothstep(sb, 1, l)`; gains
       `sh_gain = lerp(1, shadow_tint.rgb * 2, w_sh * split_strength)`,
       `hi_gain = lerp(1, highlight_tint.rgb * 2, w_hi * split_strength)`;
       `c = max(c * sh_gain * hi_gain, 0)`. A tint of 0.5 per channel is neutral; e.g. teal
       shadows (0.10, 0.55, 0.62) give a (0.2, 1.1, 1.24) gain in the darkest tones.
     - **Warmth + tint**: `r *= 1 + warmth`, `b *= 1 - warmth`, then `c *= tint_rgb`.
     - **3D LUT** (after underwater tint, before vignette; skipped when `lut_strength <= 0.0005`):
       display-referred lookup in sRGB-encoded space. `enc = linear_to_srgb(c)`, `n = t_lut` width
       (texels), `f = enc * (n - 1)`, slice `b0 = floor(f.z)`, `b1 = min(b0 + 1, n - 1)`,
       `fb = f.z - b0`; two linear samples of the strip at `uv = ((f.x + 0.5) / n,
       (b * n + f.y + 0.5) / (n * n))` (texel centres = exact bilinear inside the slice),
       `lut_c = lerp(l0, l1, fb)`, `graded = lerp(enc, lut_c, lut_strength)`,
       `c = srgb_to_linear(saturate(graded))` (decoded so the sRGB RTV encodes once). The strip
       layout is width N, height N*N, row = `b*N + g`, column = `r` (`.cube` order: red varies
       fastest), RGB8 UNORM uploaded by `vx_set_lut`; a 1x1 dummy texel disables the branch
       (`n < 2`).
     - **Vignette**: `1 - vignette * smoothstep(0.22, 1, length((uv - 0.5) * float2(aspect, 1)))`.
     - **Light leaks** (`light_leak_at`, display space after grade + vignette, skipped when
       `g_fx.y <= 0.0005`): 3 overlapping edge-anchored blobs whose anchors slide periodically
       with `leak_phase` (`ph = frac(leak_phase) * 2π`): A amber-orange `(1, 0.52, 0.16)` at the
       left/top-left, B rose-magenta `(0.94, 0.22, 0.40)` at the bottom-right, C an
       amber↔rose-mix at the top-right; centres sit just outside the frame (radius 0.72 / 0.80
       / 0.55 in aspect-corrected units) and move slightly with `sin/cos(ph)`. Each blob
       (`leak_mask`) maps aspect-corrected distance to `p`, warps the radius by drifting 3-octave
       value-noise fbm (`warp = (n1, n2) - 0.5 * 0.95`, slow drift `time * (0.022, -0.016)`),
       shapes `body = 1 - smoothstep(0.18, 0.92, |p + warp|)` and modulates the edge with noise
       (`edge = smoothstep(0.34, 0.68, 0.55*n1 + 0.60*body)`), `m = body * (0.30 + 0.70*edge)`,
       smoothstepped. Sum × `0.88 * leak * breath` (`breath = 0.92 + 0.08*sin(time*0.45 + ph)`),
       saturated; attenuated in deep blacks (`0.72 + 0.28 * smoothstep(0, 0.22, maxc)`) and
       blended as a screen-weighted add `c = saturate(c + leak * (1 - 0.30 * c))`.
     - **Grain**: animated hash noise at `floor(uv * screen) + floor(time * 24) * (17.13, 31.71)`,
       `± grain * 0.16 * (1.20 - 0.70 * luma)` (stronger in shadows), saturate.
     - **Lens dirt** (`lens_dirt_at`, display space after grain, skipped when `g_lens_dirt.x <=
       0.0005`): a 0..1 dirt mask in aspect-corrected space `p = (uv.x * aspect, uv.y)` made of
       (1) broad smudges `smoothstep(0.52, 0.86, dirt_fbm(p * 2.3 + (3.1, 7.4))) * 0.36` (3-octave
       value-noise fbm, 0.5/0.25/0.125 weights, normalised / 0.875); (2) dust specks on a jittered
       10x10 grid - each cell with hash > 0.30 places one soft disc at a hashed position, radius
       `lerp(0.05, 0.18, h)` with `smoothstep(rad, rad * 0.25, dist)` falloff and weight
       `0.20 + 0.42 * h`, searched over the 3x3 neighbouring cells; (3) fine sparse dust on a
       27x27 grid (hash > 0.70, radius 0.08..0.26, weight 0.32); (4) two fine slightly-wavy
       scratches - a near-vertical one at `x = 0.28 * aspect + 0.16 + 0.05 * y + 0.012 sin(5y + 0.7)`
       (width 0.0055, weight 0.55) and a diagonal one through `(0.64 * aspect, 0.50)` with
       direction `(0.852, 0.523)` (width 0.0045, weight 0.50). The mask is multiplied by
       `bright = smoothstep(0.55, 1.0, luma(c))` (so dirt only glints in bright display areas),
       tinted warm-neutral `(1.0, 0.94, 0.84)` and added: `c += dirt_mask * bright * tint *
       (lens_dirt * 0.62)`; the final `saturate(c)` clamps.
     - **Overlay image** (`t_overlay`, display space after lens dirt, before the coverage-alpha
       output; skipped when `g_overlay.w <= 0.5` or `g_overlay.x <= 0.0005`): `overlay_sample_uv`
       maps screen uv into the image for fit mode `g_overlay.z`: Fit (contain, centred) scales by
       `s = (min(1, srcA / screenA), min(1, screenA / srcA))` and returns `inside = false` outside
       `[0, 1]^2`; Fill (cover, centre crop) scales by `s = (max(1, srcA / screenA), max(1,
       screenA / srcA))` (always inside); Stretch uses uv unchanged. The source aspect is
       `g_lens_dirt.y`. The RGBA8 UNORM sample (raw sRGB bytes, straight alpha) is decoded with
       `srgb_to_linear(saturate(rgb))`, blended over the display-linear colour `c` in display
       space (`overlay_blend_mode`): Normal `src`; Screen `1 - (1 - c)(1 - src)`; Add
       `min(c + src, 1)`; Multiply `c * src`; Overlay per channel `c < 0.5 ? 2*c*src : 1 -
       2*(1-c)*(1-src)`; Soft Light W3C/Photoshop (`s <= 0.5`: `c - (1 - 2s)c(1 - c)`, else
       `c + (2s - 1)(D(c) - c)` with `D(c) = ((16c - 12)c + 4)c` for `c <= 0.25`, `sqrt(c)`
       otherwise); finally `c = lerp(c, blended, saturate(src.a) * opacity)`. Alpha output is
       unchanged (coverage alpha from the scene is kept; RGB is blended even where alpha is 0,
       which is invisible in straight-alpha compositing). With FXAA on, the overlay RGB can
       marginally change FXAA's luma-driven edge blending of partial-coverage pixels; with
       `--fxaa off` the alpha channel is bit-identical with and without an overlay image.
     **Alpha:** composite reads `hdr_scene.a` as scene coverage, averages it with the same taps
     in the DOF/tilt-shift scatter, and when the backdrop is Transparent (`g_mist.z == 4`)
     outputs `out.a = saturate(coverage)` (otherwise 1.0). RGB is graded as usual (with the
     black matte sky contributing 0, so partial-coverage edge pixels composite correctly as
     straight alpha). Bloom/lens flare/god rays/particles/light leaks add RGB only (no
     coverage), and the particle "studio backdrop" pink-sparkle branch is restricted to kinds
     1..3 so transparent frames do not get studio-tinted dust. Output goes to the **LDR
     intermediate** (`ldr_color`, RTV slot 10, `B8G8R8A8_UNORM_SRGB`; SRV slot 75 as a UNORM
     view) when `fxaa > 0.5` **or a style card is active**, else straight to the swapchain sRGB
     RTV.
  7. `style_ps` (only when `scene_style` — `style_kind` 1..8 and `style_amount > 0.0005`; kind 0
     or amount 0 skips the draw entirely so the no-style path is byte-identical): reads the LDR
     intermediate (`ldr_color`, raw sRGB bytes via UNORM SRV 75) with `Load()` pixel taps and
     the linear clamp sampler, applies the card in **encoded sRGB space** (full list of card
     maths below), then decodes the result to linear and writes:
     - the **styled LDR target** (`ldr_styled`, RTV slot 11, `B8G8R8A8_UNORM_SRGB`, SRV slot 76
       as a UNORM view) when FXAA is on — `fxaa_ps` then reads slot 76 instead of 75; or
     - the swapchain / still sRGB RTV directly when FXAA is off (e.g. DXR path-traced stills,
       which disable FXAA; the style fields are not disabled in PT mode so the card runs on the
       resolved PT image through the same post tail).
     Alpha (scene coverage for the Transparent backdrop) is carried through: most cards keep
     the centre pixel's alpha (or blend the block-centre alpha for pixelate); CRT blends to 0
     outside the curved tube. All values are clamped to 0..1 before decode so there are no
     negative/overbright outputs.
  7b. **Custom `.vxshader` card pass** (only when `scene_custom_slot >= 0`; takes precedence over
     the built-in `style_ps`): `post_draw_custom` switches to the custom root signature and the
     slot's PSO, binds root constants `b0` = 24 DWORDs (`g_res` = width, height, 1/w, 1/h;
     `g_time_amt` = time_seconds, style_amount, 0, 0; `g_p0` = style_param..style_param4 actual
     values; `g_p1` = 0; `g_col` = style_rgb, 1.0 custom flag; `g_extra` = aspect, 0, 0, 0),
     table `t0` = SRV 75 (graded LDR intermediate, raw sRGB bytes) and the static linear clamp
     sampler `s0`, and draws the fullscreen triangle into the styled LDR target through its
     **UNORM RTV view** (slot 12). The shader returns display-encoded colour (and the coverage
     alpha it chooses), so there is no encode/decode; `fxaa_ps` always runs afterwards from
     SRV 76 (styled LDR) to the swapchain/still sRGB RTV, even when the FXAA setting is off.
  8. `fxaa_ps` (when `fxaa > 0.5`, live and still; also always after a custom card): reads the LDR intermediate (slot 75) or the
     styled LDR target (slot 76, when a style card ran; raw sRGB bytes via the UNORM SRV) and
     runs FXAA 3.11-lite (~9 taps: 2×2 luma range check, edge direction, directional blend in
     encoded space), decodes to linear and writes the swapchain / still sRGB RTV. Alpha rides
     along with the same tap weights as the filtered RGB (early-out passes the centre alpha),
     so anti-aliased silhouettes keep partial coverage in transparent mode. The 2D UI overlay
     is drawn afterwards on the swapchain, so text stays crisp.

### Stylised effect cards (`style_ps`, M19)

One card is active at a time (`SceneParams.style_kind`, `style_amount` 0..1, `style_param` 0..1,
`style_param2` reserved, `style_rgb` ink colour display sRGB 0..1 default black). Pixel sizes
and line widths are scaled by `max(1, floor(screen_h / 720 + 0.5))` so cards read the same at
any output size. `param` maps per card (all clamped 0..1):

| Kind | Card | `param` mapping | Maths summary |
|---|---|---|---|
| 0 | None | — | pass-through; pass not drawn |
| 1 | Cel / Toon | bands `3 + floor(param*3)` (3..6); edge threshold `lerp(0.20, 0.07, param)` | luma `l`, quantised `ql = min(floor(l*bands), bands-1)/(bands-1)`, hue preserved `saturate(rgb/max(l,1e-3)*ql)` mixed 8% toward grey; 3×3 Sobel on encoded luma at ±1 px (×0.25), `e = smoothstep(thr, thr*2.2, mag)`; result `lerp(lerp(orig, cel, amount), ink, e*amount)` |
| 2 | Pixelate | block `round(lerp(4,48,param))` px | block cell `floor(pix/bs)`, colour + alpha from the block-centre `Load()`; `lerp(orig, block, amount)` |
| 3 | Posterize | `levels = round(2 + param*14)` (2..16) | per channel `round(c*(levels-1))/(levels-1)`; `lerp(orig, q, amount)` |
| 4 | Halftone | cell `round(lerp(4,24,param))` px | 45° rotated grid `(x+y, x-y)*0.707/cell`, round dots `r = sqrt(1-luma)*0.72` in cell units, anti-aliased `m = 1 - smoothstep(r-aa, r+aa, dist)` with `aa = 1.5/cell`; 2-tone `lerp(paper white, ink, m)` blended by `amount` |
| 5 | Dither | `levels = round(2 + param*6)` (2..8) | 4×4 ordered Bayer threshold `(B[y&3][x&3]+0.5)/16`; `floor(c*(levels-1)+b)/(levels-1)` per channel; `lerp(orig, q, amount)` |
| 6 | CRT | curvature `param*0.22` | barrel warp `suv = (cc*(1 + k*dot(cc,cc)))*0.5+0.5` (`cc = uv*2-1`); outside `[0,1]` = black (alpha 0), inside samples bilinear with R/B phosphor shift ±0.6 px; 3 px (720p-scaled) scanlines `1 - 0.34*cos`; tri-phosphor mask `lerp(1, 0.80+0.40*trio, 0.55)` over a 3 px RGB cosine trio; tube vignette `1 - 0.30*saturate(dot(cc,cc)*0.5)`; `lerp(orig, crt, amount)` (alpha blends to the tube coverage) |
| 7 | RGB split | shift `lerp(2,16,param)` px × amount | centre-out radial direction (aspect-corrected); R sampled at `uv + dir*shift`, G at `uv`, B at `uv - dir*shift` (clamped bilinear); alpha from centre |
| 8 | Sketch | hatch cell `lerp(6,14,param)` px (720p-scaled) | pencil Sobel edges `smoothstep(0.08, 0.22, mag)`; 45° hatch lines at cell spacing whose width grows with darkness `1 - luma` (`w = 0.16 + 0.30*dark`), second perpendicular crosshatch gated by `smoothstep(0.35,0.65,dark)`; paper tone `lerp((0.94,0.92,0.87), (0.99,0.98,0.95), 1-dark)`; strokes take `ink`; `lerp(orig, sketch, amount)` |

The ink colour applies to Cel's outlines, Halftone's dots and Sketch's strokes. All neighbour
taps use `Texture2D.Load(int3(pixel, 0))` (exact pixel, no filtering) except CRT/RGB-split
resampling; the card never changes geometry/UVs outside CRT's intentional barrel warp.
### Custom `.vxshader` effect cards (M23)

User-authored single-pass HLSL pixel shaders, compiled at runtime by the app with `dxc.exe`
(`-T ps_6_0 -E main -O3 -Qstrip_debug -Qstrip_reflect`, entry `main`, DXBC/DXIL container) and
registered with `vx_style_register_custom(handle, slot, dxil, len)`:

- **Root signature** (`custom_root_sig`, created lazily on the first register):
  `b0` root constants 24 DWORDs (`g_res`, `g_time_amt`, `g_p0`, `g_p1`, `g_col`, `g_extra`),
  one 1-SRV descriptor table `t0` (pixel visibility; the graded LDR intermediate, SRV heap slot
  75), one static sampler `s0` (linear, clamp, pixel visibility). No CBV, no input layout.
- **PSOs**: `custom_pso[slot]` for slots 0..15 (`VX_MAX_CUSTOM_STYLES`), VS = `vx_dxil_custom_vs`
  (from `post.hlsl` / `post_dxil.inc`; declares `uv : TEXCOORD0` **before** `SV_Position` so its
  output registers are TEXCOORD0 @0, SV_Position @1 — matching the input signature of the
  author's minimal `float4 main(float2 uv : TEXCOORD0) : SV_Target`, whose single input the
  compiler assigns to register 0; `post_vs` puts SV_Position @0 / TEXCOORD0 @1 and would fail
  stage linkage), PS = the caller's DXIL, RTV format `B8G8R8A8_UNORM` (RTV heap slot 12, the
  UNORM view of `ldr_styled`), blend off / depth off, fullscreen triangle topology.
  Re-registering a slot waits for GPU idle, releases the old PSO and creates the new one (on
  failure the slot is left empty and `vx_last_error()` is set). `vx_style_clear_custom` releases
  every PSO + the root signature.
- **`.vxshader` contract** (wrapped by the app with a fixed prelude; see `app/README.md`): the
  author writes a leading `//` header (`@name`, up to 4 × `@param id min max default`) and
  `float4 main(float2 uv : TEXCOORD0) : SV_Target`; globals: `cbuffer CustomCard : register(b0)`
  `g_res`, `g_time_amt`, `g_p0` (four param values), `g_p1` (reserved), `g_col` (ink rgb +
  custom flag), `g_extra` (aspect); `Texture2D<float4> g_src : register(t0)` = graded LDR colour
  in sRGB-encoded 0..1 with alpha = scene coverage (transparent backdrop matte);
  `SamplerState g_samp : register(s0)` linear clamp. Return display-encoded colour in the same
  space (zero colour-space math; pass `g_src.a` through to keep a transparent matte). Amount
  (`g_time_amt.y`) is 0..1 and the pass is skipped when amount ≤ 0.0005.
- **Selection**: `SceneParams.style_custom_slot` (slot + 1, 0 = none) → `VxSceneGpu.style2.z`;
  `scene_custom_slot` is resolved in `pack_scene_state` (slot valid + PSO present + amount >
  0.0005) and takes precedence over the built-in `style_kind`. Custom params 0..3 ride in
  `style_param`, `style_param2`, `style_param3`, `style_param4` as ACTUAL values (clamped
  -64..64, not normalised to 0..1); `style_rgb` is still the ink colour.
- **3D LUT upload / SRV slot 77**: `vx_set_lut(handle, rgba, rgba_len, size)` (size N = 2..64,
  `rgba_len == N^3*4`, `.cube` order) uploads an `N x N*N` `R8G8B8A8_UNORM` DEFAULT-heap texture
  through a staging buffer on the upload command list (fence-synced, between frames), rebinds SRV
  slot 77 (`VX_SRV_LUT_SLOT`, post `t5`) and releases the previous LUT. `vx_clear_lut` restores
  the 1x1 white dummy texel created at app init. The composite samples `t5` only when
  `lut_strength > 0.0005` (see the composite LUT bullet above).
- **Native entry points** (`gpu/native/vx_gpu.h` / `abi.blood` / `gpu.blood`):
  `vx_style_register_custom`, `vx_style_clear_custom`, `vx_set_lut`, `vx_clear_lut`;
  Blood wrappers `App.register_custom_style(slot, dxil) -> Result<(), GpuError>` (new
  `GpuError.StyleFailed(str)`), `App.clear_custom_styles()`, `App.set_lut(rgba, size)`,
  `App.clear_lut()`; constants `CUSTOM_STYLE_MAX_SLOTS = 16`, `LUT_MIN_SIZE = 2`,
  `LUT_MAX_SIZE = 64`, `SPLIT_NEUTRAL = 0.5`.
- **M26 native additions:** `vx_set_overlay_image` / `vx_clear_overlay_image` (SRV slot 78,
  composite `t6`; wrappers `App.set_overlay_image(slice, w, h)` / `App.clear_overlay_image()`),
  `vx_open_file_dialog` (wrapper `App.open_file_dialog(title, filter) -> Option<str>`), a new
  `VX_EV_CHAR = 10` event (`WM_CHAR` -> UTF-32 code point in `a`, control chars < 0x20 / 0x7F
  and lone surrogates dropped, UTF-16 surrogate pairs combined via `VxApp.char_pending`; Blood
  `Event.Char { cp }`), `SceneParams.overlay_opacity/overlay_blend/overlay_fit/overlay_enabled/
  overlay_aspect/lens_dirt` + constants `OVERLAY_BLEND_*`, `OVERLAY_FIT_*`, `LENS_DIRT_MAX`.

- `Stats.post` / `Stats.bloom` (flags `VX_STATS_FLAG_POST = 0x40`,
  `VX_STATS_FLAG_BLOOM = 0x80`) report the HDR pipeline.

## Render pass ordering

`vx_frame_begin` only opens the command list. Two lazily-started passes exist:

- **HDR scene pass** (`begin_scene_pass`, started by `vx_scene_begin`): transitions `hdr_scene`
  to `RENDER_TARGET`, clears it (linear dark clear) and the scene depth (`1.0`), binds the HDR
  RTV + writable DSV (slot 0), sets the full-client viewport. `vx_scene_begin` then draws the
  sky fullscreen triangle, binds the world PSO/root state and leaves the scene open for
  `vx_draw_mesh` (opaque + cutout). On the **first** `vx_draw_mesh_blend` call
  `ensure_scene_copy` copies `hdr_scene → scene_copy` and flips the scene depth to
  `DEPTH_READ | PIXEL_SHADER_RESOURCE` (HDR RTV re-bound with the read-only DSV); the water/glass
  PSO draws the translucent meshes sorted back-to-front by the caller.
- **Swapchain overlay pass** (`begin_overlay_pass`, started by `run_post`, `vx_frame_draw` or
  `vx_ui_draw`): transitions the current back buffer `PRESENT → RENDER_TARGET`, optionally
  clears it (gradient / UI-only frames clear; post overwrites every pixel so it does not clear),
  binds the swapchain RTV only (no DSV), sets the viewport.

`vx_scene_end` (or `vx_frame_end` / `vx_ui_draw` if a scene is still open) finishes the scene:
restores the depth to `DEPTH_WRITE` if the copy flipped it, transitions `hdr_scene` to
`PIXEL_SHADER_RESOURCE` and runs the post chain (`run_post`: 6 bloom draws into the ping-pong
targets + the god-ray pass into `godray_target` + the composite into the LDR intermediate RTV 10
+ the style pass (when a card is active) + the FXAA pass onto the swapchain RTV; 8 draws with
neither FXAA nor style, 9 with FXAA or style alone, 10 with both. With `fxaa` off and no style
card the composite writes the swapchain directly). `vx_frame_end` ensures the overlay pass started
(clear for empty frames) and transitions the back buffer `RENDER_TARGET → PRESENT` before
closing/executing; `vx_scene_begin` waits for nothing itself (the per-back-buffer CB slot and
UI vertex ring are safe because `vx_frame_begin` waits on that buffer's fence).

Order within a world frame:
`frame_begin` → `shadow_begin` → `shadow_draw_mesh`* (opaque + cutout casters; app skips
translucent meshes so water does not self-shadow) → `shadow_end` → `begin_scene` (HDR clear →
sky → bind world) → `draw_mesh`* (opaque + cutout) → *(first blend draw: copy + read-only
depth)* → `draw_mesh_blend`* (translucent, back-to-front) → `fx_draw` (optional; pending FX emitters,
HDR additive particles) → `end_scene` (post → swapchain) → `ui_draw` (UI on the swapchain RTV) →
`frame_end`.

Supported frame shapes:

- **gradient only:** `frame_begin` → `draw(time)` → `frame_end`. The gradient draws straight
  into the swapchain overlay pass (unchanged; no HDR/post).
- **sky + world, with shadows (world mode / demo mesh):** the world frame above. In world mode
  the app sorts translucent chunk meshes back-to-front by chunk-center distance to the camera
  each frame (per-chunk granularity); the shadow pass runs first.
- **sky + world without shadows:** skip the shadow calls; `shadow_strength` is forced to 0.
- **gradient + world:** `draw(time)` starts the overlay pass, then `begin_scene` starts the HDR
  scene pass; post overwrites the back buffer, so the gradient is not visible.
- **sky + world + 2D UI (world mode):** `vx_ui_draw(handle, verts, n)` after `vx_scene_end` and
  before `vx_frame_end`; it reuses the overlay pass started by post (no clear) and alpha-blends
  the UI on top of the graded image, so UI colours are unaffected by bloom/tonemap/vignette.
  UI-only frames start the overlay pass with a clear.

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
- **Shader color:** the PS samples the bound texture (the atlas is `RGBA8 UNORM`: white RGB,
  coverage in A), decodes the vertex RGB with the exact sRGB→linear curve, multiplies by the
  sampled RGB, sets `a = color.a * sample.a`, and returns `(linear_rgb * a, a)`; the sRGB RTV
  re-encodes, so token bytes like `#141414` appear exactly as designed. Multiplying by the
  sampled RGB is a no-op for the glyph/fill atlas (RGB is white everywhere) and lets the same
  PSO draw a still's logo image: `vx_still_render` uploads the logo into a temporary
  `R8G8B8A8_UNORM_SRGB` texture, puts its SRV in slot 73, and draws the caller's image quads
  (full 0..1 UV, white vertex color) in a second `ui_draw_batch` pass bound to that texture.
- **Atlas:** one `1024×1024` `R8G8B8A8_UNORM` texture (`VX_UI_ATLAS_DIM`), heap DEFAULT,
  initial state `PIXEL_SHADER_RESOURCE`, SRV in the fixed heap slot `VX_SRV_UI_SLOT = 65`
  (heap cap is 75; slots 66..72 are the HDR/post SRVs, 73 still logo image, 74 god-ray target).
  Texel `(0,0)` is opaque white
  `(255,255,255,255)` and is what solid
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

## Offscreen still renderer (`vx_still_render`)

`vx_still_render(handle, tex_id, width, height, params, opaque, opaque_count, translucent,
translucent_count, overlay, overlay_count, image_quads, image_quad_count, image_w, image_h,
image_rgba, image_rgba_len, out_rgba, out_capacity) -> u64` renders **one complete frame** at
`width × height` (1..`VX_STILL_MAX_EDGE` = 8192 per side; non-multiple-of-4 widths are fine)
using the uploaded texture array `tex_id`, the uploaded meshes named by the two draw lists, the
existing 2048² shadow map, the UI atlas/text engine, and the given `VxSceneParams` (the caller
authors `view_proj` for the target aspect; the post vignette and sky/water screen size use the
still `width`/`height`). It is **synchronous**: call it between frames; it waits for the GPU
fence before reading pixels back and restores every live target, descriptor and pass flag
before returning. Returns `width * height * 4` or 0 (error in `vx_last_error()`).

Pass chain (identical to the live world frame, on temporary resources sized `W×H`):

1. **Shadow pass** — `vx_shadow_begin(light_view_proj)` → `vx_shadow_draw_mesh` for every
   `opaque` draw → `vx_shadow_end` (skipped when `opaque_count == 0` or no shadow pipeline;
   translucent meshes are not shadow casters, matching the app).
2. **HDR scene pass** — `vx_scene_begin(tex_id, params)` on a temporary `RGBA16F` scene target
   + `D32_FLOAT` depth (sky fullscreen triangle, then the world PSO), then `vx_draw_mesh` for
   every `opaque` draw.
3. **Translucent pass** — after the opaque-scene copy + read-only depth flip (`ensure_scene_copy`),
   the shim sorts the `translucent` draws back-to-front by the world-space distance from
   `params->camera_pos` to each mesh's transformed local AABB center (local center recorded at
   `vx_mesh_upload`) and draws them with `vx_draw_mesh_blend` (water/glass PSO).
3b. **FX emitters** — when `vx_set_fx_emitters` left a non-empty pending list, `vx_fx_draw`
   draws the same HDR additive particles as the live loop into the still scene pass at
   `params->time_seconds` (deterministic `--clock` stills, in-app F9 stills, batch, animation
   frames). The PSO is created lazily on the first still that uses emitters; no emitters = no
   draw. DXR path-traced stills ignore emitters (documented gap).
4. **Post chain** — `vx_scene_end` runs the same 6 bloom draws + god-ray pass (temporary
   quarter-res god-ray target, RTV 9 / SRV 74) + composite (1/2 and 1/4 res, DOF/tilt-shift,
   bloom/halation, god rays, exposure, ACES, contrast/lift/gamma/saturation/mono/warmth/tint/
   vignette/grain; the temporary still depth is bound at SRV slot 67 for DOF) onto a temporary
   `B8G8R8A8_UNORM` target with an `_SRGB` RTV (slot `VX_RTV_STILL_SLOT = 8`). The still uses the
   app's pending local light list (set with `vx_set_lights`) through the same per-frame light
   buffer slot 0, `params.emissive_gain` / `leaf_translucency` / `godray_*` tail fields, and the
   pending FX emitter list (step 3b).
5. **Overlay** — if `overlay_count > 0`: upload dirty text atlas rows (`vx_text_take_dirty`, same
   as `vx_ui_draw`) and draw `overlay` with the UI PSO sampling the glyph/fill atlas (slot 65,
   ring slot 0). If `image_quad_count > 0`: the logo `image_rgba` (`image_w × image_h` straight
   RGBA8, top-down) is staged through an UPLOAD buffer into a temporary
   `R8G8B8A8_UNORM_SRGB` texture (SRV slot 73) and `image_quads` (full 0..1 UV, white vertex
   color) are drawn with the same UI PSO (ring slot 1). Both draw on top of the graded sRGB
   target, unaffected by post; the overlay batch is the caller's composition (frame guide,
   credits, placeholder mark) — never editor chrome.
6. **Readback** — the still target transitions to `COPY_SOURCE`, `CopyTextureRegion` into a
   READBACK buffer with a 256-byte-aligned row pitch; after `ExecuteCommandLists` + fence signal
   + wait, rows are mapped and BGRA8 is swizzled to tightly packed RGBA8 (alpha copied) into
   `out_rgba`.

**Transparent alpha matte (`backdrop_kind = 4`):** the scene target is RGBA16F, so alpha flows
through the HDR scene: the clear uses alpha 0, `sky_ps` returns `(0, 0, 0, 0)`, `world_ps`
writes alpha 1 for every surviving fragment (cutout pixels below 0.5 are still clipped, so sky
shows through with alpha 0), the water/glass PSO already outputs alpha 1 (blend with src alpha 1
overwrites), and the composite/FXAA passes carry the coverage alpha into the still target (see
post chain step 6/7). The overlay UI PSO uses premultiplied `ONE / INV_SRC_ALPHA` blend for both
colour and alpha, so credits/logo/borders composite into the matte with the usual `over` rule
(opaque bars/borders stay opaque; text keeps partial coverage). `vx_still_render` readback copies
the A byte. Approximation: RGB of transparent pixels is still graded (lift/grain/leak may leave
hidden colour); bloom/flare/particles over alpha-0 sky do not add coverage, so glows and snow
over pure sky are not visible after compositing.

**DXR path-traced stills (params->pt_samples >= 1):** when DXR 1.1 is available (->dxr_ok),
the still runs the path tracer instead of steps 1–4 and then rejoins the same tail. After the
PT resolution writes linear HDR into the temporary HDR target (RTV 3), 
un_post applies the
unchanged post chain and overlay/readback follow exactly as above. The log line becomes
still: WxH, pathtrace N spp B bounces, K opaque -> bytes in ms. The raster path is untouched
and remains the default; on DXR-less devices / VX_NO_DXR=1 the shim logs a fallback note and
runs steps 1–6 unchanged. still_count / VX_STATS_FLAG_STILL are updated for PT stills too.

Implementation notes:

- The live swapchain, its back buffers, and the live scene/depth/bloom resources are never
  touched. The still swaps its temporary targets into the `VxApp` scene fields, sets
  `still_active` (so `begin_overlay_pass`, `run_post` composite and `set_full_viewport` target
  `still_target` at `W×H`), rewrites the fixed descriptors (RTV 3..7 + 9, DSV 0/2, SRV 66..72 +
  74), and
  uses back-buffer 0's command allocator/list + scene CB slot while the GPU is idle
  (`wait_gpu_idle` first). On exit it restores the saved fields and recreates the live depth and
  scene views, releases all temporary resources (no cross-call cache), records
  `still_count++` / `last_still_ms`, and (with `VX_LOG=1`) logs
  `still: WxH, N opaque, M translucent, K overlay verts, J image verts -> bytes in ms`.
- `VX_STATS_FLAG_STILL = 0x100` (`Stats.still`) is set after the first successful still.
- The still uses only back-buffer 0's UI vertex ring slots 0 and 1 and waits for its own fence
  before returning, so the next live frame (which executes after the still on the same queue)
  cannot race on the mapped ring.
- All temporary resources are released at the end of each call, so repeated stills recreate the
  targets (a few ms of allocation); there is no target cache yet.

## DXR 1.1 path-traced stills (`pathtrace.hlsl`, `pt_denoise.hlsl`, `pathtrace_resolve.hlsl`)

**M21 polish (2026-12-23):** à-trous edge-avoiding denoiser with primary-hit guides (normal/depth,
albedo/coverage + deterministic cloud-opacity sky guide; `pt_denoise` param, default on), per-mesh
BLAS cache reused across stills until `mesh_revision` changes, PT parity for the mist band/cloud
sea (hit mist + horizon void ray march) and the volumetric cloud slab (14-step march in Miss),
plus backlit foliage translucency. Raster output is unchanged (shader sources untouched, shared
`SceneParams` additions only append the PT-only field).

Opt-in offscreen still renderer selected by `VxSceneParams.pt_samples >= 1` (0 = raster default);
the live viewport and the default still chain stay raster. Capability is queried once after device
creation: `CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5)` → `RaytracingTier` (the RTX 3060
Laptop reports tier 1.2). `dxr_ok = tier >= D3D12_RAYTRACING_TIER_1_1 && !VX_NO_DXR`; the log
prints `raytracing: tier 1.2 (DXR 1.1+ available)` (or `disabled by VX_NO_DXR=1` /
`raytracing: unavailable`). `VxStats` carries `dxr_tier` and `VX_STATS_FLAG_DXR = 0x200`
(`Stats.dxr`, `Stats.dxr_tier`). If DXR is unavailable, pipeline init failed, `VX_NO_DXR=1`, or
the still has no opaque draws, `vx_still_render` logs `still: path tracing unavailable (...);
falling back to raster` and runs the raster chain unchanged (exit 0, raster output).

Pipeline objects (created once at init when DXR is available; `pt_ready`):

- **Global root signature** (visibility ALL, static sampler `s0` linear wrap/clamp):
  - `b0` root CBV — per-sample constants `VxPtGpu` (352 B, mirrors cbuffer `PtScene`):
    `inv_view_proj`, `camera_pos`, `sun_dir/sun_color`, `sky_zenith/sky_horizon/ground_color`,
    `fog` (rgb + start) / `fog2` (end), `mist_color`/`mist` (base Y, falloff, backdrop kind, ortho
    flag), `moon`, `sky_extra` (stars, time, aspect), `backdrop_a/b`, `extra` (emissive gain,
    leaf translucency, ambient strength, water level), `pt` (width, height, bounces,
    sample_index), `pt2` (light count, sun cone cos, water wave, cloud cover), `clouds`
    (altitude, thickness, speed, pt_denoise flag).
  - `b1` root CBV — local lights (2048 B, same 64 × `VxLight` layout as the raster light buffer).
  - root SRVs `t0` unified vertices (`StructuredBuffer<PtVertex>`, 32 B/vertex), `t1` unified
    indices (`StructuredBuffer<uint>`), `t2` mesh records (`StructuredBuffer<PtMeshRecord>`,
    64 B: index/vertex offsets + 3×4 model rows).
  - descriptor table with `t3` albedo `Texture2DArray` + `t4` TLAS, from a dedicated 2-slot
    shader-visible heap `pt_heap` (slot 0 = texarray SRV, slot 1 =
    `D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE` descriptor written with
    `CreateShaderResourceView(NULL, &srv, ...)` pointing at the TLAS GPU VA).
  - `u0` root UAV — accumulation `RWStructuredBuffer<float4>`.
  - `u1`/`u2` root UAVs — denoiser guide buffers `guide0` (primary-hit world geometric normal xyz +
    hit distance; miss: 0, 1e5) and `guide1` (primary-hit linear albedo rgb + coverage 0/1; miss:
    deterministic cloud opacity rgb, coverage 0). Written on sample 0 only when `g_clouds.w > 0.5`
    (when the denoiser is off the UAVs are bound to the acc buffer as an unused dummy).
- **State object** (`D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE`): DXIL library
  `pathtrace_dxil.inc` (`dxc -T lib_6_3`) with exports `RayGen`, `Miss`, `ClosestHit`, `AnyHit`;
  hit group `TriangleHitGroup` = AnyHit + ClosestHit (`D3D12_HIT_GROUP_TYPE_TRIANGLES`); shader
  config payload 48 B / attribute 8 B; pipeline config max recursion depth 8 (primary + up to 4
  bounces + 1 shadow ray); subobject-to-exports associations for shader and pipeline config;
  global root signature. Shader binding table: one 192 B mapped UPLOAD buffer with 3 × 64 B
  records (RayGen, Miss, TriangleHitGroup) filled from `ID3D12StateObjectProperties::
  GetShaderIdentifier`.
- **À-trous denoiser** (`pt_denoise.hlsl` → `pt_denoise_dxil.inc`, compute PSO `pt_denoise_pso`,
  root signature `pt_denoise_rs`): `b0` root constants 8 dw = `(scale, width, height, step_px)`
  and `(k_normal, k_depth, k_albedo, unused)`; `t0..t2` root SRVs (source, guide0, guide1);
  `u0` root UAV (destination); `[numthreads(8,8,1)]` dispatched over `ceil(W/8) × ceil(H/8)`.
  5×5 B3-spline kernel (`[1,4,6,4,1]/16` product) with edge-stopping weights `spatial × normal ×
  depth × albedo × coverage`: normal `exp(-24·(1 − dot(n0,n1)))` (0 across hit/miss, 1 for
  miss/miss), relative depth `exp(-16·|d1−d0|/min(d0,d1))`, albedo `exp(-6·|a1−a0|)` (sky misses
  use cloud opacity as the albedo feature so cloud edges survive), coverage
  `1 − smoothstep(0.15, 0.6, |cov1−cov0|)`. Alpha/coverage passes through unchanged (center
  coverage). Miss/sky pixels (normal 0) only filter with steps ≤ 4 px (passes 3/4 leave sky
  radiance untouched so clouds are not smeared).
- **Resolve**: separate root signature (`b0` root constants 4 dw = inv_samples/width/height/
  denoise flag, `t0` root SRV accumulation, `t1` root SRV denoised buffer — bound to acc when
  denoise is off) and fullscreen PSO `pt_resolve_pso` (`resolve_vs`/`resolve_ps`, RTV
  `R16G16B16A16_FLOAT`). `resolve_ps` reads `g_dn[idx]` when `r0.w > 0.5`, else
  `g_acc[idx] * r0.x`.
- **Per-sample constants**: mapped UPLOAD ring `512 × 512 B` (`VX_PT_CB_SLOTS`), one slot per
  sample so all `DispatchRays` calls can be recorded in one command list with different
  `sample_index`; a 2048 B mapped UPLOAD copy of the pending local lights is uploaded per still.
- **Geometry cache** (`pt_cache_vb`/`pt_cache_ib`, keyed by `mesh_revision`, bumped by every
  `vx_mesh_upload`/`vx_mesh_destroy`): every live mesh's vertex/index buffers are copied into two
  DEFAULT buffers at 256-byte-aligned offsets, left in `NON_PIXEL_SHADER_RESOURCE`; per-slot
  element offsets are cached in `pt_cache_voff`/`pt_cache_ioff`. Indices stay local to their mesh
  (the hit shader adds `vertex_offset`). CardyCraft radius 5: ~109.5 MB vertex + 20.5 MB index
  cache, reused across repeated stills (~stable across F9), freed on revision change/destroy.
- **BLAS cache** (`pt_blas[]`, `pt_blas_vc[]`, `pt_blas_ic[]` per mesh slot): a unique mesh's
  BLAS is reused across stills when the slot's cached resource exists with the same vertex/
  index counts (the geometry cache is unchanged because `pt_cache_ensure` only rebuilds on a
  `mesh_revision` bump). `pt_cache_release` (revision change, app destroy, pipeline release)
  releases every cached BLAS. Newly built BLAS are committed to the cache only after the still's
  fence wait succeeds; borrowed BLAS are addref'd for the duration of the still. Still log:
  `(blas N reused, M built)`.

Per still (`pt_still_record`, between frames after `pt_cache_ensure` + `wait_gpu_idle`):

1. **TLAS instances + mesh records**: one instance per `opaque` draw followed by one per
   `translucent` draw (`InstanceID` = record index, `InstanceContributionToHitGroupIndex` = 0,
   `Flags = TRIANGLE_CULL_DISABLE`); each record holds the mesh cache offsets and the draw's
   column-major model rows transposed to 3×4 (`world = r0*x + r1*y + r2*z + w`). Unique meshes
   get one **BLAS** each (reused from the per-mesh cache when unchanged, else built):
   `D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES`, flags NONE, `IndexFormat = R32_UINT`,
   `VertexFormat = R32G32B32_FLOAT` with `VertexBuffer.StrideInBytes = 32` (position at offset 0),
   `IndexBuffer`/`VertexBuffer.StartAddress` at the mesh's cache slice. Prebuild info from
   `ID3D12Device5::GetRaytracingAccelerationStructurePrebuildInfo`; BLAS resources are DEFAULT
   buffers created with `ALLOW_UNORDERED_ACCESS | RAYTRACING_ACCELERATION_STRUCTURE` in state
   `RAYTRACING_ACCELERATION_STRUCTURE`. One DEFAULT scratch buffer holds a 256-byte-aligned slice
   per newly built BLAS plus the TLAS build (reused BLAS need no slice; no reuse hazards). Builds
   are recorded on the still's command list
   (`ID3D12GraphicsCommandList4::BuildRaytracingAccelerationStructure`) with global UAV barriers:
   BLAS builds → barrier → TLAS build → barrier → DispatchRays. The TLAS, scratch, instance/record
   upload buffers, accumulation buffer and (when denoise is on) the two guide + two ping-pong
   buffers are released right after the still's fence wait — bounded per-still transient memory
   (5 × 16 B/pixel for acc + guides + 2 ping-pong = 73.7 MB at 1280×720, 59 MB of it denoise-only).
2. **Accumulation buffer**: `W*H` `float4` UAV buffer (`ALLOW_UNORDERED_ACCESS`, initial
   `UNORDERED_ACCESS`; 16 B/pixel → 14.7 MB at 1280×720, 133 MB at 4K transient), bound as root
   UAV `u0`.
3. **DispatchRays** `W×H×1` once per sample (`pt_samples` 1..512): each dispatch rebinds root
   param 0 to sample slot `s` (`SetComputeRootConstantBufferView`) and the shader also binds
   `pt_state` via `SetPipelineState1` + compute root signature/heap once; root UAVs `u1`/`u2`
   bind the guide buffers (or the acc VA when denoise is off). A UAV barrier on the accumulation
   buffer separates samples. Sample 0 writes the accumulator + guides, later samples add
   (`g_acc[idx] += val`), so no clear pass is needed.
4. **Denoise** (when `pt_denoise > 0.5`): transition acc + guides `UNORDERED_ACCESS →
   NON_PIXEL_SHADER_RESOURCE`; `pt_denoise_pso` runs 5 compute dispatches with steps 1, 2, 4, 8,
   16: pass 0 reads `acc * (1/samples)` and writes `dn_a`; passes 1..4 ping-pong `dn_a ↔ dn_b`
   (`scale = 1`); each pass transitions its destination `NON_PIXEL → UNORDERED_ACCESS`, dispatches,
   transitions back and issues a global UAV barrier. The final result is in `dn_a`
   (`NON_PIXEL → PIXEL_SHADER_RESOURCE` for the resolve PS). Constant weights: `k_normal 24`,
   `k_depth 16`, `k_albedo 6`; `dn_a`/`dn_b` are created in `NON_PIXEL_SHADER_RESOURCE` (UAV
   initial state for guides/acc).
5. **Resolve**: transition accumulation `UNORDERED_ACCESS (or NON_PIXEL when denoised) →
   PIXEL_SHADER_RESOURCE`, bind the still HDR target (RTV slot 3, `RGBA16F`) + `pt_resolve_pso`,
   bind `t0` acc and `t1` `dn_a` (or acc when denoise off), draw a fullscreen triangle that writes
   the denoised RGBA (coverage alpha preserved) or `acc.rgb / samples` / `acc.a / samples`, then
   transition the HDR target back to `PIXEL_SHADER_RESOURCE`.
6. **Post tail**: `run_post` runs the unchanged raster post chain on that HDR image (bloom,
   god rays, lens flare/star filter/leak, screen-space particles, exposure/ACES/contrast/lift/
   gamma/saturation/mono/warmth/tint/underwater tint/vignette/grain) into the still sRGB target;
   overlay, logo image and readback reuse the raster tail unchanged. In PT mode `pack_scene_state(
   ..., pt_mode = true)` disables DOF/tilt-shift (there is no raster depth buffer), forces FXAA
   off (accumulation already anti-aliases), zeroes shadow strength and stores `pt = {samples,
   bounces, 1, 0}` in the scene CB.

Transport (`pathtrace.hlsl`):

- **RayGen**: per-sample Halton(2,3) sub-pixel jitter → NDC → world ray via `inv_view_proj`
  (perspective: origin = camera, direction = far − camera; orthographic when
  `|view_proj[11]| < 0.5`: origin = near-plane point, direction = far − near). Payload (48 B):
  `{radiance, throughput, rng, depth, flags (bit0 primary hit, bit1 shadow ray, bit2 shadowed),
  primary_t}`; RNG = PCG-hashed pixel/sample seed + per-step LCG; `TraceRay` with
  `RAY_FLAG_NONE`, mask 0xFF, recursion via Callable/ClosestHit calls. After the path: primary-hit
  distance fog toward `fog_color` (smoothstep between `fog_start`/`fog_end` using `primary_t`),
  then the **mist band** at the hit world position `origin + dir * primary_t` (same formula as
  `world.hlsl apply_mist`: `h = max(y − base, 0)`, `f = clamp(density·exp(−h/falloff)·wisp, 0, 0.97)`
  with the drifting 2D value-noise wisp `0.78 + 0.44·noise(xz·0.11 + time·(0.05, −0.035))`,
  `lerp(radiance, mist_color, f)`; skipped when density ≤ 0.0005), radiance sanitized/clamped to
  256, coverage alpha (primary hit = 1; miss = 0 only for `backdrop_kind == 4`), written to
  `g_acc[px.y * W + px.x]`.
- **Miss**: `sky_color(dir, WorldRayOrigin(), jitter)`. Backdrop overrides: StudioWhite
  `(2.05, 2.05, 2.10)`, Solid `backdrop_a`, Gradient smoothstep mix `backdrop_b → backdrop_a` on
  `dir.y`, Transparent black. Kind 0: same analytic sky as `sky.hlsl` (horizon→zenith
  `pow(saturate(y), 0.32)`, below-horizon fog blend, sun-azimuth horizon scatter, sun halo/disc,
  moon disc + maria + glow, two-tier twinkling hash starfield) then the **volumetric cloud slab**
  march from `sky.hlsl` in the ray's frame: intersect `[cloud_altitude, cloud_altitude +
  cloud_thickness]` clamped to t ≤ 720 blocks, 14 jittered steps (per-pixel/per-sample hash
  jitter), 3-octave 3D value-noise fbm density (`scale 0.024`, y squash 0.78, wind drift `time *
  cloud_speed * 12` along `(0.90, 0.40)`, cover threshold/spread + rounded height profile), 3
  two-octave sun-transmittance taps toward the sun (or moon at night), Beer-Lambert `exp(-tau *
  0.075)`, powder, sky ambient, forward-scattered silver lining, front-to-back transmittance,
  horizon/dist fades; composited `col·(1−cloud_a) + acc·fade`.
  Primary misses (payload depth 0) with `dir.y < 0.03` additionally run **mist ray integration**
  (`mist_ray_color`): 12 steps over 220 blocks with per-sample stochastic start jitter,
  extinction `density · exp(-max(y − base,0)/falloff) · wisp · 0.10` per block, transmittance
  `exp(-tau)`, `lerp(mist_color, sky_col, T)` — downward void rays under the slab form the
  cloud sea (diorama) and near-horizon rays get a soft mist band; upward sky rays stay analytic +
  clouds (raster parity: mist never veils the open sky). On sample 0 primary misses with the
  denoiser on, Miss also writes the miss guides (`guide0 = (0,0,0,1e5)`, `guide1 = (ca,ca,ca,0)`
  where `ca` is a deterministic 8-step cloud-opacity march `sky_cloud_alpha_guide`). Shadow rays
  skip the miss contribution via the payload flag; secondary bounce misses use the same sky +
  clouds from the bounce origin.
- **AnyHit**: alpha cutout (`flags & 0x04`) samples the albedo texture and `IgnoreHit()` when
  alpha < 0.5 (also applies to shadow rays); shadow rays (`flags & 0x02`) `IgnoreHit()`
  translucent hits (`flags & 0x08` → transparent shadows, approximate) and otherwise set the
  `shadowed` payload bit.
- **ClosestHit**: fetches the triangle via `g_recs[InstanceID()]`, `g_indices[rec.index_offset +
  PrimitiveIndex()*3 + k]`, `g_vertices[rec.vertex_offset + i]`; interpolates local pos/normal/uv
  with barycentrics; transforms to world with the record's 3×4 rows; decodes i8 normal (`/127`),
  flags, layer from vertex 0, RGBA8 vertex tint (`pow(2.2)`); samples the sRGB albedo array at mip
  0; `albedo = tex.rgb * tint`; AO factor `lerp(0.55, 1, (flags & 3) / 3)`; emissive (`0x20`)
  adds `albedo * emissive_gain * 3.0`; metal (`0x80`) scales diffuse ×0.35 and sets `F0 = albedo`
  with a tighter GGX lobe. The geometric normal is flipped to face the incoming ray (two-sided).
  - **Sun NEE** (cone-sampled direction, half-angle `VX_PT_SUN_CONE_RAD = 0.014 rad` ≈ 0.8° for
    soft penumbras) + cutout-aware shadow ray (`ACCEPT_FIRST_HIT_AND_END_SEARCH |
    SKIP_CLOSEST_HIT_SHADER`), diffuse Lambert + GGX specular (`F0 = 0.04` dielectric / albedo
    metal, roughness 0.55 / 0.30).
  - **Backlit foliage translucency** (`flags & 0x40`): same as `world.hlsl` — `leaf_t =
    leaf_translucency · 2.4`, `back = saturate(dot(−N, sun_dir)·0.8 + 0.2)`, a shadow ray along
    `sun_dir` gives `trans_shadow = blocked ? 0.5 : 1`, adds `albedo · sun_color · leaf_t · back ·
    trans_shadow` plus the `albedo · sky_horizon · 0.08 · (0.5 + 0.5·back)` ambient floor.
  - **Local point light NEE** over up to 64 lights from `b1`: `att = saturate(1 − d²/r²)²`,
    Lambert + GGX (×2.4/×2.2 gain), shadow ray shortened to `max(dist − 0.95, 0.02)` so the
    emissive block housing the light does not shadow its own pool; zero-contribution lights are
    skipped before tracing.
  - **Indirect bounce**: cosine-weighted hemisphere around N, `throughput *= albedo * ao *
    (metal ? 0.35 : 1.0)`, `depth += 1`, recursive `TraceRay` while `depth < pt_bounces` (1..4).
  - **Water / glass / ice (`flags & 0x08`; `0x10` = water)**: approximated dielectric — Fresnel
    (`F0 = 0.02` water / `0.04` glass) stochastic choice between mirror reflection
    (`reflect(ray_dir, N)`) and straight-through tinted transmission (water: `lerp((0.66, 0.84,
    0.94), albedo, 0.30) * 0.90`; glass/ice: `albedo * 0.80`), with direct GGX sun/local-light
    glints (roughness 0.10 / 0.22). Water top faces get an animated two-sine-train ripple normal
    (`water_wave` = `pt2.z`). Counts as one depth step. No refraction bending, no Beer–Lambert
    depth absorption, no caustics/foam.

PT limits / approximations (Phase 1 + M21 polish): denoiser is a 5-pass à-trous filter (no
OIDN/ML, no temporal reuse across stills, no irradiance demodulation — it filters radiance with
albedo/normal/depth/coverage/cloud-opacity edge weights; guidance edge quality depends on the
guides, sky only filtered at steps ≤ 4 px); TLAS is rebuilt per still, per-mesh BLAS cached until
mesh upload/destroy; transparent shadows for translucents; no DOF/tilt-shift in PT; screen-space
particles still run in the post composite; lens-flare sun occlusion reads the empty PT scene depth
(far plane → flare never occluded by geometry); clouds are the same 14-step slab march as raster
(no cloud shadows on terrain, no temporal reprojection, horizon rays only above `dir.y ≥ 0.03`
get the mist sea); derived micro-PBR normals, caustics, Beer-Lambert water absorption,
underwater fog and caustics are not simulated; transparent matte works via accumulated coverage
alpha (denoise preserves center coverage and never filters across coverage edges).

## C ABI (`vx_gpu.h`)

All handles are opaque `u64` (0 invalid). Strings are UTF-8 NUL-terminated; `vx_last_error()`
is always non-NULL (empty when none). The shim never writes to stdout. Slice parameters in the
Blood `extern service` pass `(ptr, size_t count)`; fixed-size pointer params use `@ptr`.

| Function | Notes |
|---|---|
| `u32 vx_adapters(VxAdapterInfo *out, u32 cap)` | Enumerates via `IDXGIFactory6::EnumAdapterByGpuPreference(HIGH_PERFORMANCE)` then remaining `EnumAdapters1` entries (WARP/software included), de-duplicated by LUID. Fills up to `cap` (shim cap 16) and returns count found. First non-software adapter gets `VX_ADAPTER_DEFAULT`. |
| `u64 vx_app_create(const char *title, u32 w, u32 h, i32 adapter_index, u32 flags)` | Creates hidden window + device/swapchain + depth, then shows it unless `VX_APP_HIDDEN` (`0x4`, headless: window stays hidden, frame pump/swapchain/still paths unchanged). `adapter_index = -1` picks the default high-performance adapter; `flags = VX_APP_ALLOW_WARP | VX_APP_ALLOW_TEARING | VX_APP_HIDDEN` (all optional). On failure returns 0 and sets `vx_last_error()`. |
| `u32 vx_app_poll(u64 h, VxEvent *out, u32 cap)` | Pumps Win32 messages and drains queued events (up to `cap`; leftovers stay queued). |
| `bool vx_app_should_quit(u64 h)` | True after `WM_CLOSE` / `WM_QUIT`; window stays alive until destroy. |
| `bool vx_app_set_title(u64 h, const char *title)` | UTF-8 → `SetWindowTextW`. |
| `bool vx_app_resize(u64 h, u32 w, u32 h)` | Waits GPU idle, releases back buffers, `ResizeBuffers` with the original flags, recreates RTVs, the scene depth (DSVs + SRV), the HDR scene target, scene copy and half/quarter bloom targets (+ RTVs/SRVs). Zero sizes are ignored. |
| `bool vx_frame_begin(u64 h)` | Waits the frame-latency waitable object and the back buffer's fence, resets its allocator, opens the command list, resets per-frame pass flags. |
| `bool vx_frame_draw(u64 h, f32 time_seconds)` | Starts the swapchain overlay pass if needed (clear), then draws the fullscreen gradient with root constants `b0` (time, width, height, aspect). Should be called before `vx_scene_begin`. |
| `u64 vx_frame_end(u64 h)` | Auto-closes a left-open shadow pass, finishes an open scene (runs post), starts the overlay pass if nothing was drawn (clears), transitions the back buffer to `PRESENT`, closes, `ExecuteCommandLists`, fence `Signal`, `Present(sync_interval, flags)`. Returns packed bits: bit 0 `VX_FRAME_OK`, bit 1 `VX_FRAME_DEVICE_REMOVED`, bits 32..63 presented frame count. |
| `bool vx_shadow_begin(u64 h, const f32 *light_view_proj16)` | Starts the depth-only shadow pass: must run after `frame_begin` and before the main pass; transitions the 2048² shadow map to `DEPTH_WRITE`, clears to 1.0, binds shadow PSO/root sig + light view-proj root constants, sets 2048² viewport/scissor. |
| `bool vx_shadow_draw_mesh(u64 h, u64 mesh_id, const f32 *model16)` | Inside the shadow pass: sets the model root constants and draws the mesh's indices with the position-only shadow VS. |
| `bool vx_shadow_end(u64 h)` | Ends the shadow pass: transitions the shadow map to `PIXEL_SHADER_RESOURCE`, marks this frame's shadow map valid for `vx_scene_begin`. |
| `bool vx_scene_begin(u64 h, u64 tex_id, const VxSceneParams *params)` | Starts the HDR scene pass (linear clear + depth clear, HDR RTV + writable DSV), fills the per-frame 768-byte scene CB slot (688-byte struct zero-padded; incl. `inv_view_proj`, shadow fixup, screen size, clamped post/sky/cloud/particle/FX + style-card/LUT/split/sharpen extras, `lens_sun` sun projection), draws the sky fullscreen triangle (depth off, `Stats.sky`), then binds the world PSO/root state. Returns false on invalid/stale `tex_id`, null params, missing world PSO, or HDR/post targets unavailable. |
| `bool vx_draw_mesh(u64 h, u64 mesh_id, const f32 *model16)` | Inside a scene: binds the opaque/cutout world PSO + root state, model root constants (model matrix + white tint), mesh VB/IB, issues `DrawIndexedInstanced`. |
| `bool vx_draw_mesh_blend(u64 h, u64 mesh_id, const f32 *model16)` | Inside a scene: on the first call copies `hdr_scene → scene_copy` and flips the depth to read-only PSR state; binds the water/glass PSO (t2 scene_copy, t3 scene depth) + root state, alpha blend, depth write off. Falls back to the translucent world blend PSO (or opaque PSO) if the water pipeline is unavailable. Call after opaque draws, sorted back-to-front. |
| `bool vx_scene_end(u64 h)` | Ends the active scene: restores the depth state, runs the bloom + god-ray + composite post chain onto the swapchain (starting the overlay pass), leaves the back buffer ready for `vx_ui_draw`. False if none was active. |
| `bool vx_style_register_custom(u64 h, u32 slot, const u8 *dxil, size_t dxil_len)` | Registers a runtime-compiled `.vxshader` pixel shader (ps_6_0 DXIL, entry `main`, DXBC container, ≥ 28 bytes) into custom PSO slot 0..15 (`VX_MAX_CUSTOM_STYLES`): lazily creates the custom root signature (b0 root constants 24 DWORDs, t0 SRV table, static linear clamp s0), waits GPU idle when replacing an existing slot, creates the PSO (VS `vx_dxil_custom_vs`, RTV `B8G8R8A8_UNORM`). On failure the slot is cleared and `vx_last_error()` is set. Between frames. Wrapped by `App.register_custom_style(slot, dxil)`. |
| `bool vx_style_clear_custom(u64 h)` | Waits GPU idle if any custom PSO exists, releases all 16 custom PSOs + the custom root signature. Wrapped by `App.clear_custom_styles()`. |
| `bool vx_set_lut(u64 h, const u8 *rgba, size_t rgba_len, u32 size)` | Uploads a 3D LUT strip: `size` N in 2..64, `rgba_len == N^3*4` RGBA8 in `.cube` order (r fastest; row = b*N + g, column = r), display-referred output values 0..255. Creates an `N x N*N` `R8G8B8A8_UNORM` texture, copies via the upload command list (fence wait), rebinds SRV slot 77 (post `t5`) and releases the old LUT. On failure the previous LUT stays bound. Between frames. Wrapped by `App.set_lut(rgba, size)`. |
| `bool vx_clear_lut(u64 h)` | Restores the 1x1 white dummy LUT at SRV 77 (the composite LUT branch then no-ops). Wrapped by `App.clear_lut()`. |
| `bool vx_set_overlay_image(u64 h, const u8 *rgba, size_t rgba_len, u32 w, u32 h)` | M26: uploads a user overlay image (`w` x `h`, each side 1..16384, `rgba_len == w*h*4` straight RGBA8 top-down; raw display-sRGB bytes) as an `R8G8B8A8_UNORM` texture via the upload command list (fence wait, between frames), rebinds SRV slot 78 (`VX_SRV_OVERLAY_SLOT`, post `t6`) and releases the previous image. On failure the previous image stays bound. Wrapped by `App.set_overlay_image(rgba_slice, w, h) -> Result<(), GpuError>`. |
| `bool vx_clear_overlay_image(u64 h)` | Restores the 1x1 fully transparent dummy overlay image at SRV slot 78 (a no-op in composite because the blend is weighted by source alpha). |
| `bool vx_open_file_dialog(u64 h, const char *title_utf8, const char *filter_utf8, char *out_utf8, size_t out_cap)` | M26: modal `IFileOpenDialog` file picker (`FOS_FILEMUSTEXIST \| FOS_FORCEFILESYSTEM \| FOS_PATHMUSTEXIST \| FOS_NOCHANGEDIR`, no `FOS_PICKFOLDERS`, owner = app hwnd, same STA COM handling as the folder picker). `filter_utf8` is a UTF-8 wildcard list like `"*.png;*.jpg;*.jpeg;*.webp;*.bmp"` (shown as "Images" + "All files (*.*)"), or newline-separated `"Label\|patterns"` groups (up to 7 + the All files fallback). UTF-8 path out, truncated on a code-point boundary. Test hook: env var `VOXEL_TEST_FILE_PICK=<file>` returns that path immediately without showing a dialog. Wrapped by `App.open_file_dialog(a, title, filter) -> Option<str>`. |
| `bool vx_set_lights(u64 h, const VxLight *lights, u32 count)` | Replaces the world-space coloured local light list (0..`VX_MAX_LIGHTS` = 64, each 32 B: `pos[3]`, `radius`, `color[3]`, `intensity`). Stored on the app; persists across frames and `vx_still_render`; copied into the per-back-buffer 2048 B light slot at `vx_scene_begin` (`params.light_count > 0` caps the active count). False for invalid handle, count > 64, or NULL with count > 0. |
| `bool vx_set_fx_emitters(u64 h, const VxFxEmitter *emitters, u32 count)` | Replaces the pending 3D FX emitter list (0..`VX_MAX_FX_EMITTERS` = 16, each 80 B). Sanitized copy on the app: kind → 0..1, count-0 emitters dropped, per-emitter count clamped to 1..`VX_FX_MAX_PER_EMITTER` (1024), running total capped at `VX_FX_MAX_PARTICLES` (4096). No GPU work; persists across frames and `vx_still_render`. False for an invalid handle, count > 16, or NULL with count > 0. |
| `bool vx_fx_draw(u64 h, f32 time_seconds)` | Draws the pending FX emitters into the open HDR scene pass: lazily creates the FX root signature/PSO, binds `b0` 52 root constants per emitter (camera right/up/forward from `inv_view_proj`, aspect from `w/h`, viewport height from `h`, the given `time_seconds`, and the scene view-proj) and issues `DrawInstanced(6, count)` (additive ONE/ONE, depth LESS / write off). Must be between `vx_scene_begin` and `vx_scene_end`. No pending emitters = no-op returning true (no PSO, no draw call). False on a bad handle, outside a scene, or PSO creation failure. |
| `u64 vx_mesh_upload(u64 h, const VxWorldVertex *verts, size_t vertex_count, const u32 *indices, size_t index_count)` | Copies into DEFAULT-heap VB/IB via UPLOAD-heap staging + fence wait (VB left in `VERTEX_AND_CONSTANT_BUFFER`, IB in `INDEX_BUFFER`). `vertex_count > 0`, `index_count > 0` and a multiple of 3, every index `< vertex_count`. Must be called between frames. Returns a non-zero id (slot in low 16 bits, 16-bit generation above) or 0 (error set). Table capacity: `VX_MAX_MESHES = 4096`. |
| `bool vx_mesh_destroy(u64 h, u64 mesh_id)` | Waits GPU idle, releases VB/IB, invalidates the id (generation bump on next reuse). Between frames only. |
| `u64 vx_texarray_create(u64 h, u32 width, u32 height, u32 layers, const u8 *rgba, size_t rgba_len)` | Creates the sRGB `Texture2DArray` + CPU mip chain + SRV (see above). `1 <= width,height <= 16384`, `1 <= layers <= 2048`, `rgba_len == width*height*4*layers`. Between frames only. Returns a non-zero id or 0. Table capacity: `VX_MAX_TEXARRAYS = 64` (also the SRV slot index). |
| `bool vx_texarray_destroy(u64 h, u64 tex_id)` | Waits GPU idle, releases the texture (its SRV slot becomes reusable). Between frames only. |
| `bool vx_ui_draw(u64 h, const VxUiVertex *verts, size_t count)` | Draws one 2D UI batch on top of the current frame (non-zero multiple of 4, ≤ 16384): finishes an open scene first (post → overlay pass), copies verts to the per-back-buffer UPLOAD ring, uploads dirty atlas rows, binds the UI PSO and draws in vertex order on the swapchain sRGB RTV. Starts the overlay pass (clear) if nothing was drawn yet. Call between `vx_frame_begin` and `vx_frame_end`, after `vx_scene_end` when a scene was drawn. |
| `u32 vx_text_emit(u64 h, f32 x, f32 y, const char *text, f32 size_px, u32 weight, u32 rgba, VxUiVertex *out, u32 cap)` | Shapes + rasterizes one line (top-left `(x, y)`, weights 400/500/600) and writes 4 vertices per visible glyph into `out` (up to `cap/4` glyphs). New glyphs are rasterized into the atlas and uploaded at the next `vx_ui_draw`. Returns vertices written. |
| `u64 vx_text_measure(u64 h, const char *text, f32 size_px, u32 weight)` | Returns `round(width*64) | round(height*64) << 32` (width and ascent+descent line height in 1/64 px). |
| `bool vx_set_mouse_capture(u64 h, bool on)` | Enables/disables relative mouse mode (cursor hidden/clipped/recentered; movement accumulates into `vx_mouse_delta`). Focus loss releases capture. |
| `bool vx_mouse_delta(u64 h, f32 *out2)` | Reads and clears the accumulated relative mouse delta `(dx, dy)` in pixels. |
| `u64 vx_still_render(u64 h, u64 tex_id, u32 width, u32 height, const VxSceneParams *params, const VxStillDraw *opaque, size_t opaque_count, const VxStillDraw *translucent, size_t translucent_count, const VxUiVertex *overlay, size_t overlay_count, const VxUiVertex *image_quads, size_t image_quad_count, u32 image_w, u32 image_h, const u8 *image_rgba, size_t image_rgba_len, u8 *out_rgba, size_t out_capacity)` | Synchronous offscreen still: one complete `width × height` frame (shadow → HDR scene + depth → scene copy → sorted translucent water/glass → post → sRGB target → atlas overlay → logo image) on temporary targets, read back as tightly packed RGBA8 (top-to-bottom). 1..8192 per side; returns bytes written (`W*H*4`) or 0 (error). Between frames only. See "Offscreen still renderer" above. |
| `bool vx_open_folder(const char *path_utf8)` | Opens a folder/path in the Windows shell (`ShellExecuteW(NULL, L"open", …)`); true when the shell accepted it. Used by Studio "Open folder". |
| `bool vx_clipboard_copy_png(const u8 *bytes, size_t len)` | Copies complete PNG file bytes to the clipboard under the registered `"PNG"` format (retries `OpenClipboard` briefly; `EmptyClipboard` + `GlobalAlloc`/`SetClipboardData`). Pasted as an image by browsers/Word/Slack/Discord. False on empty input or clipboard failure. |
| `bool vx_open_folder_dialog(u64 h, const char *title_utf8, char *out_utf8, size_t out_cap)` | Modal folder picker: `CoCreateInstance(CLSID_FileOpenDialog)` → `IFileOpenDialog` with `FOS_PICKFOLDERS \| FOS_FORCEFILESYSTEM \| FOS_PATHMUSTEXIST \| FOS_NOCHANGEDIR`, title `title_utf8`, owner = the app hwnd (`0` = unowned); `CoInitializeEx(COINIT_APARTMENTTHREADED \| COINIT_DISABLE_OLE1DDE)` defensively around the call (`CoUninitialize` only when this call initialized; `RPC_E_CHANGED_MODE` tolerated), every COM object released. On OK copies `GetDisplayName(SIGDN_FILESYSPATH)` as UTF-8 into `out_utf8` (NUL-terminated, truncated on a code-point boundary to `out_cap`); returns false on cancel/error. Blocks the UI thread while open (the frame loop pauses). **Test hook:** env var `VOXEL_TEST_WORLD_PICK=<folder>` returns that path immediately without showing a dialog (used by `target/m22-ui-test.ps1`). Wrapped by `App.open_folder_dialog(a, title) -> Option<str>` (fixed 1024-byte buffer). |
| `int32_t vx_system_light_theme(void)` | Reads `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme` (`RegGetValueW`, `RRF_RT_REG_DWORD`): `1` = light apps, `0` = dark, `-1` = value missing/unreadable. Wrapped by `gpu.system_light_theme() -> i32`. |
| `bool vx_take_dropped_path(u64 h, char *out_utf8, size_t out_cap)` | Polls the first path dropped on the window (`DragAcceptFiles(hwnd, TRUE)` + `WM_DROPFILES` → `DragQueryFileW` → UTF-8, 1024-byte app buffer) since the last call, copies it into `out_utf8` (NUL-terminated, safely truncated) and clears it; false when nothing was dropped. Wrapped by `App.take_dropped_path(a) -> Option<str>`. |
| `bool vx_stats(u64 h, VxStats *out)` | Adapter in use, size, frame count, device-removed count, present mode, flags (incl. `VX_STATS_FLAG_UI = 0x20`, `VX_STATS_FLAG_WORLD_BLEND = 0x10` for either translucent PSO, `VX_STATS_FLAG_POST = 0x40`, `VX_STATS_FLAG_BLOOM = 0x80`, `VX_STATS_FLAG_STILL = 0x100` after a successful still), last frame CPU ms. |
| `void vx_app_destroy(u64 h)` | Waits GPU idle (unless device removed), destroys window, releases every resource (meshes, texture arrays, depth, heaps, pipelines). Idempotent. |
| `const char *vx_last_error(void)` | Static last-error string. |

### Structs (size/alignment checked by `_Static_assert` and matching `@repr(C)` records)

| Struct | Layout |
|---|---|
| `VxAdapterInfo` (144 B, align 8) | `index: u32`, `flags: u32`, `dedicated_vram: u64`, `name: [u8; 128]` at offset 16. Flags: `INTEGRATED=1`, `SOFTWARE=2`, `DEFAULT=4`. Integrated is inferred from `DedicatedVideoMemory <= 1 GiB && SharedSystemMemory > DedicatedVideoMemory`; software covers `DXGI_ADAPTER_FLAG_SOFTWARE` and vendor `0x1414` device `0x008C`. |
| `VxEvent` (32 B, align 4) | `kind`, `flags`, `a`, `b`, `x`, `y`, `w`, `h`. Kinds: `CLOSE=1`, `RESIZE=2`, `KEY_DOWN=3`, `KEY_UP=4`, `MOUSE_MOVE=5`, `MOUSE_DOWN=6`, `MOUSE_UP=7`, `FOCUS=8`, `MOUSE_WHEEL=9`. Key flags bit 0 = repeat. Mouse button `a`: 1 left, 2 right, 3 middle. |
| `VxStats` (164 B, align 4) | `adapter_name[128]`, `width`, `height`, `frame_count`, `device_removed_count`, `present_mode` (0 vsync, 1 tearing), `flags` (bit 0 `VX_STATS_FLAG_GRADIENT`, bit 1 `VX_STATS_FLAG_WORLD`, bit 2 `VX_STATS_FLAG_SKY`, bit 3 `VX_STATS_FLAG_SHADOWS`, bit 4 `VX_STATS_FLAG_WORLD_BLEND` = water/glass or fallback translucent PSO active, bit 5 `VX_STATS_FLAG_UI`, bit 6 `VX_STATS_FLAG_POST` = HDR scene + post active, bit 7 `VX_STATS_FLAG_BLOOM`, bit 8 `VX_STATS_FLAG_STILL`, bit 9 `VX_STATS_FLAG_DXR` = DXR 1.1 path tracing available, bit 10 `VX_STATS_FLAG_FX` = FX emitter PSO created), `dxr_tier: u32` (D3D12_RAYTRACING_TIER: 0/10/11/12), `last_frame_cpu_ms: f32`, `last_frame_gpu_ms: f32` (reserved 0). |
| `VxUiVertex` (20 B, align 4) | `x, y: f32` @0, `u, v: f32` @8, `rgba: u32` @16 (R low byte, A high byte; RGB sRGB-encoded, A linear). See the UI section above. |
| `VxStillDraw` (72 B, align 8) | `mesh_id: u64` @0, `model: f32[16]` @8 (column-major 4×4 model matrix, same as `vx_draw_mesh`). One mesh draw in a still's opaque / translucent list. |
| `VxWorldVertex` (32 B, align 4) | `pos: f32[3]` @0, `normal: i8[3]` @12, `flags: u8` @15, `uv: f32[2]` @16, `layer: u32` @24, `tint: u32` @28. See the vertex format table above. |
| `VxSceneParams` (688 B, align 4) | `view_proj[16]` @0, `camera_pos[3]` @64, `sun_dir[3]` @76, `sun_color[3]` @88, `sky_zenith[3]` @100, `sky_horizon[3]` @112, `ground_color[3]` @124, `fog_color[3]` @136, `fog_start` @148, `fog_end` @152, `exposure` @156, `ambient_strength` @160, `shadow_strength` @164, `light_view_proj[16]` @168, `time_seconds` @232, `bloom_threshold` @236, `bloom_intensity` @240, `saturation` @244, `contrast` @248, `warmth` @252, `vignette` @256, `cloud_cover` @260, `cloud_speed` @264, `moon_dir[3]` @268, `moon_intensity` @280, `stars` @284, `backdrop_kind` @288, `backdrop_a[3]` @292, `backdrop_b[3]` @304, `mist_color[3]` @316, `mist_density` @328, `mist_base_y` @332, `mist_falloff` @336, `mono` @340, `lift` @344, `gamma` @348, `tint_rgb[3]` @352, `halation` @364, `grain` @368, `dof_enabled` @372, `dof_focus` @376, `dof_aperture` @380, `dof_max_blur` @384, `tilt_shift` @388, `pad[2]` @392, `light_count` @400, `emissive_gain` @404, `leaf_translucency` @408, `godray_intensity` @412, `godray_decay` @416, `pad2[3]` @420, `micro_pbr` @432, `water_wave` @436, `water_reflection` @440, `caustics` @444, `foam` @448, `water_level` @452, `fxaa` @456, `pad3` @460, `cloud_altitude` @464, `cloud_thickness` @468, `particle_kind` @472, `particle_amount` @476, `particle_size` @480, `particle_speed` @484, `particle_bokeh` @488, `pad4` @492, `lens_flare` @496, `leak` @500, `leak_phase` @504, `star_filter` @508, `pt_samples` @512 (0 = raster, 1..512 = DXR path traced), `pt_bounces` @516 (1..4), `style_kind` @520 (0 none, 1 cel .. 8 sketch), `style_amount` @524, `style_param` @528, `style_param2` @532, `style_rgb[3]` @536 (ink colour, display sRGB 0..1), `pad5[3]` @548, `pt_denoise` @560 (1 = à-trous denoise on, 0 off), `pad6[3]` @564, `style_param3` @576, `style_param4` @580, `style_custom_slot` @584 (custom `.vxshader` slot + 1, 0 = none), `lut_strength` @588, `split_strength` @592, `split_balance` @596, `shadow_tint[3]` @600, `highlight_tint[3]` @612, `sharpen` @624, `clarity` @628, `overlay_opacity` @632, `overlay_blend` @636,
           `overlay_fit` @640, `overlay_enabled` @644, `overlay_aspect` @648, `lens_dirt` @652, `pad9[2]` @656,
           `pad10[6]` @664. Linear HDR RGB colors (except `style_rgb`, `shadow_tint`, `highlight_tint`, `overlay_*`); column-major matrices. |
| `VxLight` (32 B, align 4) | `pos[3]` @0, `radius` @12, `color[3]` @16, `intensity` @28. World-space point light for `vx_set_lights` (block center, influence radius in blocks, linear RGB, HDR diffuse multiplier). |
| `VxFxEmitter` (80 B, align 4) | `kind u32` @0 (0 sparks, 1 orbs), `count u32` @4, `pos f32[3]` @8, `spread` @20, `size` @24, `speed` @28, `gravity` @32, `lifetime` @36, `wander` @40, `twinkle` @44, `color f32[3]` @48, `intensity` @60, `seed` @64, `streak` @68, `pad f32[2]` @72. One 3D FX emitter particle system for `vx_set_fx_emitters`. |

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
- **Pipelines:** gradient, world (opaque + blend fallback), water/glass, sky, shadow, post
  (bright/down/blur/godray/composite/fxaa/style), and 2D UI PSOs are created at startup
  (the FX emitter PSO is created lazily by the first `vx_fx_draw` with pending emitters) (plus the shadow map,
  scene depth + DSVs/SRV, HDR scene/copy/bloom + ldr_color/ldr_styled targets, the 1x1 dummy LUT at
  SRV 77, mapped 3×768 B scene constant buffer (688 B struct);
  custom `.vxshader` PSOs (`custom_pso[0..15]` + `custom_root_sig`) and the real LUT are created
  lazily by `vx_style_register_custom` / `vx_set_lut` between frames,
  and the UI atlas + mapped vertex ring + shared quad index buffer + DirectWrite text engine).
  If the gradient pipeline fails the app keeps a clear-only fallback (`Stats.gradient = false`);
  if the world or HDR post pipeline/targets fail the app still runs (`Stats.world/post = false`,
  `vx_scene_begin` fails with an error); a failed water pipeline falls back to the translucent
  world blend PSO (`Stats.world_blend` still true); a failed sky, shadow, or UI pipeline
  degrades to the clear background / unshadowed sun / no UI (`Stats.sky`, `Stats.shadows`,
  `Stats.ui`; `vx_ui_draw` fails with an error).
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
pub fn App.poll(a: App) -> Vec<Event> needs { Vx }   // includes Event.Char { cp: u32 } (VX_EV_CHAR)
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
// HDR scene pass: sky (fullscreen, depth off) then world meshes; end_scene runs post.
pub fn App.begin_scene(a: App, tex: TexArrayId, params: SceneParams) -> bool needs { Vx }
pub fn App.draw_mesh(a: App, id: MeshId, model: [f32; 16]) -> bool needs { Vx }
pub fn App.draw_mesh_blend(a: App, id: MeshId, model: [f32; 16]) -> bool needs { Vx }
pub fn App.end_scene(a: App) -> bool needs { Vx }
// Coloured local lights (up to MAX_LIGHTS = 64; persists across frames and stills).
@derive(Eq, Show, Copy)
pub struct Light { pos: [f32; 3], radius: f32, color: [f32; 3], intensity: f32 }   // 32 B
pub fn Light.new(pos: [f32; 3], radius: f32, color: [f32; 3], intensity: f32) -> Light
pub fn App.set_lights(a: App, lights: Vec<Light>) -> Result<(), GpuError> needs { Vx }
// 3D FX emitters: procedural HDR particles drawn into the open scene pass (depth tested, additive).
@derive(Eq, Show)
pub struct FxEmitter {                      // 72 B Blood view of the 80 B native VxFxEmitter
    kind: u32, count: u32,                  // FX_KIND_SPARKS = 0 / FX_KIND_ORBS = 1
    pos: [f32; 3], spread: f32, size: f32, speed: f32, gravity: f32, lifetime: f32,
    wander: f32, twinkle: f32, color: [f32; 3], intensity: f32, seed: f32, streak: f32,
}
pub fn FxEmitter.none() -> FxEmitter                                       // count 0 = empty
pub fn FxEmitter.new(kind, count, pos, spread, size, speed, gravity, lifetime, wander, twinkle,
                     color, intensity, seed, streak) -> FxEmitter
pub fn App.set_fx_emitters(a: App, emitters: [FxEmitter]) -> Result<(), GpuError> needs { Vx }
pub fn App.draw_fx(a: App, time_seconds: f32) -> bool needs { Vx }        // between begin/end_scene
// Public constants: MAX_FX_EMITTERS = 16, MAX_FX_PARTICLES = 4096, FX_MAX_PER_EMITTER = 1024,
// FX_KIND_SPARKS = 0, FX_KIND_ORBS = 1, STATS_FLAG_FX = 1024 (Stats.fx); GpuError.FxFailed(str).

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
// Shell helpers (M14): open the output folder in Explorer; copy PNG bytes to the clipboard.
pub fn App.open_folder(a: App, path: str) -> bool needs { std.mem.Arena, Vx }
pub fn App.copy_png(a: App, bytes: [u8]) -> bool needs { Vx }
// Stage 4: offscreen still render (one full frame -> RGBA8 bytes, alpha = coverage for BACKDROP_TRANSPARENT).
pub struct StillDraw { mesh_id: u64, model: [f32; 16] }
pub fn StillDraw.new(mesh: MeshId, model: [f32; 16]) -> StillDraw
pub struct StillInput { width, height, params: SceneParams, opaque: Vec<StillDraw>,
    translucent: Vec<StillDraw>, overlay: UiBatch, image_quads: UiBatch,
    image_w, image_h: u32, image_rgba: Vec<u8> }
pub fn App.still_render(a: App, tex: TexArrayId, input: StillInput) -> Result<Vec<u8>, GpuError> needs { Vx }
pub fn scene_params_variant(p: view SceneParams, vp: [f32; 16], backdrop: u32) -> SceneParams
pub const APP_HIDDEN: u32 = 4u32
pub const BACKDROP_TRANSPARENT: u32 = 4u32
pub const STATS_FLAG_STILL: u32 = 256u32
pub const STILL_MAX_EDGE: u32 = 8192u32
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
    // realism pass 3: animation clock, HDR post + grade, cloud cover/speed, moon/stars
    time_seconds: f32, bloom_threshold: f32, bloom_intensity: f32, saturation: f32,
    contrast: f32, warmth: f32, vignette: f32, cloud_cover: f32, cloud_speed: f32,
    moon_dir: [f32; 3], moon_intensity: f32, stars: f32,
    // backdrop/mist, camera filters, DOF/tilt-shift (see SceneParams in gpu/gpu.blood)
    // realism pass 4/5 tail: light_count, emissive_gain, leaf_translucency, godray_intensity,
    // godray_decay, micro_pbr, water_wave, water_reflection, caustics, foam, water_level, fxaa
    // atmosphere tail (496 B ABI at pad4): cloud_altitude, cloud_thickness, particle_kind,
    // particle_amount, particle_size, particle_speed, particle_bokeh
    // finishing FX tail (512 B ABI at star_filter): lens_flare, leak, leak_phase, star_filter
    // DXR path-traced still tail: pt_samples (0 = raster, 1..512), pt_bounces (1..4)
    // stylised effect-card tail (560 B ABI): style_kind (0 none, 1..8), style_amount,
    // style_param, style_param2, style_rgb[3] (ink colour, display sRGB 0..1)
    // denoiser tail (576 B ABI): pt_denoise (1 = a-trous denoise on default, 0 = off)
    // M23 effect-card / grade tail (656 B ABI): style_param3, style_param4 (custom card params 2/3),
    // style_custom_slot (slot + 1, 0 = none), lut_strength, split_strength, split_balance,
    // shadow_tint[3], highlight_tint[3] (0.5 = neutral), sharpen, clarity
}
pub const STYLE_NONE/STYLE_CEL/STYLE_PIXELATE/STYLE_POSTERIZE/STYLE_HALFTONE/STYLE_DITHER/STYLE_CRT/STYLE_RGB_SPLIT/STYLE_SKETCH: f32
pub const SPLIT_NEUTRAL: f32 = 0.5
pub const CUSTOM_STYLE_MAX_SLOTS: u32 = 16
pub const LUT_MIN_SIZE: u32 = 2
pub const LUT_MAX_SIZE: u32 = 64
pub fn App.register_custom_style(a: App, slot: u32, dxil: Vec<u8>) -> Result<(), GpuError> needs { Vx }
pub fn App.clear_custom_styles(a: App) -> bool needs { Vx }
pub fn App.set_lut(a: App, rgba: Vec<u8>, size: u32) -> Result<(), GpuError> needs { Vx }
pub fn App.clear_lut(a: App) -> bool needs { Vx }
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
pub const VERTEX_WATER: u8 = 16u8
pub const VERTEX_EMISSIVE: u8 = 32u8
pub const VERTEX_LEAF: u8 = 64u8
pub const MAX_LIGHTS: u32 = 64u32
```

Presets (post/sky fields): `golden_hour` (warm sun `(3.10, 2.15, 1.35)` at ~28°, zenith
`(0.14, 0.32, 0.70)`, horizon `(1.30, 0.78, 0.38)`, ground bounce `(0.46, 0.37, 0.28)`, fog
`(1.16, 0.68, 0.32)` from `0.65×` to `1.55×` the scene radius, exposure `0.56`, ambient `1.0`,
shadow strength `1.0`; bloom `0.22 @ threshold 1.0`, saturation `1.05`, contrast `1.04`,
warmth `0.03`, vignette `0.08`, clouds cover `0.40` speed `0.55` at altitude `120` thickness
`55`, dust particles `2 / 0.28 / 1.0 / 0.7 / 0.2` (kind/amount/size/speed/bokeh), moon off /
opposite the sun, stars `0`); `noon` (high neutral-warm sun, pale blue sky, exposure `0.50`,
bloom `0.15 @ 1.10`, sat `1.02`, contrast `1.02`, warmth `0`, vignette `0.04`, clouds `0.45`
speed `0.50` at `130/70`, dust `2 / 0.18 / 0.9 / 0.6 / 0.1`, no moon/stars); `overcast` (cool
grey sky, dim diffuse sun, shadow strength `0.55`, ambient `1.15`, exposure `0.58`, bloom `0.10
@ 1.25`, sat `0.95`, warmth `-0.02`, vignette `0.05`, clouds `0.82` speed `0.60` at `110/85`,
snow `1 / 0.65 / 1.1 / 0.9 / 0.75`). All colors are linear HDR (pre-exposure); `time_seconds` in
the presets is `0` (the app overwrites it with the frame clock).

Types: `Adapter { index, flags, dedicated_vram, name }` with `is_integrated()`, `is_software()`,
`is_default()`; `Event` (`Close`, `Resize`, `KeyDown`, `KeyUp`, `MouseMove`, `MouseDown`,
`MouseUp`, `MouseWheel`, `Focus`); `FrameEnd { ok, device_removed, frame_count }`;
`Stats { adapter_name, width, height, frame_count, device_removed_count, present_tearing,
gradient, world, sky, shadows, world_blend, ui, post, bloom, last_frame_cpu_ms }`;
`MeshId { raw: u64 }`, `TexArrayId { raw: u64 }`; `WorldVertex { pos, normal, pad, uv, layer,
tint }`; `SceneParams`; `StillDraw`, `StillInput`; `GpuError.CreateFailed(str)` /
`GpuError.UploadFailed(str)` / `GpuError.StillFailed(str)` (messages come from
`vx_last_error()`). `Stats` also carries `still: bool`. Constants mirror the C header
(`ADAPTER_*`, `APP_*`, `EV_*`, `KEY_REPEAT`, `KEY_ESCAPE`, `FRAME_*`,
`STATS_FLAG_GRADIENT/WORLD/SKY/SHADOWS/WORLD_BLEND/UI/POST/BLOOM/STILL`,
`SHADOW_MAP_SIZE = 2048`, `STILL_MAX_EDGE = 8192`, `TINT_WHITE`, `UI_MAX_VERTICES`,
`UI_ATLAS_DIM`, `UI_WHITE_UV`, `TEXT_REGULAR/MEDIUM/SEMIBOLD`, `MOUSE_LEFT/RIGHT/MIDDLE`,
`TEXT_CALL_MAX_GLYPHS`).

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
  and the 16:9 ↔ 1:1 aspect. `--theme dark|light`, `--aspect 16:9|1:1`, `--preset ID` and
  `--elev DEG` (orbit elevation −5..85°, default 38°) choose the initial state (used for
  screenshots). Each frame: `q.tick` (relative deltas) → shadow pass (light view-projection
  from the current rig's sun direction, half-extent `radius*16*1.25`, centered at pivot + 4 Y,
  eye 260 blocks toward the sun, near 1 / far 520; opaque + cutout casters only) →
  `begin_scene(tex, params)` (rig mapped onto `gpu.SceneParams` with `radius*16` as the fog
  radius and `time_seconds = elapsed_s`) → `draw_mesh` for every opaque chunk → translucent
  chunks sorted back-to-front via `draw_mesh_blend` (water/glass PSO) → `end_scene` (post) →
  build `gpu.UiBatch` + `draw_quick` → `App.ui_draw(batch)` on the graded swapchain image →
  `frame_end`. The load report adds `states:` counts, a `translucent:` geometry line (incl.
  water state count + names), and `post: golden hour, exposure 0.56, ACES, HDR scene, bloom
  1/2+1/4, sky on, shadows: on 2048, translucent water/glass on`; the summary appends
  `, translucent PSO, ..., HDR post, bloom, UI` for active subsystems. `--frames N` still
  renders the UI and exits cleanly; `--demo mesh` / `--demo gradient` are unchanged (no UI; the
  mesh demo still renders through the HDR/post chain).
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
To change `first_light.hlsl`, `world.hlsl`, `sky.hlsl`, `shadow.hlsl`, `ui2d.hlsl`,
`water.hlsl`, `fx.hlsl`, `post.hlsl`, `pathtrace.hlsl` (lib_6_3), `pt_denoise.hlsl` (cs_6_0), or
`pathtrace_resolve.hlsl`:

```powershell
pwsh -File gpu/shaders/build.ps1
# or: DXC=C:\path\to\dxc.exe pwsh -File gpu/shaders/build.ps1
```

The script finds `dxc.exe` via `DXC`, `PATH`, or `%ProgramFiles(x86)%\Windows Kits\10\bin\*\x64`,
compiles `first_light_vs`/`first_light_ps`, `world_vs`/`world_ps`, `sky_vs`/`sky_ps`,
`shadow_vs`, `ui2d_vs`/`ui2d_ps`, `water_vs`/`water_ps`, `fx_vs`/`fx_ps`, `post_vs`/`bright_ps`/`down_ps`/
`blur_ps`/`composite_ps`/`fxaa_ps` (`vs_6_0`/`ps_6_0`), `resolve_vs`/`resolve_ps`,
`pt_denoise_cs` (`cs_6_0`), and the raytracing library `pathtrace.hlsl` (`lib_6_3` → one blob
exporting RayGen/Miss/ClosestHit/AnyHit) with `-O3 -WX -Qstrip_debug -Qstrip_reflect`, verifies
each DXBC container header, and rewrites `gpu/native/first_light_dxil.inc`, `world_dxil.inc`,
`sky_dxil.inc`, `shadow_dxil.inc`, `ui2d_dxil.inc`, `water_dxil.inc`, `fx_dxil.inc`, `post_dxil.inc`,
`pathtrace_resolve_dxil.inc`, `pt_denoise_dxil.inc`, and `pathtrace_dxil.inc` (LF line endings,
source SHA-256 in the manifest comment).
If a pipeline fails at startup the shim logs it (with `VX_LOG=1`) and degrades gracefully:
gradient → clear-only fallback; world/post → `vx_scene_begin` fails; water → translucent world
blend PSO fallback; sky → clear color behind the world; shadow → sun unshadowed.
`Stats.gradient/world/sky/shadows/world_blend/post/bloom` report which PSOs are active.

## Branding, overlay image & lens dirt (M26)

- **Events (`VX_EV_CHAR = 10`, `Event.Char { cp: u32 }`):** `vx_win32.c` adds a `WM_CHAR` arm
  that drops control codes (`< 0x20`, `0x7F`; Backspace/Enter/Tab still arrive as
  `VX_EV_KEY_DOWN`), combines UTF-16 surrogate pairs into one UTF-32 code point (pending high
  surrogate in `VxApp.char_pending`) and pushes `VX_EV_CHAR` with `a = cp`. `App.poll` decodes
  it to `Event.Char { cp }`; the app's inline text fields (Studio -> Overlay Credits/Mark)
  append the code point, Backspace deletes the last UTF-8 code point, Enter/Esc/click
  elsewhere blurs, and every global keyboard shortcut is suppressed while a field is focused
  (posted key-downs still go through `TranslateMessage`, so a letter key becomes that letter).
- **File picker (`vx_open_file_dialog`):** `IFileOpenDialog` in file mode
  (`FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR`, never
  `FOS_PICKFOLDERS`), `COMDLG_FILTERSPEC`s built by `build_file_filters` from `filter_utf8`
  (`"Images"` + the wildcard list, plus an `"All files"` `*.*` fallback; newline-separated
  `Label|patterns` groups also accepted, up to 7 + fallback). `VOXEL_TEST_FILE_PICK` returns a
  path without showing the dialog (scripted UI tests). Blood: `App.open_file_dialog(title,
  filter) -> Option<str>`.
- **Overlay image texture (SRV slot 78, `t6`):** `vx_set_overlay_image(handle, rgba, len, w,
  h)` creates an `R8G8B8A8_UNORM` DEFAULT-heap texture `w x h` (1..16384 per side, tightly
  packed straight RGBA8 top-down), uploads it through a 256-byte-row-pitch staging buffer on
  the upload command list (fence-synced, between frames), transitions to
  `PIXEL_SHADER_RESOURCE`, writes an `R8G8B8A8_UNORM` SRV at slot 78 and releases the previous
  texture; `vx_clear_overlay_image` restores the 1x1 transparent `(0,0,0,0)` dummy created at
  init. The post root signature has 9 parameters: `b0` constants, 7 SRV tables (`t0..t6`), `b1`
  scene constants; `post_draw_fullscreen` binds `t5` (slot 77) and `t6` (slot 78) on every
  pass. The texture is raw sRGB bytes (same convention as the style pass), decoded with
  `srgb_to_linear` inside composite_ps; it persists across live frames, raster stills, PT
  stills, batch recipes and animation frames until replaced/cleared.
- **SceneParams / VxSceneGpu tail:** `VxSceneParams` grows 656 -> 688 B (`overlay_opacity`
  @632, `overlay_blend` @636, `overlay_fit` @640, `overlay_enabled` @644, `overlay_aspect`
  @648, `lens_dirt` @652, `pad9[2]` @656, `pad10[6]` @664; `abi.blood` `SceneParamsRaw`
  matches, `gpu.SceneParams` carries the six public fields, defaults `overlay_opacity 1,
  overlay_blend 0, overlay_fit 0, overlay_enabled 0, overlay_aspect 1, lens_dirt 0`).
  `VxSceneGpu` grows 688 -> 720 B: `overlay[4]` @688 `(opacity, blend 0..5, fit 0..2,
  enabled)` and `lens_dirt[4]` @704 `(strength 0..1.2, overlay source aspect, 0, 0)`, still
  inside the 768 B CB slot; `_Static_assert`s check every offset. `pack_scene_state` rounds and
  clamps blend 0..5, fit 0..2, opacity 0..1, enabled 0/1, lens dirt 0..1.2, aspect 0.01..100.
- **Composite order (display space, after grain and before the coverage-alpha output):** lens
  dirt (dust specks + smudges + two scratches, lit by `smoothstep(0.55, 1.0, luma(c))`, warm
  tint, `0.62 * strength`) -> overlay image (fit/fill/stretch remap, raw-sRGB decode, blend
  Normal / Screen / Add / Multiply / Overlay / Soft Light, weighted by source alpha * opacity).
  Both branches are skipped below 0.0005 / when disabled, so the default state keeps older
  stills byte-identical. Lens dirt defaults to 0 everywhere (rigs unchanged); it is
  user-controlled (`--lens-dirt N`, Studio slider, settings `lens_dirt`).
- **Alpha:** the composite keeps scene coverage alpha (`out_a` unchanged; transparent sky
  stays alpha 0, world alpha 255). RGB is blended everywhere the overlay covers (including
  alpha-0 sky pixels, invisible in straight-alpha compositing). With FXAA off the alpha channel
  is bit-identical with/without an overlay; with FXAA on, luma-driven edge blending can shift
  partial-coverage alpha slightly at sky/world silhouettes.
- **Path-traced stills:** PT stills run the same `run_post` composite, so overlay image + lens
  dirt apply to DXR path-traced stills (and to PT batch/animation frames) with the same
  SceneParams tail; the overlay texture upload is independent of the PT path.
- **Known gaps (M26):** overlay image is a single screen-space layer (one texture, fixed
  centred fit modes - no free transform/position/rotation/tint/shadow), no world-plane
  watermark placement or gizmos, no multi-layer watermark/overlay stack with per-layer z-order,
  anchors or drag-reorder (the Finishing stack list is a fixed pipeline-order overview with
  On/Off toggles only), no freehand masks, no text selection/clipboard/caret movement in the
  inline text fields, and no per-rig default lens dirt.

## Known gaps / next steps

- **Branding / display effects (M26 state):** see the M26 section above - single screen-space
  overlay image layer with fixed fit modes and no transform gizmo; fixed-order finishing stack
  overview (no drag-reorder/per-layer duplicate/delete); lens dirt is one procedural layer
  (no per-rig defaults, no user dirt mask); inline text fields have no selection/clipboard.
- **3D FX emitters (M25 state):** raster only — DXR path-traced stills ignore the pending
  emitter list (no particle geometry in the BLAS/TLAS, no emissive contribution to PT lighting);
  particles do not collide with blocks or write depth (sparks fall through terrain), do not
  feed the local-light list, are not lit or fogged, have no directional cone / box / line
  shapes or gizmo, and have no per-emitter drag control (fixed spark drag 0.5; wander drives
  turbulence for sparks and drift radius for orbs). Streaks are camera-facing elongated quads
  (not true motion-blur trails) and additive particles over a Transparent backdrop stay
  coverage-alpha 0 (visible over world/glass but not after compositing on pure alpha-0 sky).
- **DXR path-traced stills (M21 state):** stills only (live viewport stays raster); denoiser is a
  5-pass à-trous filter (no OIDN/ML, no temporal reuse; residual low-spp grain in heavy indirect
  areas); per-mesh BLAS cached + TLAS rebuilt per still (unified geometry cache ~130 MB at radius
  5, retained until next mesh upload/destroy); denoise temporaries (guides + ping-pong) are
  per-still transients (59 MB at 720p, 237 MB at 1080p, 133 MB acc); water/glass/ice are Fresnel
  reflection + straight-through tinted transmission with transparent shadows (no refraction
  bending, Beer-Lambert absorption, caustics or foam); no DOF/tilt-shift in PT (disabled in the
  scene CB); lens-flare occlusion reads the unused PT depth (always visible); sky clouds use the
  same 14-step volumetric slab march as raster and mist band/cloud sea is integrated for hits +
  horizon misses (sky rays above `dir.y ≥ 0.03` are not veiled); micro-PBR derived normals,
  underwater fog, caustics and temporal cloud reprojection are not simulated; accumulation +
  guide/ping-pong buffers are RGBA32F (5 × 16 B/pixel transient when denoise is on: ~59 MB at
  720p, 237 MB at 1080p, 1.3 GB at 4K); PT is disabled with VX_NO_DXR=1 (falls back to raster).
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
  per-back-buffer 768-byte mapped constant buffer (688-byte struct; root CBV), so per-draw size stays capped at
  model (64 B) + tint (16 B) plus the fixed SRV tables. The SRV heap is fixed at 78 slots
  (0 shadow map, 1..64 texture arrays, 65 UI atlas, 66 scene copy, 67 scene depth, 68 HDR
  scene, 69..72 bloom ping-pong, 73 still logo image, 74 god rays, 75 LDR intermediate,
  76 styled LDR target, 77 3D LUT strip), the RTV heap at 13 slots (3 swapchain + HDR + 4 bloom + still +
  god rays + LDR + styled LDR sRGB + styled LDR UNORM), the
  DSV heap at 3 slots (writable + read-only scene depth, shadow map). `vx_scene_begin` waits
  for nothing itself; the per-frame CB slot is safe only because `vx_frame_begin` waits on the
  fence for that back buffer.
- **Material/shader scope:** single directional sun with one 2048² cascade (3×3 PCF, fixed
  normal-offset + constant/slope depth bias, no PCSS/variance/cascades), simple hemisphere
  sky/ground ambient, analytic sky gradient with sun halo/disc, ray-marched volumetric cloud slab
  (3D fbm, 3 sun-transmittance taps, self-shadowed through Beer-Lambert; no cloud shadows on
  terrain, no vanilla cloud-layer option, no temporal reprojection / half-res pass yet, fixed 20
  steps at full resolution), a single full moon disc + glow (no phases), hash star points (no
  constellation/milky way), linear distance fog (no height fog or aerial perspective LUT), ACES
  + a light contrast/saturation/warmth/vignette grade. Weather/atmosphere particles are a
  procedural post-composite layer (snow, dust motes/sparkles, embers; no rain/wetness, no
  per-particle GPU buffers or world-space collision, no ash/petals presets yet, lens depth-of-
  field does not blur particles per particle depth because they composite after the DOF scatter).
  Water uses **analytic sky reflections only** (no SSR, no planar reflection, no reflected
  terrain/blocks), screen-space refraction of the opaque scene copy (no underwater geometry
  beyond the copy, no caustics, no shoreline foam/fade, no surface displacement/wave geometry,
  no underwater fog when the camera is submerged), and depth-based Beer-Lambert absorption.
  Glass/ice use the sky reflection + tinted/frosted transmission branch (no roughness/PBR).
  Alpha cutout is binary `clip(alpha - 0.5)` (no alpha-to-coverage), shadow-caster silhouettes
  are full quads (the shadow PSO has no pixel shader), and translucent meshes are not drawn as
  shadow casters by the app (the shim still accepts any mesh in the shadow pass). Translucent
  meshes are sorted per chunk, not per quad (water/glass overwrite with alpha 1, so ordering
  only matters where multiple translucent meshes overlap). Per-vertex AO comes from the mesher
  (no SSAO/smooth block light). Biome tints cover grass/foliage/water colormaps from
  `mcdata.Tints`. No normal maps, PBR/roughness packs, or SSAO/TAA. Normals assume rigid or
  uniform-scale model matrices. The shadow pass uses one map covering the orbit pivot only.
- **Resource lifetime:** `mesh_destroy` / `texarray_destroy` wait for GPU idle and are rejected
  during a frame; there is no deferred-delete queue, so destroying many meshes per frame would
  stall. Mesh/texarray tables are fixed-capacity (4096 / 64) with linear free-slot scan.
- **Depth buffer** is a single D32_FLOAT scene target recreated on resize after waiting for GPU
  idle (along with the HDR/copy/bloom targets); no depth prepass, no reversed-Z, no depth
  readback. `hdr_scene` and the bloom targets are single-sample RGBA16F (no MSAA/FXAA/TAA).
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
  must keep geometry on screen; `App.batch_text` emits at most 64 glyphs per call), no rotation
  or gradients (still logo images are drawn through the same UI PSO with a temporary sRGB
  texture in SRV slot 73, not embedded in the atlas), rounded corners are CPU triangle fans
  (6 segments per corner, no analytic AA), no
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
- **Presentation format/HDR:** fixed `B8G8R8A8_UNORM` + `_SRGB` RTV; the scene renders to an
  offscreen RGBA16F target but presentation is 8-bit sRGB (no HDR10/scRGB output). Offscreen
  stills (`vx_still_render`) read back one 8-bit sRGB RGBA frame with the same post chain; there
  is no progressive/accumulated supersampling, no transparent background, no EXR/16-bit output,
  no live-window screenshot/readback path into the UI atlas, and temporary still targets are
  recreated and released per call (no cache).
