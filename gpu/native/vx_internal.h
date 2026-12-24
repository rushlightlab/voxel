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
#define VX_NAME_CAP 128u
#define VX_ERROR_CAP 512u
#define VX_SRV_HEAP_CAP 76u        // 0 shadow, 1..64 tex arrays, 65 UI, 66..72 HDR/post, 73 still image, 74 god rays, 75 LDR (FXAA src)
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
#define VX_SRV_UI_IMAGE_SLOT 73u   // still logo image bound to the UI PSO while drawing image quads
#define VX_SRV_GODRAY_SLOT 74u     // quarter-res RGBA16F god-ray target (post composite t4)
#define VX_SRV_LDR_COLOR_SLOT 75u  // B8G8R8A8_UNORM LDR intermediate (sRGB bytes, FXAA t0)
// RTV heap: slots 0..2 = swapchain back buffers, 3 = HDR scene, 4..7 = bloom ping-pong targets,
// 8 = temporary offscreen still output target (B8G8R8A8_UNORM_SRGB, used while still_active),
// 9 = quarter-res god-ray target (RGBA16F), 10 = LDR intermediate for FXAA (B8G8R8A8_UNORM_SRGB
// view of the B8G8R8A8_UNORM resource; composite writes it, fxaa_ps reads slot 75).
#define VX_RTV_HDR_SLOT 3u
#define VX_RTV_BLOOM_HALF_A_SLOT 4u
#define VX_RTV_BLOOM_HALF_B_SLOT 5u
#define VX_RTV_BLOOM_QUARTER_A_SLOT 6u
#define VX_RTV_BLOOM_QUARTER_B_SLOT 7u
#define VX_RTV_STILL_SLOT 8u
#define VX_RTV_GODRAY_SLOT 9u
#define VX_RTV_LDR_SLOT 10u
#define VX_UI_ATLAS_BYTES ((size_t)VX_UI_ATLAS_DIM * (size_t)VX_UI_ATLAS_DIM * 4u)
#define VX_UI_VERTEX_BYTES 20u     // sizeof(VxUiVertex), asserted in vx_gpu.c
#define VX_WORLD_CAMERA_DWORDS 20u // view_proj[16] + camera xyz + reserve
#define VX_WORLD_MODEL_DWORDS 20u  // model[16] + tint RGBA
#define VX_SHADOW_LIGHT_DWORDS 16u // light_view_proj[16]
#define VX_SHADOW_MODEL_DWORDS 16u // model[16]
#define VX_POST_CONST_DWORDS 12u   // p0 (threshold/intensity/sat/contrast), p1 (warm/vig/aspect/exp), p2 (dir, texel)
#define VX_SCENE_CB_BYTES 768u     // per-frame SceneConstants slot (one per back buffer, 256-aligned; struct is 576 B)
#define VX_SCENE_CB_SLOTS VX_SWAPCHAIN_BUFFERS
#define VX_LIGHT_CB_BYTES 2048u    // per-frame local light buffer: 64 x VxLight (32 B each)
#define VX_LIGHT_CB_SLOTS VX_SWAPCHAIN_BUFFERS

typedef struct VxPendingEvents {
    VxEvent items[VX_MAX_PENDING_EVENTS];
    uint32_t head;
    uint32_t count;
} VxPendingEvents;

// One uploaded mesh: DEFAULT-heap vertex/index buffers, permanently in the VB/IB states.
typedef struct VxMesh {
    ID3D12Resource *vb;
    ID3D12Resource *ib;
    uint32_t vertex_count;
    uint32_t index_count;
    uint16_t gen;
    bool alive;
    float center[3]; // local-space center of the vertex AABB (translucent still sort)
} VxMesh;

