// Shared definitions between gpu/native/vx_win32.c (window + event pump) and
// gpu/native/vx_gpu.c (DXGI/D3D12). Not part of the public ABI.
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif

#include "vx_gpu.h"

#include <windows.h>
#include <shellapi.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define VX_MAX_PENDING_EVENTS 256u
#define VX_MAX_APPS 8u
#define VX_SWAPCHAIN_BUFFERS 3u
// Per-back-buffer UI vertex slot capacity: room for the main UI batch plus secondary batches in
// the same frame (e.g. Studio World minimap overlay after ui_image_draw), each draw capped at
// VX_MAX_UI_VERTICES. Batches accumulate at a per-frame cursor instead of overwriting offset 0.
#define VX_UI_SLOT_VERTICES (VX_MAX_UI_VERTICES * 2u)
#define VX_NAME_CAP 128u
#define VX_ERROR_CAP 512u
#define VX_SRV_HEAP_CAP 80u        // 0 shadow, 1..64 tex arrays, 65 UI, 66..72 HDR/post, 73 still image, 74 god rays, 75 LDR (FXAA/style src), 76 styled LDR (FXAA src), 77 LUT strip, 78 overlay image, 79 live UI image
#define VX_SRV_SHADOW_SLOT 0u      // fixed SRV slot of the sun shadow map
#define VX_SRV_TEXARRAY_BASE 1u    // texture array table slot i -> SRV slot 1 + i
#define VX_SRV_UI_SLOT 65u         // fixed SRV slot of the 2D UI glyph/fill atlas
#define VX_SRV_SCENE_COPY_SLOT 66u // RGBA16F copy of the opaque scene (water/glass refraction)
#define VX_SRV_SCENE_DEPTH_SLOT 67u // R32_FLOAT view of the scene D32_FLOAT depth buffer
#define VX_SRV_HDR_SCENE_SLOT 68u  // RGBA16F linear HDR scene target (post bright/composite)
#define VX_SRV_BLOOM_HALF_A_SLOT 69u
#define VX_SRV_BLOOM_HALF_B_SLOT 70u
#define VX_SRV_BLOOM_QUARTER_A_SLOT 71u
#define VX_SRV_BLOOM_QUARTER_B_SLOT 72u
#define VX_SRV_STILL_IMAGE_SLOT 73u // still logo image bound to the UI PSO while drawing image quads
#define VX_SRV_GODRAY_SLOT 74u     // quarter-res R11G11B10F god-ray target (post composite t4)
#define VX_SRV_LDR_COLOR_SLOT 75u  // B8G8R8A8_UNORM LDR intermediate (sRGB bytes, FXAA/style t0)
#define VX_SRV_LDR_STYLED_SLOT 76u // B8G8R8A8_UNORM post-style LDR target (sRGB bytes, FXAA t0 when styled)
#define VX_SRV_LUT_SLOT 77u        // 3D LUT strip (N x N*N R8G8B8A8_UNORM, post composite t5; 1x1 dummy until vx_set_lut)
#define VX_SRV_OVERLAY_SLOT 78u    // user overlay image (RGBA8 UNORM, raw sRGB bytes, post composite t6; 1x1
                                   // transparent dummy until vx_set_overlay_image)
#define VX_SRV_UI_IMAGE_SLOT 79u   // live 2D UI image (RGBA8 UNORM, raw display bytes, ui_image PSO t0; 1x1
                                   // transparent dummy until vx_set_ui_image)
