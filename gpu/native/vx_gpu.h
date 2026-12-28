// Voxel native GPU shim: flat C ABI over Win32 + DXGI + Direct3D 12 (first-light slice).
//
// All functions are plain C (no callbacks into Blood during a frame). Handles are opaque
// uint64_t values; 0 is always invalid. Strings crossing the ABI are UTF-8 and NUL-terminated
// (except fixed-size name buffers, which are UTF-8, NUL-terminated and truncated to fit).
// The shim never writes to stdout; set VX_LOG=1 for stderr diagnostics and VX_D3D12_DEBUG=1
// for the D3D12 debug layer (both read once).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// VxAdapterInfo.flags bits.
#define VX_ADAPTER_INTEGRATED 0x1u // shared-memory integrated GPU
#define VX_ADAPTER_SOFTWARE 0x2u   // WARP / Microsoft Basic Render Driver
#define VX_ADAPTER_DEFAULT 0x4u    // what adapter_index = -1 selects (high-performance default)

// vx_app_create flags.
#define VX_APP_ALLOW_WARP 0x1u    // fall back to the WARP software adapter when hardware fails
#define VX_APP_ALLOW_TEARING 0x2u // present with sync interval 0 + ALLOW_TEARING when supported
#define VX_APP_HIDDEN 0x4u        // headless: create the window hidden (never shown / focused)

// VxEvent.kind values.
#define VX_EV_NONE 0u
#define VX_EV_CLOSE 1u      // close requested (WM_CLOSE); a = b = 0
#define VX_EV_RESIZE 2u     // client area resized; w, h = new size in pixels (never 0x0)
#define VX_EV_KEY_DOWN 3u   // a = Win32 VK code, b = scan code, flags bit 0 = auto-repeat
#define VX_EV_KEY_UP 4u     // a = Win32 VK code, b = scan code
#define VX_EV_MOUSE_MOVE 5u // x, y = client pixels, flags = MK_* button state
#define VX_EV_MOUSE_DOWN 6u // a = button (1 left, 2 right, 3 middle), x, y, flags = MK_* state
#define VX_EV_MOUSE_UP 7u   // a = button (1 left, 2 right, 3 middle), x, y, flags = MK_* state
#define VX_EV_FOCUS 8u      // a = 1 gained focus, 0 lost focus
#define VX_EV_MOUSE_WHEEL 9u // a = wheel delta (+ up, - down), x, y = client pixels
#define VX_EV_CHAR 10u       // a = UTF-32 code point typed via WM_CHAR (control chars < 0x20 and 0x7F,
                             //     and lone surrogates, are dropped; Backspace/Enter arrive as key events)

// VxEvent.flags bits.
#define VX_KEY_REPEAT 0x1u // VX_EV_KEY_DOWN auto-repeat (held key)

// Packed result of vx_frame_end: low bit = presented ok, next bit = device removed/reset,
// bits 32..63 = presented frame count (1-based, saturating at u32 max).
#define VX_FRAME_OK 0x1ull
#define VX_FRAME_DEVICE_REMOVED 0x2ull
#define VX_FRAME_INDEX_SHIFT 32u

// VxStats.flags bits.
#define VX_STATS_FLAG_GRADIENT 0x1u // first-light DXIL gradient PSO is active (else clear only)
#define VX_STATS_FLAG_WORLD 0x2u    // world mesh PSO (depth + Texture2DArray) is active
#define VX_STATS_FLAG_SKY 0x4u      // sky PSO (gradient + sun disc) is active
#define VX_STATS_FLAG_SHADOWS 0x8u  // 2048x2048 sun shadow map + depth-only shadow PSO are active
#define VX_STATS_FLAG_WORLD_BLEND 0x10u // translucent PSO (water/glass or fallback blend) is active
#define VX_STATS_FLAG_UI 0x20u // 2D UI batch PSO + glyph atlas are active
#define VX_STATS_FLAG_POST 0x40u // HDR scene target + post chain (bloom/ACES/grade) are active
#define VX_STATS_FLAG_BLOOM 0x80u // bloom bright/blur/down passes are active (with POST)
#define VX_STATS_FLAG_STILL 0x100u // offscreen still renderer is available and has rendered a frame
#define VX_STATS_FLAG_DXR 0x200u   // DXR 1.1 path tracing is available (raytracing tier >= 1.1, not disabled)
#define VX_STATS_FLAG_FX 0x400u    // 3D FX emitter PSO (HDR additive particles) is active (lazily created)

// DXR path-traced stills: max accumulated samples per pixel and max bounces accepted in VxSceneParams.
#define VX_PT_MAX_SAMPLES 512u
#define VX_PT_MAX_BOUNCES 4u

// Offscreen still renderer: largest width/height accepted by vx_still_render (pixels per side).
#define VX_STILL_MAX_EDGE 8192u

// Fixed shadow-map edge length (D32_FLOAT, one directional sun cascade around the orbit pivot).
#define VX_SHADOW_MAP_SIZE 2048u

// 2D UI batch limits. One vx_ui_draw call takes at most this many vertices (4 per quad, drawn in
// vertex order, quad i uses vertices 4i..4i+3 as triangles (0,1,2) and (0,2,3)).
#define VX_MAX_UI_VERTICES 16384u
// UI atlas edge length in texels (RGBA8 UNORM; white RGB + coverage alpha; (0,0) is opaque white).
#define VX_UI_ATLAS_DIM 1024u
// Live 2D UI image: largest width/height accepted by vx_set_ui_image (pixels per side).
#define VX_UI_IMAGE_MAX_EDGE 2048u

// VxStats.present_mode values.
#define VX_PRESENT_VSYNC 0u
#define VX_PRESENT_TEARING 1u

typedef struct VxAdapterInfo {
    uint32_t index;      // stable 0-based index in vx_adapters order
    uint32_t flags;      // VX_ADAPTER_*
    uint64_t dedicated_vram; // dedicated video memory in bytes
    uint8_t name[128];   // UTF-8 adapter description, NUL-terminated
} VxAdapterInfo;

typedef struct VxEvent {
    uint32_t kind;  // VX_EV_*
    uint32_t flags; // VX_KEY_REPEAT or MK_* state
    int32_t a;      // VK code / mouse button / focus / wheel delta
    int32_t b;      // scan code
    int32_t x;      // client x (mouse events)
    int32_t y;      // client y (mouse events)
    uint32_t w;     // client width (VX_EV_RESIZE)
    uint32_t h;     // client height (VX_EV_RESIZE)
} VxEvent;

typedef struct VxStats {
    uint8_t adapter_name[128]; // adapter actually in use, UTF-8 NUL-terminated
    uint32_t width;            // current back-buffer width in pixels
    uint32_t height;           // current back-buffer height in pixels
    uint32_t frame_count;      // frames successfully presented
    uint32_t device_removed_count;
    uint32_t present_mode;     // VX_PRESENT_*
    uint32_t flags;            // VX_STATS_FLAG_*
    uint32_t dxr_tier;         // D3D12_RAYTRACING_TIER_* (0 unavailable, 10 = 1.0, 11 = 1.1)
    float last_frame_cpu_ms;   // CPU ms from vx_frame_begin to Present returning
    float last_frame_gpu_ms;   // reserved (0 for now)
} VxStats;

