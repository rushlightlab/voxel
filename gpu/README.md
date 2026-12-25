# `gpu` - native D3D12 + Win32 slice

## Overview

Blood wrapper (`gpu/abi.blood`, `gpu/gpu.blood`) over a C23 shim (`gpu/native/`): one Win32
window, DXGI adapters, D3D12 device/flip-model swapchain, HDR renderer (shadow, sky, world,
water/glass, 3D FX particles, post chain, 2D UI), offscreen still renderer and opt-in DXR 1.1
path-traced stills. Shaders compile offline to checked-in DXIL (`native/*_dxil.inc`); startup
compiles 0 shaders (custom `.vxshader` cards compile at app level).

## Layout

| Path | Role |
|---|---|
| `native/vx_gpu.h` | Public C ABI (structs, constants, events, all `vx_*`). |
| `native/vx_internal.h` | Private `VxApp`, `VxSceneGpu` (720 B), `VxPtGpu` (352 B), `VxPtMeshRecord` (64 B), `VxPtTargets`, slot maps, PT caches. |
| `native/vx_win32.c` | Window/PMv2 DPI, event ring (`WM_CHAR` -> `VX_EV_CHAR`, `WM_DROPFILES`), mouse capture, folder/file pickers (`VOXEL_TEST_WORLD_PICK` / `VOXEL_TEST_FILE_PICK`), theme read. |
| `native/vx_gpu.c` | DXGI/D3D12 init, targets, pipelines, heaps, tables, uploads, frame loop, still renderer, DXR driver. |
| `native/vx_text.c` | DirectWrite: Geist 400/500/600 (+ Segoe UI / Symbol), 4 subpixel bins, 1024x1024 RGBA8 atlas, 8192-entry cache. |
| `native/vx_dwrite.h` | C23 DirectWrite COM vtables + IIDs. |
| `native/*_dxil.inc` | Checked-in DXIL: `first_light`, `world`, `sky`, `shadow`, `ui2d`, `ui_image`, `water`, `fx`, `post`, `pathtrace_resolve`, `pt_denoise`, `pathtrace`. |
| `shaders/build.ps1` | Offline dxc build (`-I gpu/shaders`) -> rewrites all `native/*_dxil.inc`. |
| `shaders/scene_common.hlsli` | Shared scene shader block: `VX_SCENE_COMMON_CB_FIELDS` (the 34-float4 / 544 B scene cbuffer prefix of `VxSceneGpu`) + `srgb_to_linear`, `mist_hash`, `mist_noise`, `caustic_pattern`, optional `shadow_visibility` (`VX_SHADOW_COMMON`). Included by `world`/`water`/`sky`/`post`. |
| `shaders/first_light.hlsl` | Fullscreen aurora gradient (demo / home backdrop); `b0` = time, w, h, aspect. |
| `shaders/world.hlsl` | World PSO: PCF shadow, AO, cutout, tint, emissive, 64 lights, leaf, micro-PBR, metal, caustics, fog + mist. Includes `scene_common.hlsli`. |
| `shaders/water.hlsl` | Water/glass PSO: ripples, Fresnel, sky + SSR, refraction + Beer-Lambert, glints, caustics, foam; frosted glass. Includes `scene_common.hlsli`. |
| `shaders/sky.hlsl` | Sky: gradient, sun, moon, stars, 20-step cloud slab, backdrop overrides. Includes `scene_common.hlsli` for the scene cbuffer fields. |
| `shaders/shadow.hlsl` | Depth-only caster VS (`b0` light view-proj, `b1` model). |
| `shaders/fx.hlsl` | FX billboards: closed-form sparks/orbs, 52 root dwords, additive HDR, alpha 0. |
| `shaders/post.hlsl` | `post_vs/custom_vs/bright_ps/down_ps/blur_ps/godray_ps/composite_ps/fxaa_ps/style_ps` (post + finishing chain). Includes `scene_common.hlsli` + the 11-float4 post tail. |
| `shaders/ui2d.hlsl` | 2D UI batch: pixel -> NDC, sRGB vertex color x texture, premultiplied alpha. |
| `shaders/ui_image.hlsl` | Live 2D UI image quad (`ui_image_vs/ps`): `SV_VertexID` quad from pixel rect -> NDC, `b0` 8 dwords (rect x,y,w,h + opacity, vp_w, vp_h, pad), `t0` R8G8B8A8_UNORM display bytes, static linear clamp `s0`; PS decodes sRGB -> linear and outputs premultiplied alpha. |
| `shaders/pathtrace.hlsl` | DXR `lib_6_3`: iterative RayGen path loop + sample batching (payload 72 B, recursion 2), Miss (full primary sky/clouds/mist, cheap indirect sky), fast-path AnyHit (cutout/translucent shadows), ClosestHit hit decode + sample-0 guides, stochastic light NEE, 1/PI-calibrated diffuse, GGX metal bounce, dielectric water/glass. |
| `shaders/pt_denoise.hlsl` | A-trous denoiser `cs_6_0`: 5x5 B3-spline, 5 passes (steps 1/2/4/8/16), normal/depth/albedo/luma/coverage edge stops, albedo demod/remod. |
| `shaders/pathtrace_resolve.hlsl` | Resolve VS/PS: accumulated/samples or denoised -> still RGBA16F. |
| `package.blood` | FFI manifest: `symbols: ["vx_*"]`, 3 C files (`-std=c23`), links `d3d12 dxgi dxguid dwmapi user32 gdi32 dwrite shell32 ole32 oleaut32 advapi32 uuid`. |
| `abi.blood` | `@repr(C)` records (`AdapterRaw`, `EventRaw`, `StatsRaw`, `WorldVertex`, `SceneParamsRaw`, `FxEmitterRaw`) + `extern service Vx` (takes the public `@repr(C)` `Light`/`UiVertex`/`StillDraw` directly where layouts match). |
| `gpu.blood` | Safe Blood API (`adapters`, `App`, `Event`, `Stats`, `SceneParams`, `FxEmitter`, `Light`, `UiBatch`, `StillInput`, constants, presets). `Light` (32 B), `UiVertex` (20 B) and `StillDraw` (72 B) are `@repr(C)` zero-copy FFI records. |

## Conventions

- **Matrices:** column-major `float[16]` (`(r,c)` at `c*4+r`, translation `12..14`); shaders use
  `mul(M, v)`. **Space:** right-handed, +Y up, camera looks down -Z; `model` is rigid or uniform
  scale only (normals use its 3x3 as-is).