// RTV heap: slots 0..2 = swapchain back buffers, 3 = HDR scene, 4..7 = bloom ping-pong targets,
// 8 = temporary offscreen still output target (B8G8R8A8_UNORM_SRGB, used while still_active),
// 9 = quarter-res god-ray target (RGBA16F), 10 = LDR intermediate (B8G8R8A8_UNORM_SRGB view of
// the B8G8R8A8_UNORM resource; composite writes it, style_ps/fxaa_ps read slot 75), 11 = styled
// LDR target (B8G8R8A8_UNORM_SRGB view; built-in style_ps writes it, fxaa_ps reads slot 76),
// 12 = styled LDR target raw UNORM view (custom .vxshader cards write sRGB-encoded bytes here
// with their own UNORM PSO; fxaa_ps then reads slot 76 identically).
#define VX_RTV_HDR_SLOT 3u
#define VX_RTV_BLOOM_HALF_A_SLOT 4u
#define VX_RTV_BLOOM_HALF_B_SLOT 5u
#define VX_RTV_BLOOM_QUARTER_A_SLOT 6u
#define VX_RTV_BLOOM_QUARTER_B_SLOT 7u
#define VX_RTV_STILL_SLOT 8u
#define VX_RTV_GODRAY_SLOT 9u
#define VX_RTV_LDR_SLOT 10u
#define VX_RTV_LDR_STYLED_SLOT 11u
#define VX_RTV_LDR_STYLED_UNORM_SLOT 12u
#define VX_MAX_CUSTOM_STYLES 16u   // custom .vxshader card PSO slots (SceneParams.style_custom_slot = slot + 1)
#define VX_UI_ATLAS_BYTES ((size_t)VX_UI_ATLAS_DIM * (size_t)VX_UI_ATLAS_DIM)
#define VX_UI_VERTEX_BYTES 20u     // sizeof(VxUiVertex), asserted in vx_gpu.c
#define VX_WORLD_CAMERA_DWORDS 20u // view_proj[16] + camera xyz + reserve
#define VX_WORLD_MODEL_DWORDS 20u  // model[16] + tint RGBA
#define VX_SHADOW_LIGHT_DWORDS 16u // light_view_proj[16]
#define VX_SHADOW_MODEL_DWORDS 16u // model[16]
#define VX_POST_CONST_DWORDS 12u   // p0 (threshold/intensity/sat/contrast), p1 (warm/vig/aspect/exp), p2 (dir, texel)
#define VX_SCENE_CB_BYTES 768u     // per-frame SceneConstants slot (one per back buffer, 256-aligned; struct is 688 B)
#define VX_SCENE_CB_SLOTS VX_SWAPCHAIN_BUFFERS
#define VX_LIGHT_CB_BYTES 2048u    // per-frame local light buffer: 64 x VxLight (32 B each)
#define VX_LIGHT_CB_SLOTS VX_SWAPCHAIN_BUFFERS
#define VX_FX_CONST_DWORDS 52u     // fx PSO b0 root constants: emitter + camera basis + view_proj
#define VX_PT_CB_BYTES 512u        // per-sample path-trace constant slot (VxPtGpu is 352 B, 256-aligned)
#define VX_PT_CB_SLOTS 512u        // == VX_PT_MAX_SAMPLES
#define VX_PT_HEAP_SLOTS 2u        // PT descriptor heap: 0 = texture array SRV (t3), 1 = TLAS SRV (t4)
#define VX_PT_SUN_CONE_RAD 0.014f  // sun angular half-angle (rad) for soft penumbra shadows

typedef struct VxPendingEvents {
    VxEvent items[VX_MAX_PENDING_EVENTS];
    uint32_t head;
    uint32_t count;
} VxPendingEvents;

// Shared suballocated GPU arena block (DEFAULT heap) used by batched uploads. Defined in
// vx_gpu.c; meshes reference blocks via vb_owner/ib_owner with per-block refcounts.
typedef struct VxUploadArena VxUploadArena;
typedef struct VxStagingBlock VxStagingBlock;

// One uploaded mesh: DEFAULT-heap vertex/index buffers (standalone) or 256-byte-aligned ranges
// inside shared upload arenas (vb_owner/ib_owner non-NULL, refcounted per arena block). Buffers
// are permanently in the VB/IB states; vb_off/ib_off are byte offsets within vb/ib.
typedef struct VxMesh {
    ID3D12Resource *vb;
    ID3D12Resource *ib;
    uint64_t vb_off;
    uint64_t ib_off;
    VxUploadArena *vb_owner;
    VxUploadArena *ib_owner;
    bool ib_shared;  // ib points at a->world_quad_ib (never released per mesh)
    uint32_t vertex_count;
    uint32_t index_count;
    uint16_t gen;
    bool alive;
    bool pt_opaque;  // no vertex carries cutout/translucent flags: DXR BLAS may use OPAQUE flag
    float center[3]; // local-space center of the vertex AABB (translucent still sort)
} VxMesh;