// World vertex format (32 bytes, align 4), consumed by the world PSO input layout:
//   offset  0: pos[3]     f32x3            POSITION  R32G32B32_FLOAT
//   offset 12: normal[3]  i8 snorm [-127..127] NORMAL R8G8B8A8_SNORM (byte 3 shares flags)
//   offset 15: flags      u8               TEXFLAGS0 R8_UINT
//       bits 0..1 = AO level (0 darkest .. 3 unoccluded), bit 2 (0x04) = alpha cutout
//       (clip alpha < 0.5), bit 3 (0x08) = translucent, bit 4 (0x10) = water (water.hlsl water
//       branch: ripples/fresnel/refraction/absorption vs the glass/ice branch), bit 5 (0x20) =
//       emissive block (world.hlsl adds HDR surface emission), bit 6 (0x40) = foliage / plant
//       (backlit sun translucency + ambient floor), bit 7 (0x80) = metal family block (storage/
//       copper/quartz/prismarine; world.hlsl metal micro-PBR branch)
//   offset 16: uv[2]      f32x2            TEXCOORD0 R32G32_FLOAT
//   offset 24: layer      u32              TEXLAYER0 R32_UINT (Texture2DArray slice)
//   offset 28: tint       u32 (RGBA8, UNORM: R = bits 0..7, A = bits 24..31) COLOR0 R8G8B8A8_UNORM
//       RGB is an sRGB-encoded multiplier (white = no tint); PS decodes sRGB -> linear (pow 2.2)
// Front faces are wound counter-clockwise viewed from outside (right-handed, +Y up).
typedef struct VxWorldVertex {
    float pos[3];
    int8_t normal[3];
    uint8_t flags;
    float uv[2];
    uint32_t layer;
    uint32_t tint;
} VxWorldVertex;