- **Depth/winding:** D3D clip z in [0,1]; `D32_FLOAT`, clear 1.0, test LESS, write on. Front faces
  CCW from outside; world/water `CULL_BACK` + `FrontCounterClockwise = TRUE`; shadow `CULL_NONE`.
- **Color:** swapchain/LDR RTVs `B8G8R8A8_UNORM_SRGB`; HDR scene/copy/bloom/god-ray
  `R16G16B16A16_FLOAT` linear; world/sky/water output linear HDR pre-exposure. Albedo
  `R8G8B8A8_UNORM_SRGB`; vertex tint RGB sRGB-encoded, decoded `pow(t, 2.2)`; `SceneParams`
  colors linear HDR; composite writes display-linear to an `_SRGB` RTV (single encode).
- **UI:** pixel coords, top-left origin, +y down, physical pixels 1:1; `UiVertex.rgba` RGB sRGB,
  A linear coverage; PS outputs premultiplied alpha. **Live UI image:** RGBA8 straight alpha,
  raw display-sRGB bytes stored in an `R8G8B8A8_UNORM` (not `_SRGB`) texture; `ui_image_ps`
  decodes sRGB -> linear before writing the sRGB RTV, so opaque texel bytes appear unchanged on
  screen at opacity 1 (alpha 0 = transparent, blended in linear space).

## Resources & formats

### `VxWorldVertex` (32 B, align 4; `WorldVertex` in `gpu.blood`)

| Offset | Field | Format | Notes |
|---|---|---|---|
| 0 | `pos f32[3]` | `POSITION` R32G32B32_FLOAT | world space |
| 12 | `normal i8[3]` | `NORMAL` R8G8B8A8_SNORM | -127..127; byte 3 aliases `flags` |
| 15 | `flags u8` | `TEXFLAGS0` R8_UINT | AO bits 0..1 (0..3), `0x04` cutout, `0x08` translucent, `0x10` water, `0x20` emissive, `0x40` leaf, `0x80` metal |
| 16 | `uv f32[2]` | `TEXCOORD0` R32G32_FLOAT | wrap, trilinear |
| 24 | `layer u32` | `TEXLAYER0` R32_UINT | array slice |
| 28 | `tint u32` | `COLOR0` R8G8B8A8_UNORM | R 0..7 .. A 24..31; RGB sRGB multiplier (white `0xFFFFFFFF`) |

Indices `u32` triangle lists. Constants: `TINT_WHITE`, `VERTEX_AO_MASK=3`, `VERTEX_AO_MAX=3`,
`VERTEX_CUTOUT=4`, `VERTEX_TRANSLUCENT=8`, `VERTEX_WATER=16`, `VERTEX_EMISSIVE=32`,
`VERTEX_LEAF=64`, `VERTEX_METAL=128`; helpers `WorldVertex.new/with_flags`, `tint_rgba`,
`tint_rgb`.

### Texture array

`Texture2DArray` `R8G8B8A8_UNORM_SRGB` `w x h x layers` (1..16384 per side, 1..2048 layers,
tightly packed RGBA8 `w*h*4*layers`), full CPU mip chain (2x2 box in linear light with alpha
weighting, decoded from / re-encoded to sRGB; mip 0 copied verbatim), 256 B row / 512 B slice
upload pitch. Max 64 arrays (`VX_MAX_TEXARRAYS`); table entry `i` uses SRV slot `1+i`.
Sampler `s0`: 8x anisotropic, WRAP UV / CLAMP W.

### Targets and slot maps

- **SRV heap 80:** `0` shadow; `1..64` arrays; `65` UI atlas; `66` scene copy; `67` scene depth
  (`R32_FLOAT`); `68` HDR scene; `69/70` bloom half A/B; `71/72` bloom quarter A/B; `73` still
  logo (`VX_SRV_STILL_IMAGE_SLOT`); `74` god rays; `75` LDR intermediate (UNORM); `76` styled LDR
  (UNORM); `77` LUT strip (1x1 white dummy); `78` overlay image (raw sRGB, 1x1 transparent
  dummy); `79` live 2D UI image (`VX_SRV_UI_IMAGE_SLOT`, R8G8B8A8_UNORM, 1x1 transparent dummy
  until `vx_set_ui_image`).
- **RTV 13:** `0..2` swapchain; `3` HDR scene; `4..7` bloom ping-pong; `8` still output; `9` god
  rays; `10` LDR intermediate `_SRGB`; `11` styled LDR `_SRGB`; `12` styled LDR UNORM (custom
  cards). **DSV 3:** `0` depth writable, `1` shadow map, `2` depth read-only.
- **Scene depth/targets:** `D32_FLOAT` at client size, recreated on resize with RTVs/HDR targets
  after GPU idle. Opaque `DEPTH_WRITE`; first blend draw copies `hdr_scene` -> `scene_copy` and
  flips depth to `DEPTH_READ | PIXEL_SHADER_RESOURCE` (read-only DSV); scene end leaves depth
  readable for post DOF. HDR clear `{0.020, 0.026, 0.045, 1}` (alpha 0).
- **Shadow map:** fixed 2048x2048 `D32_FLOAT` (DSV 1 / SRV 0); no shadow pass forces
  `shadow_strength = 0`. **Lights CB:** 3 x 2048 B (64 x `VxLight` 32 B), root CBV `b3` in
  world/water; active count = min(pending, 64), capped by `SceneParams.light_count`.
- **Scene CB:** `VxSceneGpu` 720 B zero-padded into 3 x 768 B 256-aligned mapped slots; root CBV
  `b2` world/water, `b0` sky, `b1` post. `vx_frame_begin` waits on that slot's fence. The
  HLSL layout comes from one place: `VX_SCENE_COMMON_CB_FIELDS` in `shaders/scene_common.hlsli`
  is the shared 34-float4 (544 B) prefix (`g_light_view_proj` .. `g_particles`, offsets 0..543);
  world/water/sky cbuffers declare only that prefix, post declares it followed by its 11-float4
  (176 B) finishing tail (`g_lens_sun` .. `g_lens_dirt`) = 720 B total. Field names/order/offsets
  are identical to `VxSceneGpu` (verified by the tables below and regenerated DXIL being
  byte-identical to the pre-refactor shaders).