// Per-frame scene constants uploaded to the mapped constant-buffer slot for the current back
// buffer; read as WorldScene (b2) by world.hlsl / WaterScene (b2) by water.hlsl, SkyScene (b0)
// by sky.hlsl and PostScene (b1) by post.hlsl. Exactly 720 bytes, every field float4-aligned
// (must match the HLSL cbuffer layouts byte-for-byte; VX_SCENE_CB_BYTES = 768 pads each slot to
// a 256-byte multiple for root CBVs).
typedef struct VxSceneGpu {
    float light_view_proj[16]; // 0    column-major world -> light clip
    float inv_view_proj[16];   // 64   column-major inverse of camera view_proj (sky/water rays)
    float camera_pos[4];       // 128  xyz = eye
    float sun_dir[4];          // 144  xyz = unit vector toward the sun
    float sun_color[4];        // 160  rgb = linear sun radiance
    float sky_zenith[4];       // 176  rgb = linear zenith radiance
    float sky_horizon[4];      // 192  rgb = linear horizon radiance
    float ground_color[4];     // 208  rgb = linear ground bounce
    float fog[4];              // 224  rgb = linear fog color, w = fog start
    float params[4];           // 240  x exposure, y ambient, z shadow_strength, w fog end
    float post[4];             // 256  x bloom_threshold, y bloom_intensity, z saturation, w contrast
    float post2[4];            // 272  x warmth, y vignette, z cloud_cover, w cloud_speed
    float moon[4];             // 288  xyz = unit vector toward the moon, w = moon_intensity
    float sky_extra[4];        // 304  x stars, y time_seconds, z screen_w, w screen_h
    float backdrop_a[4];       // 320  rgb = backdrop colour A (linear HDR)
    float backdrop_b[4];       // 336  rgb = backdrop colour B (linear HDR)
    float mist_color[4];       // 352  rgb = mist colour (linear HDR), w = mist density
    float mist[4];             // 368  x mist_base_y, y mist_falloff, z backdrop_kind, w reserved
    float filters[4];          // 384  x mono, y lift, z gamma, w halation
    float tint[4];             // 400  rgb = tint multiplier, w = grain
    float dof[4];              // 416  x dof_enabled, y dof_focus, z dof_aperture, w dof_max_blur
    float tilt[4];             // 432  x tilt_shift, yzw reserved
    float extra[4];            // 448  x emissive_gain, y leaf_translucency, z godray_intensity, w godray_decay
    float light_info[4];       // 464  x active local light count (0..64), yzw reserved
    float water[4];            // 480  x micro_pbr, y water_wave, z water_reflection, w caustics
    float water2[4];           // 496  x foam, y water_level, z fxaa, w reserved
    float clouds[4];           // 512  x cloud_altitude, y cloud_thickness, z particle_kind, w particle_amount
    float particles[4];        // 528  x particle_size, y particle_speed, z particle_bokeh, w reserved
    float lens_sun[4];         // 544  x sun_uv.x, y sun_uv.y, z sun_visible, w screen_aspect (flare)
    float fx[4];               // 560  x lens_flare (0..1.5), y leak (0..1.5), z leak_phase (0..1), w star_filter (0..1.5)
    float pt[4];               // 576  x pt_samples, y pt_bounces, z path_traced flag (1 = DXR ran), w reserved
    float style[4];            // 592  x style_kind (0..8), y style_amount (0..1), z style_param (0..1), w style_param2 (0..1)
    float style_rgb[4];        // 608  rgb = outline/tint ink colour (display sRGB 0..1), w custom-shader flag
    float style2[4];           // 624  x style_param3, y style_param4, z custom slot+1 (0 = none), w lut_strength (0..1)
    float grade2[4];           // 640  x split_strength (0..1), y split_balance (0.05..0.95), z sharpen (0..1), w clarity (0..1)
    float split_sh[4];         // 656  rgb = shadow tint colour (0.5 neutral), w reserved
    float split_hi[4];         // 672  rgb = highlight tint colour (0.5 neutral), w reserved
    float overlay[4];          // 688  x overlay image opacity 0..1, y blend 0 normal / 1 screen / 2 add /
                               //      3 multiply / 4 overlay / 5 soft light, z fit 0 fit / 1 fill / 2 stretch,
                               //      w enabled (1 = sample t_overlay)
    float lens_dirt[4];        // 704  x lens dirt strength 0..1.2 (0 = off), y overlay source aspect (w/h),
                               //      z/w reserved
} VxSceneGpu;                  // 720 bytes (fits the 768-byte CB slot)

// Path-tracer per-batch constants (352 bytes, every field 16-byte aligned). Mirrors cbuffer
// PtScene in gpu/shaders/pathtrace.hlsl byte-for-byte. A fresh slot is written for each batch
// DispatchRays (pt_cb ring of VX_PT_CB_SLOTS x VX_PT_CB_BYTES mapped UPLOAD memory):
// pt[3] = batch base sample index, sky_extra[3] = samples per batch (1..16).
typedef struct VxPtGpu {
    float inv_view_proj[16]; // 0    column-major inverse camera view-proj
    float camera_pos[4];     // 64   xyz = eye
    float sun_dir[4];        // 80   xyz = unit vector toward the sun
    float sun_color[4];      // 96
    float sky_zenith[4];     // 112
    float sky_horizon[4];    // 128
    float ground_color[4];   // 144
    float fog[4];            // 160  rgb = fog colour, w = fog start
    float fog2[4];           // 176  x = fog end, yzw reserved
    float mist_color[4];     // 192  rgb = mist colour, w = mist density
    float mist[4];           // 208  x = mist base Y, y = mist falloff, z = backdrop kind, w = ortho flag
    float moon[4];           // 224  xyz = moon dir, w = moon intensity
    float sky_extra[4];      // 240  x = stars, y = time seconds, z = aspect, w = samples per batch
    float backdrop_a[4];     // 256
    float backdrop_b[4];     // 272
    float extra[4];          // 288  x = emissive_gain, y = leaf_translucency, z = ambient_strength, w = water_level
    float pt[4];             // 304  x = width, y = height, z = pt_bounces, w = batch base sample index
    float pt2[4];            // 320  x = active light count, y = sun cone cos, z = water_wave, w = cloud_cover
    float clouds[4];         // 336  x = cloud_altitude, y = cloud_thickness, z = cloud_speed, w = pt_denoise flag
} VxPtGpu;                   // 352 bytes