// Scene look parameters (576 bytes, align 4, no padding), passed to vx_scene_begin. All colors
// are linear HDR (pre-exposure / pre-tonemap) RGB. Matrices are column-major 4x4.
//   view_proj[16]      camera view-projection (camera -> clip)
//   camera_pos[3]      world-space eye position
//   sun_dir[3]         unit vector pointing TOWARD the sun
//   sun_color[3]       linear sun radiance (color * intensity)
//   sky_zenith[3]      linear zenith radiance (sky top; also the sky ambient source)
//   sky_horizon[3]     linear horizon radiance (sky band at the horizon)
//   ground_color[3]    linear ground-bounce ambient color
//   fog_color[3]       linear fog/haze color (pre-tonemap; matches the sky's below-horizon haze)
//   fog_start/fog_end  distance-fog range in world blocks (camera distance)
//   exposure           exposure multiplier applied in the post pass before ACES tone mapping
//   ambient_strength   hemisphere ambient scale
//   shadow_strength    0..1: how strongly the shadow map darkens the sun term (0 = lit)
//   light_view_proj[16] sun orthographic view-projection (world -> light clip, D3D z in [0,1])
//   time_seconds       animation clock (water ripples, cloud drift, star twinkle)
//   bloom_threshold    linear HDR luminance above which pixels feed bloom (soft knee)
//   bloom_intensity    bloom composite strength (0 = bloom off)
//   saturation         post tonemap saturation around luma (1 = neutral)
//   contrast           post tonemap contrast around mid grey (1 = neutral)
//   warmth             post channel gain: r *= 1+warmth, b *= 1-warmth (0 = neutral)
//   vignette           0..1 corner darkening (0 = off)
//   cloud_cover        0..1 cloud deck coverage (0 = clear sky)
//   cloud_speed        cloud wind drift in cloud-plane units per second
//   moon_dir[3]        unit vector pointing TOWARD the moon
//   moon_intensity     0..1 moon disc + glow strength (0 = no moon)
//   stars              0..1 night starfield strength
// Backdrop + mist band:
//   backdrop_kind      0 = Sky (procedural atmosphere), 1 = StudioWhite (bright neutral white),
//                      2 = Solid (backdrop_a), 3 = Gradient (backdrop_b bottom -> backdrop_a top),
//                      4 = Transparent (alpha matte: sky writes 0,0,0,0, world/water coverage
//                      alpha 1; composite/FXAA carry the scene coverage alpha to the still target)
//   backdrop_a[3]      linear HDR backdrop colour A (Solid fill / Gradient top)
//   backdrop_b[3]      linear HDR backdrop colour B (Gradient bottom)
//   mist_color[3]      linear HDR mist band / cloud sea colour
//   mist_density       mist density at/below mist_base_y (0 = off; clamped 0..1.2, result <= 0.97)
//   mist_base_y        world Y of the mist band base (blocks)
//   mist_falloff       exponential scale height in blocks (>= 0.01)
// Camera filters (post composite):
//   mono               0..1 desaturate toward luma (0 = color, 1 = black & white)
//   lift               0..0.5 shadow lift: c += lift * (1 - c)
//   gamma              gamma curve exponent applied as pow(c, 1 / gamma), 1.0 = neutral
//   tint_rgb[3]        RGB channel multiplier applied after warmth (1,1,1 = neutral)
//   halation           0..1 blends the bloom add toward warm red-orange (1.0, 0.35, 0.12)
//   grain              0..1 animated film grain (stronger in shadows)
// Depth of field + tilt-shift (post composite):
//   dof_enabled        0 = DOF off (tilt-shift still works), > 0.5 = DOF on
//   dof_focus          focus distance from the camera in blocks
//   dof_aperture       CoC slope: blur px = |dist - focus| * aperture
//   dof_max_blur       maximum blur radius in pixels at 720p (scaled by height / 720)
//   tilt_shift         0..1 miniature band blur: sharp for |uv.y-0.5| <= 0.18, ramping to
//                      dof_max_blur * tilt_shift at the top/bottom edge
// Emissive / foliage / god-ray tail (appended after the original 400-byte record):
//   light_count        requested cap on active local lights (0 = use all lights from vx_set_lights)
//   emissive_gain      emissive surface HDR gain multiplier (1.0 = base; world shader also
//                      multiplies by EMISSIVE_SURFACE_GAIN = 3.0)
//   leaf_translucency  backlit foliage translucency strength (0 = off; default ~0.5)
//   godray_intensity   screen-space god-ray strength 0..1 (0 = off)
//   godray_decay       god-ray per-step decay 0.5..0.995 (higher = longer shafts)
//   pad2[3]            padding to 432 bytes (end of the realism-pass-4 record)
// Realism pass 5 tail (water depth, micro-PBR, FXAA; appended after the 432-byte record):
//   micro_pbr          derived relief normal + micro specular strength 0..2 (0 = off, default 0.6)
//   water_wave         water ripple normal strength multiplier (1 = base; ~0.3 = mirror calm)
//   water_reflection   reflection multiplier: scales SSR hit weight + sky/spec (0.5..1.5)
//   caustics           underwater caustics strength 0..1.5 (world PS below water_level + water PS)
//   foam               shoreline foam strength 0..1 (rim where the scene depth is near the surface)
//   water_level        highest water surface Y in the loaded region (<= -900 = no water)
//   fxaa               1 = FXAA pass on (default), 0 = composite writes the sRGB target directly
//   pad3[1]            padding to 464 bytes (16-byte multiple)
// Atmosphere pass tail (volumetric clouds + weather particles; appended after the 464-byte record):
//   cloud_altitude     world Y of the cloud slab base (blocks, e.g. 110..140; 0/thickness 0 = off)
//   cloud_thickness    cloud slab thickness in blocks (e.g. 40..90; <= 1 disables clouds)
//   particle_kind      0 = none, 1 = snow, 2 = dust motes / sparkles, 3 = embers
//   particle_amount    0..1 particle density (0 = off)
//   particle_size      0.5..2 particle radius scale (clamped 0.25..4)
//   particle_speed     0.2..2 animation speed scale (clamped 0.05..4)
//   particle_bokeh     0..1 fraction/size of big soft bokeh discs / glow halos (snow uses high bokeh)
//   pad4[1]            padding to 496 bytes (16-byte multiple)
// Finishing FX tail (post.hlsl composite; appended after the 496-byte record -> 512 bytes):
//   lens_flare         0..1.5 sun lens flare strength (core glow, halo, 6-ray burst, anamorphic
//                      streak, ghost discs; depth-occluded at the sun pixel; 0 = off)
//   leak               0..1.5 procedural light-leak strength (display-space edge blobs)
//   leak_phase         0..1 leak placement/animation phase (default 0.37)
//   star_filter        0..1.5 6-point star filter strength on bright highlights (half bloom)
// DXR path-traced still tail (appended after the 512-byte record -> 520 bytes):
//   pt_samples         path-traced samples per pixel for offscreen stills (0 = raster renderer,
//                      default; 1..512 = DXR 1.1 path traced with accumulation). Ignored by the
//                      live viewport (always raster). Falls back to raster when DXR is unavailable.
//   pt_bounces         path-trace bounces 1..4 (default 2; used when pt_samples >= 1)
// Stylised effect-card tail (appended after the path-trace tail -> 560 bytes):
//   style_kind         0 none/off, 1 cel/toon, 2 pixelate, 3 posterize, 4 halftone, 5 dither,
//                      6 CRT, 7 RGB split, 8 sketch/crosshatch (rounded + clamped 0..8)
//   style_amount       card strength 0..1 (0 disables the style pass; clamped)
//   style_param        card parameter 0..1, mapped per card in post.hlsl style_ps (clamped)
//   style_param2       secondary parameter 0..1 (reserved for custom .vxshader cards; clamped)
//   style_rgb[3]       outline / tint ink colour in display sRGB 0..1 (default black; clamped)
// Denoiser tail (appended after the 560-byte record -> 576 bytes):
//   pt_denoise         1 = a-trous edge-avoiding denoiser on (default), 0 = raw accumulation
//                      (path-traced stills only; clamped to 0/1). Uses primary-hit normal + depth
//                      and albedo + coverage guides.
// Branding / display effects tail (appended after the 656-byte record -> 688 bytes):
//   overlay_opacity    0..1 overlay image alpha multiplier (0 = off; clamped)
//   overlay_blend      blend mode: 0 normal, 1 screen, 2 add, 3 multiply, 4 overlay, 5 soft light
//                      (rounded + clamped 0..5)
//   overlay_fit        0 fit (contain, centred), 1 fill (cover, centre crop), 2 stretch (rounded +
//                      clamped 0..2)
//   overlay_enabled    0 = ignore the overlay image, > 0.5 = composite it (needs vx_set_overlay_image;
//                      the default 1x1 transparent dummy is a no-op)
//   overlay_aspect     source overlay image width/height (pass 1.0 when none; clamped 0.01..100)
//   lens_dirt          0..1.2 procedural lens-dirt strength in composite_ps (0 = off; clamped)
//   pad9[2]            padding to 688 bytes (16-byte multiple)
typedef struct VxSceneParams {
    float view_proj[16];
    float camera_pos[3];
    float sun_dir[3];
    float sun_color[3];
    float sky_zenith[3];
    float sky_horizon[3];
    float ground_color[3];
    float fog_color[3];
    float fog_start;
    float fog_end;
    float exposure;
    float ambient_strength;
    float shadow_strength;
    float light_view_proj[16];
    float time_seconds;
    float bloom_threshold;
    float bloom_intensity;
    float saturation;
    float contrast;
    float warmth;
    float vignette;
    float cloud_cover;
    float cloud_speed;
    float moon_dir[3];
    float moon_intensity;
    float stars;
    uint32_t backdrop_kind;
    float backdrop_a[3];
    float backdrop_b[3];
    float mist_color[3];
    float mist_density;
    float mist_base_y;
    float mist_falloff;
    float mono;
    float lift;
    float gamma;
    float tint_rgb[3];
    float halation;
    float grain;
    float dof_enabled;
    float dof_focus;
    float dof_aperture;
    float dof_max_blur;
    float tilt_shift;
    float pad[2]; // 392..399: pad to a 16-byte multiple (original 400-byte record)
    float light_count;       // 400
    float emissive_gain;     // 404
    float leaf_translucency; // 408
    float godray_intensity;  // 412
    float godray_decay;      // 416
    float pad2[3];           // 420..431: pad to 432 bytes (16-byte multiple)
    float micro_pbr;         // 432
    float water_wave;        // 436
    float water_reflection;  // 440
    float caustics;          // 444
    float foam;              // 448
    float water_level;       // 452
    float fxaa;              // 456
    float pad3[1];           // 460..463: pad to 464 bytes (16-byte multiple)
    float cloud_altitude;    // 464
    float cloud_thickness;   // 468
    float particle_kind;     // 472
    float particle_amount;   // 476
    float particle_size;     // 480
    float particle_speed;    // 484
    float particle_bokeh;    // 488
    float pad4[1];           // 492..495: pad to 496 bytes (start of the finishing FX tail)
    float lens_flare;        // 496
    float leak;              // 500
    float leak_phase;        // 504
    float star_filter;       // 508
    float pt_samples;        // 512 path-traced samples per pixel (0 = raster; 1..512 = DXR)
    float pt_bounces;        // 516 path-trace bounces (1..4; used when pt_samples >= 1)
    float style_kind;        // 520 stylised effect card id (0 none, 1 cel .. 8 sketch)
    float style_amount;      // 524 card strength 0..1
    float style_param;       // 528 card parameter 0..1 (per-card meaning in the shader)
    float style_param2;      // 532 secondary parameter 0..1 (custom .vxshader cards)
    float style_rgb[3];      // 536..547 outline/tint ink colour (display sRGB 0..1)
    float pad5[3];           // 548..559 pad to 560 bytes (16-byte multiple)
    float pt_denoise;        // 560 path-trace denoiser: 1 = on (default), 0 = off
    float pad6[3];           // 564..575 pad to 576 bytes (16-byte multiple)
    // Requested effect-card / grade tail (appended after the 576-byte record -> 656 bytes):
    float style_param3;      // 576 custom card param 2 (params 0/1 ride in style_param/style_param2)
    float style_param4;      // 580 custom card param 3
    float style_custom_slot; // 584 custom .vxshader card slot + 1 (0 = none; clamped 0..16)
    float lut_strength;      // 588 3D LUT blend 0..1 (0 = off; LUT uploaded with vx_set_lut)
    float split_strength;    // 592 split toning strength 0..1 (0 = off)
    float split_balance;     // 596 split toning balance luma 0.05..0.95 (default 0.5)
    float shadow_tint[3];    // 600..611 shadow tint colour (0.5 = neutral; teal = 0.10,0.55,0.62)
    float highlight_tint[3]; // 612..623 highlight tint colour (0.5 = neutral)
    float sharpen;           // 624 unsharp mask strength 0..1 (0 = off)
    float clarity;           // 628 local-contrast (ring) strength 0..1 (0 = off)
    float overlay_opacity;   // 632 overlay image opacity 0..1 (0 = off)
    float overlay_blend;     // 636 0 normal, 1 screen, 2 add, 3 multiply, 4 overlay, 5 soft light
    float overlay_fit;       // 640 0 fit (contain), 1 fill (cover), 2 stretch
    float overlay_enabled;   // 644 0 = ignored, > 0.5 = composite the overlay texture (t6)
    float overlay_aspect;    // 648 overlay source aspect (width / height; default 1.0)
    float lens_dirt;         // 652 lens dirt strength 0..1.2 (0 = off)
    float pad9[2];           // 656..663 pad
    float pad10[6];          // 664..687 pad to 688 bytes (16-byte multiple)
} VxSceneParams;             // 688 bytes total