// Per-frame scene constants uploaded to the mapped constant-buffer slot for the current back
// buffer; read as WorldScene (b2) by world.hlsl / WaterScene (b2) by water.hlsl, SkyScene (b0)
// by sky.hlsl and PostScene (b1) by post.hlsl. Exactly 576 bytes, every field float4-aligned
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
} VxSceneGpu;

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
    ID3D12Resource *ldr_color;   // B8G8R8A8_UNORM LDR intermediate: composite RTV 10, FXAA SRV 75
    ID3D12Resource *bloom_half[2];
    ID3D12Resource *bloom_quarter[2];
    ID3D12Resource *godray_target; // quarter-res RGBA16F god-ray target (RTV 9, SRV 74)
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

    // --- HDR post chain (fullscreen passes: bright -> blur -> down -> composite -> sRGB RTV) ---
    ID3D12RootSignature *post_root_sig;
    ID3D12PipelineState *post_bright_pso;    // RGBA16F bloom target
    ID3D12PipelineState *post_down_pso;      // RGBA16F bloom target
    ID3D12PipelineState *post_blur_pso;      // RGBA16F bloom target
    ID3D12PipelineState *post_godray_pso;    // quarter-res RGBA16F god-ray target
    ID3D12PipelineState *post_composite_pso; // LDR intermediate (or sRGB target when FXAA off)
    ID3D12PipelineState *post_fxaa_pso;      // LDR intermediate SRV -> sRGB target (swapchain/still)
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

    // --- Per-frame scene constants: mapped UPLOAD buffer, VX_SCENE_CB_SLOTS x 512 B ---
    ID3D12Resource *scene_cb;
    uint8_t *scene_cb_mapped;

    // --- World-space local lights: CPU-side pending list (persists across frames/stills) +
    //     per-back-buffer mapped UPLOAD light buffer (VX_LIGHT_CB_SLOTS x 2048 B, root CBV b3) ---
    ID3D12Resource *lights_cb;
    uint8_t *lights_cb_mapped;
    VxLight pending_lights[VX_MAX_LIGHTS];
    uint32_t pending_light_count;

    // --- 2D UI pipeline: pixel-space quads + glyph/fill atlas, premultiplied alpha, depth off ---
    ID3D12RootSignature *ui_root_sig;
    ID3D12PipelineState *ui_pso;
    bool has_ui;
    ID3D12Resource *ui_atlas;        // 1024x1024 R8G8B8A8_UNORM, PIXEL_SHADER_RESOURCE for life
    ID3D12Resource *ui_atlas_upload; // mapped UPLOAD buffer mirroring ui_atlas (4 MB)
    uint8_t *ui_atlas_mapped;
    ID3D12Resource *ui_vb;           // per-back-buffer UPLOAD vertex ring (VX_MAX_UI_VERTICES each)
    uint8_t *ui_vb_mapped;
    ID3D12Resource *ui_ib;           // mapped UPLOAD index buffer: quad pattern 0,1,2,0,2,3
    VxText *text;

    // --- Shader-visible CBV/SRV/UAV heap: slot 0 shadow map, slots 1..64 texture arrays, 65 UI ---
    ID3D12DescriptorHeap *srv_heap;
    uint32_t srv_inc;

    // --- Upload path (fence-synced staging copies, used between frames) ---
    ID3D12CommandAllocator *upload_alloc;
    ID3D12GraphicsCommandList *upload_cmd;
    uint64_t upload_fence_value;

    // --- Resource tables ---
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
    uint32_t frame_buffer_index;
    bool frame_drew;
    // Scene bindings saved at vx_scene_begin so later draws can rebind root state.
    float scene_cam[VX_WORLD_CAMERA_DWORDS]; // view_proj[16] + camera xyz
    D3D12_GPU_VIRTUAL_ADDRESS scene_cb_va;
    D3D12_GPU_VIRTUAL_ADDRESS scene_lights_va;
    uint32_t scene_tex_slot;
    float scene_exposure;
    float scene_bloom[4]; // post p0: threshold, intensity, saturation, contrast
    float scene_grade[4]; // post p1: warmth, vignette, aspect, exposure
    float scene_godray[4]; // godray_ps p2: sun_uv.x, sun_uv.y, sun_visible, screen_aspect
    bool scene_fxaa;       // this scene's params.fxaa > 0.5: composite -> ldr_color, then fxaa_ps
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