// One per-instance record read by the hit shaders (structured buffer, 64 B). The unified
// vertex/index caches hold every live mesh concatenated (256-byte aligned per mesh); indices stay
// local to their mesh and are offset by vertex_offset in the hit shader.
typedef struct VxPtMeshRecord {
    uint32_t index_offset;  // offset into the unified index buffer (uint32 units)
    uint32_t vertex_offset; // offset into the unified vertex buffer (VxWorldVertex units)
    uint32_t tri_count;
    uint32_t pad;
    float r0[4];            // model matrix row 0 (world = r0*x + r1*y + r2*z + r0.w)
    float r1[4];            // row 1
    float r2[4];            // row 2
} VxPtMeshRecord;           // 64 bytes

// Persistent DXR path-trace targets cached across same-size stills in VxApp (released on
// resolution change, mesh revision change for the AS buffers, and app/pipeline release).
// States are tracked explicitly so cached buffers can be reused in any still/denoise order.
typedef struct VxPtTargets {
    uint32_t w;
    uint32_t h;
    bool has_dn;                  // guide0/guide1/dn_a/dn_b allocated
    uint64_t mesh_rev;            // mesh revision the AS buffers (tlas/scratch/instances/records) belong to
    ID3D12Resource *acc;          // RGBA32F accumulation (W*H float4, UAV)
    ID3D12Resource *guide0;       // RGBA32F denoiser guides: world normal xyz + hit distance (W*H)
    ID3D12Resource *guide1;       // RGBA32F denoiser guides: linear albedo rgb + coverage (W*H)
    ID3D12Resource *dn_a;         // RGBA32F denoise ping-pong A
    ID3D12Resource *dn_b;         // RGBA32F denoise ping-pong B
    D3D12_RESOURCE_STATES acc_state;
    D3D12_RESOURCE_STATES guide0_state;
    D3D12_RESOURCE_STATES guide1_state;
    D3D12_RESOURCE_STATES dna_state;
    D3D12_RESOURCE_STATES dnb_state;
    ID3D12Resource *tlas;         // DEFAULT top-level acceleration structure
    ID3D12Resource *scratch;      // DEFAULT scratch for BLAS + TLAS builds
    ID3D12Resource *instances;    // UPLOAD TLAS instance descs
    ID3D12Resource *records;      // UPLOAD one VxPtMeshRecord per draw
    uint64_t tlas_cap;
    uint64_t scratch_cap;
    uint64_t inst_cap;
    uint64_t rec_cap;
} VxPtTargets;

// One uploaded Texture2DArray: DEFAULT-heap sRGB texture with a full mip chain, SRV in slot
// `srv_slot` of the app's shader-visible SRV heap.
typedef struct VxTexArray {
    ID3D12Resource *res;
    uint32_t srv_slot;
    uint32_t width;
    uint32_t height;
    uint32_t layers;
    uint32_t mips;
    uint32_t gen;
    bool alive;
} VxTexArray;

// DirectWrite text engine (vx_text.c): per-app glyph atlas cache + faces, writing glyph
// coverage into the app's mapped UI atlas upload buffer. Opaque to the other translation units.
typedef struct VxText VxText;