// World-space coloured local light for vx_set_lights (32 bytes, align 4). `pos` is the world
// position (block centers), `radius` the influence radius in blocks, `color` linear RGB and
// `intensity` the HDR diffuse multiplier at the light center. World.hlsl attenuates each light
// with saturate(1 - d^2/radius^2)^2 and a Lambert ndl term; water.hlsl adds specular glints.
typedef struct VxLight {
    float pos[3];
    float radius;
    float color[3];
    float intensity;
} VxLight;

#define VX_MAX_LIGHTS 64u

// 3D FX emitter for vx_set_fx_emitters (80 bytes, align 4). One emitter is one procedural
// billboard particle system drawn by vx_fx_draw into the HDR scene pass (DrawInstanced(6, count)):
//   kind 0 = Sparks: rising gravity-arced spark streaks (speed, gravity, lifetime, wander =
//            turbulence, twinkle = flicker, streak = velocity stretch; colour ramps white-hot ->
//            colour -> ember over each particle's life).
//   kind 1 = Orbs: slow drifting glowing points (spread = orbit radius, speed = drift speed,
//            wander = wander amount, twinkle = blink; lifetime/gravity/streak unused).
//   spread = spawn / orbit radius in blocks, size = particle half-size in world blocks, color =
//   linear RGB, intensity = HDR multiplier (pre-exposure, so bloom/DOF/star pick it up), seed =
//   per-emitter random phase. Particles are depth-tested (LESS) with depth write off and additive
//   ONE/ONE blending.
typedef struct VxFxEmitter {
    uint32_t kind;
    uint32_t count;
    float pos[3];
    float spread;
    float size;
    float speed;
    float gravity;
    float lifetime;
    float wander;
    float twinkle;
    float color[3];
    float intensity;
    float seed;
    float streak;
    float pad[2];
} VxFxEmitter;

#define VX_MAX_FX_EMITTERS 16u
#define VX_FX_MAX_PARTICLES 4096u
#define VX_FX_MAX_PER_EMITTER 1024u

// Mesh table / texture-array table limits (per app). 16384 live meshes covers the max
// streaming radius (40 chunks -> 81x81 = 6561 chunks, worst case 2 meshes per chunk = 13122).
#define VX_MAX_MESHES 16384u
#define VX_MAX_TEXARRAYS 64u
// Largest vertex count that uses the shared static canonical quad index buffer (0,1,2,0,2,3
// per quad). 1M vertices = 262k quads = 1.5M indices = 6 MB, created once at init and shared
// by every canonical world mesh instead of per-mesh index buffers.
#define VX_SHARED_QUAD_MAX_VERTS (1u << 20)

// 2D UI vertex (20 bytes, align 4), consumed by the UI PSO input layout:
//   offset  0: x, y   f32x2            POSITION  R32G32_FLOAT (pixels, origin top-left, +y down)
//   offset  8: u, v   f32x2            TEXCOORD0 R32G32_FLOAT (UI atlas uv, 0..1)
//   offset 16: rgba   u32              COLOR0    R8G8B8A8_UNORM
//       R = bits 0..7, G = 8..15, B = 16..23, A = 24..31; RGB is sRGB-encoded (like WorldVertex.tint),
//       A is linear coverage. Solid fills sample the opaque white texel (uv = 0.5/1024).
// Quads are emitted as 4 vertices in order TL, TR, BR, BL; alpha blend is premultiplied
// (ONE / INV_SRC_ALPHA), depth test/write off, no scissor (the caller keeps geometry on screen).
typedef struct VxUiVertex {
    float x;
    float y;
    float u;
    float v;
    uint32_t rgba;
} VxUiVertex;

// One mesh draw for vx_still_render: an uploaded mesh id plus its column-major 4x4 model matrix
// (rigid or uniform scale, same as vx_draw_mesh / vx_shadow_draw_mesh). 72 bytes, align 8.
typedef struct VxStillDraw {
    uint64_t mesh_id;
    float model[16];
} VxStillDraw;

/// Enumerates DXGI adapters. Order: high-performance preference first (IDXGIFactory6::
/// EnumAdapterByGpuPreference with DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE), then any remaining
/// adapters from EnumAdapters1 (including software/WARP), de-duplicated by LUID. The first
/// non-software adapter carries VX_ADAPTER_DEFAULT. Fills up to `cap` entries in `out` and
/// returns the number of adapters found (up to the shim's 16-entry enumeration cap; entry
/// `index` always matches its position). Safe with out == NULL.
uint32_t vx_adapters(VxAdapterInfo *out, uint32_t cap);

