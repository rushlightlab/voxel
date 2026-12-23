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
#define VX_SRV_HEAP_CAP 64u
#define VX_WORLD_CAMERA_DWORDS 20u // view_proj[16] + camera xyz + reserve
#define VX_WORLD_MODEL_DWORDS 20u  // model[16] + tint RGBA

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

    // --- World pipeline (camera/model root constants, SRV table, static sampler) ---
    ID3D12RootSignature *world_root_sig;
    ID3D12PipelineState *world_pso;
    bool has_world;

    // --- Shader-visible CBV/SRV/UAV heap: one slot per live texture array (+ future SRVs) ---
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