// One live app: Win32 window state + event queue (owned by vx_win32.c semantics) and the
// D3D12 device, swapchain and frame state (owned by vx_gpu.c).
typedef struct VxApp {
    // --- Window / events (vx_win32.c) ---
    HWND hwnd;
    uint32_t client_w;
    uint32_t client_h;
    bool quit_requested;
    bool window_destroyed;
    VxPendingEvents events;
    // Relative mouse mode (RMB drag-look): cursor hidden/clipped/recentered, deltas accumulated.
    bool mouse_captured;
    int32_t cap_cx;
    int32_t cap_cy;
    float cap_dx;
    float cap_dy;
    // Drag & drop (WM_DROPFILES): first dropped path (UTF-8), polled by vx_take_dropped_path.
    char drop_path[1024];
    bool drop_pending;
    // Pending UTF-16 high surrogate from WM_CHAR (0 = none) so a surrogate pair is combined
    // into one UTF-32 VX_EV_CHAR code point.
    uint32_t char_pending;

    // --- Device / swapchain (vx_gpu.c) ---
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    IDXGISwapChain3 *swapchain;
    ID3D12DescriptorHeap *rtv_heap;
    uint32_t rtv_inc;
    ID3D12Resource *sc_bufs[VX_SWAPCHAIN_BUFFERS];
    uint32_t buffer_count;
    ID3D12CommandAllocator *allocs[VX_SWAPCHAIN_BUFFERS];
    ID3D12GraphicsCommandList *cmd;
    ID3D12Fence *fence;
    HANDLE fence_event;
    HANDLE frame_waitable; // frame-latency waitable handle; closed in release_app
    uint64_t fence_values[VX_SWAPCHAIN_BUFFERS];
    uint64_t fence_next;
    uint32_t frame_count;
    uint32_t width;
    uint32_t height;
    uint32_t swapchain_flags;
    bool allow_tearing;
    bool tearing_present;
    bool vsync;

    // --- Scene depth (D32_FLOAT, recreated with the swapchain size; DSV slots 0 writable + 2
    //     read-only, SRV slot 67) and HDR scene targets (RGBA16F, recreated with the swapchain) ---
    ID3D12Resource *scene_depth;
    ID3D12Resource *hdr_scene;   // linear HDR scene color (SRV slot 68), PSR after post
    ID3D12Resource *scene_copy;  // opaque scene copy for refraction (SRV slot 66)
    ID3D12Resource *ldr_color;   // B8G8R8A8_UNORM LDR intermediate: composite RTV 10, FXAA/style SRV 75
    ID3D12Resource *ldr_styled;  // B8G8R8A8_UNORM post-style LDR target: style RTV 11, custom RTV 12, FXAA SRV 76
    ID3D12Resource *lut_tex;     // N x N*N R8G8B8A8_UNORM 3D LUT strip (SRV 77; 1x1 dummy until vx_set_lut)
    ID3D12Resource *overlay_tex; // W x H R8G8B8A8_UNORM user overlay image (SRV 78; 1x1 transparent dummy until
                                 // vx_set_overlay_image)
    ID3D12Resource *ui_image_tex; // W x H R8G8B8A8_UNORM live 2D UI image (SRV 79; 1x1 transparent dummy until
                                  // vx_set_ui_image)
    uint32_t ui_image_w;
    uint32_t ui_image_h;
    ID3D12Resource *bloom_half[2];
    ID3D12Resource *bloom_quarter[2];
    ID3D12Resource *godray_target; // quarter-res R11G11B10F god-ray target (RTV 9, SRV 74)
    uint32_t bloom_half_w;
    uint32_t bloom_half_h;
    uint32_t bloom_quarter_w;
    uint32_t bloom_quarter_h;
    bool hdr_is_psr; // hdr_scene currently in PIXEL_SHADER_RESOURCE (else RENDER_TARGET)
    ID3D12DescriptorHeap *dsv_heap;

    // --- First-light pipeline ---
    ID3D12RootSignature *root_sig;
    ID3D12PipelineState *pso;
    bool has_gradient;

    // --- World pipeline (camera/model root constants, scene CBV, SRV tables, 2 static samplers) ---
    ID3D12RootSignature *world_root_sig;
    ID3D12PipelineState *world_pso;       // opaque + cutout: blend off, depth write on (HDR RTV)
    ID3D12PipelineState *world_blend_pso; // translucent fallback: alpha blend, depth write off
    bool has_world;
    bool has_world_blend;

    // --- Water/glass translucent pipeline (own root sig: + scene_copy t2 + scene_depth t3) ---
    ID3D12RootSignature *water_root_sig;
    ID3D12PipelineState *water_pso;
    bool has_water;

    // --- 3D FX emitter particles (own root sig: b0 root constants 52 dwords, single PSO: RGBA16F
    //     HDR target, D32 test LESS / write off, additive ONE/ONE; created lazily by vx_fx_draw) ---
    ID3D12RootSignature *fx_root_sig;
    ID3D12PipelineState *fx_pso;
    bool has_fx;
    bool fx_tried;

    // --- HDR post chain (fullscreen passes: bright -> blur -> down -> composite -> sRGB RTV) ---
    ID3D12RootSignature *post_root_sig;
    ID3D12PipelineState *post_bright_pso;    // R11G11B10F bloom target
    ID3D12PipelineState *post_down_pso;      // R11G11B10F bloom target
    ID3D12PipelineState *post_blur_pso;      // R11G11B10F bloom target
    ID3D12PipelineState *post_godray_pso;    // quarter-res R11G11B10F god-ray target
    ID3D12PipelineState *post_composite_pso; // LDR intermediate (or sRGB target when FXAA off)
    ID3D12PipelineState *post_fxaa_pso;      // LDR intermediate SRV -> sRGB target (swapchain/still)
    ID3D12PipelineState *post_style_pso;     // stylised effect card: LDR intermediate SRV -> sRGB target
    // Custom .vxshader effect cards: own root signature (root constants b0 = 24 dwords, t0 SRV
    // table, static linear clamp sampler s0) + one PSO per slot (RTV format B8G8R8A8_UNORM, the
    // UNORM view of ldr_styled in RTV slot 12). Root sig created lazily by vx_style_register_custom.
    ID3D12RootSignature *custom_root_sig;
    ID3D12PipelineState *custom_pso[VX_MAX_CUSTOM_STYLES];
    bool has_post;
    bool has_bloom;

    // --- Sky pipeline (fullscreen triangle, root CBV b0, depth off/write off) ---
    ID3D12RootSignature *sky_root_sig;
    ID3D12PipelineState *sky_pso;
    bool has_sky;

    // --- Shadow pass (fixed 2048x2048 D32_FLOAT map, own DSV slot 1 + SRV slot 0) ---
    ID3D12Resource *shadow_map;
    ID3D12RootSignature *shadow_root_sig;
    ID3D12PipelineState *shadow_pso;
    bool has_shadow;
    bool shadow_in_psr; // map currently in PIXEL_SHADER_RESOURCE (else DEPTH_WRITE)
    // Static shadow-map cache: valid while mesh_revision and the light view-proj are unchanged.
    bool shadow_cache_valid;
    uint64_t shadow_cache_rev;
    float shadow_cache_vp[16];
    float shadow_pending_vp[16];

    // --- Per-frame scene constants: mapped UPLOAD buffer, VX_SCENE_CB_SLOTS x 512 B ---
    ID3D12Resource *scene_cb;
    uint8_t *scene_cb_mapped;

    // --- World-space local lights: CPU-side pending list (persists across frames/stills) +
    //     per-back-buffer mapped UPLOAD light buffer (VX_LIGHT_CB_SLOTS x 2048 B, root CBV b3) ---
    ID3D12Resource *lights_cb;
    uint8_t *lights_cb_mapped;
    VxLight pending_lights[VX_MAX_LIGHTS];
    uint32_t pending_light_count;

    // --- 3D FX emitter particles: CPU-side pending list (persists across frames/stills; consumed
    //     by vx_fx_draw, and by vx_still_render for the raster path) ---
    VxFxEmitter pending_fx[VX_MAX_FX_EMITTERS];
    uint32_t pending_fx_count;

    // --- 2D UI pipeline: pixel-space quads + glyph/fill atlas, premultiplied alpha, depth off ---
    ID3D12RootSignature *ui_root_sig;
    ID3D12PipelineState *ui_pso;
    bool has_ui;
    // Live 2D UI image quad (own root sig: b0 root constants 8 dwords, t0 SRV table, static linear
    // clamp sampler s0; one PSO: sRGB RTV, premultiplied alpha blend, depth off, no vertex input).
    ID3D12RootSignature *ui_image_root_sig;
    ID3D12PipelineState *ui_image_pso;
    bool has_ui_image;
    ID3D12Resource *ui_atlas;                                 // 1024x1024 R8_UNORM (swizzled 1,1,1,R), PIXEL_SHADER_RESOURCE for life
    uint8_t *ui_atlas_cpu;                                    // CPU-side R8 coverage mirror written by vx_text.c (1 MB)
    ID3D12Resource *ui_atlas_upload[VX_SWAPCHAIN_BUFFERS];    // per-frame mapped UPLOAD staging buffers (1 MB each)
    uint8_t *ui_atlas_mapped[VX_SWAPCHAIN_BUFFERS];
    ID3D12Resource *ui_vb;           // per-back-buffer UPLOAD vertex ring (VX_UI_SLOT_VERTICES each)
    uint8_t *ui_vb_mapped;
    uint32_t ui_vb_used[VX_SWAPCHAIN_BUFFERS]; // vertices uploaded into each ring slot this frame
    ID3D12Resource *ui_ib;           // mapped UPLOAD index buffer: quad pattern 0,1,2,0,2,3
    ID3D12Resource *world_quad_ib;   // shared static canonical world-quad index buffer (VX_SHARED_QUAD_MAX_VERTS/4 quads)
    VxText *text;

    // --- Shader-visible CBV/SRV/UAV heap: slot 0 shadow map, slots 1..64 texture arrays, 65 UI ---
    ID3D12DescriptorHeap *srv_heap;
    uint32_t srv_inc;

    // --- Upload path (fence-synced staging copies, used between frames) ---
    ID3D12CommandAllocator *upload_alloc;
    ID3D12GraphicsCommandList *upload_cmd;
    uint64_t upload_fence_value;
    bool upload_batching;
    ID3D12Resource **batch_temp_res;
    uint32_t batch_temp_count;
    uint32_t batch_temp_cap;
    // Batched mesh upload arenas: persistent DEFAULT-heap vertex/index arena blocks (linked list
    // of all live blocks, refcounted by meshes), per-batch current blocks, and per-batch UPLOAD
    // staging blocks (mapped, released at upload_end).
    VxUploadArena *upload_arenas;
    VxUploadArena *batch_cur_vb_arena;
    VxUploadArena *batch_cur_ib_arena;
    VxStagingBlock *batch_staging;
    uint32_t batch_staging_count;
    uint32_t batch_staging_cap;
    uint32_t batch_staging_cur;
    bool gpu_idle_since_submit;

    // --- DXR 1.1 path-traced stills (offscreen only; raster viewport untouched) ---
    bool dxr_ok;                    // ray tracing tier >= 1.1, VX_NO_DXR not set, pipeline created
    uint32_t dxr_tier;              // D3D12_RAYTRACING_TIER_* reported by the device (0/10/11)
    bool pt_ready;                  // state object + root sigs + resolve PSO + SBT ready
    ID3D12StateObject *pt_state;    // raytracing state object (pathtrace_dxil.inc library)
    ID3D12RootSignature *pt_global_rs;  // global root signature of the raytracing shaders
    ID3D12RootSignature *pt_resolve_rs; // resolve pass root signature (root CBV b0 + root SRV t0)
    ID3D12PipelineState *pt_resolve_pso;
    ID3D12DescriptorHeap *pt_heap;  // 2-slot shader-visible heap: 0 = albedo texarray, 1 = TLAS
    ID3D12Resource *pt_sbt;         // 3 x 64 B shader binding table (raygen, miss, hitgroup)
    ID3D12Resource *pt_cb;          // VX_PT_CB_SLOTS x VX_PT_CB_BYTES mapped UPLOAD per-sample constants
    uint8_t *pt_cb_mapped;
    ID3D12Resource *pt_lights_cb;   // 2048 B mapped UPLOAD local-light copy for PtLights (b1)
    uint8_t *pt_lights_cb_mapped;
    uint64_t mesh_revision;         // bumped on every mesh upload/destroy (PT geometry cache key)
    ID3D12Resource *pt_cache_vb;    // unified vertex buffer (all live meshes, DEFAULT, NON_PIXEL_SHADER_RESOURCE)
    ID3D12Resource *pt_cache_ib;    // unified index buffer (all live meshes, DEFAULT, NON_PIXEL_SHADER_RESOURCE)
    uint64_t pt_cache_rev;          // mesh_revision the cache was built from
    bool pt_cache_valid;
    uint32_t pt_cache_voff[VX_MAX_MESHES]; // per-slot vertex offset (VxWorldVertex units)
    uint32_t pt_cache_ioff[VX_MAX_MESHES]; // per-slot index offset (uint32 units)
    uint32_t pt_cache_vc[VX_MAX_MESHES];   // per-slot cached vertex count (layout signature; 0 = dead)
    uint32_t pt_cache_ic[VX_MAX_MESHES];   // per-slot cached index count (layout signature; 0 = dead)
    uint32_t pt_cache_gen[VX_MAX_MESHES];  // per-slot mesh generation copied into the unified cache
    // Per-mesh BLAS cache (reused across stills while the mesh layout + slot generation match).
    // Valid while pt_cache_valid and built against the current unified vertex/index buffers;
    // released per changed slot on incremental cache updates, all at once on layout rebuilds,
    // app destroy and pipeline release.
    ID3D12Resource *pt_blas[VX_MAX_MESHES];
    uint32_t pt_blas_vc[VX_MAX_MESHES];
    uint32_t pt_blas_ic[VX_MAX_MESHES];
    uint32_t pt_blas_gen[VX_MAX_MESHES];
    // Persistent per-still targets (acc/guides/ping-pong/TLAS/scratch/instances/records).
    VxPtTargets pt_tgt;
    // A-trous denoiser (pt_denoise.hlsl compiled as cs_6_0): compute root signature (b0 root
    // constants + t0..t2 root SRVs + u0 root UAV) and compute PSO.
    ID3D12RootSignature *pt_denoise_rs;
    ID3D12PipelineState *pt_denoise_pso;

    // --- Resource tables ---
    uint32_t live_mesh_count; // live VxMesh entries; reaching 0 releases PT caches/targets
    uint32_t mesh_slot_hint;  // O(1) next-slot hint for vx_mesh_upload
    VxMesh meshes[VX_MAX_MESHES];
    VxTexArray texarrays[VX_MAX_TEXARRAYS];

    // --- Frame state ---
    bool in_frame;
    bool frame_pass_started;    // any pass (HDR scene or swapchain overlay) started this frame
    bool scene_active;
    bool scene_pass_started;    // HDR scene pass bound + cleared this frame
    bool scene_copied;          // hdr_scene copied to scene_copy, depth transitioned read-only
    bool overlay_pass_started;  // swapchain back buffer is RENDER_TARGET this frame
    bool post_done;             // post chain ran this frame (back buffer holds the graded image)
    bool shadow_active;         // between vx_shadow_begin and vx_shadow_end
    bool frame_shadow_valid;    // a shadow pass completed in this frame
    uint32_t world_bound_mode;  // 0=none, 1=opaque, 2=water, 3=blend
    ID3D12Resource *bound_ib;   // currently bound IB resource in this pass (dedups IASetIndexBuffer)
    uint64_t bound_ib_off;
    bool sky_drawn;             // Early-Z sky pass already recorded for this scene
    bool scene_need_bloom;      // bloom / halation / god-rays / star filter active this scene
    bool scene_need_godray;     // god-rays active and sun visible this scene
    uint32_t frame_buffer_index;
    bool frame_drew;
    // Scene bindings saved at vx_scene_begin so later draws can rebind root state.
    float scene_cam[VX_WORLD_CAMERA_DWORDS]; // view_proj[16] + camera xyz
    D3D12_GPU_VIRTUAL_ADDRESS scene_cb_va;
    D3D12_GPU_VIRTUAL_ADDRESS scene_lights_va;
    // Camera basis derived from inv_view_proj at scene begin (fx.hlsl billboards).
    float scene_cam_right[3];
    float scene_cam_up[3];
    float scene_cam_fwd[3];
    uint32_t scene_tex_slot;
    float scene_exposure;
    float scene_bloom[4]; // post p0: threshold, intensity, saturation, contrast
    float scene_grade[4]; // post p1: warmth, vignette, aspect, exposure
    float scene_godray[4]; // godray_ps p2: sun_uv.x, sun_uv.y, sun_visible, screen_aspect
    bool scene_fxaa;       // this scene's params.fxaa > 0.5: composite -> ldr_color, then fxaa_ps
    bool scene_style;      // this scene's params.style_kind >= 1 and style_amount > 0.0005: built-in style pass runs
    int scene_custom_slot; // 0-based custom card PSO slot active this scene, -1 = none (takes precedence over style_kind)
    float scene_style_time;    // custom card g_time_amt.x = time_seconds
    float scene_style_amount;  // custom card g_time_amt.y = style_amount (0..1)
    float scene_style_p[4];    // custom card g_p0.xyzw = style_param..style_param4 (actual values)
    float scene_style_col[3];  // custom card g_col.rgb = style_rgb (display sRGB 0..1)
    bool device_removed;
    uint32_t device_removed_count;
    LARGE_INTEGER frame_ts;
    LARGE_INTEGER qpc_freq;
    double last_frame_cpu_ms;

    // --- Offscreen still render (vx_still_render): while still_active the scene/post/overlay
    //     passes target temporary offscreen resources swapped into the scene fields above, and
    //     post/overlay output goes to still_target (RTV slot VX_RTV_STILL_SLOT) instead of a
    //     swapchain back buffer. Live resources and descriptors are restored before returning. ---
    bool still_active;
    ID3D12Resource *still_target;
    uint32_t still_count; // successful vx_still_render calls (drives VX_STATS_FLAG_STILL)
    double last_still_ms;

    // --- Identity / stats ---
    uint8_t adapter_name[VX_NAME_CAP];
    uint32_t adapter_index;
    uint32_t adapter_flags;
} VxApp;