/// Creates the window and D3D12 device/swapchain. `adapter_index` is an index from vx_adapters
/// (order is stable within a process), or -1 for the default high-performance adapter.
/// `width`/`height` are the initial client area in pixels. Returns 0 on failure and sets
/// vx_last_error().
uint64_t vx_app_create(const char *title_utf8, uint32_t width, uint32_t height,
                       int32_t adapter_index, uint32_t flags);

/// Pumps Win32 messages and drains queued events into `out` (up to `cap`). Returns how many
/// events were written. Events that do not fit stay queued for the next call.
uint32_t vx_app_poll(uint64_t handle, VxEvent *out, uint32_t cap);

/// True once a close was requested (WM_CLOSE / WM_QUIT); the window is not destroyed yet.
bool vx_app_should_quit(uint64_t handle);

/// Sets the window title from UTF-8 (SetWindowTextW).
bool vx_app_set_title(uint64_t handle, const char *title_utf8);

/// Sets the window title from a UTF-8 byte range (no NUL terminator needed; truncated to 255
/// bytes). Allocation-free alternative to vx_app_set_title for per-frame/title-update use.
bool vx_app_set_title_n(uint64_t handle, const char *title_utf8, size_t title_len);

/// Resizes the swapchain to a new client size in pixels; w/h must be non-zero. Recreates the
/// RTVs and the D32_FLOAT depth buffer at the new size.
bool vx_app_resize(uint64_t handle, uint32_t width, uint32_t height);

/// Frame begin: waits for frame pacing + the fence for this back buffer, resets its command
/// allocator, and opens the command list. Returns false if the device is lost or busy. The
/// render pass itself (back buffer transition, color + depth clear, viewport) starts lazily on
/// the first draw call of the frame.
bool vx_frame_begin(uint64_t handle);

/// Records the first-light gradient draw into the open command list (starts the render pass if
/// it has not started yet: clear color + depth, bind the back buffer RTV + depth DSV). Should be
/// called before vx_scene_begin when both the gradient background and world meshes are drawn.
/// Returns false if no frame is open.
bool vx_frame_draw(uint64_t handle, float time_seconds);

/// Shadow pass: begins the depth-only sun shadow map pass. Must be called after vx_frame_begin
/// and BEFORE the main pass starts (i.e. before vx_scene_begin / vx_frame_draw). Transitions
/// the 2048x2048 D32_FLOAT shadow map to DEPTH_WRITE, clears it to 1.0, binds the shadow PSO
/// and sets the light view-projection root constants (`light_view_proj16`, column-major 4x4,
/// orthographic with D3D z in [0,1]). Follow with vx_shadow_draw_mesh calls and vx_shadow_end.
bool vx_shadow_begin(uint64_t handle, const float *light_view_proj16);

/// Draws a shadow caster with the shadow PSO (position-only vertex shader; `model16` is the
/// same column-major model matrix used by vx_draw_mesh). Must be between shadow_begin/end.
bool vx_shadow_draw_mesh(uint64_t handle, uint64_t mesh_id, const float *model16);

/// Ends the shadow pass: transitions the shadow map to PIXEL_SHADER_RESOURCE so the world PSO
/// can sample it in the main pass. Mark the frame's shadow map valid for vx_scene_begin.
bool vx_shadow_end(uint64_t handle);

/// Reuses the cached shadow map (from an earlier frame / still) when the caster geometry
/// (mesh_revision) and `light_view_proj16` are unchanged. Returns true when the caller may skip
/// vx_shadow_begin/draw_mesh/shadow_end for this frame (the scene shader still samples the map).
bool vx_shadow_reuse(uint64_t handle, const float *light_view_proj16);

/// Begins a textured 3D scene: starts the render pass if needed (color + depth clear), draws
/// the sky fullscreen triangle first (depth off, behind the world), then binds the world PSO,
/// depth state (D32_FLOAT, LESS, write on), the shader-visible SRV heap + the texture array and
/// shadow-map SRV tables, the per-frame SceneConstants CBV (exposure, sun/sky/ground, fog,
/// light matrix), and the camera root constants. `params` is a VxSceneParams record (512 B);
/// pending local lights from vx_set_lights are copied into the per-frame light buffer here.
/// If no shadow pass ran for this frame, shadow_strength is forced to 0 (fully lit sun) for
/// this frame. Meshes drawn afterwards (vx_draw_mesh) are depth-tested against each other and
/// against the cleared depth buffer.
bool vx_scene_begin(uint64_t handle, uint64_t tex_id, const VxSceneParams *params);

/// Draws a previously uploaded mesh with the world PSO. `model16` is a column-major 4x4 model
/// matrix (rigid or uniform scale; normals use its 3x3). Must be between vx_scene_begin and
/// vx_scene_end.
bool vx_draw_mesh(uint64_t handle, uint64_t mesh_id, const float *model16);

/// Draws a translucent mesh with the world blend PSO (same shaders/root signature/vertex
/// layout as vx_draw_mesh; SRC_ALPHA / INV_SRC_ALPHA blending, depth test on, depth write off).
/// Call after the opaque draws, sorted back-to-front by the caller. Must be between
/// vx_scene_begin and vx_scene_end.
bool vx_draw_mesh_blend(uint64_t handle, uint64_t mesh_id, const float *model16);

/// Ends the scene opened by vx_scene_begin. No more meshes may be drawn until the next
/// vx_scene_begin. Returns false if no scene was active.
bool vx_scene_end(uint64_t handle);

/// Replaces the world-space coloured local light list used by the world and water shaders.
/// `count` is 0..VX_MAX_LIGHTS (64); each VxLight is 32 bytes (pos.xyz + radius, color.rgb +
/// intensity). The list is stored on the app and persists across frames and vx_still_render
/// calls; it is copied into the per-frame light buffer at the next vx_scene_begin (the still
/// renderer uses the same pending list). `params.light_count` in vx_scene_begin can cap the
/// active count for one frame (0 = all). Safe between frames or during a frame before
/// vx_scene_begin. Returns false on an invalid handle, count > 64 or NULL lights with count>0.
bool vx_set_lights(uint64_t handle, const VxLight *lights, uint32_t count);

/// Replaces the pending 3D FX emitter list (up to VX_MAX_FX_EMITTERS = 16 emitters, each 80 B;
/// total particles capped at VX_FX_MAX_PARTICLES = 4096, per-emitter count clamped to
/// 1..VX_FX_MAX_PER_EMITTER). Emitters with count 0 are skipped; the list persists across frames
/// and vx_still_render calls and is consumed by vx_fx_draw. Only the CPU-side list is stored
/// here (no GPU work). Returns false on an invalid handle, count > 16 or NULL with count > 0.
bool vx_set_fx_emitters(uint64_t handle, const VxFxEmitter *emitters, uint32_t count);

