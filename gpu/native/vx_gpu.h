// Voxel native GPU shim: flat C ABI over Win32 + DXGI + Direct3D 12 (first-light slice).
//
// All functions are plain C (no callbacks into Blood during a frame). Handles are opaque
// uint64_t values; 0 is always invalid. Strings crossing the ABI are UTF-8 and NUL-terminated
// (except fixed-size name buffers, which are UTF-8, NUL-terminated and truncated to fit).
// The shim never writes to stdout; set VX_LOG=1 for stderr diagnostics and VX_D3D12_DEBUG=1
// for the D3D12 debug layer (both read once).
#pragma once

#include <stdbool.h>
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

// VxEvent.flags bits.
#define VX_KEY_REPEAT 0x1u // VX_EV_KEY_DOWN auto-repeat (held key)

// Packed result of vx_frame_end: low bit = presented ok, next bit = device removed/reset,
// bits 32..63 = presented frame count (1-based, saturating at u32 max).
#define VX_FRAME_OK 0x1ull
#define VX_FRAME_DEVICE_REMOVED 0x2ull
#define VX_FRAME_INDEX_SHIFT 32u

// VxStats.flags bits.
#define VX_STATS_FLAG_GRADIENT 0x1u // first-light DXIL gradient PSO is active (else clear only)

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
    float last_frame_cpu_ms;   // CPU ms from vx_frame_begin to Present returning
    float last_frame_gpu_ms;   // reserved (0 for now)
} VxStats;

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

/// Resizes the swapchain to a new client size in pixels; w/h must be non-zero.
bool vx_app_resize(uint64_t handle, uint32_t width, uint32_t height);

/// Frame begin: waits for frame pacing + the fence for this back buffer, resets its command
/// allocator, and opens the command list. Returns false if the device is lost or busy.
bool vx_frame_begin(uint64_t handle);

/// Records the first-light draw into the open command list: transitions the current back buffer
/// PRESENT -> RENDER_TARGET, clears it, and (when available) draws the fullscreen gradient with
/// `time_seconds` as the animation clock. Returns false if no frame is open.
bool vx_frame_draw(uint64_t handle, float time_seconds);

/// Frame end: closes the command list, executes it, signals the fence, and presents (vsync or
/// tearing). Returns the packed VX_FRAME_* result (0 if no frame was open).
uint64_t vx_frame_end(uint64_t handle);

/// Copies the current statistics into `out`. Returns false for an invalid handle or NULL out.
bool vx_stats(uint64_t handle, VxStats *out);

/// Waits for GPU idle, destroys the window and releases every resource. Safe with 0 or an
/// already-destroyed handle.
void vx_app_destroy(uint64_t handle);

/// Last error message (UTF-8, NUL-terminated; empty string when none). Never NULL.
const char *vx_last_error(void);

#ifdef __cplusplus
}
#endif