- **Samplers:** world/water/PT albedo `s0` anisotropic (`MaxAnisotropy = 8`) wrap/clamp;
  `s1` shadow comparison `LESS_EQUAL`, `BORDER`, `OPAQUE_WHITE`, `COMPARISON_MIN_MAG_MIP_LINEAR`.

### `VxSceneGpu` (720 B, all `float4`)

```
0 light_view_proj[16] | 64 inv_view_proj[16] | 128 camera_pos | 144 sun_dir | 160 sun_color
176 sky_zenith | 192 sky_horizon | 208 ground_color | 224 fog(rgb,start)
240 params(exposure,ambient,shadow,fog_end) | 256 post(bloom_thr,bloom_int,sat,contrast)
272 post2(warmth,vignette,cloud_cover,cloud_speed) | 288 moon(dir,intensity)
304 sky_extra(stars,time,screen_w,screen_h) | 320 backdrop_a | 336 backdrop_b
352 mist_color(rgb,density) | 368 mist(base_y,falloff,backdrop_kind,reserved)
384 filters(mono,lift,gamma,halation) | 400 tint(rgb,grain)
416 dof(enabled,focus,aperture,max_blur) | 432 tilt(tilt_shift)
448 extra(emissive_gain,leaf_translucency,godray_intensity,godray_decay)
464 light_info(count) | 480 water(micro_pbr,wave,reflection,caustics)
496 water2(foam,water_level,fxaa,reserved) | 512 clouds(altitude,thickness,particle_kind,amount)
528 particles(size,speed,bokeh) | 544 lens_sun(sun_uv.xy,visible,aspect)
560 fx(flare,leak,phase,star) | 576 pt(samples,bounces,path_traced,reserved)
592 style(kind,amount,param,param2) | 608 style_rgb(rgb,custom_flag)
624 style2(param3,param4,custom_slot+1,lut_strength) | 640 grade2(split_strength,balance,sharpen,clarity)
656 split_sh(rgb) | 672 split_hi(rgb) | 688 overlay(opacity,blend,fit,enabled)
704 lens_dirt(strength,overlay_aspect,reserved,reserved)
```

### `VxSceneParams` (C twin, 688 B, align 4)

Scalar C twin of `VxSceneGpu` in the same field order (no float4 padding), 688 B; exact C
offsets live in `vx_gpu.h` / `abi.blood` `SceneParamsRaw`. Base `view_proj..stars` 0..287,
backdrop/mist/filters/DOF 288..391, lights/god rays 400..431, water/micro-PBR 432..463,
clouds/particles 464..495, finishing FX 496..511, PT 512..519, style 520..547, `pt_denoise@560`,
card/grade tail 576..631 (`style_param3..clarity`), `overlay_opacity@632`..`overlay_aspect@648`,
`lens_dirt@652`, padded to 688.

`pack_scene_state` (shared with the PT still path) computes `inv_view_proj`, fixes shadow
strength/screen size and clamps inputs to documented ranges: shadow 0..1, vignette <= 0.9,
sat/contrast 0..2, bloom 0..4 / threshold 0..32, warmth +-0.5, cloud cover 0..1 / speed +-4,
moon/stars 0..4, tint 0.25..4 (zero -> 1), DOF focus >= 0.01 / aperture 0..4 / max_blur 0..64,
emissive_gain 0..8, leaf 0..2, godray 0..1 / decay 0.5..0.995, mist density 0..1.2/falloff
0.01..512, micro_pbr 0..2, wave 0..3, reflection 0..2, caustics 0..1.5, foam 0..1, cloud
altitude/thickness 0..512, particle kind round 0..3 / amount/bokeh 0..1 / size 0.25..4 / speed
0.05..4, flare/leak/star 0..1.5, leak_phase 0..1, pt_samples 0..512, pt_bounces 1..4,
style_kind round 0..8, custom_slot round 0..16, params 0..1 (custom -64..64), lut/split/
sharpen/clarity 0..1, split_balance 0.05..0.95, overlay opacity 0..1 / blend 0..5 / fit 0..2 /
aspect 0.01..100, lens_dirt 0..1.2. Sets `scene_style` (built-in kind >= 1, amount > 0.0005)
or `scene_custom_slot` (valid PSO + amount > 0.0005, takes precedence); projects sun into
`lens_sun` (visible when `sun_dir.y > 0.005`, in front, uv in [-0.8, 1.8]) and god-ray
constants (zero visibility when `godray_intensity <= 0.0005`). PT forces DOF/tilt-shift/FXAA
off. `vx_scene_begin` ignores `pt_samples`/`pt_denoise`; `vx_still_render` uses them.

## Passes & pipeline

```
frame_begin -> shadow -> scene_begin -> draw_mesh* -> [Early-Z sky -> scene copy + read-only depth]
-> draw_mesh_blend* -> fx_draw -> scene_end -> ui_draw -> frame_end
```

Sky is deferred until opaque draws finish (`ensure_sky_drawn`, called lazily by first blend/copy,
`fx_draw` or `scene_end`); the sky PSO outputs z = 1.0 with `LESS_EQUAL` depth test and depth
write off, bound to the writable scene DSV, so terrain/water pixels skip the sky/cloud shader.
Redundant world/water/blend state binds are skipped via `world_bound_mode` (reset on any PSO or
root-signature switch).

Gradient-only: `frame_begin -> draw -> frame_end`; no shadow pass forces `shadow_strength = 0`;
`vx_frame_end` auto-closes open passes; empty frames clear the overlay.

- **Shadow:** depth-only VS (`CULL_NONE`), 2048² map cleared 1.0, `b0` light view-proj (ortho,
  half-extent `radius*16*1.25`, eye 260 toward sun, near 1/far 520), `b1` model. `vx_shadow_reuse`
  reuses the cached map while `mesh_revision` + light view-proj match (skip pass).
- **Sky:** root CBV `b0`, depth off; backdrop overrides (StudioWhite `(2.05,2.05,2.10)`, Solid,
  Gradient, Transparent `(0,0,0,0)`) or gradient + haze + sun + moon + hash stars + 20-step cloud
  slab (cover/thickness/wind, 3-tap sun transmittance; off when cover <= 0.01 or thickness <= 1).