/// Draws the pending FX emitters into the currently open HDR scene pass: procedural HDR
/// billboards, depth test LESS against the scene depth (depth write off), additive ONE/ONE blend,
/// drawn after opaque/translucent meshes and before vx_scene_end so bloom, DOF and the finishing
/// lens effects pick them up. Must be called between vx_scene_begin and vx_scene_end. Creates the
/// FX PSO lazily on first use; with no pending emitters it is a no-op returning true (no PSO, no
/// draw call). Returns false on a bad handle, outside a scene, or PSO creation failure.
bool vx_fx_draw(uint64_t handle, float time_seconds);

/// Frame end: starts the (empty) render pass if nothing was drawn this frame, transitions the
/// back buffer RENDER_TARGET -> PRESENT, closes the command list, executes it, signals the
/// fence, and presents (vsync or tearing). Returns the packed VX_FRAME_* result (0 if no frame
/// was open).
uint64_t vx_frame_end(uint64_t handle);

/// Begins a batched GPU upload: opens the upload command list once so subsequent
/// vx_mesh_upload / vx_texarray_create calls record copies into the same command list and
/// defer staging buffer release until vx_upload_end submits once and waits once on the fence.
/// Must be called between frames (not while a frame or another upload batch is open).
bool vx_upload_begin(uint64_t handle);

/// Ends a batched GPU upload started by vx_upload_begin: closes and executes the upload
/// command list once, waits once on the fence, and releases all deferred staging buffers.
bool vx_upload_end(uint64_t handle);

/// Uploads a static world mesh: copies `vertex_count` VxWorldVertex and `index_count` uint32
/// indices (must be non-zero, indices reference vertices) into DEFAULT-heap vertex/index
/// buffers via UPLOAD-heap staging with a fence wait. The caller's memory is copied before the
/// call returns. Must be called between frames (not while a frame is open). Returns a non-zero
/// mesh id (slot + generation) on success, 0 on failure (sets vx_last_error()).
uint64_t vx_mesh_upload(uint64_t handle, const VxWorldVertex *vertices, size_t vertex_count,
                        const uint32_t *indices, size_t index_count);

/// Destroys a mesh uploaded by vx_mesh_upload. Waits for GPU idle; must be called between
/// frames. Returns false for an invalid/stale id.
bool vx_mesh_destroy(uint64_t handle, uint64_t mesh_id);

/// Creates a Texture2DArray (DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width x height x layers) with a
/// full mip chain down to 1x1 (2x2 box filter generated on the CPU from the uploaded slices, in
/// stored sRGB-encoded space). `rgba` holds `layers` tightly packed width*height*4 slices; the
/// data is copied into a UPLOAD-heap staging buffer and copied to a DEFAULT-heap texture with a
/// fence wait. Creates an SRV in the shader-visible SRV heap. Must be called between frames.
/// Returns a non-zero texture array id on success, 0 on failure (sets vx_last_error()).
uint64_t vx_texarray_create(uint64_t handle, uint32_t width, uint32_t height, uint32_t layers,
                            const uint8_t *rgba, size_t rgba_len);

/// Destroys a texture array created by vx_texarray_create (frees its SRV slot). Waits for GPU
/// idle; must be called between frames. Returns false for an invalid/stale id.
bool vx_texarray_destroy(uint64_t handle, uint64_t tex_id);

/// Draws one 2D UI batch on top of everything drawn so far this frame (after the world/scene
/// passes, inside the same main render pass). `verts` is `vertex_count` VxUiVertex records
/// (multiple of 4, 1..VX_MAX_UI_VERTICES), copied into a per-back-buffer UPLOAD ring at that
/// ring slot's per-frame cursor and drawn in vertex order with the UI PSO (pixel coordinates,
/// premultiplied alpha blend, depth off). Several vx_ui_draw calls may be interleaved with
/// other overlay draws in one frame (up to 2 * VX_MAX_UI_VERTICES vertices per back-buffer slot;
/// each call keeps its own vertices). Any glyphs rasterized since the last draw are copied into
/// the UI atlas first. Starts the render pass if nothing was drawn yet. Call between
/// vx_frame_begin and vx_frame_end.
bool vx_ui_draw(uint64_t handle, const VxUiVertex *verts, size_t vertex_count);

/// Shapes and rasterizes `text_utf8` for the UI batch: appends 4 vertices per visible glyph to
/// `out` (capacity `cap` vertices, rounded down to quads) at top-left `(x, y)` in pixels for the
/// given em size (`size_px`) and weight (400 regular / 500 medium / 600 semibold, other values
/// snap to the nearest), in color `rgba` (same packing as VxUiVertex.rgba). Missing glyphs are
/// rasterized into the app's UI atlas (DirectWrite grayscale, Geist with Segoe UI fallback per
/// character) and uploaded at the next vx_ui_draw. Returns the number of vertices written.
uint32_t vx_text_emit(uint64_t handle, float x, float y, const char *text_utf8, float size_px,
                      uint32_t weight, uint32_t rgba, VxUiVertex *out, uint32_t cap);

/// Measures a single line of text: low 32 bits = advance width, high 32 bits = line height
/// (ascent + descent), both in 1/64 pixel units (round(width*64) | round(height*64) << 32).
/// `y` passed to vx_text_emit is the top of this line box; the baseline sits at y + ascent.
uint64_t vx_text_measure(uint64_t handle, const char *text_utf8, float size_px, uint32_t weight);

/// Length-taking variants of vx_text_emit / vx_text_measure: the text is a UTF-8 byte range of
/// `text_len` bytes (no NUL needed). Used by the Blood wrapper so measuring/shaping text needs
/// no arena copy per call.
uint32_t vx_text_emit_n(uint64_t handle, float x, float y, const char *text_utf8, size_t text_len,
                        float size_px, uint32_t weight, uint32_t rgba, VxUiVertex *out, uint32_t cap);
uint64_t vx_text_measure_n(uint64_t handle, const char *text_utf8, size_t text_len, float size_px,
                           uint32_t weight);

/// Emits one built-in icon quad (4 vertices) at top-left `(x, y)` with edge `size_px`, tinted by
/// `rgba` (same packing as VxUiVertex.rgba). `icon_id` indexes the generated Lucide icon masks
/// (gpu/native/voxel_icons.inc, 0..VX_ICON_COUNT-1); masks live in the shared UI atlas band and
/// are uploaded with the glyph atlas. No DirectWrite state is needed, so icons also work when
/// the font system fails. Returns the number of vertices written.
uint32_t vx_icon_emit(uint64_t handle, float x, float y, float size_px, uint32_t icon_id,
                      uint32_t rgba, VxUiVertex *out, uint32_t cap);