// --- vx_gpu.c helpers used by vx_win32.c (and vice versa) ---
void vx_set_error(const char *fmt, ...);
void vx_log(const char *fmt, ...);
VxApp *vx_app_from_handle(uint64_t handle);

// --- vx_win32.c ---
bool vx_win32_create_window(VxApp *a, const char *title_utf8, uint32_t w, uint32_t h);
void vx_win32_show_window(VxApp *a);
void vx_win32_destroy_window(VxApp *a);
uint32_t vx_win32_poll(VxApp *a, VxEvent *out, uint32_t cap);
bool vx_win32_set_title(VxApp *a, const char *title_utf8);
void vx_win32_push_event(VxApp *a, const VxEvent *ev);
bool vx_win32_set_mouse_capture(VxApp *a, bool on);
bool vx_win32_mouse_delta(VxApp *a, float out[2]);

// --- vx_text.c (DirectWrite glyph atlas + single-line shaper/measurer) ---
VxText *vx_text_create(uint8_t *atlas_rgba);
void vx_text_destroy(VxText *t);
uint32_t vx_text_emit_line(VxText *t, float x, float y, const char *text_utf8, float size_px,
                           uint32_t weight, uint32_t rgba, VxUiVertex *out, uint32_t cap);
uint32_t vx_text_emit_line_n(VxText *t, float x, float y, const char *text_utf8, size_t len, float size_px,
                             uint32_t weight, uint32_t rgba, VxUiVertex *out, uint32_t cap);
uint64_t vx_text_measure_line(VxText *t, const char *text_utf8, float size_px, uint32_t weight);
uint64_t vx_text_measure_line_n(VxText *t, const char *text_utf8, size_t len, float size_px, uint32_t weight);
bool vx_text_take_dirty(VxText *t, uint32_t *y0, uint32_t *y1);
uint32_t vx_text_icon_emit(float x, float y, float size_px, uint32_t icon_id, uint32_t rgba,
                           VxUiVertex *out, uint32_t cap);