- **World:** `b0` camera 20 dw, `b1` model+tint 20 dw, `b2` scene, `t0` array, `t1` shadow, `b3`
  lights, `s0/s1`; back-face cull, depth write; cutout `clip(a-0.5)`, 3x3 PCF, AO, hemisphere
  ambient, emissive (`emissive_gain * 3.0`), 64 local lights, leaf translucency, micro-PBR
  relief/specular, metal branch, submerged caustics, fog, mist band (clamp 0.97); alpha `tex.a`
  (x0.72 translucent); `world_blend_pso` alpha-blended fallback.
- **Water/glass:** `t0` albedo, `t1` shadow, `t2` scene copy, `t3` depth, `b3` lights; alpha
  blend, depth off; water branch (`flags & 0x10`): ripples, Fresnel F0 0.03, sky + SSR, refraction
  + Beer-Lambert, light glints, caustics, foam, fog/mist; glass/ice F0 0.04 + frosted transmission.
- **FX:** `b0` root constants `VX_FX_CONST_DWORDS = 52`, no buffers, `DrawInstanced(6, count)`,
  RGBA16F additive ONE/ONE, depth LESS/write off; closed-form sparks/orbs; PS alpha 0; lazy PSO;
  empty = no-op; `VX_STATS_FLAG_FX = 0x400`.
- **Post:** `b0` 12 root dwords, `t0` source, `t1/t2` half/quarter bloom, `t3` depth, `t4` god
  rays, `t5` LUT, `t6` overlay, `b1` scene CBV. The bright/blur/down chain is skipped when
  bloom_intensity, halation, lens_flare, star_filter and godray_intensity are all <= 0.0005;
  `godray_ps` (28 taps toward sun, decay, radial mask) is skipped when the sun is not visible.
  `bright_ps` -> half/quarter blur -> `godray_ps` -> `composite_ps`: DOF + tilt-shift -> sharpen/clarity
  -> `particles_at` (snow/dust/embers) -> lens flare + star filter -> bloom/halation + god rays
  -> exposure + ACES -> contrast -> lift/gamma -> sat/mono -> split toning -> warmth/tint ->
  underwater tint -> LUT -> vignette -> light leaks -> grain -> lens dirt -> overlay image
  (fit/fill/stretch, 6 blends, src alpha x opacity; coverage alpha kept) -> LDR intermediate
  (when FXAA/style) or target -> `style_ps` or custom `.vxshader` pass (root sig `b0` 24 dw,
  `t0` LDR, `s0`; PSO 0..15; FXAA always follows) -> `fxaa_ps` (carries coverage alpha).
  - **Cards (`style_kind`):** 1 Cel/Toon, 2 Pixelate, 3 Posterize, 4 Halftone, 5 Dither, 6 CRT,
    7 RGB Split, 8 Sketch; params 0..1, sizes scaled by height/720, ink color `style_rgb`.
  - **`.vxshader`:** `// @name` + up to 4 `// @param id min max default`; `float4 main(float2 uv
    : TEXCOORD0) : SV_Target`; `CustomCard` cbuffer (`g_res`, `g_time_amt`, `g_p0`.., `g_col`,
    `g_extra`), `g_src` (graded LDR sRGB + coverage alpha), `g_samp`; return display-encoded.
  - **LUT/FX:** `vx_set_lut` = `N x N*N` RGBA8 strip (N 2..64, `.cube` order), `vx_clear_lut`;
    `vx_set_fx_emitters` sanitized CPU list (max 16, 1..1024 each, total <= 4096), `vx_fx_draw`.
- **Shadow reuse / mesh memory:** `vx_shadow_reuse(handle, light_view_proj16)` returns true when
  `mesh_revision` and the light view-proj still match the cached map (map left in PSR state), so
  the caller skips the whole shadow pass on static-sun/orbit/UI frames. Canonical world quad
  indices `(0,1,2),(0,2,3)` share one static UPLOAD `world_quad_ib` (`VX_SHARED_QUAD_MAX_VERTS` =
  1M verts): the mesher rotates AO-flipped quads' vertices instead of swapping indices, and
  `vx_mesh_upload` skips per-mesh IB staging/arena storage when indices are canonical (any
  arbitrary non-canonical mesh keeps per-mesh IB). `VX_MAX_MESHES = 8192`; when the last live
  mesh is destroyed the DXR geometry cache and per-still PT targets are released (VRAM not kept
  across world switches), and acceleration-structure scratch is created with
  `ALLOW_UNORDERED_ACCESS`.