/// Uploads the live 2D UI image: `rgba` is `w * h * 4` tightly packed RGBA8 bytes (top-down,
/// straight alpha) whose raw bytes are display-sRGB colours (an R8G8B8A8_UNORM texture, NOT an
/// _SRGB format: ui_image.hlsl decodes the bytes to linear before writing the sRGB overlay
/// target, so the bitmap's bytes land on screen unchanged at opacity 1 / alpha 1). `w`/`h` must
/// be 1..VX_UI_IMAGE_MAX_EDGE (2048). Replaces the previous image (releases its texture) and
/// rebinds SRV heap slot 79 (VX_SRV_UI_IMAGE_SLOT). Must be called between frames: rejected
/// while a frame is open, while an upload batch (vx_upload_begin) is open, or while
/// vx_still_render is running. Blocks on a fence. Returns false and sets vx_last_error() on bad
/// input or allocation failure (the previous image stays bound on failure).
bool vx_set_ui_image(uint64_t handle, const uint8_t *rgba, size_t rgba_len, uint32_t w, uint32_t h);

/// Draws the live UI image as one textured quad in pixel coordinates: top-left `(x, y)`, size
/// `w` x `h` (physical pixels, origin top-left, +y down, clipped naturally by the viewport).
/// `w <= 0`, `h <= 0` or a non-finite rect is a no-op returning true; `opacity` is clamped 0..1
/// (0 or less draws nothing). Samples the full texture (uv 0..1) with a linear clamp sampler and
/// premultiplied-alpha blend (ONE / INV_SRC_ALPHA), depth off, on the overlay pass on top of
/// everything drawn so far this frame. Must be called inside a frame between vx_frame_begin and
/// vx_frame_end (not during vx_still_render); if a scene is still open it is finished first (the
/// post chain runs), then the quad is recorded immediately. Multiple calls draw in call order and
/// interleave freely with vx_ui_draw (each call rebinds its PSO/root state). Until an image is
/// uploaded the 1x1 transparent dummy is sampled (no visible change); a missing UI-image pipeline
/// or texture is a silent no-op returning true. Returns false on an invalid handle or outside a
/// frame (no frame open).
bool vx_ui_image_draw(uint64_t handle, float x, float y, float w, float h, float opacity);

/// Relative mouse mode for drag-look: when `on` is true the cursor is hidden, captured and
/// clipped/recentered to the client area; mouse movement then accumulates relative deltas
/// (read + reset with vx_mouse_delta) instead of absolute VX_EV_MOUSE_MOVE events. When `on` is
/// false capture/clip are released and the cursor is shown again. Focus loss releases capture.
bool vx_set_mouse_capture(uint64_t handle, bool on);

/// Reads and clears the relative mouse delta accumulated since the last call (pixels; +x right,
/// +y down). Returns false for an invalid handle or NULL out. Safe to call without capture (zeros).
bool vx_mouse_delta(uint64_t handle, float *out_dx_dy);

/// Renders ONE complete offscreen frame at `width x height` and copies it to `out_rgba` as
/// tightly packed RGBA8 rows, top-to-bottom (`width * height * 4` bytes; the destination must
/// have room for that many bytes). Runs the exact live pass chain synchronously on temporary
/// offscreen targets sized to `width x height` (live swapchain/scene targets are untouched):
///   1. depth-only sun shadow pass for `opaque` meshes (light_view_proj from `params`);
///   2. HDR scene pass: sky + `opaque` meshes (vx_draw_mesh) on a temporary RGBA16F scene target
///      + D32_FLOAT depth (uploaded texture array `tex_id`, meshes, and shadow map are reused);
///   3. translucent pass: `translucent` meshes sorted back-to-front by the shim (world-space
///      mesh-center distance to `params->camera_pos`) and drawn with the water/glass PSO;
///   3b. FX emitter pass: the pending vx_set_fx_emitters list drawn by vx_fx_draw at
///      `params->time_seconds` (HDR additive particles, depth tested; skipped when empty and by
///      the DXR path-traced branch);
///   4. the same post chain as the live frame (bloom 1/2 + 1/4, ACES, grade, vignette) onto a
///      temporary B8G8R8A8_UNORM_SRGB target;
///   5. optional overlay `overlay` (atlas-sampled UI vertices: frame guide, glyphs) and optional
///      logo image: `image_rgba` (width x height RGBA8, straight alpha, top-down, uploaded into a
///      temporary sRGB texture) drawn as the `image_quads` vertices (full 0..1 UV, same UI PSO);
///   6. readback through a staging buffer after waiting for the GPU fence; BGRA8 rows are
///      swizzled to RGBA8 (alpha copied) into `out_rgba`.
/// `width`/`height` must be 1..VX_STILL_MAX_EDGE (non-multiple-of-4 widths are fine; readback rows
/// are 256-byte aligned internally). `params` must carry a view_proj authored for the target
/// aspect (the shim uses it as-is; the post vignette uses width/height aspect). `overlay` /
/// `image_quads` may be NULL/0 (non-zero counts must be multiples of 4 and <=
/// VX_MAX_UI_VERTICES); `opaque` / `translucent` may be NULL/0. `image_*` are only read when
/// `image_quad_count > 0` (`image_rgba_len == image_w * image_h * 4`, each side 1..16384).
/// Must be called between frames (not while a swapchain frame is open). Blocks until the GPU has
/// finished and the pixels have been copied out; live targets, descriptors and stats are
/// restored before returning. Returns the byte count written (`width * height * 4`), or 0 on
/// failure (sets vx_last_error()). Sets VX_STATS_FLAG_STILL after the first success and logs a
/// one-line timing summary under VX_LOG=1.
uint64_t vx_still_render(uint64_t handle, uint64_t tex_id, uint32_t width, uint32_t height,
                         const VxSceneParams *params, const VxStillDraw *opaque, size_t opaque_count,
                         const VxStillDraw *translucent, size_t translucent_count,
                         const VxUiVertex *overlay, size_t overlay_count,
                         const VxUiVertex *image_quads, size_t image_quad_count, uint32_t image_w,
                         uint32_t image_h, const uint8_t *image_rgba, size_t image_rgba_len,
                         uint8_t *out_rgba, size_t out_capacity);

/// Opens a folder (or any path) in the Windows shell (ShellExecuteW "open"). `path_utf8` is
/// UTF-8 NUL-terminated. Returns true when the shell accepted the request.
bool vx_open_folder(const char *path_utf8);
bool vx_relaunch_self(void);

/// Modal world-folder picker: IFileOpenDialog with FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
/// FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR, owned by the app window for `handle` (0 = no owner).
/// `title_utf8` is the dialog title (UTF-8 NUL-terminated). On OK writes the picked folder's
/// filesystem path to `out_utf8` as UTF-8 (NUL-terminated, truncated on a code-point boundary to
/// `out_cap`). Returns false on cancel/error. Blocks the calling (UI) thread while open.
/// Test hook: when the env var VOXEL_TEST_WORLD_PICK is set to a non-empty path, that path is
/// returned as if picked (no dialog is shown; used by scripted UI tests).
bool vx_open_folder_dialog(uint64_t handle, const char *title_utf8, char *out_utf8, size_t out_cap);

