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
#define VX_SRV_HEAP_CAP 66u        // slot 0 = shadow map; slots 1..64 = texture arrays; slot 65 = UI atlas
#define VX_SRV_SHADOW_SLOT 0u      // fixed SRV slot of the sun shadow map
#define VX_SRV_TEXARRAY_BASE 1u    // texture array table slot i -> SRV slot 1 + i
#define VX_SRV_UI_SLOT 65u         // fixed SRV slot of the 2D UI glyph/fill atlas
#define VX_UI_ATLAS_BYTES ((size_t)VX_UI_ATLAS_DIM * (size_t)VX_UI_ATLAS_DIM * 4u)
#define VX_UI_VERTEX_BYTES 20u     // sizeof(VxUiVertex), asserted in vx_gpu.c
#define VX_WORLD_CAMERA_DWORDS 20u // view_proj[16] + camera xyz + reserve
#define VX_WORLD_MODEL_DWORDS 20u  // model[16] + tint RGBA
#define VX_SHADOW_LIGHT_DWORDS 16u // light_view_proj[16]
#define VX_SHADOW_MODEL_DWORDS 16u // model[16]
#define VX_SCENE_CB_BYTES 256u     // per-frame SceneConstants slot (one per back buffer)
#define VX_SCENE_CB_SLOTS VX_SWAPCHAIN_BUFFERS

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
} VxMesh;

// Per-frame scene constants uploaded to the mapped constant-buffer slot for the current back
// buffer; read as WorldScene (b2) by world.hlsl and SkyScene (b0) by sky.hlsl. Exactly 256
// bytes, every field float4-aligned (must match the HLSL cbuffer layouts byte-for-byte).
typedef struct VxSceneGpu {
    float light_view_proj[16]; // 0    column-major world -> light clip
    float inv_view_proj[16];   // 64   column-major inverse of camera view_proj (sky rays)
    float camera_pos[4];       // 128  xyz = eye
    float sun_dir[4];          // 144  xyz = unit vector toward the sun
    float sun_color[4];        // 160  rgb = linear sun radiance
    float sky_zenith[4];       // 176  rgb = linear zenith radiance
    float sky_horizon[4];      // 192  rgb = linear horizon radiance
    float ground_color[4];     // 208  rgb = linear ground bounce
    float fog[4];              // 224  rgb = linear fog color, w = fog start
    float params[4];           // 240  x exposure, y ambient, z shadow_strength, w fog end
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

    // --- Depth buffer (D32_FLOAT, recreated with the swapchain size) ---
    ID3D12Resource *depth;
    ID3D12DescriptorHeap *dsv_heap;

    // --- First-light pipeline ---
    ID3D12RootSignature *root_sig;
    ID3D12PipelineState *pso;
    bool has_gradient;

    // --- World pipeline (camera/model root constants, scene CBV, SRV tables, 2 static samplers) ---
    ID3D12RootSignature *world_root_sig;
    ID3D12PipelineState *world_pso;       // opaque + cutout: blend off, depth write on
    ID3D12PipelineState *world_blend_pso; // translucent: alpha blend, depth write off
    bool has_world;
    bool has_world_blend;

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

    // --- Per-frame scene constants: mapped UPLOAD buffer, VX_SCENE_CB_SLOTS x 256 B ---
    ID3D12Resource *scene_cb;
    uint8_t *scene_cb_mapped;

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
    bool frame_pass_started; // back buffer transitioned + cleared for this frame
    bool scene_active;
    bool shadow_active;      // between vx_shadow_begin and vx_shadow_end
    bool frame_shadow_valid; // a shadow pass completed in this frame
    uint32_t frame_buffer_index;
    bool frame_drew;
    bool device_removed;
    uint32_t device_removed_count;
    LARGE_INTEGER frame_ts;
    LARGE_INTEGER qpc_freq;
    double last_frame_cpu_ms;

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
uint64_t vx_text_measure_line(VxText *t, const char *text_utf8, float size_px, uint32_t weight);
bool vx_text_take_dirty(VxText *t, uint32_t *y0, uint32_t *y1);