- **Scheduling/UI:** scene pass clears + sky; first blend copies scene + flips depth;
  `vx_scene_end` restores depth + runs post; overlay pass PRESENT -> RT (clears only gradient/UI
  frames). `VxUiVertex` 20 B (`x,y,u,v,rgba`), quads TL,TR,BR,BL, index `0,1,2,0,2,3`, paint
  order; `vx_ui_draw` <= 16384 verts per call into a 3-slot mapped ring (2x16384 verts per slot;
  calls in one frame append at a per-frame cursor so a second batch / overlay never overwrites
  the first batch's vertices), `b0 = (w,h)`, premultiplied
  blend; atlas 1024² RGBA8 (white RGB + coverage, white texel `UI_WHITE_UV`), same PSO draws
  still logos via temp sRGB texture (SRV 73); DirectWrite Geist 400/500/600 + Segoe UI/Symbol
  fallback, 4 subpixel bins, 8192 glyph cache; `vx_text_measure` = `round(w*64) |
  round(h*64)<<32`; `_n` byte-range variants; `App.batch_text` <= 64 glyphs. Events `CLOSE=1`,
  `RESIZE=2`, `KEY_DOWN=3`, `KEY_UP=4`, `MOUSE_MOVE=5`, `MOUSE_DOWN=6`, `MOUSE_UP=7`, `FOCUS=8`,
  `MOUSE_WHEEL=9`, `CHAR=10`; relative capture; drag-drop; picker hooks.
  - **Live UI image:** `vx_set_ui_image(handle, rgba, len, w, h)` (between frames; 1..2048 per
    side, `len == w*h*4`, RGBA8 top-down straight alpha, 256-aligned staging pitch) creates a
    DEFAULT-heap R8G8B8A8_UNORM texture, copies it on the upload path (blocks on a fence, rejected
    inside a frame / open upload batch), transitions to PIXEL_SHADER_RESOURCE, rebinds SRV 79 and
    releases the old texture (on failure the previous image stays bound). Init uploads a 1x1
    transparent dummy. `vx_ui_image_draw(handle, x, y, w, h, opacity)` (inside a frame, not in
    stills) finishes any open scene (post runs), opens/uses the overlay pass, then immediately
    records one `DrawInstanced(6,1)` quad with `ui_image` PSO (`ui_image_root_sig`: `b0` 8 dwords
    = rect x,y,w,h + opacity, viewport_w, viewport_h, unused; `t0` table = SRV 79; static linear
    clamp `s0`; no input layout; premultiplied ONE/INV_SRC_ALPHA blend, depth off, no cull; sRGB
    RTV). Pixel rect -> NDC in the VS from `SV_VertexID` (TL,TR,BR,TL,BR,BL, full 0..1 UV);
    PS `srgb_to_linear(sample.rgb) * a`, `a = sample.a * opacity` output premultiplied. Multiple
    calls draw in call order and interleave with `vx_ui_draw` (each rebinds PSO/root state);
    `w<=0`, `h<=0`, non-finite rect or `opacity<=0` is a no-op returning true; opacity clamped
    0..1; missing pipeline/texture is a silent no-op returning true; dummy transparent image leaves
    the target unchanged. PSO/root sig created at init (failure disables only UI image draws) and
    released on destroy.
- **Still (`vx_still_render`):** synchronous, 1..8192 per side, returns `w*h*4` or 0: shadow
  (`opaque`) -> HDR scene (sky + opaque) -> translucent sorted back-to-front by AABB centre
  distance to `camera_pos` -> raster FX emitters at `time_seconds` -> post (RTV 8) -> overlay +
  logo (SRV 73) -> 256-aligned readback BGRA8 -> RGBA8. Uses pending lights + all tails;
  `VX_STATS_FLAG_STILL`; temporaries per call. Transparent matte (`backdrop_kind=4`): alpha 0
  sky, alpha 1 world/water, coverage carried through post/FXAA/overlay; additive glows add no
  coverage.
- **DXR PT stills:** enabled when `pt_samples >= 1`, tier >= 1.1, no `VX_NO_DXR`, init ok
  (`dxr_ok`/`pt_ready`, `Stats.dxr/dxr_tier`, `VX_STATS_FLAG_DXR = 0x200`); else raster
  fallback. `VX_PT_MAX_SAMPLES = 512`, `VX_PT_MAX_BOUNCES = 4`, `pt_denoise` on. `VxPtGpu` 352 B
  x 512 slots (per-batch slots: `pt[3]` = batch base sample index, `sky_extra[3]` = samples in
  this batch); lights 2048 B. Root sig: `b0` `VxPtGpu`, `b1` lights, `t0` `PtVertex` (32 B),
  `t1` indices, `t2` `PtMeshRecord` (64 B), `t3` albedo + `t4` TLAS, UAV `u0` acc, `u1` guide0
  (normal/dist), `u2` guide1 (albedo/coverage). State object exports RayGen/Miss/ClosestHit/
  AnyHit, `TriangleHitGroup`, payload 72 B, recursion 2, SBT 3 x 64 B.
  - **Shader structure (iterative):** RayGen owns the entire path loop (origin/dir,
    throughput, radiance, PCG RNG, bounce depth as locals) and calls `TraceRay` sequentially for
    each bounce and each shadow ray; ClosestHit only decodes the hit (`fetch_tri` position/normal,
    albedo texture/tint, material flags, primary distance, sample-0 denoiser guides); Miss
    evaluates the sky/backdrop; AnyHit fast-paths on vertex 0 flags (cutout faces load the other
    two vertices + alpha sample; shadow hits use translucent pass-through/occlusion bit).
  - **Sample batching:** one DispatchRays runs up to 16 samples per pixel (`batch` capped by
    `16M sample-pixels / (W*H)`: 16 at 720p, 8 at 1080p, 2 at 4K for TDR safety) with Halton(2,3)
    jitter indexed by `base + s`; the batch accumulates locally and writes RGBA32F `u0` once
    (write on base 0, add on later batches), with one UAV barrier between `ceil(samples/batch)`
    dispatches (1 dispatch for 1/8/16 spp, 2 for 32 spp, partial tail batch supported). Results
    are deterministic for a given sample count.
  - **Lighting / units:** primary Halton jitter + PCG; sun cone NEE (`VX_PT_SUN_CONE_RAD =
    0.014`) + cutout-aware shadow ray per shaded bounce; direct Lambert NEE is normalized
    `albedo/PI * NdotL` multiplied by `PT_DIFFUSE_COMP = PI` (brightness calibration that
    cancels 1/PI to keep the old PT/raster units; mean luminance within ~2%); specular uses
    `ggx_spec` (already BRDF*NdotL) once; local point lights use stochastic NEE at the primary
    hit only: weight `att * intensity` over lights with `NdotL > 0`, pick one proportional to
    weight, trace one shortened shadow ray (`max(dist-0.95, 0.02)`), weight contribution by the
    weight sum `W` (unbiased; indirect hits skip local NEE). Emissive x3, leaf translucency,
    dielectric water/glass (F0 0.02/0.04, straight tinted transmission, ripples, translucent
    shadow pass-through; no refraction/absorption/caustics/foam), hit fog + mist.
  - **Metal:** flag 0x80 surfaces keep reduced diffuse + direct GGX NEE but bounce via GGX
    half-vector importance sampling around N (`sample_ggx_half`, roughness 0.30) with
    throughput `F * G * (V.H) / (N.V * N.H)`; non-metal bounces use cosine hemisphere with
    `throughput *= diffuse_albedo`.
  - **Miss / sky:** primary misses evaluate full `sky_color` (14-step cloud slab, jittered) plus
    `mist_ray_color` for `dir.y < 0.03`; indirect (`depth > 0`) misses use a cheap analytic sky
    without the cloud march plus a cheap cloud-lit blend (`cover * horizon_fade * 0.75`) to keep
    diffuse cloud energy/colour close to the primary sky; translucent max-bounce env uses the
    cheap sky.
  - **Denoiser (`pt_denoise.hlsl`):** 5 à-trous passes (steps 1/2/4/8/16, B3-spline 5x5), edge
    stops `k_normal 24`, `k_depth 16`, `k_albedo 6`, `k_luma 0.75` (symmetric relative luma:
    `exp(-k_luma * |L1-L0| / (max(L0,L1) + 0.05))`), coverage weight, sky filtered only at
    steps <= 4; hit pixels are filtered in irradiance space (demodulate by
    `max(albedo, 0.05)` via `rcp`, remodulate by center albedo; sky/miss skips demodulation);
    coverage/alpha passes through -> resolve -> raster post/overlay/readback.
  - **Caches / reuse:** `VxPtTargets` in `VxApp` caches RGBA32F acc/guides/denoise ping-pong
    keyed by (width, height) and TLAS/scratch/instances/records keyed by capacity + mesh revision,
    with explicit per-buffer state tracking; released on still-size change, mesh-revision change
    (AS buffers), `vx_app_resize`, and app/pipeline destroy. Unified VB/IB geometry cache is
    built with GPU `CopyBufferRegion`; when the live-mesh layout is unchanged an incremental
    update copies only changed slot generations and invalidates only those BLAS; layout changes
    rebuild the unified buffers and flush all BLAS. Per-mesh BLAS cache is keyed by (slot,
    generation, vertex/index counts); BLAS + TLAS build with `PREFER_FAST_TRACE`. Mesh upload
    scans vertex flags into `VxMesh.pt_opaque`; only meshes proven free of cutout/translucent
    flags get `D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE` (skips AnyHit), everything else keeps
    AnyHit for alpha-cutout/translucent-shadow semantics. Direct-from-raster-buffer BLAS remains
    deferred: batched meshes span shared upload-arena blocks, so the shader still needs the
    unified VB/IB SRV layout for `fetch_tri` (one copy per layout).
  - **Numbers (RTX 3060 Laptop, 1280x720 Java CardyCraft r4):** PT still first-run GPU ms
    16/32/64 spp + denoise: ~438/682-690/1292 before, ~260/400/722 after (-41%..-44%; in-process
    second F9 warm 32 spp 610 -> 266 ms with 74 BLAS reused, 0 built). In-process F9 first still
    builds 74 BLAS/chunk; geometry cache ~61.1 MB vertex + 11.5 MB index in ~6 ms (mesh slices
    concurrently reduced the world from 74.7 + 14.0 MB). Mean luminance old/new 32 spp ratio
    ~0.98 (barely any shift). GPU-only changes do not touch raster; current raster still matches
    its pre-change mean luminance (0.6116 -> 0.6111) though its PNG hash differs from the
    pre-existing baseline because concurrent mesh/mcdata changes altered world quads.
    PT disables DOF/tilt-shift/FXAA and FX emitters; flare occlusion reads empty depth.

## C ABI (`vx_gpu.h`)

Opaque `u64` handles (0 invalid); UTF-8 NUL-terminated strings; stdout clean; `vx_last_error()`
always non-NULL.

| Family | Functions |
|---|---|
| App/window/frame | `vx_adapters`, `vx_app_create`, `vx_app_poll`, `vx_app_should_quit`, `vx_app_set_title`, `vx_app_set_title_n`, `vx_app_resize`, `vx_frame_begin`, `vx_frame_draw`, `vx_frame_end`, `vx_stats`, `vx_app_destroy`, `vx_last_error` |
| Scene/draws | `vx_shadow_begin`, `vx_shadow_draw_mesh`, `vx_shadow_end`, `vx_scene_begin`, `vx_draw_mesh`, `vx_draw_mesh_blend`, `vx_scene_end` |
| Meshes/textures | `vx_upload_begin`, `vx_upload_end`, `vx_mesh_upload`, `vx_mesh_destroy`, `vx_texarray_create`, `vx_texarray_destroy` |
| Lights/FX | `vx_set_lights`, `vx_set_fx_emitters`, `vx_fx_draw` |
| LUT/style/overlay | `vx_style_register_custom`, `vx_style_clear_custom`, `vx_set_lut`, `vx_clear_lut`, `vx_set_overlay_image`, `vx_clear_overlay_image` |
| UI/text/mouse | `vx_ui_draw`, `vx_set_ui_image`, `vx_ui_image_draw`, `vx_text_emit`, `vx_text_measure`, `vx_text_emit_n`, `vx_text_measure_n`, `vx_set_mouse_capture`, `vx_mouse_delta` |
| Still | `vx_still_render` |
| Shell/system | `vx_open_folder`, `vx_clipboard_copy_png`, `vx_open_folder_dialog`, `vx_open_file_dialog`, `vx_system_light_theme`, `vx_take_dropped_path` |

- **Flags/limits:** `VX_APP_ALLOW_WARP=0x1`, `VX_APP_ALLOW_TEARING=0x2`, `VX_APP_HIDDEN=0x4`;
  `adapter_index=-1` = default high-performance adapter (`INTEGRATED=1`, `SOFTWARE=2`,
  `DEFAULT=4`); swapchain FLIP_DISCARD, 3 buffers, waitable frame latency, vsync or tearing.
  Limits: `VX_MAX_LIGHTS=64`, `VX_MAX_FX_EMITTERS=16`, `VX_FX_MAX_PARTICLES=4096`,
  `VX_FX_MAX_PER_EMITTER=1024`, `VX_MAX_MESHES=4096`, `VX_MAX_TEXARRAYS=64`,
  `VX_MAX_UI_VERTICES=16384`, `VX_UI_ATLAS_DIM=1024`, `VX_UI_IMAGE_MAX_EDGE=2048`,
  `VX_SHADOW_MAP_SIZE=2048`, `VX_STILL_MAX_EDGE=8192`, `VX_MAX_CUSTOM_STYLES=16`, LUT 2..64.
- **Structs:** `VxAdapterInfo` 144 B (name[128]@16); `VxEvent` 32 B (`kind,flags,a,b,x,y,w,h`);
  `VxStats` 164 B (adapter_name[128], width, height, frame_count, device_removed_count,
  present_mode, flags, dxr_tier, last_frame_cpu_ms, last_frame_gpu_ms=0); `VxLight` 32 B;
  `VxFxEmitter` 80 B (kind,count,pos[3],spread,size,speed,gravity,lifetime,wander,twinkle,
  color[3],intensity,seed,streak,pad[2]); `VxUiVertex` 20 B; `VxStillDraw` 72 B;
  `VxWorldVertex` 32 B; `VxSceneParams` 688 B.
- **Bits:** stats `GRADIENT=0x1`, `WORLD=0x2`, `SKY=0x4`, `SHADOWS=0x8`, `WORLD_BLEND=0x10`,
  `UI=0x20`, `POST=0x40`, `BLOOM=0x80`, `STILL=0x100`, `DXR=0x200`, `FX=0x400`; frame
  `VX_FRAME_OK=1`, `VX_FRAME_DEVICE_REMOVED=2`, count bits 32..63.
- **ABI rules:** `_Static_assert`s in `vx_gpu.c` match `@repr(C)` in `abi.blood`. Atomic:
  `VxSceneParams` 688 B, `VxSceneGpu` 720 B in 768 B 256-aligned slot, `VxPtGpu` 352 B,
  `VxPtMeshRecord` 64 B, `VxUiVertex` 20 B, `VxWorldVertex` 32 B; SRV 0..79, RTV 0..12, DSV 0..2;
  swapchain `B8G8R8A8_UNORM`+`_SRGB`, HDR `R16G16B16A16_FLOAT`, depth `D32_FLOAT`, albedo
  `R8G8B8A8_UNORM_SRGB`, LUT/overlay/live UI image/styled `R8G8B8A8_UNORM`/`B8G8R8A8_UNORM`;
  colours linear HDR except `style_rgb`, `shadow_tint`, `highlight_tint`, overlay controls and the
  live UI image's raw display-sRGB bytes.
- **Behavior:** errors set `vx_last_error()`; device removal sets frame bit 1 +
  `device_removed_count` (no recovery); uploads/destroys rejected during a frame, destroys wait
  GPU idle; 16-bit generation ids; pipeline failure degrades (gradient clear, world/post scene
  begin fails, water blend fallback, sky/shadow/UI missing). `vx_upload_begin/end` wrap
  `vx_mesh_upload` / `vx_texarray_create` in one upload command list (call between frames, no
  nesting/interleaved frame): copies are recorded and staging buffers freed on the single
  `vx_upload_end` submit+wait. Non-batched calls stay self-contained and use
  `gpu_idle_since_submit` to skip redundant fence waits.
  - **Batched mesh arenas:** mesh uploads inside a batch suballocate from shared 16 MB
    blocks instead of creating per-mesh resources: mapped UPLOAD staging blocks (256-byte aligned
    ranges, non-temporal `wc_memcpy` + `sfence`) and separate DEFAULT-heap vertex/index arena
    blocks (`VxUploadArena`, 256-byte aligned ranges, one COPY_DEST -> VERTEX_AND_CONSTANT_BUFFER
    / INDEX_BUFFER transition per block in `upload_end`). `VxMesh` stores `vb_off`/`ib_off` plus
    refcounted `vb_owner`/`ib_owner`; draw/shadow/still/PT-cache paths add the offsets (PT cache
    transitions each distinct shared source buffer once). Arena blocks persist until the last
    mesh referencing them is destroyed (or `release_app`); standalone non-batched meshes keep
    their own buffers. Java CardyCraft release numbers (`--release --opt 3 --lto thin`):
    r4 upload 55 ms (was 236 ms batched / 179 ms pre-Slice-2), r6 122 ms (was 496 / 359 ms),
    with still PNGs byte-identical. Texarray staging still uses `batch_temp_res`.

## Blood API (`namespace gpu`)

- `adapters() -> Vec<Adapter>` (`index, flags, dedicated_vram, name`; `is_integrated/is_software/
  is_default`); `App.create(title,w,h,adapter_index)` (`APP_FLAGS_DEFAULT = APP_ALLOW_WARP`),
  `create_with_flags`, `raw_handle`, `poll() -> Vec<Event>` (incl. `Event.Char { cp }`),
  `should_quit`, `set_title`, `resize`, `frame_begin`, `draw(time)`, `frame_end() -> FrameEnd
  { ok, device_removed, frame_count }`, `stats() -> Stats` (incl. `still, dxr, fx, dxr_tier`),
  `destroy`, `last_error()`.
- `upload_begin` / `upload_end` (batched uploads; between frames), `mesh_upload(vertices:[WorldVertex], indices:[u32]) -> Result<MeshId, GpuError>`,
  `mesh_destroy`, `texarray_create(w,h,layers,rgba) -> Result<TexArrayId, GpuError>`,
  `texarray_destroy`, `shadow_begin/draw_mesh/end`, `begin_scene(tex,params)`, `draw_mesh`,
  `draw_mesh_blend`, `end_scene`, `set_lights([Light])`, `Light.new`,
  `set_fx_emitters([FxEmitter])`, `draw_fx(time)` (`FxEmitter` is the 72 B public 14-field
  record; native `VxFxEmitter` adds `pad[2]` to 80 B; `set_fx_emitters` marshals up to 16
  emitters through a stack array, no heap allocation; `FX_KIND_SPARKS=0`, `FX_KIND_ORBS=1`).
  **Zero-copy FFI records:** `Light` (32 B), `UiVertex` (20 B) and `StillDraw` (72 B) are
  `@repr(C)` and match `VxLight` / `VxUiVertex` / `VxStillDraw` byte-for-byte, so `set_lights`
  passes the caller slice directly, `ui_draw` passes `batch.verts.view_of()[0..min(n,
  UI_MAX_VERTICES)]` directly (no per-frame scratch `Vec` / copy), `batch_text` fills a stack
  `[UiVertex; 256]` scratch straight into the batch, and `still_render` passes the opaque /
  translucent `Vec<StillDraw>` and overlay / image `Vec<UiVertex>` slices straight to C (the four
  scratch conversion Vecs are gone). Remaining per-call copies are stack-only: `FxEmitter` ->
  `FxEmitterRaw` (<= 16 entries) and `SceneParams` -> `SceneParamsRaw` (one 688 B struct passed
  by value to `scene_begin` / `still_render`; `SceneParams` keeps its public field set without
  ABI padding fields so app-side struct literals stay source-compatible).
- `register_custom_style(slot, dxil)` / `clear_custom_styles`, `set_lut(rgba, size)` /
  `clear_lut`, `set_overlay_image(rgba:[u8], w, h)` / `clear_overlay_image`,
  `set_ui_image(rgba:[u8], w, h) -> bool` (between frames, 1..2048 per side, `rgba.len() ==
  w*h*4`; replaces the live UI image at SRV 79; false + `last_error()` on failure, previous image
  stays), `ui_image_draw(x, y, w, h, opacity) -> bool` (inside a frame, not stills; pixel rect
  top-left origin, premultiplied alpha over the overlay pass; no-op true for empty rect or
  opacity <= 0, transparent dummy until uploaded); `StillDraw`,
  `StillInput`, `still_render(tex, input) -> Result<Vec<u8>, GpuError>`;
  `scene_params_variant(p, vp, backdrop)`; presets `SceneParams.golden_hour/noon/overcast(...)`,
  `golden_hour_sun_dir/noon_sun_dir/overcast_sun_dir`; `WorldVertex.new/with_flags`, `tint_rgba`,
  `tint_rgb`; `UiVertex`, `UiBatch` (`new/clear/quad/rect/tri`), `ui_draw(batch)`,
  `text_size`, `batch_text`, `set_mouse_capture`, `mouse_delta()`, `open_folder`, `copy_png`,
  `open_folder_dialog(title)`, `open_file_dialog(title, filter)`, `system_light_theme()`
  (1 light / 0 dark / -1 unknown), `take_dropped_path()`.
- Constants mirror the header (`ADAPTER_*`, `APP_*`, `EV_*`, `KEY_*`, `FRAME_*`, `STATS_FLAG_*`,
  `FX_*`, `PT_*`, `STILL_MAX_EDGE`, `UI_*`, `TEXT_*`, `MOUSE_*`, `VERTEX_*`, `MAX_LIGHTS`,
  `SHADOW_MAP_SIZE`, `TINT_WHITE`, `PARTICLE_*`, `BACKDROP_*`, `STUDIO_WHITE_RGB`,
  `LEAK_PHASE_DEFAULT`, `OVERLAY_*`, `LENS_DIRT_MAX`, `STYLE_*`, `SPLIT_NEUTRAL`,
  `CUSTOM_STYLE_MAX_SLOTS`, `LUT_MIN_SIZE`, `LUT_MAX_SIZE`, `UI_IMAGE_MAX_EDGE=2048`).
  `GpuError`: `CreateFailed`,
  `UploadFailed`, `StillFailed`, `LightFailed`, `StyleFailed`, `FxFailed`.

## Shader rebuild

```pwsh
pwsh -File gpu/shaders/build.ps1
# explicit compiler: $env:DXC = 'C:\path\to\dxc.exe'; pwsh -File gpu/shaders/build.ps1
```

Locates dxc from `DXC`, `PATH`, or Windows Kits `bin\<ver>\x64\dxc.exe` (the app's runtime
`.vxshader` compile uses `VOXEL_DXC`; this script reads `DXC`). Compiles all 12 sources
(`ui_image.hlsl` entries `ui_image_vs`/`ui_image_ps`; `post.hlsl` entries `post_vs`, `custom_vs`,
`bright_ps`, `down_ps`, `blur_ps`, `godray_ps`, `composite_ps`, `fxaa_ps`, `style_ps`;
`pt_denoise` `cs_6_0`; `pathtrace` `lib_6_3`) with `-O3
-WX -Qstrip_debug -Qstrip_reflect -I gpu/shaders` (so `#include "scene_common.hlsli"`
resolves), validates DXBC magic, rewrites all `native/*_dxil.inc` (LF; header records the source
SHA-256 and a combined hash of all `shaders/*.hlsli` includes); commit regenerated `.inc`.
`scene_common.hlsli` also lists the `VX_SCENE_COMMON_CB_FIELDS` byte-offset table for the shared
544 B scene cbuffer prefix.

## Debugging

- `VX_LOG=1` logs adapter, raytracing tier, pipeline status, still timing, BLAS reuse, debug
  summary to stderr; stdout stays clean. `VX_D3D12_DEBUG=1` enables the debug layer + drain;
  known `ClearRenderTargetView` clear-value warnings on temporary/still targets, no errors.
- `VX_NO_DXR=1`, `VX_APP_HIDDEN` flag 4, `VOXEL_TEST_WORLD_PICK` / `VOXEL_TEST_FILE_PICK`.

## Known gaps

- **PT:** stills only; 5-pass à-trous denoise (no OIDN/ML/temporal reuse). TLAS is rebuilt each
  still (its buffer/scratch/instances capacity-cached and reused); per-mesh BLAS reused across
  stills, incremental re-copy/re-build only for changed slot generations when the mesh layout is
  unchanged, full flush on layout change; direct-from-raster-buffer BLAS deferred (shared arena
  blocks keep the unified VB/IB cache needed by `fetch_tri`). RGBA32F acc + guides + ping-pong
  (5 x 16 B/px) cached per (width,height) and reused across same-size stills (released on size
  change/resize/mesh-revision AS change/app destroy). Local point lights sample one stochastic
  light at the primary hit only (no local NEE on indirect bounces); indirect misses skip the
  cloud slab and use a cheap analytic cloud-lit blend. No DOF/tilt-shift, FX emitters, micro-PBR
  normals, underwater fog or cloud shadows; lens-flare occlusion reads empty PT depth;
  water/glass Fresnel + straight transmission with transparent shadows (no refraction
  bending/Beer-Lambert/caustics/foam); 14-step single-scatter cloud slab on primary misses only;
  mist ray only `dir.y < 0.03`.
- **Raster:** single 2048² sun cascade (3x3 PCF, no PCSS/cascades/cloud shadows, god rays not
  cloud-occluded); hash stars, single moon disc; linear fog; screen-space water only (no planar
  mirror/wave displacement); binary cutout; particles composite after DOF; translucent sorted
  per draw/chunk.
- **Resources/device:** no MSAA, static anisotropic sampler; non-batched mesh uploads still
  create per-mesh resources (batched uploads use 16 MB arena blocks, no cross-batch arena reuse
  beyond live meshes); fixed mesh/array tables; destroy waits GPU idle; no device-removed
  recovery; 8-bit swapchain only; vsync via DXGI without runtime toggle; one app per device
  (`VX_MAX_APPS = 8`).
- **UI/output:** 1024² atlas, 16384 verts/draw, no scissor/rotation/gradients, CPU rounded
  corners, no kerning/shaping/bidi, physical pixels only, `last_frame_gpu_ms` reserved; one live
  UI image (2048² max, full re-upload per change, not drawn by `vx_still_render`); still
  targets per call, 8-bit RGBA readback, 8192 max edge. No EXR/16-bit, AgX, TAA, LabPBR/normal
  maps, planar water mirror or live PT viewport.