/// Modal image/file picker: IFileOpenDialog with FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM |
/// FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR, owned by the app window for `handle` (0 = no owner).
/// `title_utf8` is the dialog title (UTF-8 NUL-terminated). `filter_utf8` is a UTF-8 NUL-terminated
/// filter spec: either a single Win32 wildcard list such as "*.png;*.jpg;*.jpeg;*.webp;*.bmp"
/// (shown as "Images" plus an "All files (*.*)" fallback) or newline-separated groups of the form
/// "Label|pattern1;pattern2" (up to 8 groups). On OK writes the picked file's filesystem path to
/// `out_utf8` as UTF-8 (NUL-terminated, truncated on a code-point boundary to `out_cap`). Returns
/// false on cancel/error. Blocks the calling (UI) thread while open. Test hook: when the env var
/// VOXEL_TEST_FILE_PICK is set to a non-empty path, that path is returned as if picked (no dialog
/// is shown; used by scripted UI tests).
bool vx_open_file_dialog(uint64_t handle, const char *title_utf8, const char *filter_utf8,
                         char *out_utf8, size_t out_cap);

/// Windows app theme (HKCU\...\Themes\Personalize\AppsUseLightTheme): 1 = light, 0 = dark,
/// -1 = value missing/unreadable.
int32_t vx_system_light_theme(void);

/// Polls the first path dropped on the window (WM_DROPFILES) since the last call: writes the
/// UTF-8 path into `out_utf8` (NUL-terminated, safely truncated) and clears the pending drop.
/// Returns false when nothing was dropped.
bool vx_take_dropped_path(uint64_t handle, char *out_utf8, size_t out_cap);

/// Copies PNG file bytes to the Windows clipboard under the registered "PNG" format (pasted as an
/// image by browsers, Word, Slack, Discord, etc.). `bytes`/`len` must be a complete PNG file.
/// Returns false on invalid input or when the clipboard cannot be opened/allocated.
bool vx_clipboard_copy_png(const uint8_t *bytes, size_t len);

/// Registers a runtime-compiled custom effect card (`.vxshader`, ps_6_0 DXIL with entry `main`,
/// compiled by dxc at app level) into PSO slot `slot` (0..VX_MAX_CUSTOM_STYLES-1 = 15). Creates
/// the shared custom root signature lazily (root constants b0 = 24 dwords: g_res, g_time_amt,
/// g_p0 (params 0..3), g_p1 (reserved), g_col (ink rgb + custom flag), g_extra; t0 SRV table =
/// the graded LDR intermediate; static linear clamp sampler s0) and a PSO with RTV format
/// B8G8R8A8_UNORM writing the styled LDR target's UNORM view (RTV heap slot 12). Re-registering
/// a slot replaces its PSO (old PSO released). Returns false and sets vx_last_error() on an
/// invalid handle/slot, empty/non-DXBC bytecode, or PSO creation failure (the slot is cleared).
bool vx_style_register_custom(uint64_t handle, uint32_t slot, const uint8_t *dxil, size_t dxil_len);

/// Releases every registered custom effect-card PSO (and the custom root signature). The live
/// post chain then treats any active custom slot as inactive (falls back to no style pass).
bool vx_style_clear_custom(uint64_t handle);

/// Uploads a 3D colour LUT as an N x N*N R8G8B8A8_UNORM strip (`rgba` = N*N*N*4 bytes in .cube
/// order: index = r + g*N + b*N*N with r varying fastest, i.e. row = b*N + g, column = r; each
/// texel is the display-referred RGB 0..255 output value). `size` = N, 2..64. Replaces the
/// previous LUT and rebinds SRV heap slot 77 (post root signature t5). Must be called between
/// frames (blocks on a fence). The LUT stays bound until replaced or vx_clear_lut; the
/// composite samples it only when SceneParams.lut_strength > 0.0005. Returns false and sets
/// vx_last_error() on bad input/allocation failure (the previous LUT stays bound on failure).
bool vx_set_lut(uint64_t handle, const uint8_t *rgba, size_t rgba_len, uint32_t size);

/// Restores the 1x1 dummy LUT at SRV slot 77 (a 1x1 identity/white texel; the composite ignores
/// LUTs smaller than 2 texels, so lut_strength becomes a no-op).
bool vx_clear_lut(uint64_t handle);

/// Uploads a user overlay image (straight RGBA8, top-down, `w` x `h`, each side 1..16384) as an
/// R8G8B8A8_UNORM texture whose raw bytes are treated as display sRGB (the composite decodes them
/// with srgb_to_linear, blends in display-linear space and lets the sRGB RTV encode once). Binds
/// SRV heap slot 78 (post root signature t6; VX_SRV_OVERLAY_SLOT). Replaces the previous overlay
/// image; must be called between frames (blocks on a fence). The texture stays bound until
/// replaced or vx_clear_overlay_image; composite_ps samples it only when SceneParams.overlay_enabled
/// > 0.5 and overlay_opacity > 0.0005. Returns false and sets vx_last_error() on bad input or
/// allocation failure (the previous image stays bound on failure).
bool vx_set_overlay_image(uint64_t handle, const uint8_t *rgba, size_t rgba_len, uint32_t w, uint32_t h);

/// Restores the 1x1 fully transparent dummy overlay image at SRV slot 78 (a no-op in the
/// composite because the overlay blend is weighted by source alpha).
bool vx_clear_overlay_image(uint64_t handle);

/// Copies the current statistics into `out`. Returns false for an invalid handle or NULL out.
bool vx_stats(uint64_t handle, VxStats *out);

/// Waits for GPU idle, destroys the window and releases every resource. Safe with 0 or an
/// already-destroyed handle.
void vx_app_destroy(uint64_t handle);

/// Last error message (UTF-8, NUL-terminated; empty string when none). Never NULL.
const char *vx_last_error(void);

// Background GitHub Releases updater (vx_update.c; WinHTTP + CNG SHA-256 verification).
#define VX_UPDATE_IDLE        0u
#define VX_UPDATE_CHECKING    1u
#define VX_UPDATE_UP_TO_DATE  2u
#define VX_UPDATE_AVAILABLE   3u
#define VX_UPDATE_DOWNLOADING 4u
#define VX_UPDATE_READY       5u
#define VX_UPDATE_ERROR       6u

/// Starts a background check against GitHub Releases (`owner/repo`). When `silent_errors` is true,
/// offline/404 failures return to VX_UPDATE_IDLE instead of VX_UPDATE_ERROR.
bool vx_update_check(const char *repo_utf8, const char *current_ver_utf8, bool silent_errors);

/// Downloads the available installer + SHA256SUMS.txt on a background thread, verifies SHA-256,
/// and launches the silent Inno Setup installer (transitions to VX_UPDATE_READY so the app exits).
bool vx_update_install(void);

/// Polls current updater state (VX_UPDATE_*), latest version string, error message, and download %.
uint32_t vx_update_poll(char *ver_out, size_t ver_cap, char *err_out, size_t err_cap, uint32_t *progress_out);

#ifdef __cplusplus
}
#endif
