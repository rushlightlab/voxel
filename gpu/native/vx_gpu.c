// Voxel DXGI/D3D12 backend (gpu/native/vx_gpu.c).
// First-light slice: adapter enumeration, one window + device + flip-model swapchain (triple
// buffered, waitable object, ALLOW_TEARING when supported), per-back-buffer allocators and
// fences, and one offline-compiled DXIL fullscreen-gradient PSO (clear-only fallback).
// No runtime shader compilation, no callbacks into Blood during a frame, no stdout output.
#include "vx_internal.h"
#include "first_light_dxil.inc"
#include "world_dxil.inc"
#include "sky_dxil.inc"
#include "shadow_dxil.inc"
#include "ui2d_dxil.inc"
#include "ui_image_dxil.inc"
#include "water_dxil.inc"
#include "fx_dxil.inc"
#include "post_dxil.inc"
#include "pathtrace_dxil.inc"
#include "pathtrace_resolve_dxil.inc"
#include "pt_denoise_dxil.inc"
#include <math.h>
#include <emmintrin.h>

_Static_assert(sizeof(VxAdapterInfo) == 144u, "VxAdapterInfo ABI size");
_Static_assert(offsetof(VxAdapterInfo, name) == 16u, "VxAdapterInfo.name offset");
_Static_assert(sizeof(VxEvent) == 32u, "VxEvent ABI size");
_Static_assert(sizeof(VxStats) == 164u, "VxStats ABI size");
_Static_assert(offsetof(VxStats, dxr_tier) == 152u, "VxStats.dxr_tier offset");
_Static_assert(sizeof(VxWorldVertex) == 32u, "VxWorldVertex ABI size");
_Static_assert(offsetof(VxWorldVertex, normal) == 12u, "VxWorldVertex.normal offset");
_Static_assert(offsetof(VxWorldVertex, flags) == 15u, "VxWorldVertex.flags offset");
_Static_assert(offsetof(VxWorldVertex, uv) == 16u, "VxWorldVertex.uv offset");
_Static_assert(offsetof(VxWorldVertex, layer) == 24u, "VxWorldVertex.layer offset");
_Static_assert(offsetof(VxWorldVertex, tint) == 28u, "VxWorldVertex.tint offset");
_Static_assert(sizeof(VxSceneParams) == 688u, "VxSceneParams ABI size");
_Static_assert(offsetof(VxSceneParams, light_view_proj) == 168u, "VxSceneParams.light_view_proj offset");
_Static_assert(offsetof(VxSceneParams, time_seconds) == 232u, "VxSceneParams.time_seconds offset");
_Static_assert(offsetof(VxSceneParams, moon_dir) == 268u, "VxSceneParams.moon_dir offset");
_Static_assert(offsetof(VxSceneParams, stars) == 284u, "VxSceneParams.stars offset");
_Static_assert(offsetof(VxSceneParams, backdrop_kind) == 288u, "VxSceneParams.backdrop_kind offset");
_Static_assert(offsetof(VxSceneParams, backdrop_a) == 292u, "VxSceneParams.backdrop_a offset");
_Static_assert(offsetof(VxSceneParams, mist_color) == 316u, "VxSceneParams.mist_color offset");
_Static_assert(offsetof(VxSceneParams, mist_density) == 328u, "VxSceneParams.mist_density offset");
_Static_assert(offsetof(VxSceneParams, mono) == 340u, "VxSceneParams.mono offset");
_Static_assert(offsetof(VxSceneParams, tint_rgb) == 352u, "VxSceneParams.tint_rgb offset");
_Static_assert(offsetof(VxSceneParams, halation) == 364u, "VxSceneParams.halation offset");
_Static_assert(offsetof(VxSceneParams, dof_enabled) == 372u, "VxSceneParams.dof_enabled offset");
_Static_assert(offsetof(VxSceneParams, tilt_shift) == 388u, "VxSceneParams.tilt_shift offset");
_Static_assert(sizeof(VxSceneGpu) == 720u, "VxSceneGpu matches 720-byte cbuffer struct");
_Static_assert(VX_SCENE_CB_BYTES >= sizeof(VxSceneGpu) && (VX_SCENE_CB_BYTES % 256u) == 0u,
               "VxSceneGpu fits its 256-byte-aligned cbuffer slot");
_Static_assert(offsetof(VxSceneGpu, camera_pos) == 128u, "VxSceneGpu.camera_pos offset");
_Static_assert(offsetof(VxSceneGpu, sun_dir) == 144u, "VxSceneGpu.sun_dir offset");
_Static_assert(offsetof(VxSceneGpu, fog) == 224u, "VxSceneGpu.fog offset");
_Static_assert(offsetof(VxSceneGpu, params) == 240u, "VxSceneGpu.params offset");
_Static_assert(offsetof(VxSceneGpu, post) == 256u, "VxSceneGpu.post offset");
_Static_assert(offsetof(VxSceneGpu, post2) == 272u, "VxSceneGpu.post2 offset");
_Static_assert(offsetof(VxSceneGpu, moon) == 288u, "VxSceneGpu.moon offset");
_Static_assert(offsetof(VxSceneGpu, sky_extra) == 304u, "VxSceneGpu.sky_extra offset");
_Static_assert(offsetof(VxSceneGpu, backdrop_a) == 320u, "VxSceneGpu.backdrop_a offset");
_Static_assert(offsetof(VxSceneGpu, mist) == 368u, "VxSceneGpu.mist offset");
_Static_assert(offsetof(VxSceneGpu, filters) == 384u, "VxSceneGpu.filters offset");
_Static_assert(offsetof(VxSceneGpu, dof) == 416u, "VxSceneGpu.dof offset");
_Static_assert(offsetof(VxSceneGpu, tilt) == 432u, "VxSceneGpu.tilt offset");
_Static_assert(offsetof(VxSceneGpu, extra) == 448u, "VxSceneGpu.extra offset");
_Static_assert(offsetof(VxSceneGpu, light_info) == 464u, "VxSceneGpu.light_info offset");
_Static_assert(offsetof(VxSceneGpu, water) == 480u, "VxSceneGpu.water offset");
_Static_assert(offsetof(VxSceneGpu, water2) == 496u, "VxSceneGpu.water2 offset");
_Static_assert(offsetof(VxSceneGpu, clouds) == 512u, "VxSceneGpu.clouds offset");
_Static_assert(offsetof(VxSceneGpu, particles) == 528u, "VxSceneGpu.particles offset");
_Static_assert(offsetof(VxSceneGpu, lens_sun) == 544u, "VxSceneGpu.lens_sun offset");
_Static_assert(offsetof(VxSceneGpu, fx) == 560u, "VxSceneGpu.fx offset");
_Static_assert(offsetof(VxSceneGpu, pt) == 576u, "VxSceneGpu.pt offset");
_Static_assert(offsetof(VxSceneGpu, style) == 592u, "VxSceneGpu.style offset");
_Static_assert(offsetof(VxSceneGpu, style_rgb) == 608u, "VxSceneGpu.style_rgb offset");
_Static_assert(offsetof(VxSceneGpu, style2) == 624u, "VxSceneGpu.style2 offset");
_Static_assert(offsetof(VxSceneGpu, grade2) == 640u, "VxSceneGpu.grade2 offset");
_Static_assert(offsetof(VxSceneGpu, split_sh) == 656u, "VxSceneGpu.split_sh offset");
_Static_assert(offsetof(VxSceneGpu, split_hi) == 672u, "VxSceneGpu.split_hi offset");
_Static_assert(offsetof(VxSceneGpu, overlay) == 688u, "VxSceneGpu.overlay offset");
_Static_assert(offsetof(VxSceneGpu, lens_dirt) == 704u, "VxSceneGpu.lens_dirt offset");
_Static_assert(sizeof(VxSceneGpu) == 720u, "VxSceneGpu matches 720-byte cbuffer struct");
_Static_assert(sizeof(VxPtGpu) == 352u, "VxPtGpu matches 352-byte PtScene cbuffer struct");
_Static_assert(offsetof(VxPtGpu, pt) == 304u, "VxPtGpu.pt offset");
_Static_assert(offsetof(VxPtGpu, pt2) == 320u, "VxPtGpu.pt2 offset");
_Static_assert(offsetof(VxPtGpu, clouds) == 336u, "VxPtGpu.clouds offset");
_Static_assert(sizeof(VxPtMeshRecord) == 64u, "VxPtMeshRecord matches 64-byte HLSL struct");
_Static_assert(offsetof(VxSceneParams, light_count) == 400u, "VxSceneParams.light_count offset");
_Static_assert(offsetof(VxSceneParams, emissive_gain) == 404u, "VxSceneParams.emissive_gain offset");
_Static_assert(offsetof(VxSceneParams, leaf_translucency) == 408u, "VxSceneParams.leaf_translucency offset");
_Static_assert(offsetof(VxSceneParams, godray_intensity) == 412u, "VxSceneParams.godray_intensity offset");
_Static_assert(offsetof(VxSceneParams, godray_decay) == 416u, "VxSceneParams.godray_decay offset");
_Static_assert(offsetof(VxSceneParams, micro_pbr) == 432u, "VxSceneParams.micro_pbr offset");
_Static_assert(offsetof(VxSceneParams, water_wave) == 436u, "VxSceneParams.water_wave offset");
_Static_assert(offsetof(VxSceneParams, water_reflection) == 440u, "VxSceneParams.water_reflection offset");
_Static_assert(offsetof(VxSceneParams, caustics) == 444u, "VxSceneParams.caustics offset");
_Static_assert(offsetof(VxSceneParams, foam) == 448u, "VxSceneParams.foam offset");
_Static_assert(offsetof(VxSceneParams, water_level) == 452u, "VxSceneParams.water_level offset");
_Static_assert(offsetof(VxSceneParams, fxaa) == 456u, "VxSceneParams.fxaa offset");
_Static_assert(offsetof(VxSceneParams, cloud_altitude) == 464u, "VxSceneParams.cloud_altitude offset");
_Static_assert(offsetof(VxSceneParams, cloud_thickness) == 468u, "VxSceneParams.cloud_thickness offset");
_Static_assert(offsetof(VxSceneParams, particle_kind) == 472u, "VxSceneParams.particle_kind offset");
_Static_assert(offsetof(VxSceneParams, particle_amount) == 476u, "VxSceneParams.particle_amount offset");
_Static_assert(offsetof(VxSceneParams, particle_size) == 480u, "VxSceneParams.particle_size offset");
_Static_assert(offsetof(VxSceneParams, particle_speed) == 484u, "VxSceneParams.particle_speed offset");
_Static_assert(offsetof(VxSceneParams, particle_bokeh) == 488u, "VxSceneParams.particle_bokeh offset");
_Static_assert(offsetof(VxSceneParams, pad4) == 492u, "VxSceneParams.pad4 offset");
_Static_assert(offsetof(VxSceneParams, lens_flare) == 496u, "VxSceneParams.lens_flare offset");
_Static_assert(offsetof(VxSceneParams, leak) == 500u, "VxSceneParams.leak offset");
_Static_assert(offsetof(VxSceneParams, leak_phase) == 504u, "VxSceneParams.leak_phase offset");
_Static_assert(offsetof(VxSceneParams, star_filter) == 508u, "VxSceneParams.star_filter offset");
_Static_assert(offsetof(VxSceneParams, pt_samples) == 512u, "VxSceneParams.pt_samples offset");
_Static_assert(offsetof(VxSceneParams, pt_bounces) == 516u, "VxSceneParams.pt_bounces offset");
_Static_assert(offsetof(VxSceneParams, style_kind) == 520u, "VxSceneParams.style_kind offset");
_Static_assert(offsetof(VxSceneParams, style_amount) == 524u, "VxSceneParams.style_amount offset");
_Static_assert(offsetof(VxSceneParams, style_param) == 528u, "VxSceneParams.style_param offset");
_Static_assert(offsetof(VxSceneParams, style_param2) == 532u, "VxSceneParams.style_param2 offset");
_Static_assert(offsetof(VxSceneParams, style_rgb) == 536u, "VxSceneParams.style_rgb offset");
_Static_assert(offsetof(VxSceneParams, pt_denoise) == 560u, "VxSceneParams.pt_denoise offset");
_Static_assert(offsetof(VxSceneParams, style_param3) == 576u, "VxSceneParams.style_param3 offset");
_Static_assert(offsetof(VxSceneParams, style_param4) == 580u, "VxSceneParams.style_param4 offset");
_Static_assert(offsetof(VxSceneParams, style_custom_slot) == 584u, "VxSceneParams.style_custom_slot offset");
_Static_assert(offsetof(VxSceneParams, lut_strength) == 588u, "VxSceneParams.lut_strength offset");
_Static_assert(offsetof(VxSceneParams, split_strength) == 592u, "VxSceneParams.split_strength offset");
_Static_assert(offsetof(VxSceneParams, split_balance) == 596u, "VxSceneParams.split_balance offset");
_Static_assert(offsetof(VxSceneParams, shadow_tint) == 600u, "VxSceneParams.shadow_tint offset");
_Static_assert(offsetof(VxSceneParams, highlight_tint) == 612u, "VxSceneParams.highlight_tint offset");
_Static_assert(offsetof(VxSceneParams, sharpen) == 624u, "VxSceneParams.sharpen offset");
_Static_assert(offsetof(VxSceneParams, clarity) == 628u, "VxSceneParams.clarity offset");
_Static_assert(offsetof(VxSceneParams, overlay_opacity) == 632u, "VxSceneParams.overlay_opacity offset");
_Static_assert(offsetof(VxSceneParams, overlay_blend) == 636u, "VxSceneParams.overlay_blend offset");
_Static_assert(offsetof(VxSceneParams, overlay_fit) == 640u, "VxSceneParams.overlay_fit offset");
_Static_assert(offsetof(VxSceneParams, overlay_enabled) == 644u, "VxSceneParams.overlay_enabled offset");
_Static_assert(offsetof(VxSceneParams, overlay_aspect) == 648u, "VxSceneParams.overlay_aspect offset");
_Static_assert(offsetof(VxSceneParams, lens_dirt) == 652u, "VxSceneParams.lens_dirt offset");
_Static_assert(sizeof(VxSceneParams) == 688u, "VxSceneParams ABI size");
_Static_assert(sizeof(VxLight) == 32u, "VxLight ABI size");
_Static_assert(VX_MAX_LIGHTS * sizeof(VxLight) == VX_LIGHT_CB_BYTES, "light buffer holds VX_MAX_LIGHTS");
_Static_assert(sizeof(VxFxEmitter) == 80u, "VxFxEmitter ABI size");
_Static_assert(offsetof(VxFxEmitter, spread) == 20u, "VxFxEmitter.spread offset");
_Static_assert(offsetof(VxFxEmitter, color) == 48u, "VxFxEmitter.color offset");
_Static_assert(offsetof(VxFxEmitter, seed) == 64u, "VxFxEmitter.seed offset");
_Static_assert(VX_SWAPCHAIN_BUFFERS == 3u, "RTV slots 3..7 assume 3 swapchain buffers");
_Static_assert(VX_RTV_HDR_SLOT == VX_SWAPCHAIN_BUFFERS, "hdr RTV slot follows swapchain RTVs");
_Static_assert(sizeof(VxUiVertex) == VX_UI_VERTEX_BYTES, "VxUiVertex ABI size");
_Static_assert(offsetof(VxUiVertex, u) == 8u, "VxUiVertex.u offset");
_Static_assert(offsetof(VxUiVertex, rgba) == 16u, "VxUiVertex.rgba offset");
_Static_assert(sizeof(VxStillDraw) == 72u, "VxStillDraw ABI size");
_Static_assert(offsetof(VxStillDraw, model) == 8u, "VxStillDraw.model offset");
_Static_assert(VX_RTV_STILL_SLOT == VX_SWAPCHAIN_BUFFERS + 5u, "still RTV slot follows the bloom RTVs");
_Static_assert(VX_RTV_GODRAY_SLOT == VX_SWAPCHAIN_BUFFERS + 6u, "god-ray RTV slot follows the still slot");
_Static_assert(VX_RTV_LDR_SLOT == VX_SWAPCHAIN_BUFFERS + 7u, "LDR RTV slot follows the god-ray slot");
_Static_assert(VX_RTV_LDR_STYLED_SLOT == VX_SWAPCHAIN_BUFFERS + 8u, "styled LDR RTV slot follows the LDR slot");
_Static_assert(VX_RTV_LDR_STYLED_UNORM_SLOT == VX_SWAPCHAIN_BUFFERS + 9u, "custom-card UNORM RTV follows the styled LDR slot");
_Static_assert(VX_SRV_STILL_IMAGE_SLOT + 1u == VX_SRV_GODRAY_SLOT, "god-ray SRV slot follows the still image slot");
_Static_assert(VX_SRV_GODRAY_SLOT + 1u == VX_SRV_LDR_COLOR_SLOT, "LDR SRV slot follows the god-ray slot");
_Static_assert(VX_SRV_LDR_COLOR_SLOT + 1u == VX_SRV_LDR_STYLED_SLOT, "styled LDR SRV slot follows the LDR slot");
_Static_assert(VX_SRV_LDR_STYLED_SLOT + 1u == VX_SRV_LUT_SLOT, "LUT SRV slot follows the styled LDR slot");
_Static_assert(VX_SRV_LUT_SLOT + 1u == VX_SRV_OVERLAY_SLOT, "overlay image SRV slot follows the LUT slot");
_Static_assert(VX_SRV_OVERLAY_SLOT + 1u == VX_SRV_UI_IMAGE_SLOT, "live UI image SRV slot follows the overlay slot");
_Static_assert(VX_SRV_UI_IMAGE_SLOT + 1u == VX_SRV_HEAP_CAP, "SRV heap ends with the live UI image slot");

static uint32_t overlay_rtv_slot(VxApp *a);
static uint64_t align_up_u64(uint64_t x, uint64_t a);
static void ui_upload_dirty_atlas(VxApp *a);
static bool ui_draw_batch(VxApp *a, uint32_t ring_slot, const VxUiVertex *verts, size_t vertex_count,
                          uint32_t srv_slot);
static void create_depth_views(VxApp *a, ID3D12Resource *res);
static void create_scene_views(VxApp *a);

static ID3D12Resource *create_buffer_resource(ID3D12Device *dev, D3D12_HEAP_TYPE heap,
                                              D3D12_RESOURCE_STATES initial, uint64_t bytes);
static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu_handle(VxApp *a, uint32_t slot);
static bool upload_begin(VxApp *a);
static bool upload_end(VxApp *a);
static bool lut_make_dummy(VxApp *a);
static bool overlay_make_dummy(VxApp *a);
static bool ui_image_make_dummy(VxApp *a);
static void barrier_transition(ID3D12GraphicsCommandList *cmd, ID3D12Resource *res, D3D12_RESOURCE_STATES before,
                               D3D12_RESOURCE_STATES after);
static void pt_cache_release(VxApp *a);
static void pt_targets_release(VxApp *a);
static bool upload_begin(VxApp *a);
static bool upload_end(VxApp *a);

#define COM_RELEASE(p)                                                                                                 \
    do {                                                                                                               \
        if (p) {                                                                                                       \
            IUnknown_Release((IUnknown *)(p));                                                                         \
            (p) = NULL;                                                                                                \
        }                                                                                                              \
    } while (0)

static char g_last_error[VX_ERROR_CAP];
static IDXGIFactory6 *g_factory = NULL;
static bool g_debug_init = false;
static bool g_debug_layer = false;
static VxApp *g_apps[VX_MAX_APPS];

// ---------------------------------------------------------------------------
// Diagnostics
// ---------------------------------------------------------------------------

static bool env_is_one(const char *name) {
    char buf[8];
    DWORD n = GetEnvironmentVariableA(name, buf, (DWORD)sizeof(buf));
    return n > 0u && n < (DWORD)sizeof(buf) && buf[0] == '1' && buf[1] == '\0';
}

static bool log_enabled(void) {
    static int cached = -1;
    if (cached < 0) cached = env_is_one("VX_LOG") ? 1 : 0;
    return cached == 1;
}

void vx_log(const char *fmt, ...) {
    if (!log_enabled()) return;
    va_list ap;
    va_start(ap, fmt);
    fputs("[voxel-gpu] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

void vx_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_last_error, sizeof(g_last_error), fmt, ap);
    va_end(ap);
    g_last_error[sizeof(g_last_error) - 1u] = '\0';
    if (log_enabled()) fprintf(stderr, "[voxel-gpu] error: %s\n", g_last_error);
}

const char *vx_last_error(void) { return g_last_error; }

// ---------------------------------------------------------------------------
// Handle registry
// ---------------------------------------------------------------------------

static VxApp **app_slot(VxApp *a) {
    if (!a) return NULL;
    for (uint32_t i = 0u; i < VX_MAX_APPS; i++) {
        if (g_apps[i] == a) return &g_apps[i];
    }
    return NULL;
}

static VxApp *app_from_handle(uint64_t handle) {
    if (handle == 0u) return NULL;
    VxApp *a = (VxApp *)(uintptr_t)handle;
    return app_slot(a) ? a : NULL;
}

VxApp *vx_app_from_handle(uint64_t handle) { return app_from_handle(handle); }

// ---------------------------------------------------------------------------
// DXGI factory and adapter enumeration
// ---------------------------------------------------------------------------

static IDXGIFactory6 *ensure_factory(void) {
    if (g_factory) return g_factory;
    if (!g_debug_init) {
        g_debug_init = true;
        if (env_is_one("VX_D3D12_DEBUG")) {
            ID3D12Debug *dbg = NULL;
            if (SUCCEEDED(D3D12GetDebugInterface(&IID_ID3D12Debug, (void **)&dbg)) && dbg) {
                ID3D12Debug_EnableDebugLayer(dbg);
                COM_RELEASE(dbg);
                g_debug_layer = true;
            }
        }
    }
    UINT flags = g_debug_layer ? (UINT)DXGI_CREATE_FACTORY_DEBUG : 0u;
    HRESULT hr = CreateDXGIFactory2(flags, &IID_IDXGIFactory6, (void **)&g_factory);
    if (FAILED(hr) && flags != 0u) {
        hr = CreateDXGIFactory2(0u, &IID_IDXGIFactory6, (void **)&g_factory);
        g_debug_layer = false;
    }
    if (FAILED(hr) || !g_factory) {
        g_factory = NULL;
        vx_set_error("CreateDXGIFactory2 failed (0x%08lX)", (unsigned long)hr);
        return NULL;
    }
    return g_factory;
}

typedef struct VxAdapterEntry {
    IDXGIAdapter1 *adapter;
    DXGI_ADAPTER_DESC1 desc;
    uint32_t flags;
} VxAdapterEntry;

static void wide_to_utf8(const WCHAR *w, uint8_t *out, uint32_t cap) {
    if (!out || cap == 0u) return;
    out[0] = 0u;
    int n = WideCharToMultiByte(CP_UTF8, 0u, w, -1, (char *)out, (int)cap, NULL, NULL);
    if (n <= 0) {
        // Buffer too small (or conversion failed): convert as much as fits explicitly.
        int wlen = (int)wcslen(w);
        if (wlen > 0) {
            int want = WideCharToMultiByte(CP_UTF8, 0u, w, wlen, NULL, 0, NULL, NULL);
            if (want > 0) {
                char *tmp = (char *)malloc((size_t)want + 1u);
                if (tmp) {
                    int got = WideCharToMultiByte(CP_UTF8, 0u, w, wlen, tmp, want, NULL, NULL);
                    if (got > 0) {
                        uint32_t copy = (uint32_t)got < cap - 1u ? (uint32_t)got : cap - 1u;
                        // Avoid splitting a UTF-8 sequence at the truncation point.
                        while (copy > 0u && (((uint8_t)tmp[copy] & 0xC0u) == 0x80u)) copy--;
                        memcpy(out, tmp, copy);
                        out[copy] = 0u;
                    }
                    free(tmp);
                }
            }
        }
        return;
    }
    out[cap - 1u] = 0u;
}

static uint32_t classify_adapter(const DXGI_ADAPTER_DESC1 *d) {
    bool basic = (d->VendorId == 0x1414u && d->DeviceId == 0x008cu);
    if ((d->Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u || basic) return VX_ADAPTER_SOFTWARE;
    const uint64_t one_gib = 1024ull * 1024ull * 1024ull;
    if ((uint64_t)d->DedicatedVideoMemory <= one_gib &&
        (uint64_t)d->SharedSystemMemory > (uint64_t)d->DedicatedVideoMemory) {
        return VX_ADAPTER_INTEGRATED;
    }
    return 0u; // discrete
}

static bool luid_seen(const VxAdapterEntry *entries, uint32_t n, const LUID *luid) {
    for (uint32_t i = 0u; i < n; i++) {
        if (entries[i].desc.AdapterLuid.LowPart == luid->LowPart &&
            entries[i].desc.AdapterLuid.HighPart == luid->HighPart) {
            return true;
        }
    }
    return false;
}

// Collects adapters into `entries`: high-performance preference order first
// (IDXGIFactory6::EnumAdapterByGpuPreference), then any remaining EnumAdapters1 entries
// (notably WARP / software), deduplicated by adapter LUID. Caller releases each entry.adapter.
static uint32_t collect_adapters(VxAdapterEntry *entries, uint32_t cap) {
    IDXGIFactory6 *f = ensure_factory();
    if (!f || !entries || cap == 0u) return 0u;
    uint32_t n = 0u;

    for (UINT i = 0u;; i++) {
        IDXGIAdapter1 *ad = NULL;
        HRESULT hr = IDXGIFactory6_EnumAdapterByGpuPreference(
            f, i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &IID_IDXGIAdapter1, (void **)&ad);
        if (hr == DXGI_ERROR_NOT_FOUND || FAILED(hr) || !ad) break;
        DXGI_ADAPTER_DESC1 desc;
        memset(&desc, 0, sizeof(desc));
        bool ok = SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &desc));
        if (!ok || luid_seen(entries, n, &desc.AdapterLuid) || n >= cap) {
            COM_RELEASE(ad);
            continue;
        }
        entries[n].adapter = ad;
        entries[n].desc = desc;
        entries[n].flags = classify_adapter(&desc);
        n++;
    }

    for (UINT i = 0u;; i++) {
        IDXGIAdapter1 *ad = NULL;
        HRESULT hr = IDXGIFactory6_EnumAdapters1(f, i, &ad);
        if (hr == DXGI_ERROR_NOT_FOUND || FAILED(hr) || !ad) break;
        DXGI_ADAPTER_DESC1 desc;
        memset(&desc, 0, sizeof(desc));
        bool ok = SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &desc));
        if (!ok || luid_seen(entries, n, &desc.AdapterLuid) || n >= cap) {
            COM_RELEASE(ad);
            continue;
        }
        entries[n].adapter = ad;
        entries[n].desc = desc;
        entries[n].flags = classify_adapter(&desc);
        n++;
    }

    // Default = first non-software adapter (high-performance order); else the first entry.
    uint32_t def = n;
    for (uint32_t i = 0u; i < n; i++) {
        if ((entries[i].flags & VX_ADAPTER_SOFTWARE) == 0u) {
            def = i;
            break;
        }
    }
    if (def == n && n > 0u) def = 0u;
    if (def < n) entries[def].flags |= VX_ADAPTER_DEFAULT;
    return n;
}

uint32_t vx_adapters(VxAdapterInfo *out, uint32_t cap) {
    g_last_error[0] = '\0';
    VxAdapterEntry entries[16];
    uint32_t n = collect_adapters(entries, 16u);
    for (uint32_t i = 0u; i < n; i++) {
        if (out && i < cap) {
            VxAdapterInfo *info = &out[i];
            memset(info, 0, sizeof(*info));
            info->index = i;
            info->flags = entries[i].flags;
            info->dedicated_vram = (uint64_t)entries[i].desc.DedicatedVideoMemory;
            wide_to_utf8(entries[i].desc.Description, info->name, (uint32_t)sizeof(info->name));
        }
        COM_RELEASE(entries[i].adapter);
    }
    return n;
}

// ---------------------------------------------------------------------------
// D3D12 device, pipeline, swapchain
// ---------------------------------------------------------------------------

static bool create_device_on(IDXGIAdapter1 *adapter, ID3D12Device **out) {
    *out = NULL;
    const D3D_FEATURE_LEVEL levels[2] = { D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_0 };
    for (int i = 0; i < 2; i++) {
        HRESULT hr = D3D12CreateDevice((IUnknown *)adapter, levels[i], &IID_ID3D12Device, (void **)out);
        if (SUCCEEDED(hr) && *out) return true;
        *out = NULL;
    }
    return false;
}

static bool create_warp_device(IDXGIFactory6 *f, ID3D12Device **out, DXGI_ADAPTER_DESC1 *desc_out,
                               uint32_t *flags_out) {
    IDXGIAdapter1 *warp = NULL;
    HRESULT hr = IDXGIFactory6_EnumWarpAdapter(f, &IID_IDXGIAdapter1, (void **)&warp);
    if (FAILED(hr) || !warp) return false;
    bool ok = create_device_on(warp, out);
    if (ok) {
        if (desc_out) {
            memset(desc_out, 0, sizeof(*desc_out));
            (void)IDXGIAdapter1_GetDesc1(warp, desc_out);
        }
        if (flags_out) *flags_out = VX_ADAPTER_SOFTWARE;
    }
    COM_RELEASE(warp);
    return ok;
}

static bool create_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER param;
    memset(&param, 0, sizeof(param));
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    param.Constants.Num32BitValues = 4u;
    param.Constants.ShaderRegister = 0u;
    param.Constants.RegisterSpace = 0u;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 1u;
    rsd.pParameters = &param;
    rsd.NumStaticSamplers = 0u;
    rsd.pStaticSamplers = NULL;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("D3D12SerializeRootSignature failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);

    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->root_sig) {
        vx_set_error("CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        return false;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->root_sig;
    d.VS.pShaderBytecode = vx_dxil_first_light_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_first_light_vs);
    d.PS.pShaderBytecode = vx_dxil_first_light_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_first_light_ps);
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = FALSE;
    d.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = FALSE;
    d.RasterizerState.DepthClipEnable = FALSE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.DepthStencilState.DepthEnable = FALSE;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->pso);
    if (FAILED(hr) || !a->pso) {
        vx_log("CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->root_sig);
        return false;
    }
    return true;
}

// World PSO: depth test + write on, CCW front faces (right-handed world, +Y up), textured via a
// Texture2DArray plus the sun shadow map, scene constants through a root CBV, and two static
// samplers (trilinear albedo; comparison shadow with opaque-white border = lit outside).
static bool create_world_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[6];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = VX_WORLD_CAMERA_DWORDS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.ShaderRegister = 1u;
    params[1].Constants.RegisterSpace = 0u;
    params[1].Constants.Num32BitValues = VX_WORLD_MODEL_DWORDS;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    // b2: per-frame SceneConstants (root CBV = GPU virtual address, no descriptor slot).
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[2].Descriptor.ShaderRegister = 2u;
    params[2].Descriptor.RegisterSpace = 0u;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // t0: active texture array SRV (table 0), t1: shadow map SRV (table 1). They live in
    // separate heap slots (texture arrays at 1+i, shadow at fixed slot 0), so two 1-SRV tables.
    D3D12_DESCRIPTOR_RANGE srv_ranges[2];
    memset(srv_ranges, 0, sizeof(srv_ranges));
    srv_ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srv_ranges[0].NumDescriptors = 1u;
    srv_ranges[0].BaseShaderRegister = 0u; // t0
    srv_ranges[0].RegisterSpace = 0u;
    srv_ranges[0].OffsetInDescriptorsFromTableStart = 0u;
    srv_ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srv_ranges[1].NumDescriptors = 1u;
    srv_ranges[1].BaseShaderRegister = 1u; // t1
    srv_ranges[1].RegisterSpace = 0u;
    srv_ranges[1].OffsetInDescriptorsFromTableStart = 0u;

    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[3].DescriptorTable.NumDescriptorRanges = 1u;
    params[3].DescriptorTable.pDescriptorRanges = &srv_ranges[0];
    params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[4].DescriptorTable.NumDescriptorRanges = 1u;
    params[4].DescriptorTable.pDescriptorRanges = &srv_ranges[1];
    params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // b3: local light buffer (64 x 32 B, root CBV, pixel visibility).
    params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[5].Descriptor.ShaderRegister = 3u;
    params[5].Descriptor.RegisterSpace = 0u;
    params[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC samplers[2];
    memset(samplers, 0, sizeof(samplers));
    // s0: albedo 8x anisotropic sampler (wrap UV, clamp array slice).
    samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
    samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].MipLODBias = 0.0f;
    samplers[0].MaxAnisotropy = 8u;
    samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    samplers[0].BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    samplers[0].MinLOD = 0.0f;
    samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
    samplers[0].ShaderRegister = 0u;
    samplers[0].RegisterSpace = 0u;
    samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    // s1: shadow comparison sampler: hardware PCF, LESS_EQUAL, opaque-white border => taps
    // outside the shadow map compare 1.0 against the reference and return fully lit (1.0).
    samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR;
    samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].MipLODBias = 0.0f;
    samplers[1].MaxAnisotropy = 1u;
    samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    samplers[1].MinLOD = 0.0f;
    samplers[1].MaxLOD = 0.0f;
    samplers[1].ShaderRegister = 1u;
    samplers[1].RegisterSpace = 0u;
    samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 6u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 2u;
    rsd.pStaticSamplers = samplers;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("world root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);

    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->world_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->world_root_sig) {
        vx_log("world CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->world_root_sig);
        return false;
    }

    const D3D12_INPUT_ELEMENT_DESC il[6] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, (UINT)offsetof(VxWorldVertex, pos),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "NORMAL", 0u, DXGI_FORMAT_R8G8B8A8_SNORM, 0u, (UINT)offsetof(VxWorldVertex, normal),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        // Byte 3 of the normal is the flags byte: AO bits + cutout/translucent flags. Input
        // elements may overlap the same bytes; NORMAL.w is ignored by the shader.
        { "TEXFLAGS", 0u, DXGI_FORMAT_R8_UINT, 0u, (UINT)offsetof(VxWorldVertex, flags),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "TEXCOORD", 0u, DXGI_FORMAT_R32G32_FLOAT, 0u, (UINT)offsetof(VxWorldVertex, uv),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "TEXLAYER", 0u, DXGI_FORMAT_R32_UINT, 0u, (UINT)offsetof(VxWorldVertex, layer),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "COLOR", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, (UINT)offsetof(VxWorldVertex, tint),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->world_root_sig;
    d.VS.pShaderBytecode = vx_dxil_world_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_world_vs);
    d.PS.pShaderBytecode = vx_dxil_world_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_world_ps);
    d.InputLayout.pInputElementDescs = il;
    d.InputLayout.NumElements = 6u;
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = FALSE;
    d.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    d.RasterizerState.FrontCounterClockwise = TRUE; // CCW from outside is front-facing
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT; // linear HDR scene target
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->world_pso);
    if (FAILED(hr) || !a->world_pso) {
        vx_log("world CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->world_pso);
        COM_RELEASE(a->world_root_sig);
        return false;
    }

    // Translucent variant: same root signature/shaders/input layout, alpha blend SRC_ALPHA /
    // INV_SRC_ALPHA, depth test on but depth write off (drawn back-to-front after opaque).
    D3D12_GRAPHICS_PIPELINE_STATE_DESC bd = d;
    bd.BlendState.RenderTarget[0].BlendEnable = TRUE;
    bd.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    bd.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    bd.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    bd.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    bd.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    bd.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    bd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &bd, &IID_ID3D12PipelineState,
                                                 (void **)&a->world_blend_pso);
    if (FAILED(hr) || !a->world_blend_pso) {
        vx_log("world blend CreateGraphicsPipelineState failed (0x%08lX); translucent draws fall back to opaque",
               (unsigned long)hr);
        COM_RELEASE(a->world_blend_pso);
    }
    return true;
}

// Water/glass translucent PSO: same camera/model root constants, scene CBV and albedo/shadow
// SRV tables as the world PSO, plus two extra 1-SRV tables for the opaque scene copy (t2, used
// for refraction) and the scene depth buffer (t3, used for depth-based absorption). Alpha
// blend SRC_ALPHA / INV_SRC_ALPHA, depth test on, depth write off, renders into the HDR scene.
static bool create_water_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[8];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.Num32BitValues = VX_WORLD_CAMERA_DWORDS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.ShaderRegister = 1u;
    params[1].Constants.Num32BitValues = VX_WORLD_MODEL_DWORDS;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[2].Descriptor.ShaderRegister = 2u;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_DESCRIPTOR_RANGE ranges[4];
    memset(ranges, 0, sizeof(ranges));
    for (uint32_t i = 0u; i < 4u; i++) {
        ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ranges[i].NumDescriptors = 1u;
        ranges[i].BaseShaderRegister = i; // t0 albedo, t1 shadow, t2 scene copy, t3 scene depth
        ranges[i].RegisterSpace = 0u;
        ranges[i].OffsetInDescriptorsFromTableStart = 0u;
        params[3u + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[3u + i].DescriptorTable.NumDescriptorRanges = 1u;
        params[3u + i].DescriptorTable.pDescriptorRanges = &ranges[i];
        params[3u + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    // b3: local light buffer (same 64 x 32 B layout as the world PSO).
    params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[7].Descriptor.ShaderRegister = 3u;
    params[7].Descriptor.RegisterSpace = 0u;
    params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC samplers[2];
    memset(samplers, 0, sizeof(samplers));
    samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
    samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].MipLODBias = 0.0f;
    samplers[0].MaxAnisotropy = 8u;
    samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    samplers[0].BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    samplers[0].MinLOD = 0.0f;
    samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
    samplers[0].ShaderRegister = 0u;
    samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR;
    samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    samplers[1].MinLOD = 0.0f;
    samplers[1].MaxLOD = 0.0f;
    samplers[1].ShaderRegister = 1u;
    samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 8u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 2u;
    rsd.pStaticSamplers = samplers;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("water root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->water_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->water_root_sig) {
        vx_log("water CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->water_root_sig);
        return false;
    }

    const D3D12_INPUT_ELEMENT_DESC il[6] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, (UINT)offsetof(VxWorldVertex, pos),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "NORMAL", 0u, DXGI_FORMAT_R8G8B8A8_SNORM, 0u, (UINT)offsetof(VxWorldVertex, normal),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "TEXFLAGS", 0u, DXGI_FORMAT_R8_UINT, 0u, (UINT)offsetof(VxWorldVertex, flags),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "TEXCOORD", 0u, DXGI_FORMAT_R32G32_FLOAT, 0u, (UINT)offsetof(VxWorldVertex, uv),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "TEXLAYER", 0u, DXGI_FORMAT_R32_UINT, 0u, (UINT)offsetof(VxWorldVertex, layer),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "COLOR", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, (UINT)offsetof(VxWorldVertex, tint),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->water_root_sig;
    d.VS.pShaderBytecode = vx_dxil_water_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_water_vs);
    d.PS.pShaderBytecode = vx_dxil_water_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_water_ps);
    d.InputLayout.pInputElementDescs = il;
    d.InputLayout.NumElements = 6u;
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = TRUE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    d.RasterizerState.FrontCounterClockwise = TRUE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->water_pso);
    if (FAILED(hr) || !a->water_pso) {
        vx_log("water CreateGraphicsPipelineState failed (0x%08lX); using the translucent world PSO", (unsigned long)hr);
        COM_RELEASE(a->water_pso);
        COM_RELEASE(a->water_root_sig);
        return false;
    }
    return true;
}

// 3D FX emitter PSO: procedural HDR particle billboards (fx.hlsl) drawn into the RGBA16F HDR
// scene target after opaque/translucent meshes. Root signature: one b0 root-constant block of
// VX_FX_CONST_DWORDS (52) dwords = emitter params + camera basis/aspect/height + time + view_proj.
// No input layout (SV_VertexID quad + SV_InstanceID particle), no SRVs/samplers. Blend ONE/ONE
// (additive HDR), depth test LESS with depth write off (compatible with both the writable depth
// state after opaque draws and the read-only DEPTH_READ DSV after translucent water draws).
static bool create_fx_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[1];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = VX_FX_CONST_DWORDS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 1u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 0u;
    rsd.pStaticSamplers = NULL;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("fx root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->fx_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->fx_root_sig) {
        vx_log("fx CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->fx_root_sig);
        return false;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->fx_root_sig;
    d.VS.pShaderBytecode = vx_dxil_fx_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_fx_vs);
    d.PS.pShaderBytecode = vx_dxil_fx_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_fx_ps);
    d.InputLayout.pInputElementDescs = NULL;
    d.InputLayout.NumElements = 0u;
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = TRUE;
    d.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = TRUE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT; // linear HDR scene target
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->fx_pso);
    if (FAILED(hr) || !a->fx_pso) {
        vx_log("fx CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->fx_pso);
        COM_RELEASE(a->fx_root_sig);
        return false;
    }
    return true;
}

static bool ensure_fx_pipeline(VxApp *a) {
    if (!a) return false;
    if (a->fx_pso && a->fx_root_sig) {
        a->has_fx = true;
        return true;
    }
    if (a->fx_tried) return false;
    a->fx_tried = true;
    if (!create_fx_pipeline(a)) {
        a->has_fx = false;
        vx_set_error("vx_fx_draw: FX emitter pipeline unavailable");
        return false;
    }
    a->has_fx = true;
    return true;
}

// HDR post chain: root constants b0 (12 dwords: threshold/intensity/sat/contrast, warmth/
// vignette/aspect/exposure, blur dir + source texel), seven 1-SRV tables (t0 source, t1 half
// bloom, t2 quarter bloom, t3 scene depth for DOF/particles, t4 god rays, t5 LUT strip, t6 user
// overlay image), root CBV b1 (scene constants for DOF/filters/particles/LUT/split/sharpen/
// overlay/lens dirt) and one linear clamp sampler s0. Passes that write the RGBA16F targets use
// bright/down/blur/godray PSOs; composite_ps also composites the procedural atmosphere particles
// in linear HDR (after DOF, pre-exposure); the final composite targets the swapchain (or still)
// sRGB RTV.
static bool create_post_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[9];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = VX_POST_CONST_DWORDS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_DESCRIPTOR_RANGE ranges[7];
    memset(ranges, 0, sizeof(ranges));
    for (uint32_t i = 0u; i < 7u; i++) {
        ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ranges[i].NumDescriptors = 1u;
        ranges[i].BaseShaderRegister = i; // t0 source, t1 half bloom, t2 quarter bloom, t3 depth,
                                          // t4 god rays, t5 LUT, t6 overlay image
        ranges[i].RegisterSpace = 0u;
        ranges[i].OffsetInDescriptorsFromTableStart = 0u;
        params[1u + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1u + i].DescriptorTable.NumDescriptorRanges = 1u;
        params[1u + i].DescriptorTable.pDescriptorRanges = &ranges[i];
        params[1u + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[8].Descriptor.ShaderRegister = 1u;
    params[8].Descriptor.RegisterSpace = 0u;
    params[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC smp;
    memset(&smp, 0, sizeof(smp));
    smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    smp.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    smp.MinLOD = 0.0f;
    smp.MaxLOD = D3D12_FLOAT32_MAX;
    smp.ShaderRegister = 0u;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 9u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 1u;
    rsd.pStaticSamplers = &smp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("post root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->post_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->post_root_sig) {
        vx_log("post CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->post_root_sig);
        return false;
    }

    const struct {
        const uint8_t *code;
        size_t len;
        DXGI_FORMAT rtv;
        ID3D12PipelineState **out;
    } passes[7] = {
        { vx_dxil_bright_ps, sizeof(vx_dxil_bright_ps), DXGI_FORMAT_R11G11B10_FLOAT, &a->post_bright_pso },
        { vx_dxil_down_ps, sizeof(vx_dxil_down_ps), DXGI_FORMAT_R11G11B10_FLOAT, &a->post_down_pso },
        { vx_dxil_blur_ps, sizeof(vx_dxil_blur_ps), DXGI_FORMAT_R11G11B10_FLOAT, &a->post_blur_pso },
        { vx_dxil_godray_ps, sizeof(vx_dxil_godray_ps), DXGI_FORMAT_R11G11B10_FLOAT, &a->post_godray_pso },
        { vx_dxil_composite_ps, sizeof(vx_dxil_composite_ps), DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, &a->post_composite_pso },
        { vx_dxil_fxaa_ps, sizeof(vx_dxil_fxaa_ps), DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, &a->post_fxaa_pso },
        { vx_dxil_style_ps, sizeof(vx_dxil_style_ps), DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, &a->post_style_pso },
    };
    for (uint32_t i = 0u; i < 7u; i++) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
        memset(&d, 0, sizeof(d));
        d.pRootSignature = a->post_root_sig;
        d.VS.pShaderBytecode = vx_dxil_post_vs;
        d.VS.BytecodeLength = sizeof(vx_dxil_post_vs);
        d.PS.pShaderBytecode = passes[i].code;
        d.PS.BytecodeLength = passes[i].len;
        d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        d.SampleMask = UINT_MAX;
        d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        d.RasterizerState.DepthClipEnable = FALSE;
        d.DepthStencilState.DepthEnable = FALSE;
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        d.NumRenderTargets = 1u;
        d.RTVFormats[0] = passes[i].rtv;
        d.SampleDesc.Count = 1u;
        d.SampleDesc.Quality = 0u;
        hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)passes[i].out);
        if (FAILED(hr) || !*passes[i].out) {
            vx_log("post CreateGraphicsPipelineState(%u) failed (0x%08lX)", i, (unsigned long)hr);
            COM_RELEASE(*passes[i].out);
            return false;
        }
    }
    return true;
}

// Sky PSO: SV_VertexID fullscreen triangle at z = 1.0 (far plane), one root CBV (b0 =
// SceneConstants), Early-Z LESS_EQUAL depth test with depth write off so it runs AFTER opaque
// terrain and only shades pixels whose depth is still 1.0 (sky/clear).
static bool create_sky_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER param;
    memset(&param, 0, sizeof(param));
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    param.Descriptor.ShaderRegister = 0u;
    param.Descriptor.RegisterSpace = 0u;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 1u;
    rsd.pParameters = &param;
    rsd.NumStaticSamplers = 0u;
    rsd.pStaticSamplers = NULL;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("sky root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);

    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->sky_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->sky_root_sig) {
        vx_log("sky CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->sky_root_sig);
        return false;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->sky_root_sig;
    d.VS.pShaderBytecode = vx_dxil_sky_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_sky_vs);
    d.PS.pShaderBytecode = vx_dxil_sky_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_sky_ps);
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = FALSE;
    d.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = FALSE;
    d.RasterizerState.DepthClipEnable = FALSE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT; // linear HDR scene target
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->sky_pso);
    if (FAILED(hr) || !a->sky_pso) {
        vx_log("sky CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->sky_pso);
        COM_RELEASE(a->sky_root_sig);
        return false;
    }
    return true;
}

// Shadow PSO: position-only VS (no PS, no render targets), depth-only into the D32_FLOAT
// shadow map, no back-face culling so single-sided leaf/plant quads still cast.
static bool create_shadow_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[2];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = VX_SHADOW_LIGHT_DWORDS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.ShaderRegister = 1u;
    params[1].Constants.RegisterSpace = 0u;
    params[1].Constants.Num32BitValues = VX_SHADOW_MODEL_DWORDS;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 2u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 0u;
    rsd.pStaticSamplers = NULL;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("shadow root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);

    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->shadow_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->shadow_root_sig) {
        vx_log("shadow CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->shadow_root_sig);
        return false;
    }

    const D3D12_INPUT_ELEMENT_DESC il[1] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, (UINT)offsetof(VxWorldVertex, pos),
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->shadow_root_sig;
    d.VS.pShaderBytecode = vx_dxil_shadow_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_shadow_vs);
    d.InputLayout.pInputElementDescs = il;
    d.InputLayout.NumElements = 1u;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = FALSE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.RasterizerState.DepthBias = 0;
    d.RasterizerState.SlopeScaledDepthBias = 0.0f;
    d.RasterizerState.DepthBiasClamp = 0.0f;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 0u;
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->shadow_pso);
    if (FAILED(hr) || !a->shadow_pso) {
        vx_log("shadow CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->shadow_pso);
        COM_RELEASE(a->shadow_root_sig);
        return false;
    }
    return true;
}

// 2D UI PSO: pixel-space quads + glyph atlas. Root constants b0 = (screen_w, screen_h, 0, 0),
// descriptor table t0 = UI atlas SRV, static linear clamp sampler s0. Premultiplied alpha blend
// (ONE / INV_SRC_ALPHA), depth test/write off, no back-face culling, viewport-sized scissor.
static bool create_ui_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[2];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = 4u;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_DESCRIPTOR_RANGE range;
    memset(&range, 0, sizeof(range));
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1u;
    range.BaseShaderRegister = 0u; // t0
    range.RegisterSpace = 0u;
    range.OffsetInDescriptorsFromTableStart = 0u;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1u;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC smp;
    memset(&smp, 0, sizeof(smp));
    smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.MipLODBias = 0.0f;
    smp.MaxAnisotropy = 1u;
    smp.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    smp.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    smp.MinLOD = 0.0f;
    smp.MaxLOD = D3D12_FLOAT32_MAX;
    smp.ShaderRegister = 0u;
    smp.RegisterSpace = 0u;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 2u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 1u;
    rsd.pStaticSamplers = &smp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("ui root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->ui_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->ui_root_sig) {
        vx_log("ui CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->ui_root_sig);
        return false;
    }

    const D3D12_INPUT_ELEMENT_DESC il[3] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32_FLOAT, 0u, 0u, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "TEXCOORD", 0u, DXGI_FORMAT_R32G32_FLOAT, 0u, 8u, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
        { "COLOR", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 16u, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->ui_root_sig;
    d.VS.pShaderBytecode = vx_dxil_ui2d_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_ui2d_vs);
    d.PS.pShaderBytecode = vx_dxil_ui2d_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_ui2d_ps);
    d.InputLayout.pInputElementDescs = il;
    d.InputLayout.NumElements = 3u;
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = TRUE;
    d.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE; // PS outputs premultiplied alpha
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = FALSE;
    d.RasterizerState.DepthClipEnable = FALSE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.DepthStencilState.DepthEnable = FALSE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState, (void **)&a->ui_pso);
    if (FAILED(hr) || !a->ui_pso) {
        vx_log("ui CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->ui_pso);
        COM_RELEASE(a->ui_root_sig);
        return false;
    }
    return true;
}

// Live 2D UI image PSO: one textured pixel-space quad generated from SV_VertexID (6 triangle-list
// vertices, no vertex buffer / input layout). Root constants b0 = 8 dwords (rect x, y, w, h;
// opacity, viewport_w, viewport_h, unused), descriptor table t0 = live UI image SRV (slot 79),
// static linear clamp sampler s0. Same premultiplied alpha blend (ONE / INV_SRC_ALPHA),
// rasterizer and depth-off state as the UI PSO; sRGB RTV (B8G8R8A8_UNORM_SRGB).
static bool create_ui_image_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[2];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = 8u;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_DESCRIPTOR_RANGE range;
    memset(&range, 0, sizeof(range));
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1u;
    range.BaseShaderRegister = 0u; // t0
    range.RegisterSpace = 0u;
    range.OffsetInDescriptorsFromTableStart = 0u;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1u;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC smp;
    memset(&smp, 0, sizeof(smp));
    smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.MipLODBias = 0.0f;
    smp.MaxAnisotropy = 1u;
    smp.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    smp.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    smp.MinLOD = 0.0f;
    smp.MaxLOD = D3D12_FLOAT32_MAX;
    smp.ShaderRegister = 0u;
    smp.RegisterSpace = 0u;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 2u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 1u;
    rsd.pStaticSamplers = &smp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("ui image root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->ui_image_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->ui_image_root_sig) {
        vx_log("ui image CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->ui_image_root_sig);
        return false;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->ui_image_root_sig;
    d.VS.pShaderBytecode = vx_dxil_ui_image_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_ui_image_vs);
    d.PS.pShaderBytecode = vx_dxil_ui_image_ps;
    d.PS.BytecodeLength = sizeof(vx_dxil_ui_image_ps);
    d.InputLayout.pInputElementDescs = NULL;
    d.InputLayout.NumElements = 0u;
    d.BlendState.AlphaToCoverageEnable = FALSE;
    d.BlendState.IndependentBlendEnable = FALSE;
    d.BlendState.RenderTarget[0].BlendEnable = TRUE;
    d.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    d.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE; // PS outputs premultiplied alpha
    d.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    d.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    d.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = FALSE;
    d.RasterizerState.DepthClipEnable = FALSE;
    d.RasterizerState.MultisampleEnable = FALSE;
    d.RasterizerState.AntialiasedLineEnable = FALSE;
    d.DepthStencilState.DepthEnable = FALSE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = FALSE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    d.DSVFormat = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;

    hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState,
                                                  (void **)&a->ui_image_pso);
    if (FAILED(hr) || !a->ui_image_pso) {
        vx_log("ui image CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->ui_image_pso);
        COM_RELEASE(a->ui_image_root_sig);
        return false;
    }
    return true;
}

// Creates the UI atlas texture (1024x1024 RGBA8 UNORM, initial upload of opaque RGB / transparent
// alpha with texel (0,0) opaque white), its SRV in heap slot VX_SRV_UI_SLOT, a CPU-side 4 MB
// atlas mirror written by vx_text.c, per-back-buffer mapped 4 MB UPLOAD staging buffers (so CPU
// writes never race with an in-flight GPU CopyTextureRegion), the per-back-buffer vertex ring
// and the shared quad index pattern. Requires the upload path and the SRV heap.
static bool create_ui_resources(VxApp *a) {
    if (!a || !a->device || !a->srv_heap) return false;

    a->ui_atlas_cpu = (uint8_t *)malloc(VX_UI_ATLAS_BYTES);
    if (!a->ui_atlas_cpu) {
        vx_set_error("UI atlas CPU mirror allocation failed");
        goto fail;
    }
    memset(a->ui_atlas_cpu, 0, VX_UI_ATLAS_BYTES);
    a->ui_atlas_cpu[0] = 0xFFu; // solid-fill texel (0,0): coverage 1.0 (swizzled to (1,1,1,1))

    for (uint32_t bi = 0u; bi < VX_SWAPCHAIN_BUFFERS; bi++) {
        a->ui_atlas_upload[bi] = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                        D3D12_RESOURCE_STATE_GENERIC_READ,
                                                        (uint64_t)VX_UI_ATLAS_BYTES);
        if (!a->ui_atlas_upload[bi]) {
            vx_set_error("UI atlas upload buffer allocation failed");
            goto fail;
        }
        void *mapped_u = NULL;
        if (FAILED(ID3D12Resource_Map(a->ui_atlas_upload[bi], 0u, NULL, &mapped_u)) || !mapped_u) {
            vx_set_error("UI atlas upload buffer map failed");
            goto fail;
        }
        a->ui_atlas_mapped[bi] = (uint8_t *)mapped_u;
    }
    memcpy(a->ui_atlas_mapped[0], a->ui_atlas_cpu, VX_UI_ATLAS_BYTES);

    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC td;
    memset(&td, 0, sizeof(td));
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = VX_UI_ATLAS_DIM;
    td.Height = VX_UI_ATLAS_DIM;
    td.DepthOrArraySize = 1u;
    td.MipLevels = 1u;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    td.Flags = D3D12_RESOURCE_FLAG_NONE;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &td,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource,
                                                      (void **)&a->ui_atlas);
    if (FAILED(hr) || !a->ui_atlas) {
        vx_set_error("CreateCommittedResource(ui atlas) failed (0x%08lX)", (unsigned long)hr);
        goto fail;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1,
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1,
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1,
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0);
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, a->ui_atlas, &srv, srv_cpu_handle(a, VX_SRV_UI_SLOT));

    // Full initial upload (COPY_DEST -> PIXEL_SHADER_RESOURCE for the atlas lifetime).
    if (!upload_begin(a)) goto fail;
    D3D12_TEXTURE_COPY_LOCATION src;
    memset(&src, 0, sizeof(src));
    src.pResource = a->ui_atlas_upload[0];
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0u;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UNORM;
    src.PlacedFootprint.Footprint.Width = VX_UI_ATLAS_DIM;
    src.PlacedFootprint.Footprint.Height = VX_UI_ATLAS_DIM;
    src.PlacedFootprint.Footprint.Depth = 1u;
    src.PlacedFootprint.Footprint.RowPitch =
        (UINT)align_up_u64(VX_UI_ATLAS_DIM, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
    D3D12_TEXTURE_COPY_LOCATION dst;
    memset(&dst, 0, sizeof(dst));
    dst.pResource = a->ui_atlas;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0u;
    ID3D12GraphicsCommandList_CopyTextureRegion(a->upload_cmd, &dst, 0u, 0u, 0u, &src, NULL);
    barrier_transition(a->upload_cmd, a->ui_atlas, D3D12_RESOURCE_STATE_COPY_DEST,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (!upload_end(a)) goto fail;

    // Per-back-buffer UI vertex ring: VX_UI_SLOT_VERTICES * 20 B per swapchain buffer, mapped.
    a->ui_vb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                      (uint64_t)VX_SWAPCHAIN_BUFFERS * (uint64_t)VX_UI_SLOT_VERTICES *
                                          VX_UI_VERTEX_BYTES);
    if (!a->ui_vb) {
        vx_set_error("UI vertex ring allocation failed");
        goto fail;
    }
    void *mapped = NULL;
    if (FAILED(ID3D12Resource_Map(a->ui_vb, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("UI vertex ring map failed");
        goto fail;
    }
    a->ui_vb_mapped = (uint8_t *)mapped;

    // Shared quad index pattern 0,1,2, 0,2,3 repeated up to VX_MAX_UI_VERTICES / 4 quads,
    // plus the shared canonical world-quad index buffer (VX_SHARED_QUAD_MAX_VERTS / 4 quads).
    // Both live in DEFAULT GPU VRAM (uploaded once at init via temporary staging buffers) so
    // GPU index fetches never traverse PCIe/system RAM.
    size_t quad_cap = (size_t)VX_MAX_UI_VERTICES / 4u;
    size_t ib_bytes = quad_cap * 6u * sizeof(uint32_t);
    size_t wquad_cap = (size_t)VX_SHARED_QUAD_MAX_VERTS / 4u;
    size_t wib_bytes = wquad_cap * 6u * sizeof(uint32_t);
    ID3D12Resource *ui_ib_up = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                      D3D12_RESOURCE_STATE_GENERIC_READ, (uint64_t)ib_bytes);
    ID3D12Resource *wib_up = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                    D3D12_RESOURCE_STATE_GENERIC_READ, (uint64_t)wib_bytes);
    a->ui_ib = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON,
                                      (uint64_t)ib_bytes);
    a->world_quad_ib = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON,
                                              (uint64_t)wib_bytes);
    if (!ui_ib_up || !wib_up || !a->ui_ib || !a->world_quad_ib) {
        COM_RELEASE(ui_ib_up);
        COM_RELEASE(wib_up);
        vx_set_error("static index buffer allocation failed");
        goto fail;
    }
    mapped = NULL;
    if (FAILED(ID3D12Resource_Map(ui_ib_up, 0u, NULL, &mapped)) || !mapped) {
        COM_RELEASE(ui_ib_up);
        COM_RELEASE(wib_up);
        vx_set_error("UI index buffer staging map failed");
        goto fail;
    }
    uint32_t *idx = (uint32_t *)mapped;
    for (size_t q = 0u; q < quad_cap; q++) {
        uint32_t base = (uint32_t)(q * 4u);
        idx[q * 6u + 0u] = base;
        idx[q * 6u + 1u] = base + 1u;
        idx[q * 6u + 2u] = base + 2u;
        idx[q * 6u + 3u] = base;
        idx[q * 6u + 4u] = base + 2u;
        idx[q * 6u + 5u] = base + 3u;
    }
    ID3D12Resource_Unmap(ui_ib_up, 0u, NULL);

    mapped = NULL;
    if (FAILED(ID3D12Resource_Map(wib_up, 0u, NULL, &mapped)) || !mapped) {
        COM_RELEASE(ui_ib_up);
        COM_RELEASE(wib_up);
        vx_set_error("shared world quad index buffer staging map failed");
        goto fail;
    }
    idx = (uint32_t *)mapped;
    for (size_t q = 0u; q < wquad_cap; q++) {
        uint32_t base = (uint32_t)(q * 4u);
        idx[q * 6u + 0u] = base;
        idx[q * 6u + 1u] = base + 1u;
        idx[q * 6u + 2u] = base + 2u;
        idx[q * 6u + 3u] = base;
        idx[q * 6u + 4u] = base + 2u;
        idx[q * 6u + 5u] = base + 3u;
    }
    ID3D12Resource_Unmap(wib_up, 0u, NULL);

    if (!upload_begin(a)) {
        COM_RELEASE(ui_ib_up);
        COM_RELEASE(wib_up);
        goto fail;
    }
    ID3D12GraphicsCommandList_CopyBufferRegion(a->upload_cmd, a->ui_ib, 0u, ui_ib_up, 0u, (UINT64)ib_bytes);
    ID3D12GraphicsCommandList_CopyBufferRegion(a->upload_cmd, a->world_quad_ib, 0u, wib_up, 0u, (UINT64)wib_bytes);
    D3D12_RESOURCE_BARRIER ib_bars[2];
    memset(ib_bars, 0, sizeof(ib_bars));
    ib_bars[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    ib_bars[0].Transition.pResource = a->ui_ib;
    ib_bars[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    ib_bars[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    ib_bars[0].Transition.StateAfter = D3D12_RESOURCE_STATE_INDEX_BUFFER;
    ib_bars[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    ib_bars[1].Transition.pResource = a->world_quad_ib;
    ib_bars[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    ib_bars[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    ib_bars[1].Transition.StateAfter = D3D12_RESOURCE_STATE_INDEX_BUFFER;
    ID3D12GraphicsCommandList_ResourceBarrier(a->upload_cmd, 2u, ib_bars);
    bool ib_ok = upload_end(a);
    COM_RELEASE(ui_ib_up);
    COM_RELEASE(wib_up);
    if (!ib_ok) {
        vx_set_error("static index buffer upload failed");
        goto fail;
    }

    a->text = vx_text_create(a->ui_atlas_cpu);
    if (!a->text) {
        vx_set_error("UI text engine initialization failed");
        goto fail;
    }
    return true;

fail:
    if (a->text) {
        vx_text_destroy(a->text);
        a->text = NULL;
    }
    COM_RELEASE(a->world_quad_ib);
    COM_RELEASE(a->ui_ib);
    if (a->ui_vb && a->ui_vb_mapped) {
        ID3D12Resource_Unmap(a->ui_vb, 0u, NULL);
        a->ui_vb_mapped = NULL;
    }
    COM_RELEASE(a->ui_vb);
    COM_RELEASE(a->ui_atlas);
    for (uint32_t bi = 0u; bi < VX_SWAPCHAIN_BUFFERS; bi++) {
        if (a->ui_atlas_upload[bi] && a->ui_atlas_mapped[bi]) {
            ID3D12Resource_Unmap(a->ui_atlas_upload[bi], 0u, NULL);
            a->ui_atlas_mapped[bi] = NULL;
        }
        COM_RELEASE(a->ui_atlas_upload[bi]);
    }
    free(a->ui_atlas_cpu);
    a->ui_atlas_cpu = NULL;
    return false;
}

static D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle(VxApp *a, uint32_t slot) {
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(a->rtv_heap, &h);
    h.ptr += (SIZE_T)slot * (SIZE_T)a->rtv_inc;
    return h;
}

static bool create_rtvs(VxApp *a) {
    D3D12_RENDER_TARGET_VIEW_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    for (uint32_t i = 0u; i < a->buffer_count; i++) {
        HRESULT hr = IDXGISwapChain3_GetBuffer(a->swapchain, i, &IID_ID3D12Resource, (void **)&a->sc_bufs[i]);
        if (FAILED(hr) || !a->sc_bufs[i]) {
            vx_set_error("IDXGISwapChain3::GetBuffer(%u) failed (0x%08lX)", i, (unsigned long)hr);
            return false;
        }
        ID3D12Device_CreateRenderTargetView(a->device, a->sc_bufs[i], &rd, rtv_handle(a, i));
    }
    return true;
}

// DSV heap slots: 0 = writable scene D32_FLOAT depth (recreated on resize), 1 = fixed shadow
// map, 2 = read-only view of the scene depth for the translucent water/glass pass.
static D3D12_CPU_DESCRIPTOR_HANDLE dsv_slot_handle(VxApp *a, uint32_t slot) {
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(a->dsv_heap, &h);
    UINT inc = ID3D12Device_GetDescriptorHandleIncrementSize(a->device, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    h.ptr += (SIZE_T)slot * (SIZE_T)inc;
    return h;
}

static D3D12_CPU_DESCRIPTOR_HANDLE dsv_handle(VxApp *a) { return dsv_slot_handle(a, 0u); }
static D3D12_CPU_DESCRIPTOR_HANDLE shadow_dsv_handle(VxApp *a) { return dsv_slot_handle(a, 1u); }
static D3D12_CPU_DESCRIPTOR_HANDLE dsv_ro_handle(VxApp *a) { return dsv_slot_handle(a, 2u); }

static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu_handle(VxApp *a, uint32_t slot) {
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(a->srv_heap, &h);
    h.ptr += (SIZE_T)slot * (SIZE_T)a->srv_inc;
    return h;
}

static D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu_handle(VxApp *a, uint32_t slot) {
    D3D12_GPU_DESCRIPTOR_HANDLE h;
    ID3D12DescriptorHeap_GetGPUDescriptorHandleForHeapStart(a->srv_heap, &h);
    h.ptr += (SIZE_T)slot * (SIZE_T)a->srv_inc;
    return h;
}

// Creates the depth views for `res` (D32_FLOAT): writable DSV (heap slot 0), read-only DSV
// (slot 2, used while the translucent pass depth-tests and samples the scene depth) and the
// R32_FLOAT SRV (SRV heap slot 67). Shared by the live depth target and the still renderer.
static void create_depth_views(VxApp *a, ID3D12Resource *res) {
    if (!a || !res || !a->device || !a->dsv_heap) return;
    D3D12_DEPTH_STENCIL_VIEW_DESC dd;
    memset(&dd, 0, sizeof(dd));
    dd.Format = DXGI_FORMAT_D32_FLOAT;
    dd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dd.Flags = D3D12_DSV_FLAG_NONE;
    ID3D12Device_CreateDepthStencilView(a->device, res, &dd, dsv_handle(a));
    dd.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
    ID3D12Device_CreateDepthStencilView(a->device, res, &dd, dsv_ro_handle(a));

    if (a->srv_heap) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv;
        memset(&srv, 0, sizeof(srv));
        srv.Format = DXGI_FORMAT_R32_FLOAT; // depth SRV reads D32_FLOAT as R32_FLOAT
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MostDetailedMip = 0u;
        srv.Texture2D.MipLevels = 1u;
        srv.Texture2D.PlaneSlice = 0u;
        srv.Texture2D.ResourceMinLODClamp = 0.0f;
        ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_SCENE_DEPTH_SLOT));
    }
}

// Allocates one D32_FLOAT depth texture (initial DEPTH_WRITE, clear 1.0). Returns NULL on failure.
static ID3D12Resource *create_depth_texture(VxApp *a, uint32_t w, uint32_t h) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;

    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE cv;
    memset(&cv, 0, sizeof(cv));
    cv.Format = DXGI_FORMAT_D32_FLOAT;
    cv.DepthStencil.Depth = 1.0f;
    cv.DepthStencil.Stencil = 0u;

    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("CreateCommittedResource(depth %ux%u) failed (0x%08lX)", w, h, (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    return res;
}

// (Re)creates the D32_FLOAT scene depth buffer and its views. Safe to call on resize after waiting
// for GPU idle; releases the previous texture first.
static bool create_depth(VxApp *a) {
    COM_RELEASE(a->scene_depth);
    if (!a->dsv_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC hd;
        memset(&hd, 0, sizeof(hd));
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        hd.NumDescriptors = 3u; // 0 writable scene depth, 1 shadow map, 2 read-only scene depth
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        HRESULT hr = ID3D12Device_CreateDescriptorHeap(a->device, &hd, &IID_ID3D12DescriptorHeap,
                                                       (void **)&a->dsv_heap);
        if (FAILED(hr) || !a->dsv_heap) {
            vx_set_error("CreateDescriptorHeap(DSV) failed (0x%08lX)", (unsigned long)hr);
            return false;
        }
    }
    a->scene_depth = create_depth_texture(a, a->width, a->height);
    if (!a->scene_depth) return false;
    create_depth_views(a, a->scene_depth);
    return true;
}

// Creates one floating-point render-target texture (initial PIXEL_SHADER_RESOURCE) for the HDR
// scene/copy (RGBA16F) or bloom/god-ray chain (R11G11B10F), with an optimized clear value.
static ID3D12Resource *create_hdr_texture_fmt(VxApp *a, uint32_t w, uint32_t h, DXGI_FORMAT fmt, float clear_a) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = fmt;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv;
    memset(&cv, 0, sizeof(cv));
    cv.Format = fmt;
    cv.Color[0] = 0.020f;
    cv.Color[1] = 0.026f;
    cv.Color[2] = 0.045f;
    cv.Color[3] = clear_a;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("CreateCommittedResource(HDR %ux%u) failed (0x%08lX)", w, h, (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    return res;
}

static ID3D12Resource *create_hdr_texture_a(VxApp *a, uint32_t w, uint32_t h, float clear_a) {
    return create_hdr_texture_fmt(a, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, clear_a);
}

static ID3D12Resource *create_hdr_texture(VxApp *a, uint32_t w, uint32_t h) {
    return create_hdr_texture_fmt(a, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, 1.0f);
}

static ID3D12Resource *create_bloom_texture(VxApp *a, uint32_t w, uint32_t h) {
    return create_hdr_texture_fmt(a, w, h, DXGI_FORMAT_R11G11B10_FLOAT, 1.0f);
}

static void create_hdr_rtv_srv(VxApp *a, ID3D12Resource *res, DXGI_FORMAT fmt, uint32_t rtv_slot, uint32_t srv_slot) {
    D3D12_RENDER_TARGET_VIEW_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.Format = fmt;
    rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    ID3D12Device_CreateRenderTargetView(a->device, res, &rd, rtv_handle(a, rtv_slot));
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = fmt;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, srv_slot));
}

// Creates one B8G8R8A8_UNORM render-target texture (initial PIXEL_SHADER_RESOURCE) for the LDR
// FXAA intermediate: composite writes it through an _SRGB RTV (slot 10, hardware sRGB encode)
// and fxaa_ps samples it through a plain UNORM SRV (slot 75, raw sRGB-encoded values) before
// re-encoding the filtered result onto the swapchain/still sRGB target. Returns NULL on failure.
static ID3D12Resource *create_ldr_texture(VxApp *a, uint32_t w, uint32_t h) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv;
    memset(&cv, 0, sizeof(cv));
    cv.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    cv.Color[0] = 0.020f;
    cv.Color[1] = 0.026f;
    cv.Color[2] = 0.045f;
    cv.Color[3] = 1.0f;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("CreateCommittedResource(LDR %ux%u) failed (0x%08lX)", w, h, (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    return res;
}

static void create_ldr_views_at(VxApp *a, ID3D12Resource *res, uint32_t rtv_slot, uint32_t srv_slot) {
    D3D12_RENDER_TARGET_VIEW_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    ID3D12Device_CreateRenderTargetView(a->device, res, &rd, rtv_handle(a, rtv_slot));
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_B8G8R8A8_UNORM; // raw sRGB-encoded 0..1 values for perceptual FXAA/style
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, srv_slot));
}

// Creates the fixed RTVs/SRVs for the current scene targets: hdr_scene (RTV 3, SRV 68),
// bloom half A/B (RTV 4/5, SRV 69/70), bloom quarter A/B (RTV 6/7, SRV 71/72), scene_copy
// (SRV 66, no RTV), ldr_color (RTV 10 + SRV 75) and ldr_styled (RTV 11 + SRV 76). Shared by
// the live targets and the still renderer (and to restore the live descriptors after a still).
static void create_scene_views(VxApp *a) {
    if (!a || !a->device || !a->rtv_heap || !a->srv_heap) return;
    if (a->ldr_color) create_ldr_views_at(a, a->ldr_color, VX_RTV_LDR_SLOT, VX_SRV_LDR_COLOR_SLOT);
    if (a->ldr_styled) {
        create_ldr_views_at(a, a->ldr_styled, VX_RTV_LDR_STYLED_SLOT, VX_SRV_LDR_STYLED_SLOT);
        // Second RTV view of the same resource with the plain UNORM format: custom .vxshader
        // cards write sRGB-encoded bytes straight through it (no hardware encode/decode).
        D3D12_RENDER_TARGET_VIEW_DESC ru;
        memset(&ru, 0, sizeof(ru));
        ru.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        ru.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        ID3D12Device_CreateRenderTargetView(a->device, a->ldr_styled, &ru,
                                            rtv_handle(a, VX_RTV_LDR_STYLED_UNORM_SLOT));
    }
    if (a->hdr_scene)
        create_hdr_rtv_srv(a, a->hdr_scene, DXGI_FORMAT_R16G16B16A16_FLOAT, VX_RTV_HDR_SLOT, VX_SRV_HDR_SCENE_SLOT);
    if (a->bloom_half[0])
        create_hdr_rtv_srv(a, a->bloom_half[0], DXGI_FORMAT_R11G11B10_FLOAT, VX_RTV_BLOOM_HALF_A_SLOT,
                           VX_SRV_BLOOM_HALF_A_SLOT);
    if (a->bloom_half[1])
        create_hdr_rtv_srv(a, a->bloom_half[1], DXGI_FORMAT_R11G11B10_FLOAT, VX_RTV_BLOOM_HALF_B_SLOT,
                           VX_SRV_BLOOM_HALF_B_SLOT);
    if (a->bloom_quarter[0])
        create_hdr_rtv_srv(a, a->bloom_quarter[0], DXGI_FORMAT_R11G11B10_FLOAT, VX_RTV_BLOOM_QUARTER_A_SLOT,
                           VX_SRV_BLOOM_QUARTER_A_SLOT);
    if (a->bloom_quarter[1])
        create_hdr_rtv_srv(a, a->bloom_quarter[1], DXGI_FORMAT_R11G11B10_FLOAT, VX_RTV_BLOOM_QUARTER_B_SLOT,
                           VX_SRV_BLOOM_QUARTER_B_SLOT);
    if (a->godray_target)
        create_hdr_rtv_srv(a, a->godray_target, DXGI_FORMAT_R11G11B10_FLOAT, VX_RTV_GODRAY_SLOT, VX_SRV_GODRAY_SLOT);
    if (a->scene_copy) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv;
        memset(&srv, 0, sizeof(srv));
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MostDetailedMip = 0u;
        srv.Texture2D.MipLevels = 1u;
        srv.Texture2D.ResourceMinLODClamp = 0.0f;
        ID3D12Device_CreateShaderResourceView(a->device, a->scene_copy, &srv,
                                              srv_cpu_handle(a, VX_SRV_SCENE_COPY_SLOT));
    }
}

// (Re)creates the HDR scene target (client size RGBA16F), the opaque-scene copy used for water
// and glass refraction (client size RGBA16F) and the half/quarter-res bloom ping-pong targets,
// with their RTVs (slots 3..7 + 9 god-ray) and fixed SRV slots 66..72 + 74. Safe on resize after GPU idle.
static bool create_scene_targets(VxApp *a) {
    if (!a || !a->device || !a->rtv_heap || !a->srv_heap) return false;
    COM_RELEASE(a->hdr_scene);
    COM_RELEASE(a->scene_copy);
    COM_RELEASE(a->ldr_color);
    COM_RELEASE(a->ldr_styled);
    COM_RELEASE(a->bloom_half[0]);
    COM_RELEASE(a->bloom_half[1]);
    COM_RELEASE(a->bloom_quarter[0]);
    COM_RELEASE(a->bloom_quarter[1]);
    COM_RELEASE(a->godray_target);
    uint32_t w = a->width > 0u ? a->width : 1u;
    uint32_t h = a->height > 0u ? a->height : 1u;
    a->bloom_half_w = w > 1u ? (w >> 1) : 1u;
    a->bloom_half_h = h > 1u ? (h >> 1) : 1u;
    a->bloom_quarter_w = w > 3u ? (w >> 2) : 1u;
    a->bloom_quarter_h = h > 3u ? (h >> 2) : 1u;

    a->hdr_scene = create_hdr_texture(a, w, h);
    a->scene_copy = create_hdr_texture(a, w, h);
    a->ldr_color = create_ldr_texture(a, w, h);
    a->ldr_styled = create_ldr_texture(a, w, h);
    a->bloom_half[0] = create_bloom_texture(a, a->bloom_half_w, a->bloom_half_h);
    a->bloom_half[1] = create_bloom_texture(a, a->bloom_half_w, a->bloom_half_h);
    a->bloom_quarter[0] = create_bloom_texture(a, a->bloom_quarter_w, a->bloom_quarter_h);
    a->bloom_quarter[1] = create_bloom_texture(a, a->bloom_quarter_w, a->bloom_quarter_h);
    a->godray_target = create_bloom_texture(a, a->bloom_quarter_w, a->bloom_quarter_h);
    if (!a->hdr_scene || !a->scene_copy || !a->ldr_color || !a->ldr_styled || !a->bloom_half[0] ||
        !a->bloom_half[1] || !a->bloom_quarter[0] || !a->bloom_quarter[1] || !a->godray_target) {
        COM_RELEASE(a->hdr_scene);
        COM_RELEASE(a->scene_copy);
        COM_RELEASE(a->ldr_color);
        COM_RELEASE(a->ldr_styled);
        COM_RELEASE(a->bloom_half[0]);
        COM_RELEASE(a->bloom_half[1]);
        COM_RELEASE(a->bloom_quarter[0]);
        COM_RELEASE(a->bloom_quarter[1]);
        COM_RELEASE(a->godray_target);
        return false;
    }
    create_scene_views(a);
    a->hdr_is_psr = true;
    return true;
}

// Creates the fixed VX_SHADOW_MAP_SIZE^2 D32_FLOAT shadow map (initial state DEPTH_WRITE,
// clear value 1.0), its DSV (dsv heap slot 1) and its R32_FLOAT SRV (SRV heap slot 0).
// Called once at init after create_depth (dsv_heap) and the SRV heap exist.
static bool create_shadow_resources(VxApp *a) {
    if (!a->device || !a->dsv_heap || !a->srv_heap) return false;
    if (a->shadow_map) return true;

    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;

    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = VX_SHADOW_MAP_SIZE;
    d.Height = VX_SHADOW_MAP_SIZE;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_D32_FLOAT;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE cv;
    memset(&cv, 0, sizeof(cv));
    cv.Format = DXGI_FORMAT_D32_FLOAT;
    cv.DepthStencil.Depth = 1.0f;
    cv.DepthStencil.Stencil = 0u;

    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
                                                      &IID_ID3D12Resource, (void **)&a->shadow_map);
    if (FAILED(hr) || !a->shadow_map) {
        vx_set_error("CreateCommittedResource(shadow %ux%u) failed (0x%08lX)", VX_SHADOW_MAP_SIZE,
                     VX_SHADOW_MAP_SIZE, (unsigned long)hr);
        COM_RELEASE(a->shadow_map);
        return false;
    }
    a->shadow_in_psr = false;

    D3D12_DEPTH_STENCIL_VIEW_DESC dd;
    memset(&dd, 0, sizeof(dd));
    dd.Format = DXGI_FORMAT_D32_FLOAT;
    dd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dd.Flags = D3D12_DSV_FLAG_NONE;
    ID3D12Device_CreateDepthStencilView(a->device, a->shadow_map, &dd, shadow_dsv_handle(a));

    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R32_FLOAT; // depth SRV reads D32_FLOAT as R32_FLOAT
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, a->shadow_map, &srv, srv_cpu_handle(a, VX_SRV_SHADOW_SLOT));
    return true;
}

// ---------------------------------------------------------------------------
// DXR 1.1 path-traced stills: capability query, global root signature, raytracing state object,
// shader binding table, per-sample constant ring and the accumulation resolve PSO.
// The raster pipelines are untouched; this block is only used by vx_still_render when
// VxSceneParams.pt_samples >= 1 and the device reports raytracing tier 1.1 (and VX_NO_DXR is unset).
// ---------------------------------------------------------------------------

typedef struct VxPtRootSigBlob {
    D3D12_ROOT_PARAMETER params[9];
    D3D12_DESCRIPTOR_RANGE ranges[2];
    D3D12_STATIC_SAMPLER_DESC sampler;
    D3D12_ROOT_SIGNATURE_DESC desc;
} VxPtRootSigBlob;

// Drains D3D12 debug-layer messages into the log (only useful with VX_D3D12_DEBUG=1).
static void pt_log_debug_messages(VxApp *a, const char *tag) {
    if (!a || !a->device || !g_debug_layer) return;
    ID3D12InfoQueue *iq = NULL;
    if (FAILED(ID3D12Device_QueryInterface(a->device, &IID_ID3D12InfoQueue, (void **)&iq)) || !iq) return;
    UINT64 n = ID3D12InfoQueue_GetNumStoredMessages(iq);
    UINT64 start = n > 10u ? n - 10u : 0u;
    for (UINT64 i = start; i < n; i++) {
        SIZE_T len = 0u;
        if (FAILED(ID3D12InfoQueue_GetMessage(iq, i, NULL, &len)) || len == 0u) continue;
        D3D12_MESSAGE *msg = (D3D12_MESSAGE *)malloc(len);
        if (!msg) continue;
        if (SUCCEEDED(ID3D12InfoQueue_GetMessage(iq, i, msg, &len))) {
            vx_log("%s debug[%llu]: %s", tag, (unsigned long long)i, msg->pDescription ? msg->pDescription : "");
        }
        free(msg);
    }
    ID3D12InfoQueue_ClearStoredMessages(iq);
    COM_RELEASE(iq);
}

// Logs a one-line debug-layer summary (stored message count + errors/warnings, with the first
// few problem descriptions) at app destroy. Only active with VX_D3D12_DEBUG=1.
static void pt_log_debug_summary(VxApp *a) {
    if (!a || !a->device || !g_debug_layer) return;
    ID3D12InfoQueue *iq = NULL;
    if (FAILED(ID3D12Device_QueryInterface(a->device, &IID_ID3D12InfoQueue, (void **)&iq)) || !iq) return;
    UINT64 n = ID3D12InfoQueue_GetNumStoredMessages(iq);
    UINT64 errors = 0u;
    UINT64 warns = 0u;
    for (UINT64 i = 0u; i < n; i++) {
        SIZE_T len = 0u;
        if (FAILED(ID3D12InfoQueue_GetMessage(iq, i, NULL, &len)) || len == 0u) continue;
        D3D12_MESSAGE *msg = (D3D12_MESSAGE *)malloc(len);
        if (!msg) continue;
        if (SUCCEEDED(ID3D12InfoQueue_GetMessage(iq, i, msg, &len))) {
            const char *desc = msg->pDescription ? msg->pDescription : "";
            if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
                errors++;
                if (errors <= 8u) vx_log("d3d12 debug ERROR[%llu]: %s", (unsigned long long)i, desc);
            } else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING) {
                // The raster path's buffer-creation initial-state warning is expected/benign.
                if (strstr(desc, "Ignoring InitialState") == NULL) {
                    warns++;
                    if (warns <= 8u) vx_log("d3d12 debug WARNING[%llu]: %s", (unsigned long long)i, desc);
                }
            }
        }
        free(msg);
    }
    vx_log("d3d12 debug: %llu stored messages, %llu errors, %llu warnings (excluding legacy Ignoring InitialState)",
           (unsigned long long)n, (unsigned long long)errors, (unsigned long long)warns);
    COM_RELEASE(iq);
}

static bool pt_serialize_root_sig(VxApp *a, const D3D12_ROOT_SIGNATURE_DESC *rsd, const char *what,
                                  ID3D12RootSignature **out) {
    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_log("pt %s root signature serialize failed (0x%08lX): %s", what, (unsigned long)hr,
               (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature, (void **)out);
    COM_RELEASE(sig);
    if (FAILED(hr) || !*out) {
        vx_log("pt %s CreateRootSignature failed (0x%08lX)", what, (unsigned long)hr);
        COM_RELEASE(*out);
        return false;
    }
    return true;
}

static bool create_pt_pipeline(VxApp *a) {
    if (!a || !a->device) return false;

    // --- Global root signature of the raytracing shaders (matches pathtrace.hlsl) ---
    VxPtRootSigBlob b;
    memset(&b, 0, sizeof(b));
    // 0: b0 PtScene (per-sample)
    b.params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    b.params[0].Descriptor.ShaderRegister = 0u;
    b.params[0].Descriptor.RegisterSpace = 0u;
    b.params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 1: b1 PtLights
    b.params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    b.params[1].Descriptor.ShaderRegister = 1u;
    b.params[1].Descriptor.RegisterSpace = 0u;
    b.params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 2: t0 vertices (root SRV)
    b.params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    b.params[2].Descriptor.ShaderRegister = 0u;
    b.params[2].Descriptor.RegisterSpace = 0u;
    b.params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 3: t1 indices (root SRV)
    b.params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    b.params[3].Descriptor.ShaderRegister = 1u;
    b.params[3].Descriptor.RegisterSpace = 0u;
    b.params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 4: t2 mesh records (root SRV)
    b.params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    b.params[4].Descriptor.ShaderRegister = 2u;
    b.params[4].Descriptor.RegisterSpace = 0u;
    b.params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 5: descriptor table, 2 SRVs: t3 albedo Texture2DArray + t4 TLAS (pt_heap slots 0, 1)
    b.ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    b.ranges[0].NumDescriptors = 1u;
    b.ranges[0].BaseShaderRegister = 3u;
    b.ranges[0].RegisterSpace = 0u;
    b.ranges[0].OffsetInDescriptorsFromTableStart = 0u;
    b.ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    b.ranges[1].NumDescriptors = 1u;
    b.ranges[1].BaseShaderRegister = 4u;
    b.ranges[1].RegisterSpace = 0u;
    b.ranges[1].OffsetInDescriptorsFromTableStart = 1u;
    b.params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    b.params[5].DescriptorTable.NumDescriptorRanges = 2u;
    b.params[5].DescriptorTable.pDescriptorRanges = b.ranges;
    b.params[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 6: u0 accumulation buffer (root UAV)
    b.params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    b.params[6].Descriptor.ShaderRegister = 0u;
    b.params[6].Descriptor.RegisterSpace = 0u;
    b.params[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 7: u1 denoiser guide0 (normal xyz, hit distance) root UAV
    b.params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    b.params[7].Descriptor.ShaderRegister = 1u;
    b.params[7].Descriptor.RegisterSpace = 0u;
    b.params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // 8: u2 denoiser guide1 (albedo rgb, coverage) root UAV
    b.params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    b.params[8].Descriptor.ShaderRegister = 2u;
    b.params[8].Descriptor.RegisterSpace = 0u;
    b.params[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    // s0 static sampler: 8x anisotropic wrap UV / clamp W (same as the world PSO)
    b.sampler.Filter = D3D12_FILTER_ANISOTROPIC;
    b.sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    b.sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    b.sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    b.sampler.MipLODBias = 0.0f;
    b.sampler.MaxAnisotropy = 8u;
    b.sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    b.sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    b.sampler.MinLOD = 0.0f;
    b.sampler.MaxLOD = D3D12_FLOAT32_MAX;
    b.sampler.ShaderRegister = 0u;
    b.sampler.RegisterSpace = 0u;
    b.sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    b.desc.NumParameters = 9u;
    b.desc.pParameters = b.params;
    b.desc.NumStaticSamplers = 1u;
    b.desc.pStaticSamplers = &b.sampler;
    b.desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    if (!pt_serialize_root_sig(a, &b.desc, "global", &a->pt_global_rs)) return false;

    // --- Resolve pass root signature: b0 root constants (4 dw) + t0 acc SRV + t1 denoised SRV ---
    D3D12_ROOT_PARAMETER rp[3];
    memset(rp, 0, sizeof(rp));
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.ShaderRegister = 0u;
    rp[0].Constants.RegisterSpace = 0u;
    rp[0].Constants.Num32BitValues = 4u;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rp[1].Descriptor.ShaderRegister = 0u;
    rp[1].Descriptor.RegisterSpace = 0u;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rp[2].Descriptor.ShaderRegister = 1u;
    rp[2].Descriptor.RegisterSpace = 0u;
    rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 3u;
    rsd.pParameters = rp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    if (!pt_serialize_root_sig(a, &rsd, "resolve", &a->pt_resolve_rs)) return false;

    // --- A-trous denoise root signature: b0 root constants (8 dw) + t0..t2 root SRVs + u0 UAV ---
    D3D12_ROOT_PARAMETER dp[5];
    memset(dp, 0, sizeof(dp));
    dp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    dp[0].Constants.ShaderRegister = 0u;
    dp[0].Constants.RegisterSpace = 0u;
    dp[0].Constants.Num32BitValues = 8u;
    dp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (uint32_t i = 1u; i < 4u; i++) {
        dp[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        dp[i].Descriptor.ShaderRegister = i - 1u;
        dp[i].Descriptor.RegisterSpace = 0u;
        dp[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    dp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    dp[4].Descriptor.ShaderRegister = 0u;
    dp[4].Descriptor.RegisterSpace = 0u;
    dp[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC dsd;
    memset(&dsd, 0, sizeof(dsd));
    dsd.NumParameters = 5u;
    dsd.pParameters = dp;
    dsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    if (!pt_serialize_root_sig(a, &dsd, "denoise", &a->pt_denoise_rs)) return false;
    D3D12_COMPUTE_PIPELINE_STATE_DESC cpd;
    memset(&cpd, 0, sizeof(cpd));
    cpd.pRootSignature = a->pt_denoise_rs;
    cpd.CS.pShaderBytecode = vx_dxil_pt_denoise_cs;
    cpd.CS.BytecodeLength = sizeof(vx_dxil_pt_denoise_cs);
    HRESULT dhr = ID3D12Device_CreateComputePipelineState(a->device, &cpd, &IID_ID3D12PipelineState,
                                                          (void **)&a->pt_denoise_pso);
    if (FAILED(dhr) || !a->pt_denoise_pso) {
        vx_log("pt denoise CreateComputePipelineState failed (0x%08lX)", (unsigned long)dhr);
        return false;
    }

    // --- Resolve PSO: fullscreen triangle -> RGBA16F linear HDR scene target ---
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd;
    memset(&pd, 0, sizeof(pd));
    pd.pRootSignature = a->pt_resolve_rs;
    pd.VS.pShaderBytecode = vx_dxil_resolve_vs;
    pd.VS.BytecodeLength = sizeof(vx_dxil_resolve_vs);
    pd.PS.pShaderBytecode = vx_dxil_resolve_ps;
    pd.PS.BytecodeLength = sizeof(vx_dxil_resolve_ps);
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = FALSE;
    pd.DepthStencilState.DepthEnable = FALSE;
    pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1u;
    pd.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    pd.SampleDesc.Count = 1u;
    pd.SampleDesc.Quality = 0u;
    HRESULT hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &pd, &IID_ID3D12PipelineState,
                                                          (void **)&a->pt_resolve_pso);
    if (FAILED(hr) || !a->pt_resolve_pso) {
        vx_log("pt resolve CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        return false;
    }

    // --- Raytracing state object (DXIL library + hit group + shader/pipeline config) ---
    ID3D12Device5 *dev5 = NULL;
    hr = ID3D12Device_QueryInterface(a->device, &IID_ID3D12Device5, (void **)&dev5);
    if (FAILED(hr) || !dev5) {
        vx_log("pt ID3D12Device5 unavailable (0x%08lX)", (unsigned long)hr);
        return false;
    }
    static const WCHAR *exp_names[4] = { L"RayGen", L"Miss", L"ClosestHit", L"AnyHit" };
    D3D12_EXPORT_DESC exps[4];
    memset(exps, 0, sizeof(exps));
    for (uint32_t i = 0u; i < 4u; i++) {
        exps[i].Name = exp_names[i];
        exps[i].ExportToRename = NULL;
        exps[i].Flags = D3D12_EXPORT_FLAG_NONE;
    }
    D3D12_DXIL_LIBRARY_DESC lib;
    memset(&lib, 0, sizeof(lib));
    lib.DXILLibrary.pShaderBytecode = vx_dxil_pathtrace_lib;
    lib.DXILLibrary.BytecodeLength = sizeof(vx_dxil_pathtrace_lib);
    lib.NumExports = 4u;
    lib.pExports = exps;
    D3D12_HIT_GROUP_DESC hg;
    memset(&hg, 0, sizeof(hg));
    hg.HitGroupExport = L"TriangleHitGroup";
    hg.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
    hg.AnyHitShaderImport = L"AnyHit";
    hg.ClosestHitShaderImport = L"ClosestHit";
    hg.IntersectionShaderImport = NULL;
    D3D12_RAYTRACING_SHADER_CONFIG sc;
    sc.MaxPayloadSizeInBytes = 72u; // sizeof(Payload) in pathtrace.hlsl (iterative RayGen loop)
    sc.MaxAttributeSizeInBytes = 8u; // 2 floats (barycentrics)
    D3D12_RAYTRACING_PIPELINE_CONFIG pc;
    pc.MaxTraceRecursionDepth = 2u; // RayGen -> hit (ClosestHit/Miss) or RayGen -> shadow AnyHit
    D3D12_GLOBAL_ROOT_SIGNATURE grs;
    grs.pGlobalRootSignature = a->pt_global_rs;
    LPCWSTR assoc_exports[4] = { L"RayGen", L"Miss", L"ClosestHit", L"AnyHit" };
    D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION assoc_sc;
    memset(&assoc_sc, 0, sizeof(assoc_sc));
    assoc_sc.NumExports = 4u;
    assoc_sc.pExports = assoc_exports;
    D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION assoc_pc;
    memset(&assoc_pc, 0, sizeof(assoc_pc));
    assoc_pc.NumExports = 4u;
    assoc_pc.pExports = assoc_exports;
    D3D12_STATE_SUBOBJECT subs[7];
    memset(subs, 0, sizeof(subs));
    subs[0].Type = D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY;
    subs[0].pDesc = &lib;
    subs[1].Type = D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP;
    subs[1].pDesc = &hg;
    subs[2].Type = D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG;
    subs[2].pDesc = &sc;
    assoc_sc.pSubobjectToAssociate = &subs[2];
    subs[3].Type = D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION;
    subs[3].pDesc = &assoc_sc;
    subs[4].Type = D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG;
    subs[4].pDesc = &pc;
    assoc_pc.pSubobjectToAssociate = &subs[4];
    subs[5].Type = D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION;
    subs[5].pDesc = &assoc_pc;
    subs[6].Type = D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE;
    subs[6].pDesc = &grs;
    D3D12_STATE_OBJECT_DESC sod;
    memset(&sod, 0, sizeof(sod));
    sod.Type = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE;
    sod.NumSubobjects = 7u;
    sod.pSubobjects = subs;
    hr = ID3D12Device5_CreateStateObject(dev5, &sod, &IID_ID3D12StateObject, (void **)&a->pt_state);
    if (FAILED(hr) || !a->pt_state) {
        vx_log("pt CreateStateObject failed (0x%08lX)", (unsigned long)hr);
        pt_log_debug_messages(a, "pt");
        COM_RELEASE(dev5);
        return false;
    }

    // --- Shader binding table: 3 x 64-byte records (RayGen, Miss, TriangleHitGroup) ---
    a->pt_sbt = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                       3u * (uint64_t)D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT);
    if (!a->pt_sbt) {
        vx_log("pt shader binding table allocation failed");
        COM_RELEASE(dev5);
        return false;
    }
    ID3D12StateObjectProperties *props = NULL;
    hr = ID3D12StateObject_QueryInterface(a->pt_state, &IID_ID3D12StateObjectProperties, (void **)&props);
    uint8_t *sbt = NULL;
    if (FAILED(hr) || !props || FAILED(ID3D12Resource_Map(a->pt_sbt, 0u, NULL, (void **)&sbt)) || !sbt) {
        vx_log("pt shader binding table map/properties failed");
        COM_RELEASE(props);
        COM_RELEASE(dev5);
        return false;
    }
    memset(sbt, 0, 3u * D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT);
    const void *id_rg = ID3D12StateObjectProperties_GetShaderIdentifier(props, L"RayGen");
    const void *id_ms = ID3D12StateObjectProperties_GetShaderIdentifier(props, L"Miss");
    const void *id_hg = ID3D12StateObjectProperties_GetShaderIdentifier(props, L"TriangleHitGroup");
    if (!id_rg || !id_ms || !id_hg) {
        vx_log("pt GetShaderIdentifier failed (missing export?)");
        ID3D12Resource_Unmap(a->pt_sbt, 0u, NULL);
        COM_RELEASE(props);
        COM_RELEASE(dev5);
        return false;
    }
    memcpy(sbt + 0u, id_rg, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
    memcpy(sbt + 64u, id_ms, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
    memcpy(sbt + 128u, id_hg, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
    ID3D12Resource_Unmap(a->pt_sbt, 0u, NULL);
    COM_RELEASE(props);
    COM_RELEASE(dev5);

    // --- Dedicated 2-slot shader-visible descriptor heap: 0 albedo texarray, 1 TLAS ---
    D3D12_DESCRIPTOR_HEAP_DESC hd;
    memset(&hd, 0, sizeof(hd));
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = VX_PT_HEAP_SLOTS;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = ID3D12Device_CreateDescriptorHeap(a->device, &hd, &IID_ID3D12DescriptorHeap, (void **)&a->pt_heap);
    if (FAILED(hr) || !a->pt_heap) {
        vx_log("pt CreateDescriptorHeap failed (0x%08lX)", (unsigned long)hr);
        return false;
    }

    // --- Per-sample constant ring (512 x 512 B) + local-light copy (2048 B), mapped UPLOAD ---
    a->pt_cb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                      (uint64_t)VX_PT_CB_SLOTS * VX_PT_CB_BYTES);
    a->pt_lights_cb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                            VX_LIGHT_CB_BYTES);
    void *m1 = NULL;
    void *m2 = NULL;
    if (a->pt_cb && SUCCEEDED(ID3D12Resource_Map(a->pt_cb, 0u, NULL, &m1)) && m1) a->pt_cb_mapped = (uint8_t *)m1;
    if (a->pt_lights_cb && SUCCEEDED(ID3D12Resource_Map(a->pt_lights_cb, 0u, NULL, &m2)) && m2) {
        a->pt_lights_cb_mapped = (uint8_t *)m2;
        memset(a->pt_lights_cb_mapped, 0, VX_LIGHT_CB_BYTES);
    }
    if (!a->pt_cb_mapped || !a->pt_lights_cb_mapped) {
        vx_log("pt constant buffer allocation/map failed");
        return false;
    }
    memset(a->pt_cb_mapped, 0, (size_t)VX_PT_CB_SLOTS * VX_PT_CB_BYTES);
    a->pt_ready = true;
    return true;
}

static void pt_blas_cache_release_all(VxApp *a) {
    if (!a) return;
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        if (a->pt_blas[i]) {
            IUnknown_Release((IUnknown *)a->pt_blas[i]);
            a->pt_blas[i] = NULL;
        }
        a->pt_blas_vc[i] = 0u;
        a->pt_blas_ic[i] = 0u;
        a->pt_blas_gen[i] = 0u;
        a->pt_cache_vc[i] = 0u;
        a->pt_cache_ic[i] = 0u;
        a->pt_cache_gen[i] = 0u;
    }
}

// Releases the per-resolution render targets (acc/guides/ping-pong) and the AS/instance buffers
// cached in VxApp->pt_tgt. Caller must ensure the GPU is idle.
static void pt_targets_release_geom(VxApp *a) {
    VxPtTargets *t = &a->pt_tgt;
    COM_RELEASE(t->acc);
    COM_RELEASE(t->guide0);
    COM_RELEASE(t->guide1);
    COM_RELEASE(t->dn_a);
    COM_RELEASE(t->dn_b);
    t->acc_state = D3D12_RESOURCE_STATE_COMMON;
    t->guide0_state = D3D12_RESOURCE_STATE_COMMON;
    t->guide1_state = D3D12_RESOURCE_STATE_COMMON;
    t->dna_state = D3D12_RESOURCE_STATE_COMMON;
    t->dnb_state = D3D12_RESOURCE_STATE_COMMON;
    t->has_dn = false;
    t->w = 0u;
    t->h = 0u;
}

static void pt_targets_release_as(VxApp *a) {
    VxPtTargets *t = &a->pt_tgt;
    COM_RELEASE(t->tlas);
    COM_RELEASE(t->scratch);
    COM_RELEASE(t->instances);
    COM_RELEASE(t->records);
    t->tlas_cap = 0u;
    t->scratch_cap = 0u;
    t->inst_cap = 0u;
    t->rec_cap = 0u;
    t->mesh_rev = 0u;
}

static void pt_targets_release(VxApp *a) {
    pt_targets_release_geom(a);
    pt_targets_release_as(a);
}

static void pt_release(VxApp *a) {
    if (!a) return;
    COM_RELEASE(a->pt_state);
    COM_RELEASE(a->pt_global_rs);
    COM_RELEASE(a->pt_resolve_rs);
    COM_RELEASE(a->pt_resolve_pso);
    COM_RELEASE(a->pt_denoise_rs);
    COM_RELEASE(a->pt_denoise_pso);
    pt_blas_cache_release_all(a);
    pt_targets_release(a);
    COM_RELEASE(a->pt_heap);
    COM_RELEASE(a->pt_sbt);
    if (a->pt_cb && a->pt_cb_mapped) ID3D12Resource_Unmap(a->pt_cb, 0u, NULL);
    a->pt_cb_mapped = NULL;
    COM_RELEASE(a->pt_cb);
    if (a->pt_lights_cb && a->pt_lights_cb_mapped) ID3D12Resource_Unmap(a->pt_lights_cb, 0u, NULL);
    a->pt_lights_cb_mapped = NULL;
    COM_RELEASE(a->pt_lights_cb);
    COM_RELEASE(a->pt_cache_vb);
    COM_RELEASE(a->pt_cache_ib);
    a->pt_cache_valid = false;
    a->pt_cache_rev = 0u;
    a->pt_ready = false;
}

static bool init_gpu(VxApp *a, int32_t adapter_index, uint32_t flags) {
    IDXGIFactory6 *f = ensure_factory();
    if (!f) return false;

    VxAdapterEntry entries[16];
    uint32_t n = collect_adapters(entries, 16u);
    ID3D12Device *dev = NULL;
    DXGI_ADAPTER_DESC1 chosen;
    memset(&chosen, 0, sizeof(chosen));
    uint32_t chosen_flags = 0u;
    int32_t chosen_index = -1;
    bool ok = false;

    if (adapter_index >= 0) {
        if ((uint32_t)adapter_index >= n) {
            vx_set_error("adapter index %d is out of range (%u adapter(s) found)", (int)adapter_index, n);
        } else if ((entries[adapter_index].flags & VX_ADAPTER_SOFTWARE) != 0u) {
            // Explicit software adapter: prefer WARP, fall back to the basic render driver.
            if (create_warp_device(f, &dev, &chosen, &chosen_flags)) {
                chosen_index = adapter_index;
                ok = true;
            } else if (create_device_on(entries[adapter_index].adapter, &dev)) {
                chosen = entries[adapter_index].desc;
                chosen_flags = entries[adapter_index].flags;
                chosen_index = adapter_index;
                ok = true;
            }
        } else if (create_device_on(entries[adapter_index].adapter, &dev)) {
            chosen = entries[adapter_index].desc;
            chosen_flags = entries[adapter_index].flags;
            chosen_index = adapter_index;
            ok = true;
        }
        if (!ok && (uint32_t)adapter_index < n && (flags & VX_APP_ALLOW_WARP) != 0u) {
            vx_log("device creation failed on adapter %d; falling back to WARP", (int)adapter_index);
            if (create_warp_device(f, &dev, &chosen, &chosen_flags)) {
                chosen_index = adapter_index;
                ok = true;
            }
        }
    } else {
        // Auto: high-performance preference order, first non-software adapter.
        for (uint32_t i = 0u; i < n; i++) {
            if ((entries[i].flags & VX_ADAPTER_SOFTWARE) != 0u) continue;
            if (create_device_on(entries[i].adapter, &dev)) {
                chosen = entries[i].desc;
                chosen_flags = entries[i].flags;
                chosen_index = (int32_t)i;
                ok = true;
                break;
            }
        }
        if (!ok && (flags & VX_APP_ALLOW_WARP) != 0u) {
            vx_log("no usable hardware adapter; falling back to WARP");
            if (create_warp_device(f, &dev, &chosen, &chosen_flags)) {
                chosen_index = -1;
                ok = true;
            }
        }
    }

    for (uint32_t i = 0u; i < n; i++) COM_RELEASE(entries[i].adapter);

    if (!ok || !dev) {
        if (g_last_error[0] == '\0') {
            vx_set_error("no usable Direct3D 12 adapter (pass VX_APP_ALLOW_WARP to allow WARP)");
        }
        return false;
    }

    a->device = dev;
    a->adapter_index = (uint32_t)(chosen_index < 0 ? 0 : chosen_index);
    a->adapter_flags = chosen_flags;
    wide_to_utf8(chosen.Description, a->adapter_name, (uint32_t)sizeof(a->adapter_name));
    if (a->adapter_name[0] == 0u) {
        const char *fallback = (chosen_flags & VX_ADAPTER_SOFTWARE) ? "WARP" : "Unknown adapter";
        snprintf((char *)a->adapter_name, sizeof(a->adapter_name), "%s", fallback);
    }

    QueryPerformanceFrequency(&a->qpc_freq);
    if (a->qpc_freq.QuadPart <= 0) a->qpc_freq.QuadPart = 1000000;

    // DXR capability: D3D12_OPTIONS5.RaytracingTier >= 1.1; VX_NO_DXR=1 force-disables path tracing
    // (for exercising the raster fallback). Path tracing is stills-only; the raster path is default.
    a->dxr_tier = 0u;
    a->dxr_ok = false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 opts5;
    memset(&opts5, 0, sizeof(opts5));
    if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(a->device, D3D12_FEATURE_D3D12_OPTIONS5, &opts5, sizeof(opts5)))) {
        a->dxr_tier = (uint32_t)opts5.RaytracingTier;
    }
    bool no_dxr = env_is_one("VX_NO_DXR");
    if (no_dxr) {
        vx_log("raytracing: disabled by VX_NO_DXR=1 (adapter tier %u.%u)", a->dxr_tier / 10u, a->dxr_tier % 10u);
    } else if (a->dxr_tier >= (uint32_t)D3D12_RAYTRACING_TIER_1_1) {
        vx_log("raytracing: tier %u.%u (DXR 1.1+ available)", a->dxr_tier / 10u, a->dxr_tier % 10u);
    } else if (a->dxr_tier == (uint32_t)D3D12_RAYTRACING_TIER_1_0) {
        vx_log("raytracing: tier 1.0 (DXR 1.1 required; path tracing disabled)");
    } else {
        vx_log("raytracing: unavailable (path tracing disabled)");
    }

    D3D12_COMMAND_QUEUE_DESC qd;
    memset(&qd, 0, sizeof(qd));
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    qd.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    qd.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    qd.NodeMask = 0u;
    HRESULT hr = ID3D12Device_CreateCommandQueue(a->device, &qd, &IID_ID3D12CommandQueue, (void **)&a->queue);
    if (FAILED(hr) || !a->queue) {
        vx_set_error("CreateCommandQueue failed (0x%08lX)", (unsigned long)hr);
        return false;
    }

    // Tearing support is queried once; ALLOW_TEARING is passed at swapchain creation only when the
    // caller requested vsync-off presentation (VX_APP_ALLOW_TEARING) and DXGI supports it.
    BOOL tearing = FALSE;
    IDXGIFactory5 *f5 = NULL;
    if (SUCCEEDED(IDXGIFactory6_QueryInterface(f, &IID_IDXGIFactory5, (void **)&f5)) && f5) {
        (void)IDXGIFactory5_CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing,
                                                (UINT)sizeof(tearing));
        COM_RELEASE(f5);
    }
    a->allow_tearing = tearing != FALSE;
    a->tearing_present = a->allow_tearing && (flags & VX_APP_ALLOW_TEARING) != 0u;
    a->vsync = !a->tearing_present;
    a->swapchain_flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (a->tearing_present) a->swapchain_flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;

    DXGI_SWAP_CHAIN_DESC1 scd;
    memset(&scd, 0, sizeof(scd));
    scd.Width = a->width;
    scd.Height = a->height;
    scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1u;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = VX_SWAPCHAIN_BUFFERS;
    scd.Scaling = DXGI_SCALING_STRETCH;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    scd.Flags = a->swapchain_flags;

    IDXGISwapChain1 *sc1 = NULL;
    hr = IDXGIFactory6_CreateSwapChainForHwnd(f, (IUnknown *)a->queue, a->hwnd, &scd, NULL, NULL, &sc1);
    if (FAILED(hr) || !sc1) {
        vx_set_error("CreateSwapChainForHwnd failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    hr = IDXGISwapChain1_QueryInterface(sc1, &IID_IDXGISwapChain3, (void **)&a->swapchain);
    COM_RELEASE(sc1);
    if (FAILED(hr) || !a->swapchain) {
        vx_set_error("QueryInterface(IDXGISwapChain3) failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    a->buffer_count = VX_SWAPCHAIN_BUFFERS;

    IDXGISwapChain2 *sc2 = NULL;
    if (SUCCEEDED(IDXGISwapChain3_QueryInterface(a->swapchain, &IID_IDXGISwapChain2, (void **)&sc2)) && sc2) {
        (void)IDXGISwapChain2_SetMaximumFrameLatency(sc2, 2u);
        a->frame_waitable = IDXGISwapChain2_GetFrameLatencyWaitableObject(sc2);
        COM_RELEASE(sc2);
    }
    vx_log("frame-latency waitable: %s", a->frame_waitable ? "yes" : "no (no frame pacing)");

    D3D12_DESCRIPTOR_HEAP_DESC rhd;
    memset(&rhd, 0, sizeof(rhd));
    rhd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rhd.NumDescriptors = VX_SWAPCHAIN_BUFFERS + 10u; // back buffers + HDR scene + 4 bloom + still + god-ray + LDR + styled LDR + custom-card UNORM styled LDR targets
    rhd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    rhd.NodeMask = 0u;
    hr = ID3D12Device_CreateDescriptorHeap(a->device, &rhd, &IID_ID3D12DescriptorHeap, (void **)&a->rtv_heap);
    if (FAILED(hr) || !a->rtv_heap) {
        vx_set_error("CreateDescriptorHeap(RTV) failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    a->rtv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(a->device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    hr = ID3D12Device_CreateFence(a->device, 0ull, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&a->fence);
    if (FAILED(hr) || !a->fence) {
        vx_set_error("CreateFence failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    a->fence_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!a->fence_event) {
        vx_set_error("CreateEvent for fence failed (GetLastError=%lu)", (unsigned long)GetLastError());
        return false;
    }

    for (uint32_t i = 0u; i < a->buffer_count; i++) {
        hr = ID3D12Device_CreateCommandAllocator(a->device, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                 &IID_ID3D12CommandAllocator, (void **)&a->allocs[i]);
        if (FAILED(hr) || !a->allocs[i]) {
            vx_set_error("CreateCommandAllocator(%u) failed (0x%08lX)", i, (unsigned long)hr);
            return false;
        }
    }
    hr = ID3D12Device_CreateCommandList(a->device, 0u, D3D12_COMMAND_LIST_TYPE_DIRECT, a->allocs[0], NULL,
                                        &IID_ID3D12GraphicsCommandList, (void **)&a->cmd);
    if (FAILED(hr) || !a->cmd) {
        vx_set_error("CreateCommandList failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    (void)ID3D12GraphicsCommandList_Close(a->cmd);

    // Upload allocator + command list (fence-synced staging copies for meshes/texture arrays).
    hr = ID3D12Device_CreateCommandAllocator(a->device, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                             &IID_ID3D12CommandAllocator, (void **)&a->upload_alloc);
    if (FAILED(hr) || !a->upload_alloc) {
        vx_set_error("CreateCommandAllocator(upload) failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    hr = ID3D12Device_CreateCommandList(a->device, 0u, D3D12_COMMAND_LIST_TYPE_DIRECT, a->upload_alloc, NULL,
                                        &IID_ID3D12GraphicsCommandList, (void **)&a->upload_cmd);
    if (FAILED(hr) || !a->upload_cmd) {
        vx_set_error("CreateCommandList(upload) failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    (void)ID3D12GraphicsCommandList_Close(a->upload_cmd);

    // Shader-visible CBV/SRV/UAV heap: one SRV slot per texture array (plus room for future SRVs).
    D3D12_DESCRIPTOR_HEAP_DESC shd;
    memset(&shd, 0, sizeof(shd));
    shd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    shd.NumDescriptors = VX_SRV_HEAP_CAP;
    shd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = ID3D12Device_CreateDescriptorHeap(a->device, &shd, &IID_ID3D12DescriptorHeap, (void **)&a->srv_heap);
    if (FAILED(hr) || !a->srv_heap) {
        vx_set_error("CreateDescriptorHeap(SRV) failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    a->srv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(a->device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    if (!no_dxr && a->dxr_tier >= (uint32_t)D3D12_RAYTRACING_TIER_1_1) {
        if (create_pt_pipeline(a)) {
            a->dxr_ok = true;
        } else {
            pt_release(a);
            vx_log("path tracing pipeline unavailable; path-traced stills fall back to raster");
        }
    }

    if (create_pipeline(a)) {
        a->has_gradient = true;
    } else {
        // Keep going with the clear-only fallback; log the reason without failing the app.
        COM_RELEASE(a->pso);
        COM_RELEASE(a->root_sig);
        a->has_gradient = false;
        vx_set_error("first-light gradient pipeline unavailable; using clear-only fallback");
        vx_log("gradient pipeline unavailable; using clear-only fallback");
    }

    if (create_world_pipeline(a)) {
        a->has_world = true;
        a->has_world_blend = (a->world_blend_pso != NULL);
    } else {
        COM_RELEASE(a->world_pso);
        COM_RELEASE(a->world_blend_pso);
        COM_RELEASE(a->world_root_sig);
        a->has_world = false;
        a->has_world_blend = false;
        vx_log("world pipeline unavailable; meshes cannot be drawn");
    }

    if (create_sky_pipeline(a)) {
        a->has_sky = true;
    } else {
        COM_RELEASE(a->sky_pso);
        COM_RELEASE(a->sky_root_sig);
        a->has_sky = false;
        vx_log("sky pipeline unavailable; clear color shows behind the world");
    }

    if (create_water_pipeline(a)) {
        a->has_water = true;
    } else {
        COM_RELEASE(a->water_pso);
        COM_RELEASE(a->water_root_sig);
        a->has_water = false;
        vx_log("water pipeline unavailable; translucent meshes use the world blend PSO");
    }

    if (create_post_pipeline(a)) {
        a->has_post = true;
        a->has_bloom = true;
    } else {
        COM_RELEASE(a->post_bright_pso);
        COM_RELEASE(a->post_down_pso);
        COM_RELEASE(a->post_blur_pso);
        COM_RELEASE(a->post_godray_pso);
        COM_RELEASE(a->post_composite_pso);
        COM_RELEASE(a->post_fxaa_pso);
        COM_RELEASE(a->post_style_pso);
        COM_RELEASE(a->post_root_sig);
        a->has_post = false;
        a->has_bloom = false;
        vx_log("post pipeline unavailable; HDR scenes cannot be drawn");
    }

    if (create_shadow_pipeline(a)) {
        a->has_shadow = true;
    } else {
        COM_RELEASE(a->shadow_pso);
        COM_RELEASE(a->shadow_root_sig);
        a->has_shadow = false;
        vx_log("shadow pipeline unavailable; sun is unshadowed");
    }

    if (!create_rtvs(a)) return false;
    if (!create_depth(a)) return false;
    if (a->has_shadow && !create_shadow_resources(a)) {
        COM_RELEASE(a->shadow_pso);
        COM_RELEASE(a->shadow_root_sig);
        a->has_shadow = false;
        vx_log("shadow map unavailable; sun is unshadowed");
    }
    if (a->has_post && !create_scene_targets(a)) {
        a->has_post = false;
        a->has_bloom = false;
        a->has_water = false;
        vx_log("HDR scene targets unavailable; vx_scene_begin will fail");
    }
    // Initial LUT binding: 1x1 white dummy texel at SRV slot 77 (post composite t5 is always
    // bound; a real LUT arrives later via vx_set_lut).
    if (a->srv_heap && !lut_make_dummy(a)) vx_log("dummy LUT upload failed; %s", g_last_error);
    // Initial overlay image binding: 1x1 transparent dummy at SRV slot 78 (post composite t6).
    if (a->srv_heap && !overlay_make_dummy(a)) vx_log("dummy overlay upload failed; %s", g_last_error);
    // Initial live UI image binding: 1x1 transparent dummy at SRV slot 79 (ui_image PSO t0).
    if (a->srv_heap && !ui_image_make_dummy(a)) vx_log("dummy UI image upload failed; %s", g_last_error);

    if (create_ui_pipeline(a) && create_ui_resources(a)) {
        a->has_ui = true;
    } else {
        COM_RELEASE(a->ui_pso);
        COM_RELEASE(a->ui_root_sig);
        a->has_ui = false;
        vx_log("UI pipeline unavailable; 2D UI draws are disabled");
    }
    if (create_ui_image_pipeline(a)) {
        a->has_ui_image = true;
    } else {
        COM_RELEASE(a->ui_image_pso);
        COM_RELEASE(a->ui_image_root_sig);
        a->has_ui_image = false;
        vx_log("UI image pipeline unavailable; live 2D UI image draws are disabled");
    }

    // Per-frame scene constants: mapped UPLOAD-heap buffer, one 256-byte slot per back buffer.
    a->scene_cb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                         D3D12_RESOURCE_STATE_GENERIC_READ,
                                         (uint64_t)VX_SCENE_CB_SLOTS * VX_SCENE_CB_BYTES);
    if (a->scene_cb) {
        void *mapped = NULL;
        if (SUCCEEDED(ID3D12Resource_Map(a->scene_cb, 0u, NULL, &mapped)) && mapped) {
            a->scene_cb_mapped = (uint8_t *)mapped;
            memset(a->scene_cb_mapped, 0, (size_t)VX_SCENE_CB_SLOTS * VX_SCENE_CB_BYTES);
        }
    }
    if (!a->scene_cb_mapped) {
        vx_set_error("scene constant buffer allocation failed");
        return false;
    }

    // Per-frame local light buffer (64 lights x 32 B per back buffer, mapped UPLOAD heap).
    a->pending_light_count = 0u;
    memset(a->pending_lights, 0, sizeof(a->pending_lights));
    // 3D FX emitters: CPU-side pending list only (no GPU buffer; lazily created PSO on first draw).
    a->pending_fx_count = 0u;
    memset(a->pending_fx, 0, sizeof(a->pending_fx));
    a->has_fx = false;
    a->fx_tried = false;
    a->fx_pso = NULL;
    a->fx_root_sig = NULL;
    a->lights_cb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                          D3D12_RESOURCE_STATE_GENERIC_READ,
                                          (uint64_t)VX_LIGHT_CB_SLOTS * VX_LIGHT_CB_BYTES);
    if (a->lights_cb) {
        void *mapped = NULL;
        if (SUCCEEDED(ID3D12Resource_Map(a->lights_cb, 0u, NULL, &mapped)) && mapped) {
            a->lights_cb_mapped = (uint8_t *)mapped;
            memset(a->lights_cb_mapped, 0, (size_t)VX_LIGHT_CB_SLOTS * VX_LIGHT_CB_BYTES);
        }
    }
    if (!a->lights_cb_mapped) {
        vx_set_error("local light buffer allocation failed");
        return false;
    }

    a->gpu_idle_since_submit = true;
    vx_log("adapter \"%s\" (%ux%u): vsync=%d tearing=%d gradient=%d world=%d sky=%d shadow=%d ui=%d water=%d post=%d dxr_tier=%u pt=%d", (const char *)a->adapter_name,
           a->width, a->height, (int)a->vsync, (int)a->tearing_present, (int)a->has_gradient, (int)a->has_world,
           (int)a->has_sky, (int)a->has_shadow, (int)a->has_ui, (int)a->has_water, (int)a->has_post,
           (unsigned)a->dxr_tier, (int)a->dxr_ok);
    return true;
}

// ---------------------------------------------------------------------------
// Synchronization helpers
// ---------------------------------------------------------------------------

static void wait_fence_value(VxApp *a, uint64_t value) {
    if (!a || !a->fence || value == 0ull) return;
    uint64_t cur = ID3D12Fence_GetCompletedValue(a->fence);
    if (cur == UINT64_MAX || cur >= value) return;
    if (a->fence_event && SUCCEEDED(ID3D12Fence_SetEventOnCompletion(a->fence, value, a->fence_event))) {
        (void)WaitForSingleObject(a->fence_event, INFINITE);
        return;
    }
    for (;;) {
        cur = ID3D12Fence_GetCompletedValue(a->fence);
        if (cur == UINT64_MAX || cur >= value) return;
        SwitchToThread();
    }
}

static void wait_gpu_idle(VxApp *a) {
    if (!a || !a->device || !a->queue || !a->fence) return;
    if (a->device_removed) return;
    if (ID3D12Device_GetDeviceRemovedReason(a->device) != S_OK) return;
    if (a->gpu_idle_since_submit) return;
    uint64_t sig = ++a->fence_next;
    if (SUCCEEDED(ID3D12CommandQueue_Signal(a->queue, a->fence, sig))) {
        wait_fence_value(a, sig);
        a->gpu_idle_since_submit = true;
    }
}

static void mark_device_removed(VxApp *a, HRESULT reason) {
    if (!a) return;
    if (!a->device_removed) {
        a->device_removed = true;
        a->device_removed_count++;
        vx_set_error("D3D12 device removed/reset (0x%08lX)", (unsigned long)reason);
    }
}

// Inverts a column-major 4x4 (element (r,c) at index c*4+r) with Gauss-Jordan in double.
// Used once per frame on the camera view-projection so the sky PS can rebuild view rays.
static bool mat4_invert(const float *m, float *out) {
    double a[4][8];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            a[r][c] = (double)m[c * 4 + r];
            a[r][c + 4] = (r == c) ? 1.0 : 0.0;
        }
    }
    for (int col = 0; col < 4; col++) {
        int piv = col;
        double best = fabs(a[col][col]);
        for (int r = col + 1; r < 4; r++) {
            double v = fabs(a[r][col]);
            if (v > best) {
                best = v;
                piv = r;
            }
        }
        if (best < 1e-12) return false;
        if (piv != col) {
            for (int k = 0; k < 8; k++) {
                double t = a[col][k];
                a[col][k] = a[piv][k];
                a[piv][k] = t;
            }
        }
        double inv = 1.0 / a[col][col];
        for (int k = 0; k < 8; k++) a[col][k] *= inv;
        for (int r = 0; r < 4; r++) {
            if (r == col) continue;
            double f = a[r][col];
            if (f == 0.0) continue;
            for (int k = 0; k < 8; k++) a[r][k] -= f * a[col][k];
        }
    }
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) out[c * 4 + r] = (float)a[r][c + 4];
    }
    return true;
}

static void barrier_transition(ID3D12GraphicsCommandList *cmd, ID3D12Resource *res, D3D12_RESOURCE_STATES before,
                               D3D12_RESOURCE_STATES after) {
    if (!cmd || !res || before == after) return;
    D3D12_RESOURCE_BARRIER b;
    memset(&b, 0, sizeof(b));
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    ID3D12GraphicsCommandList_ResourceBarrier(cmd, 1u, &b);
}

// Appends one transition barrier to a caller-owned array so several transitions can be
// submitted in a single ResourceBarrier call (order preserved).
static uint32_t barrier_push(D3D12_RESOURCE_BARRIER *arr, uint32_t n, ID3D12Resource *res,
                             D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    if (!arr || !res || before == after) return n;
    D3D12_RESOURCE_BARRIER *b = &arr[n];
    memset(b, 0, sizeof(*b));
    b->Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b->Transition.pResource = res;
    b->Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b->Transition.StateBefore = before;
    b->Transition.StateAfter = after;
    return n + 1u;
}

// ---------------------------------------------------------------------------
// Resource ids (slot in low 16 bits, 16-bit generation in high bits; 0 invalid)
// ---------------------------------------------------------------------------

static uint64_t res_id_make(uint32_t slot, uint32_t gen) {
    return ((uint64_t)(gen & 0xFFFFu) << 16) | (uint64_t)(slot + 1u);
}

static bool res_id_decode(uint64_t id, uint32_t *slot_out, uint32_t *gen_out) {
    uint32_t low = (uint32_t)(id & 0xFFFFu);
    if (low == 0u) return false;
    *slot_out = low - 1u;
    *gen_out = (uint32_t)((id >> 16) & 0xFFFFu);
    return true;
}

static VxMesh *mesh_from_id(VxApp *a, uint64_t id) {
    uint32_t slot = 0u, gen = 0u;
    if (!a || !res_id_decode(id, &slot, &gen) || slot >= VX_MAX_MESHES) return NULL;
    VxMesh *m = &a->meshes[slot];
    if (!m->alive || m->gen != gen) return NULL;
    return m;
}

static VxTexArray *texarray_from_id(VxApp *a, uint64_t id) {
    uint32_t slot = 0u, gen = 0u;
    if (!a || !res_id_decode(id, &slot, &gen) || slot >= VX_MAX_TEXARRAYS) return NULL;
    VxTexArray *t = &a->texarrays[slot];
    if (!t->alive || t->gen != gen) return NULL;
    return t;
}

static uint64_t align_up_u64(uint64_t x, uint64_t a) { return (x + (a - 1u)) & ~(a - 1u); }

// Encodes one linear-light component 0..1 back to an sRGB-encoded byte.
static uint8_t srgb_encode_u8(float lin) {
    float c = lin < 0.0f ? 0.0f : (lin > 1.0f ? 1.0f : lin);
    float s = c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
    int v = (int)(s * 255.0f + 0.5f);
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (uint8_t)v;
}

// ---------------------------------------------------------------------------
// Upload path: reset the dedicated upload allocator/list, record copies, execute on the shared
// queue, signal the shared fence and wait for it. Only valid between frames.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Batched upload arenas: shared 16 MB DEFAULT-heap vertex / index arenas (suballocated at
// 256-byte alignment, refcounted by live meshes) + per-batch 16 MB mapped UPLOAD staging blocks.
// ---------------------------------------------------------------------------
#define VX_ARENA_BLOCK_BYTES (16ull * 1024ull * 1024ull)

struct VxUploadArena {
    ID3D12Resource *res;
    uint64_t size;
    uint64_t used;
    uint32_t refs;            // live meshes referencing this block
    bool is_index;            // true = INDEX_BUFFER final state, false = VERTEX_AND_CONSTANT_BUFFER
    bool need_transition;     // copies recorded in the open batch; transition COPY_DEST -> VB/IB in upload_end
    VxUploadArena *next;      // app-wide list of live arena blocks
};

struct VxStagingBlock {
    ID3D12Resource *res;
    uint8_t *mapped;
    uint64_t size;
    uint64_t used;
};

// Copies into write-combined UPLOAD staging memory using non-temporal 16-byte stores (dst is
// 256-byte aligned so every vector store is aligned); regular memcpy on WC memory is much
// slower because it read-modify-writes partial cache lines. Call _mm_sfence before submitting.
static void wc_memcpy(uint8_t *dst, const void *src, size_t n) {
    const uint8_t *s = (const uint8_t *)src;
    size_t i = 0u;
    for (; i + 16u <= n; i += 16u) {
        __m128i v = _mm_loadu_si128((const __m128i *)(const void *)(s + i));
        _mm_stream_si128((__m128i *)(void *)(dst + i), v);
    }
    if (i < n) memcpy(dst + i, s + i, n - i);
}

static void batch_temp_release_all(VxApp *a) {
    if (!a) return;
    for (uint32_t i = 0u; i < a->batch_temp_count; i++) {
        COM_RELEASE(a->batch_temp_res[i]);
    }
    a->batch_temp_count = 0u;
}

static void batch_staging_release_all(VxApp *a) {
    if (!a) return;
    for (uint32_t i = 0u; i < a->batch_staging_count; i++) {
        VxStagingBlock *b = &a->batch_staging[i];
        if (b->res && b->mapped) ID3D12Resource_Unmap(b->res, 0u, NULL);
        b->mapped = NULL;
        COM_RELEASE(b->res);
        b->size = 0u;
        b->used = 0u;
    }
    a->batch_staging_count = 0u;
    a->batch_staging_cur = 0u;
}

static void upload_batch_release_temp(VxApp *a) {
    batch_temp_release_all(a);
    batch_staging_release_all(a);
    a->batch_cur_vb_arena = NULL;
    a->batch_cur_ib_arena = NULL;
}

// Unlinks and frees one arena block (caller guarantees no live meshes reference it and the GPU
// is idle, or it is a rollback of a just-created block with no recorded commands).
static void arena_unlink_release(VxApp *a, VxUploadArena *ar) {
    if (!a || !ar) return;
    VxUploadArena **pp = &a->upload_arenas;
    while (*pp && *pp != ar) pp = &(*pp)->next;
    if (*pp == ar) *pp = ar->next;
    if (a->batch_cur_vb_arena == ar) a->batch_cur_vb_arena = NULL;
    if (a->batch_cur_ib_arena == ar) a->batch_cur_ib_arena = NULL;
    COM_RELEASE(ar->res);
    free(ar);
}

static VxUploadArena *arena_new(VxApp *a, bool is_index, uint64_t min_bytes) {
    VxUploadArena *ar = (VxUploadArena *)calloc(1u, sizeof(*ar));
    if (!ar) {
        vx_set_error("upload arena allocation failed");
        return NULL;
    }
    uint64_t sz = VX_ARENA_BLOCK_BYTES;
    if (min_bytes > sz) sz = align_up_u64(min_bytes, 4096u);
    ar->res = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT,
                                     D3D12_RESOURCE_STATE_COPY_DEST, sz);
    if (!ar->res) {
        vx_set_error("upload arena buffer allocation (%llu bytes) failed", (unsigned long long)sz);
        free(ar);
        return NULL;
    }
    ar->size = sz;
    ar->used = 0u;
    ar->refs = 0u;
    ar->is_index = is_index;
    ar->need_transition = false;
    ar->next = a->upload_arenas;
    a->upload_arenas = ar;
    return ar;
}

// Reserves a 256-byte-aligned range from the current arena block for this batch, allocating a
// new block when the current one does not have room. Does not record any GPU command.
static bool arena_reserve(VxApp *a, VxUploadArena **cur_ptr, bool is_index, uint64_t alloc_bytes,
                          VxUploadArena **out_ar, uint64_t *out_off) {
    alloc_bytes = align_up_u64(alloc_bytes, 256u);
    VxUploadArena *ar = *cur_ptr;
    if (ar) {
        uint64_t off = align_up_u64(ar->used, 256u);
        if (off + alloc_bytes <= ar->size) {
            ar->used = off + alloc_bytes;
            *out_ar = ar;
            *out_off = off;
            return true;
        }
    }
    ar = arena_new(a, is_index, alloc_bytes);
    if (!ar) return false;
    ar->used = alloc_bytes; // starts at offset 0 (256-aligned)
    *cur_ptr = ar;
    *out_ar = ar;
    *out_off = 0u;
    return true;
}

static void arena_drop_ref(VxApp *a, VxUploadArena *ar) {
    if (!a || !ar) return;
    if (ar->refs > 0u) ar->refs--;
    if (ar->refs == 0u) arena_unlink_release(a, ar);
}

// Reserves a 256-byte-aligned range in the open batch's mapped UPLOAD staging blocks. New
// blocks are appended to a->batch_staging and released/unmapped at upload_end.
static bool batch_staging_reserve(VxApp *a, uint64_t alloc_bytes, ID3D12Resource **out_res,
                                  uint8_t **out_ptr, uint64_t *out_off) {
    if (!a || !a->upload_cmd) return false;
    alloc_bytes = align_up_u64(alloc_bytes, 256u);
    if (alloc_bytes == 0u) return false;
    if (a->batch_staging_count > 0u && a->batch_staging_cur < a->batch_staging_count) {
        VxStagingBlock *cur = &a->batch_staging[a->batch_staging_cur];
        uint64_t off = align_up_u64(cur->used, 256u);
        if (off + alloc_bytes <= cur->size) {
            cur->used = off + alloc_bytes;
            *out_res = cur->res;
            *out_ptr = cur->mapped + off;
            *out_off = off;
            return true;
        }
    }
    if (a->batch_staging_count >= a->batch_staging_cap) {
        uint32_t cap = a->batch_staging_cap ? a->batch_staging_cap * 2u : 4u;
        VxStagingBlock *grown = (VxStagingBlock *)realloc(a->batch_staging, (size_t)cap * sizeof(*grown));
        if (!grown) {
            vx_set_error("upload batch staging block table allocation failed");
            return false;
        }
        a->batch_staging = grown;
        a->batch_staging_cap = cap;
    }
    uint64_t sz = VX_ARENA_BLOCK_BYTES;
    if (alloc_bytes > sz) sz = align_up_u64(alloc_bytes, 4096u);
    ID3D12Resource *res = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                 D3D12_RESOURCE_STATE_GENERIC_READ, sz);
    if (!res) {
        vx_set_error("upload batch staging block allocation (%llu bytes) failed", (unsigned long long)sz);
        return false;
    }
    void *mapped = NULL;
    HRESULT hr = ID3D12Resource_Map(res, 0u, NULL, &mapped);
    if (FAILED(hr) || !mapped) {
        vx_set_error("upload batch staging block Map failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(res);
        return false;
    }
    uint32_t idx = a->batch_staging_count++;
    VxStagingBlock *b = &a->batch_staging[idx];
    b->res = res;
    b->mapped = (uint8_t *)mapped;
    b->size = sz;
    b->used = alloc_bytes;
    a->batch_staging_cur = idx;
    *out_res = b->res;
    *out_ptr = b->mapped;
    *out_off = 0u;
    return true;
}

// Ensures room for `extra` more deferred staging resources in the open upload batch. Called
// before recording copy commands so an allocation failure never leaves a recorded command
// referencing a freed staging buffer.
static bool batch_temp_reserve(VxApp *a, uint32_t extra) {
    uint32_t need = a->batch_temp_count + extra;
    if (need <= a->batch_temp_cap) return true;
    uint32_t cap = a->batch_temp_cap ? a->batch_temp_cap : 16u;
    while (cap < need) cap *= 2u;
    ID3D12Resource **grown = (ID3D12Resource **)realloc(a->batch_temp_res, (size_t)cap * sizeof(*grown));
    if (!grown) {
        vx_set_error("upload batch staging queue allocation failed");
        return false;
    }
    a->batch_temp_res = grown;
    a->batch_temp_cap = cap;
    return true;
}

static bool upload_begin(VxApp *a) {
    if (!a || !a->upload_alloc || !a->upload_cmd) {
        vx_set_error("upload path unavailable");
        return false;
    }
    if (a->in_frame) {
        vx_set_error("GPU uploads must happen between frames");
        return false;
    }
    if (a->upload_batching) {
        vx_set_error("an upload batch is already open");
        return false;
    }
    if (a->device_removed) {
        vx_set_error("D3D12 device removed/reset");
        return false;
    }
    HRESULT reason = ID3D12Device_GetDeviceRemovedReason(a->device);
    if (reason != S_OK) {
        mark_device_removed(a, reason);
        return false;
    }
    // Reset the upload allocator only once its previous submission finished (known done when
    // the whole GPU is idle, else wait on the upload fence value).
    if (!a->gpu_idle_since_submit) wait_fence_value(a, a->upload_fence_value);
    HRESULT hr = ID3D12CommandAllocator_Reset(a->upload_alloc);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("upload CommandAllocator::Reset failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    hr = ID3D12GraphicsCommandList_Reset(a->upload_cmd, a->upload_alloc, NULL);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("upload GraphicsCommandList::Reset failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    return true;
}

static bool upload_end(VxApp *a) {
    // Make all non-temporal staging stores visible before the copy commands are submitted.
    _mm_sfence();
    // Transition each shared arena block that received copies in this batch once: the implicit
    // COMMON -> COPY_DEST promotion from the CopyBufferRegion commands becomes copy-dest, then
    // the whole block lands in its final VB or IB state for all meshes suballocated in it.
    for (VxUploadArena *ar = a->upload_arenas; ar; ar = ar->next) {
        if (!ar->res || !ar->need_transition) continue;
        D3D12_RESOURCE_STATES after = ar->is_index ? D3D12_RESOURCE_STATE_INDEX_BUFFER
                                                   : D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
        barrier_transition(a->upload_cmd, ar->res, D3D12_RESOURCE_STATE_COPY_DEST, after);
        ar->need_transition = false;
    }
    HRESULT hr = ID3D12GraphicsCommandList_Close(a->upload_cmd);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("upload GraphicsCommandList::Close failed (0x%08lX)", (unsigned long)hr);
        upload_batch_release_temp(a);
        a->upload_batching = false;
        return false;
    }
    ID3D12CommandList *lists[1] = { (ID3D12CommandList *)a->upload_cmd };
    ID3D12CommandQueue_ExecuteCommandLists(a->queue, 1u, lists);
    a->gpu_idle_since_submit = false;
    uint64_t sig = ++a->fence_next;
    hr = ID3D12CommandQueue_Signal(a->queue, a->fence, sig);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("upload CommandQueue::Signal failed (0x%08lX)", (unsigned long)hr);
        upload_batch_release_temp(a);
        a->upload_batching = false;
        return false;
    }
    a->upload_fence_value = sig;
    wait_fence_value(a, sig);
    a->gpu_idle_since_submit = true;
    upload_batch_release_temp(a);
    a->upload_batching = false;
    return true;
}

bool vx_upload_begin(uint64_t handle) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_upload_begin: invalid app handle");
        return false;
    }
    if (a->upload_batching) {
        vx_set_error("vx_upload_begin: an upload batch is already open");
        return false;
    }
    if (a->in_frame) {
        vx_set_error("vx_upload_begin: uploads must happen between frames");
        return false;
    }
    if (!upload_begin(a)) return false;
    batch_temp_release_all(a);
    batch_staging_release_all(a);
    a->batch_cur_vb_arena = NULL;
    a->batch_cur_ib_arena = NULL;
    a->batch_staging_cur = 0u;
    a->upload_batching = true;
    return true;
}

bool vx_upload_end(uint64_t handle) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_upload_end: invalid app handle");
        return false;
    }
    if (!a->upload_batching) {
        vx_set_error("vx_upload_end: no upload batch is open");
        return false;
    }
    if (a->in_frame) {
        vx_set_error("vx_upload_end: uploads must happen between frames");
        return false;
    }
    return upload_end(a);
}

static ID3D12Resource *create_buffer_resource(ID3D12Device *dev, D3D12_HEAP_TYPE heap,
                                              D3D12_RESOURCE_STATES initial, uint64_t bytes) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = heap;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes;
    d.Height = 1u;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    // D3D12 buffers on DEFAULT heaps always start in COMMON and implicitly promote on first use;
    // passing any other state triggers CREATERESOURCE_STATE_IGNORED under the debug layer.
    if (heap == D3D12_HEAP_TYPE_DEFAULT) initial = D3D12_RESOURCE_STATE_COMMON;
    ID3D12Resource *r = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(dev, &hp, D3D12_HEAP_FLAG_NONE, &d, initial, NULL,
                                                      &IID_ID3D12Resource, (void **)&r);
    if (FAILED(hr) || !r) return NULL;
    return r;
}

// ---------------------------------------------------------------------------
// Meshes: DEFAULT-heap vertex/index buffers uploaded through UPLOAD staging + fence wait
// ---------------------------------------------------------------------------

static uint64_t mesh_commit_entry(VxApp *a, uint32_t slot, ID3D12Resource *vb, uint64_t vb_off,
                                  VxUploadArena *vb_owner, ID3D12Resource *ib, uint64_t ib_off,
                                  VxUploadArena *ib_owner, uint32_t vertex_count, uint32_t index_count,
                                  const float center[3], bool pt_opaque, bool ib_shared) {
    VxMesh *m = &a->meshes[slot];
    m->gen = (uint16_t)((m->gen + 1u) & 0xFFFFu);
    if (m->gen == 0u) m->gen = 1u;
    m->vb = vb;
    m->ib = ib;
    m->vb_off = vb_off;
    m->ib_off = ib_off;
    m->vb_owner = vb_owner;
    m->ib_owner = ib_owner;
    m->ib_shared = ib_shared;
    m->vertex_count = vertex_count;
    m->index_count = index_count;
    m->pt_opaque = pt_opaque;
    m->center[0] = center[0];
    m->center[1] = center[1];
    m->center[2] = center[2];
    m->alive = true;
    a->live_mesh_count++;
    a->mesh_revision++; // invalidates the DXR path-trace unified geometry cache
    return res_id_make(slot, m->gen);
}

uint64_t vx_mesh_upload(uint64_t handle, const VxWorldVertex *vertices, size_t vertex_count,
                        const uint32_t *indices, size_t index_count) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_mesh_upload: invalid app handle");
        return 0u;
    }
    if (!vertices || vertex_count == 0u || vertex_count > 0xFFFFFFFFu) {
        vx_set_error("vx_mesh_upload: vertices must be non-empty");
        return 0u;
    }
    if (!indices || index_count == 0u || index_count > 0xFFFFFFFFu || (index_count % 3u) != 0u) {
        vx_set_error("vx_mesh_upload: indices must be a non-empty multiple of 3");
        return 0u;
    }
    for (size_t i = 0u; i < index_count; i++) {
        if (indices[i] >= vertex_count) {
            vx_set_error("vx_mesh_upload: index %zu out of range (%u vertices)", i, (unsigned)vertex_count);
            return 0u;
        }
    }

    uint32_t slot = VX_MAX_MESHES;
    uint32_t start = a->mesh_slot_hint % VX_MAX_MESHES;
    for (uint32_t k = 0u; k < VX_MAX_MESHES; k++) {
        uint32_t i = (start + k) % VX_MAX_MESHES;
        if (!a->meshes[i].alive) {
            slot = i;
            break;
        }
    }
    if (slot >= VX_MAX_MESHES) {
        vx_set_error("vx_mesh_upload: mesh table full (max %u live meshes)", VX_MAX_MESHES);
        return 0u;
    }
    a->mesh_slot_hint = (slot + 1u) % VX_MAX_MESHES;

    // Canonical quad indices (0,1,2,0,2,3 per vertex quad) can share the static world quad IB.
    bool canonical = vertex_count <= (size_t)VX_SHARED_QUAD_MAX_VERTS && (vertex_count % 4u) == 0u
                     && index_count == (vertex_count / 4u) * 6u && a->world_quad_ib != NULL;
    if (canonical) {
        for (size_t q = 0u; canonical && q < vertex_count / 4u; q++) {
            uint32_t b = (uint32_t)(q * 4u);
            canonical = indices[q * 6u + 0u] == b && indices[q * 6u + 1u] == b + 1u
                        && indices[q * 6u + 2u] == b + 2u && indices[q * 6u + 3u] == b
                        && indices[q * 6u + 4u] == b + 2u && indices[q * 6u + 5u] == b + 3u;
        }
    }
    bool use_shared = canonical;

    uint64_t vb_bytes = (uint64_t)vertex_count * sizeof(VxWorldVertex);
    uint64_t ib_bytes = (uint64_t)index_count * sizeof(uint32_t);
    uint64_t vb_alloc = align_up_u64(vb_bytes, 256u);
    uint64_t ib_alloc = align_up_u64(ib_bytes, 256u);

    // Local-space AABB center, used to sort translucent meshes back-to-front in vx_still_render.
    float bmin[3] = { vertices[0].pos[0], vertices[0].pos[1], vertices[0].pos[2] };
    float bmax[3] = { vertices[0].pos[0], vertices[0].pos[1], vertices[0].pos[2] };
    for (size_t i = 1u; i < vertex_count; i++) {
        for (int k = 0; k < 3; k++) {
            float v = vertices[i].pos[k];
            if (v < bmin[k]) bmin[k] = v;
            if (v > bmax[k]) bmax[k] = v;
        }
    }
    float center[3] = {
        (bmin[0] + bmax[0]) * 0.5f,
        (bmin[1] + bmax[1]) * 0.5f,
        (bmin[2] + bmax[2]) * 0.5f,
    };
    // Per-mesh DXR opaque flag: only meshes with no cutout (0x04) / translucent (0x08) vertex
    // flags can safely skip AnyHit (D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE on the BLAS).
    bool pt_opaque = true;
    for (size_t i = 0u; i < vertex_count; i++) {
        if ((vertices[i].flags & 0x0Cu) != 0u) {
            pt_opaque = false;
            break;
        }
    }

    if (a->upload_batching) {
        // Fast batched path: reserve 256-byte-aligned ranges in the mapped UPLOAD staging blocks
        // and in the shared DEFAULT-heap vertex/index arena blocks, copy straight into staging,
        // and record one CopyBufferRegion per buffer into the open upload command list.
        ID3D12Resource *svb = NULL;
        ID3D12Resource *sib = NULL;
        uint8_t *svb_ptr = NULL;
        uint8_t *sib_ptr = NULL;
        uint64_t svb_off = 0u;
        uint64_t sib_off = 0u;
        if (use_shared) {
            // Canonical quads: upload only the vertex stream; all chunks share world_quad_ib.
            if (!batch_staging_reserve(a, vb_alloc, &svb, &svb_ptr, &svb_off)) return 0u;
            VxUploadArena *va = NULL;
            uint64_t voff = 0u;
            if (!arena_reserve(a, &a->batch_cur_vb_arena, false, vb_alloc, &va, &voff)) return 0u;
            wc_memcpy(svb_ptr, vertices, (size_t)vb_bytes);
            ID3D12GraphicsCommandList_CopyBufferRegion(a->upload_cmd, va->res, voff, svb, svb_off, vb_bytes);
            va->need_transition = true;
            va->refs++;
            return mesh_commit_entry(a, slot, va->res, voff, va, a->world_quad_ib, 0u, NULL,
                                     (uint32_t)vertex_count, (uint32_t)index_count, center, pt_opaque, true);
        }
        if (!batch_staging_reserve(a, vb_alloc, &svb, &svb_ptr, &svb_off) ||
            !batch_staging_reserve(a, ib_alloc, &sib, &sib_ptr, &sib_off)) {
            return 0u;
        }
        VxUploadArena *old_vcur = a->batch_cur_vb_arena;
        uint64_t old_vused = old_vcur ? old_vcur->used : 0u;
        VxUploadArena *va = NULL;
        VxUploadArena *ia = NULL;
        uint64_t voff = 0u;
        uint64_t ioff = 0u;
        if (!arena_reserve(a, &a->batch_cur_vb_arena, false, vb_alloc, &va, &voff)) return 0u;
        if (!arena_reserve(a, &a->batch_cur_ib_arena, true, ib_alloc, &ia, &ioff)) {
            // Roll back the vertex reservation (no commands recorded yet): restore the previous
            // block cursor or unlink/free a freshly created block.
            if (va == old_vcur) {
                if (va) va->used = old_vused;
            } else {
                a->batch_cur_vb_arena = old_vcur;
                arena_unlink_release(a, va);
            }
            return 0u;
        }
        wc_memcpy(svb_ptr, vertices, (size_t)vb_bytes);
        wc_memcpy(sib_ptr, indices, (size_t)ib_bytes);
        ID3D12GraphicsCommandList *cmd = a->upload_cmd;
        ID3D12GraphicsCommandList_CopyBufferRegion(cmd, va->res, voff, svb, svb_off, vb_bytes);
        ID3D12GraphicsCommandList_CopyBufferRegion(cmd, ia->res, ioff, sib, sib_off, ib_bytes);
        va->need_transition = true;
        ia->need_transition = true;
        va->refs++;
        ia->refs++;
        return mesh_commit_entry(a, slot, va->res, voff, va, ia->res, ioff, ia,
                                 (uint32_t)vertex_count, (uint32_t)index_count, center, pt_opaque, false);
    }

    // Non-batched path: standalone per-mesh DEFAULT buffers + dedicated UPLOAD staging, executed
    // and waited on the fence by this call.
    ID3D12Resource *vb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT,
                                                D3D12_RESOURCE_STATE_COPY_DEST, vb_alloc);
    ID3D12Resource *ib = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT,
                                                D3D12_RESOURCE_STATE_COPY_DEST, ib_alloc);
    ID3D12Resource *vb_up = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                   D3D12_RESOURCE_STATE_GENERIC_READ, vb_alloc);
    ID3D12Resource *ib_up = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                   D3D12_RESOURCE_STATE_GENERIC_READ, ib_alloc);
    if (!vb || !ib || !vb_up || !ib_up) {
        vx_set_error("vx_mesh_upload: buffer allocation failed");
        COM_RELEASE(vb);
        COM_RELEASE(ib);
        COM_RELEASE(vb_up);
        COM_RELEASE(ib_up);
        return 0u;
    }

    void *p = NULL;
    HRESULT hr = ID3D12Resource_Map(vb_up, 0u, NULL, &p);
    if (FAILED(hr) || !p) {
        vx_set_error("vx_mesh_upload: vertex staging Map failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(vb);
        COM_RELEASE(ib);
        COM_RELEASE(vb_up);
        COM_RELEASE(ib_up);
        return 0u;
    }
    memcpy(p, vertices, (size_t)vb_bytes);
    ID3D12Resource_Unmap(vb_up, 0u, NULL);
    p = NULL;
    hr = ID3D12Resource_Map(ib_up, 0u, NULL, &p);
    if (FAILED(hr) || !p) {
        vx_set_error("vx_mesh_upload: index staging Map failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(vb);
        COM_RELEASE(ib);
        COM_RELEASE(vb_up);
        COM_RELEASE(ib_up);
        return 0u;
    }
    memcpy(p, indices, (size_t)ib_bytes);
    ID3D12Resource_Unmap(ib_up, 0u, NULL);

    if (!upload_begin(a)) {
        COM_RELEASE(vb);
        COM_RELEASE(ib);
        COM_RELEASE(vb_up);
        COM_RELEASE(ib_up);
        return 0u;
    }
    ID3D12GraphicsCommandList *cmd = a->upload_cmd;
    ID3D12GraphicsCommandList_CopyBufferRegion(cmd, vb, 0u, vb_up, 0u, vb_bytes);
    ID3D12GraphicsCommandList_CopyBufferRegion(cmd, ib, 0u, ib_up, 0u, ib_bytes);

    D3D12_RESOURCE_BARRIER barriers[2];
    memset(barriers, 0, sizeof(barriers));
    barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[0].Transition.pResource = vb;
    barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[1].Transition.pResource = ib;
    barriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_INDEX_BUFFER;
    ID3D12GraphicsCommandList_ResourceBarrier(cmd, 2u, barriers);

    bool ok = upload_end(a);
    COM_RELEASE(vb_up);
    COM_RELEASE(ib_up);
    if (!ok) {
        COM_RELEASE(vb);
        COM_RELEASE(ib);
        return 0u;
    }
    return mesh_commit_entry(a, slot, vb, 0u, NULL, ib, 0u, NULL, (uint32_t)vertex_count,
                             (uint32_t)index_count, center, pt_opaque, false);
}

bool vx_mesh_destroy(uint64_t handle, uint64_t mesh_id) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a) return false;
    if (a->in_frame) {
        vx_set_error("vx_mesh_destroy must be called between frames");
        return false;
    }
    VxMesh *m = mesh_from_id(a, mesh_id);
    if (!m) {
        vx_set_error("vx_mesh_destroy: invalid or stale mesh id");
        return false;
    }
    wait_gpu_idle(a);
    if (m->vb_owner) {
        arena_drop_ref(a, m->vb_owner);
    } else {
        COM_RELEASE(m->vb);
    }
    if (m->ib_shared) {
        m->ib = NULL; // world_quad_ib is shared and released with the app
    } else if (m->ib_owner) {
        arena_drop_ref(a, m->ib_owner);
    } else {
        COM_RELEASE(m->ib);
    }
    m->vb = NULL;
    m->ib = NULL;
    m->vb_off = 0u;
    m->ib_off = 0u;
    m->vb_owner = NULL;
    m->ib_owner = NULL;
    m->ib_shared = false;
    m->vertex_count = 0u;
    m->index_count = 0u;
    m->pt_opaque = true;
    m->alive = false;
    if (a->live_mesh_count > 0u) a->live_mesh_count--;
    a->mesh_revision++; // invalidates the DXR path-trace unified geometry cache
    // World unload / remesh / region switch destroys every mesh: release the large DXR caches and
    // per-still targets so VRAM (e.g. 5x RGBA32F 4K PT targets) is not retained between worlds.
    if (a->live_mesh_count == 0u) {
        pt_cache_release(a);
        pt_targets_release(a);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Texture arrays: R8G8B8A8_UNORM_SRGB Texture2DArray, CPU 2x2 box mip chain, one SRV per slot
// ---------------------------------------------------------------------------

uint64_t vx_texarray_create(uint64_t handle, uint32_t width, uint32_t height, uint32_t layers,
                            const uint8_t *rgba, size_t rgba_len) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_texarray_create: invalid app handle");
        return 0u;
    }
    if (width == 0u || height == 0u || width > 16384u || height > 16384u) {
        vx_set_error("vx_texarray_create: width/height must be in 1..16384");
        return 0u;
    }
    if (layers == 0u || layers > 2048u) {
        vx_set_error("vx_texarray_create: layers must be in 1..2048");
        return 0u;
    }
    uint64_t slice_bytes = (uint64_t)width * (uint64_t)height * 4u;
    uint64_t need_bytes = slice_bytes * (uint64_t)layers;
    if (!rgba || (uint64_t)rgba_len != need_bytes) {
        vx_set_error("vx_texarray_create: rgba buffer must be exactly %llu bytes (layers x width x height x 4)",
                     (unsigned long long)need_bytes);
        return 0u;
    }

    uint32_t slot = VX_MAX_TEXARRAYS;
    for (uint32_t i = 0u; i < VX_MAX_TEXARRAYS; i++) {
        if (!a->texarrays[i].alive) {
            slot = i;
            break;
        }
    }
    if (slot >= VX_MAX_TEXARRAYS) {
        vx_set_error("vx_texarray_create: texture array table full (max %u live arrays)", VX_MAX_TEXARRAYS);
        return 0u;
    }

    // Full mip chain down to 1x1.
    uint32_t mips = 1u;
    {
        uint32_t md = width > height ? width : height;
        while (md > 1u) {
            md >>= 1;
            mips++;
        }
    }
    uint64_t level_base[16];
    uint64_t row_pitch[16];
    uint64_t slice_pitch[16];
    uint32_t level_w[16];
    uint32_t level_h[16];
    uint64_t total = 0u;
    uint32_t lw = width, lh = height;
    for (uint32_t l = 0u; l < mips; l++) {
        level_w[l] = lw;
        level_h[l] = lh;
        row_pitch[l] = align_up_u64((uint64_t)lw * 4u, 256u);
        slice_pitch[l] = align_up_u64(row_pitch[l] * (uint64_t)lh, 512u);
        level_base[l] = total;
        total += slice_pitch[l] * (uint64_t)layers;
        lw = lw > 1u ? (lw >> 1) : 1u;
        lh = lh > 1u ? (lh >> 1) : 1u;
    }

    ID3D12Resource *staging = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, total);
    uint8_t *buf0 = (uint8_t *)malloc((size_t)slice_bytes);
    uint8_t *buf1 = (uint8_t *)malloc((size_t)slice_bytes);
    if (!staging || !buf0 || !buf1) {
        vx_set_error("vx_texarray_create: out of memory for staging");
        COM_RELEASE(staging);
        free(buf0);
        free(buf1);
        return 0u;
    }

    void *mapped = NULL;
    ID3D12Resource_Map(staging, 0u, NULL, &mapped);
    if (!mapped) {
        vx_set_error("vx_texarray_create: Map(staging) failed");
        COM_RELEASE(staging);
        free(buf0);
        free(buf1);
        return 0u;
    }
    uint8_t *dst_base = (uint8_t *)mapped;
    // Staging row/slice padding bytes are never read by CopyTextureRegion, so the write-combined
    // staging buffer is not pre-zeroed: only the real row bytes below are written.

    // Decode LUT for sRGB -> linear (exact sRGB EOTF) and a 4096-entry linear -> sRGB byte LUT
    // so the inner box-filter loop performs no powf calls.
    float srgb_dec[256];
    for (uint32_t i = 0u; i < 256u; i++) {
        float c = (float)i / 255.0f;
        srgb_dec[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
    }
    uint8_t srgb_enc[4096];
    for (uint32_t i = 0u; i < 4096u; i++) {
        srgb_enc[i] = srgb_encode_u8((float)i / 4095.0f);
    }
    // Box-filter each layer's mip chain on the CPU in linear light with alpha weighting
    // (sum(rgb_linear * a) / sum(a), alpha box-averaged), then encode back to sRGB bytes and
    // scatter every subresource into the staging layout (256-byte row pitch, 512-byte slice
    // pitch). Mip 0 is copied verbatim from the caller's bytes.
    for (uint32_t layer = 0u; layer < layers; layer++) {
        memcpy(buf0, rgba + (size_t)layer * (size_t)slice_bytes, (size_t)slice_bytes);
        uint8_t *cur = buf0;
        uint8_t *nxt = buf1;
        lw = width;
        lh = height;
        for (uint32_t l = 0u; l < mips; l++) {
            uint8_t *dst = dst_base + level_base[l] + (uint64_t)layer * slice_pitch[l];
            for (uint32_t y = 0u; y < lh; y++) {
                memcpy(dst + (uint64_t)y * row_pitch[l], cur + (uint64_t)y * (uint64_t)lw * 4u, (size_t)lw * 4u);
            }
            if (l + 1u >= mips) break;
            uint32_t nlw = lw > 1u ? (lw >> 1) : 1u;
            uint32_t nlh = lh > 1u ? (lh >> 1) : 1u;
            for (uint32_t dy = 0u; dy < nlh; dy++) {
                uint32_t sy0 = dy * 2u < lh ? dy * 2u : lh - 1u;
                uint32_t sy1 = (dy * 2u + 1u) < lh ? dy * 2u + 1u : lh - 1u;
                for (uint32_t dx = 0u; dx < nlw; dx++) {
                    uint32_t sx0 = dx * 2u < lw ? dx * 2u : lw - 1u;
                    uint32_t sx1 = (dx * 2u + 1u) < lw ? dx * 2u + 1u : lw - 1u;
                    const uint8_t *p[4] = {
                        cur + ((uint64_t)sy0 * lw + sx0) * 4u,
                        cur + ((uint64_t)sy0 * lw + sx1) * 4u,
                        cur + ((uint64_t)sy1 * lw + sx0) * 4u,
                        cur + ((uint64_t)sy1 * lw + sx1) * 4u,
                    };
                    float sr = 0.0f, sg = 0.0f, sb = 0.0f, sa = 0.0f;
                    for (uint32_t k = 0u; k < 4u; k++) {
                        float a = (float)p[k][3] / 255.0f;
                        sr += srgb_dec[p[k][0]] * a;
                        sg += srgb_dec[p[k][1]] * a;
                        sb += srgb_dec[p[k][2]] * a;
                        sa += a;
                    }
                    float avga = sa * 0.25f;
                    float r = sa > 1e-6f ? sr / sa : 0.0f;
                    float g = sa > 1e-6f ? sg / sa : 0.0f;
                    float b = sa > 1e-6f ? sb / sa : 0.0f;
                    if (r < 0.0f) r = 0.0f; else if (r > 1.0f) r = 1.0f;
                    if (g < 0.0f) g = 0.0f; else if (g > 1.0f) g = 1.0f;
                    if (b < 0.0f) b = 0.0f; else if (b > 1.0f) b = 1.0f;
                    float aout = avga < 0.0f ? 0.0f : (avga > 1.0f ? 1.0f : avga);
                    uint8_t *q = nxt + ((uint64_t)dy * nlw + dx) * 4u;
                    q[0] = srgb_enc[(uint32_t)(r * 4095.0f + 0.5f)];
                    q[1] = srgb_enc[(uint32_t)(g * 4095.0f + 0.5f)];
                    q[2] = srgb_enc[(uint32_t)(b * 4095.0f + 0.5f)];
                    q[3] = (uint8_t)(aout * 255.0f + 0.5f);
                }
            }
            uint8_t *tmp = cur;
            cur = nxt;
            nxt = tmp;
            lw = nlw;
            lh = nlh;
        }
    }
    ID3D12Resource_Unmap(staging, 0u, NULL);
    free(buf0);
    free(buf1);

    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;

    D3D12_RESOURCE_DESC td;
    memset(&td, 0, sizeof(td));
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = width;
    td.Height = height;
    td.DepthOrArraySize = (UINT16)layers;
    td.MipLevels = (UINT16)mips;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.SampleDesc.Count = 1u;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    td.Flags = D3D12_RESOURCE_FLAG_NONE;

    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &td,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("vx_texarray_create: CreateCommittedResource failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(res);
        COM_RELEASE(staging);
        return 0u;
    }

    bool batched = a->upload_batching;
    if (batched) {
        if (!batch_temp_reserve(a, 1u)) {
            COM_RELEASE(res);
            COM_RELEASE(staging);
            return 0u;
        }
    } else if (!upload_begin(a)) {
        COM_RELEASE(res);
        COM_RELEASE(staging);
        return 0u;
    }
    ID3D12GraphicsCommandList *cmd = a->upload_cmd;
    for (uint32_t l = 0u; l < mips; l++) {
        for (uint32_t layer = 0u; layer < layers; layer++) {
            D3D12_TEXTURE_COPY_LOCATION src;
            memset(&src, 0, sizeof(src));
            src.pResource = staging;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = level_base[l] + (uint64_t)layer * slice_pitch[l];
            src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            src.PlacedFootprint.Footprint.Width = level_w[l];
            src.PlacedFootprint.Footprint.Height = level_h[l];
            src.PlacedFootprint.Footprint.Depth = 1u;
            src.PlacedFootprint.Footprint.RowPitch = (UINT)row_pitch[l];

            D3D12_TEXTURE_COPY_LOCATION dst;
            memset(&dst, 0, sizeof(dst));
            dst.pResource = res;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = l + layer * mips;
            ID3D12GraphicsCommandList_CopyTextureRegion(cmd, &dst, 0u, 0u, 0u, &src, NULL);
        }
    }
    barrier_transition(cmd, res, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    if (batched) {
        a->batch_temp_res[a->batch_temp_count++] = staging;
    } else {
        bool ok = upload_end(a);
        COM_RELEASE(staging);
        if (!ok) {
            COM_RELEASE(res);
            return 0u;
        }
    }
    uint32_t srv_slot = VX_SRV_TEXARRAY_BASE + slot; // slot 0 is reserved for the shadow map
    if (a->srv_heap) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv;
        memset(&srv, 0, sizeof(srv));
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2DArray.MostDetailedMip = 0u;
        srv.Texture2DArray.MipLevels = mips;
        srv.Texture2DArray.FirstArraySlice = 0u;
        srv.Texture2DArray.ArraySize = layers;
        srv.Texture2DArray.PlaneSlice = 0u;
        ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, srv_slot));
    }

    VxTexArray *t = &a->texarrays[slot];
    t->gen = (t->gen + 1u) & 0xFFFFu;
    if (t->gen == 0u) t->gen = 1u;
    t->res = res;
    t->srv_slot = srv_slot;
    t->width = width;
    t->height = height;
    t->layers = layers;
    t->mips = mips;
    t->alive = true;
    return res_id_make(slot, t->gen);
}

bool vx_texarray_destroy(uint64_t handle, uint64_t tex_id) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a) return false;
    if (a->in_frame) {
        vx_set_error("vx_texarray_destroy must be called between frames");
        return false;
    }
    VxTexArray *t = texarray_from_id(a, tex_id);
    if (!t) {
        vx_set_error("vx_texarray_destroy: invalid or stale texture array id");
        return false;
    }
    wait_gpu_idle(a);
    COM_RELEASE(t->res);
    t->alive = false;
    return true;
}

// ---------------------------------------------------------------------------
// 3D LUT strip (SRV slot 77) and custom .vxshader effect-card PSOs
// ---------------------------------------------------------------------------

static void create_lut_srv(VxApp *a, ID3D12Resource *res) {
    if (!a || !a->device || !a->srv_heap || !res) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_LUT_SLOT));
}

// Creates an R8G8B8A8_UNORM texture `w x h` (w = LUT size N, h = N*N rows... or 1x1 dummy),
// stages `rgba` (tightly packed, top-down) through a 256-byte-row-pitch UPLOAD buffer, copies on
// the upload command list, transitions to PIXEL_SHADER_RESOURCE, rebinds SRV slot 77 and
// releases the previous LUT resource. On any failure the previous LUT stays bound.
static bool lut_upload_raw(VxApp *a, uint32_t w, uint32_t h, const uint8_t *rgba) {
    if (!a || !a->device || !a->srv_heap || w == 0u || h == 0u || !rgba) {
        vx_set_error("vx_set_lut: invalid app handle or texture size");
        return false;
    }
    uint64_t row = align_up_u64((uint64_t)w * 4u, 256u);
    uint64_t total = row * (uint64_t)h;
    ID3D12Resource *staging = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, total);
    if (!staging) {
        vx_set_error("vx_set_lut: staging buffer allocation failed");
        return false;
    }
    void *mapped = NULL;
    if (FAILED(ID3D12Resource_Map(staging, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("vx_set_lut: Map(staging) failed");
        COM_RELEASE(staging);
        return false;
    }
    for (uint32_t y = 0u; y < h; y++) {
        memcpy((uint8_t *)mapped + (size_t)y * (size_t)row, rgba + (size_t)y * (size_t)w * 4u,
               (size_t)w * 4u);
    }
    ID3D12Resource_Unmap(staging, 0u, NULL);

    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC td;
    memset(&td, 0, sizeof(td));
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1u;
    td.MipLevels = 1u;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    td.Flags = D3D12_RESOURCE_FLAG_NONE;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &td,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("vx_set_lut: CreateCommittedResource failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(res);
        COM_RELEASE(staging);
        return false;
    }
    if (!upload_begin(a)) {
        COM_RELEASE(res);
        COM_RELEASE(staging);
        return false;
    }
    D3D12_TEXTURE_COPY_LOCATION src;
    memset(&src, 0, sizeof(src));
    src.pResource = staging;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0u;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1u;
    src.PlacedFootprint.Footprint.RowPitch = (UINT)row;
    D3D12_TEXTURE_COPY_LOCATION dst;
    memset(&dst, 0, sizeof(dst));
    dst.pResource = res;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0u;
    ID3D12GraphicsCommandList_CopyTextureRegion(a->upload_cmd, &dst, 0u, 0u, 0u, &src, NULL);
    barrier_transition(a->upload_cmd, res, D3D12_RESOURCE_STATE_COPY_DEST,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    bool ok = upload_end(a);
    COM_RELEASE(staging);
    if (!ok) {
        COM_RELEASE(res);
        return false;
    }
    ID3D12Resource *old = a->lut_tex;
    a->lut_tex = res;
    create_lut_srv(a, res);
    COM_RELEASE(old);
    return true;
}

// Uploads the 1x1 white dummy LUT used as the initial SRV 77 binding (t5 is always bound).
static bool lut_make_dummy(VxApp *a) {
    const uint8_t white[4] = { 255u, 255u, 255u, 255u };
    return lut_upload_raw(a, 1u, 1u, white);
}

bool vx_set_lut(uint64_t handle, const uint8_t *rgba, size_t rgba_len, uint32_t size) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_set_lut: invalid app handle");
        return false;
    }
    if (size < 2u || size > 64u) {
        vx_set_error("vx_set_lut: LUT size must be in 2..64 (got %u)", size);
        return false;
    }
    uint64_t need = (uint64_t)size * (uint64_t)size * (uint64_t)size * 4u;
    if (!rgba || (uint64_t)rgba_len != need) {
        vx_set_error("vx_set_lut: rgba buffer must be exactly %llu bytes (size^3 x 4)",
                     (unsigned long long)need);
        return false;
    }
    return lut_upload_raw(a, size, size * size, rgba);
}

bool vx_clear_lut(uint64_t handle) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_clear_lut: invalid app handle");
        return false;
    }
    return lut_make_dummy(a);
}

// ---------------------------------------------------------------------------
// User overlay image (SRV slot 78, post composite t6): RGBA8 UNORM, raw sRGB bytes
// ---------------------------------------------------------------------------

static void create_overlay_srv(VxApp *a, ID3D12Resource *res) {
    if (!a || !a->device || !a->srv_heap || !res) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_OVERLAY_SLOT));
}

// Creates a `w` x `h` R8G8B8A8_UNORM texture (raw sRGB display bytes, straight alpha), stages
// `rgba` (tightly packed, top-down) through a 256-byte-row-pitch UPLOAD buffer, copies on the
// upload command list, transitions to PIXEL_SHADER_RESOURCE, rebinds SRV slot 78 and releases
// the previous overlay texture. On any failure the previous image stays bound.
static bool overlay_upload_raw(VxApp *a, uint32_t w, uint32_t h, const uint8_t *rgba) {
    if (!a || !a->device || !a->srv_heap || w == 0u || h == 0u || !rgba) {
        vx_set_error("vx_set_overlay_image: invalid app handle or texture size");
        return false;
    }
    uint64_t row = align_up_u64((uint64_t)w * 4u, 256u);
    uint64_t total = row * (uint64_t)h;
    ID3D12Resource *staging = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, total);
    if (!staging) {
        vx_set_error("vx_set_overlay_image: staging buffer allocation failed");
        return false;
    }
    void *mapped = NULL;
    if (FAILED(ID3D12Resource_Map(staging, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("vx_set_overlay_image: Map(staging) failed");
        COM_RELEASE(staging);
        return false;
    }
    for (uint32_t y = 0u; y < h; y++) {
        memcpy((uint8_t *)mapped + (size_t)y * (size_t)row, rgba + (size_t)y * (size_t)w * 4u,
               (size_t)w * 4u);
    }
    ID3D12Resource_Unmap(staging, 0u, NULL);

    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC td;
    memset(&td, 0, sizeof(td));
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1u;
    td.MipLevels = 1u;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    td.Flags = D3D12_RESOURCE_FLAG_NONE;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &td,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("vx_set_overlay_image: CreateCommittedResource failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(res);
        COM_RELEASE(staging);
        return false;
    }
    if (!upload_begin(a)) {
        COM_RELEASE(res);
        COM_RELEASE(staging);
        return false;
    }
    D3D12_TEXTURE_COPY_LOCATION src;
    memset(&src, 0, sizeof(src));
    src.pResource = staging;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0u;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1u;
    src.PlacedFootprint.Footprint.RowPitch = (UINT)row;
    D3D12_TEXTURE_COPY_LOCATION dst;
    memset(&dst, 0, sizeof(dst));
    dst.pResource = res;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0u;
    ID3D12GraphicsCommandList_CopyTextureRegion(a->upload_cmd, &dst, 0u, 0u, 0u, &src, NULL);
    barrier_transition(a->upload_cmd, res, D3D12_RESOURCE_STATE_COPY_DEST,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    bool ok = upload_end(a);
    COM_RELEASE(staging);
    if (!ok) {
        COM_RELEASE(res);
        return false;
    }
    ID3D12Resource *old = a->overlay_tex;
    a->overlay_tex = res;
    create_overlay_srv(a, res);
    COM_RELEASE(old);
    return true;
}

// Uploads the 1x1 fully transparent dummy overlay image used as the initial SRV 78 binding
// (t6 is always bound; source alpha 0 makes the blend a no-op for every mode).
static bool overlay_make_dummy(VxApp *a) {
    const uint8_t clear[4] = { 0u, 0u, 0u, 0u };
    return overlay_upload_raw(a, 1u, 1u, clear);
}

bool vx_set_overlay_image(uint64_t handle, const uint8_t *rgba, size_t rgba_len, uint32_t w, uint32_t h) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_set_overlay_image: invalid app handle");
        return false;
    }
    if (w == 0u || h == 0u || w > 16384u || h > 16384u) {
        vx_set_error("vx_set_overlay_image: texture size %ux%u out of range (1..16384 per side)", w, h);
        return false;
    }
    uint64_t need = (uint64_t)w * (uint64_t)h * 4u;
    if (!rgba || (uint64_t)rgba_len != need) {
        vx_set_error("vx_set_overlay_image: rgba buffer must be exactly %llu bytes (w*h*4)",
                     (unsigned long long)need);
        return false;
    }
    return overlay_upload_raw(a, w, h, rgba);
}

bool vx_clear_overlay_image(uint64_t handle) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_clear_overlay_image: invalid app handle");
        return false;
    }
    return overlay_make_dummy(a);
}

// ---------------------------------------------------------------------------
// Live 2D UI image (SRV slot 79, ui_image PSO t0): RGBA8 UNORM, raw display bytes, straight alpha
// ---------------------------------------------------------------------------

static void create_ui_image_srv(VxApp *a, ID3D12Resource *res) {
    if (!a || !a->device || !a->srv_heap || !res) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_UI_IMAGE_SLOT));
}

// Creates a `w` x `h` R8G8B8A8_UNORM texture (raw display bytes, straight alpha), stages `rgba`
// (tightly packed, top-down) through a 256-byte-row-pitch UPLOAD buffer, copies on the upload
// command list, transitions to PIXEL_SHADER_RESOURCE, rebinds SRV slot 79 and releases the
// previous UI image texture. On any failure the previous image stays bound.
static bool ui_image_upload_raw(VxApp *a, uint32_t w, uint32_t h, const uint8_t *rgba) {
    if (!a || !a->device || !a->srv_heap || w == 0u || h == 0u || !rgba) {
        vx_set_error("vx_set_ui_image: invalid app handle or texture size");
        return false;
    }
    uint64_t row = align_up_u64((uint64_t)w * 4u, 256u);
    uint64_t total = row * (uint64_t)h;
    ID3D12Resource *staging = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, total);
    if (!staging) {
        vx_set_error("vx_set_ui_image: staging buffer allocation failed");
        return false;
    }
    void *mapped = NULL;
    if (FAILED(ID3D12Resource_Map(staging, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("vx_set_ui_image: Map(staging) failed");
        COM_RELEASE(staging);
        return false;
    }
    for (uint32_t y = 0u; y < h; y++) {
        memcpy((uint8_t *)mapped + (size_t)y * (size_t)row, rgba + (size_t)y * (size_t)w * 4u,
               (size_t)w * 4u);
    }
    ID3D12Resource_Unmap(staging, 0u, NULL);

    bool reuse = (a->ui_image_tex != NULL && a->ui_image_w == w && a->ui_image_h == h);
    ID3D12Resource *res = NULL;
    if (reuse) {
        res = a->ui_image_tex;
    } else {
        D3D12_HEAP_PROPERTIES hp;
        memset(&hp, 0, sizeof(hp));
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        hp.CreationNodeMask = 1u;
        hp.VisibleNodeMask = 1u;
        D3D12_RESOURCE_DESC td;
        memset(&td, 0, sizeof(td));
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = w;
        td.Height = h;
        td.DepthOrArraySize = 1u;
        td.MipLevels = 1u;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1u;
        td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        td.Flags = D3D12_RESOURCE_FLAG_NONE;
        HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &td,
                                                          D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                          &IID_ID3D12Resource, (void **)&res);
        if (FAILED(hr) || !res) {
            vx_set_error("vx_set_ui_image: CreateCommittedResource failed (0x%08lX)", (unsigned long)hr);
            COM_RELEASE(res);
            COM_RELEASE(staging);
            return false;
        }
    }
    if (!upload_begin(a)) {
        if (!reuse) COM_RELEASE(res);
        COM_RELEASE(staging);
        return false;
    }
    if (reuse) {
        barrier_transition(a->upload_cmd, res, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COPY_DEST);
    }
    D3D12_TEXTURE_COPY_LOCATION src;
    memset(&src, 0, sizeof(src));
    src.pResource = staging;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0u;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1u;
    src.PlacedFootprint.Footprint.RowPitch = (UINT)row;
    D3D12_TEXTURE_COPY_LOCATION dst;
    memset(&dst, 0, sizeof(dst));
    dst.pResource = res;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0u;
    ID3D12GraphicsCommandList_CopyTextureRegion(a->upload_cmd, &dst, 0u, 0u, 0u, &src, NULL);
    barrier_transition(a->upload_cmd, res, D3D12_RESOURCE_STATE_COPY_DEST,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    bool ok = upload_end(a);
    COM_RELEASE(staging);
    if (!ok) {
        if (!reuse) COM_RELEASE(res);
        return false;
    }
    if (!reuse) {
        ID3D12Resource *old = a->ui_image_tex;
        a->ui_image_tex = res;
        a->ui_image_w = w;
        a->ui_image_h = h;
        create_ui_image_srv(a, res);
        COM_RELEASE(old);
    }
    return true;
}

// Uploads the 1x1 fully transparent dummy UI image used as the initial SRV 79 binding (t0 is
// always bound; premultiplied source 0 leaves the destination unchanged).
static bool ui_image_make_dummy(VxApp *a) {
    const uint8_t clear[4] = { 0u, 0u, 0u, 0u };
    return ui_image_upload_raw(a, 1u, 1u, clear);
}

bool vx_set_ui_image(uint64_t handle, const uint8_t *rgba, size_t rgba_len, uint32_t w, uint32_t h) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_set_ui_image: invalid app handle");
        return false;
    }
    if (a->in_frame) {
        vx_set_error("vx_set_ui_image: must be called between frames");
        return false;
    }
    if (a->upload_batching) {
        vx_set_error("vx_set_ui_image: cannot upload while an upload batch is open");
        return false;
    }
    if (w == 0u || h == 0u || w > VX_UI_IMAGE_MAX_EDGE || h > VX_UI_IMAGE_MAX_EDGE) {
        vx_set_error("vx_set_ui_image: texture size %ux%u out of range (1..%u per side)", w, h,
                     (unsigned)VX_UI_IMAGE_MAX_EDGE);
        return false;
    }
    uint64_t need = (uint64_t)w * (uint64_t)h * 4u;
    if (!rgba || (uint64_t)rgba_len != need) {
        vx_set_error("vx_set_ui_image: rgba buffer must be exactly %llu bytes (w*h*4)",
                     (unsigned long long)need);
        return false;
    }
    return ui_image_upload_raw(a, w, h, rgba);
}

// Custom effect-card root signature (created lazily on the first register): root constants b0 =
// 24 DWORDs (6 float4: g_res, g_time_amt, g_p0, g_p1, g_col, g_extra), one 1-SRV descriptor
// table t0 (pixel visibility: the graded LDR intermediate) and one static linear clamp sampler
// s0 (pixel visibility).
static bool ensure_custom_root_sig(VxApp *a) {
    if (a->custom_root_sig) return true;
    D3D12_ROOT_PARAMETER params[2];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = 24u;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_DESCRIPTOR_RANGE range;
    memset(&range, 0, sizeof(range));
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1u;
    range.BaseShaderRegister = 0u;
    range.RegisterSpace = 0u;
    range.OffsetInDescriptorsFromTableStart = 0u;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1u;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC smp;
    memset(&smp, 0, sizeof(smp));
    smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    smp.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    smp.MinLOD = 0.0f;
    smp.MaxLOD = D3D12_FLOAT32_MAX;
    smp.ShaderRegister = 0u;
    smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsd;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumParameters = 2u;
    rsd.pParameters = params;
    rsd.NumStaticSamplers = 1u;
    rsd.pStaticSamplers = &smp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ID3DBlob *sig = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1_0, &sig, &err);
    if (FAILED(hr) || !sig) {
        vx_set_error("custom style root signature serialize failed (0x%08lX): %s", (unsigned long)hr,
                     (err && ID3D10Blob_GetBufferPointer(err)) ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        COM_RELEASE(err);
        return false;
    }
    COM_RELEASE(err);
    hr = ID3D12Device_CreateRootSignature(a->device, 0u, ID3D10Blob_GetBufferPointer(sig),
                                          ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature,
                                          (void **)&a->custom_root_sig);
    COM_RELEASE(sig);
    if (FAILED(hr) || !a->custom_root_sig) {
        vx_set_error("custom style CreateRootSignature failed (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(a->custom_root_sig);
        return false;
    }
    return true;
}

bool vx_style_register_custom(uint64_t handle, uint32_t slot, const uint8_t *dxil, size_t dxil_len) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_style_register_custom: invalid app handle");
        return false;
    }
    if (slot >= VX_MAX_CUSTOM_STYLES) {
        vx_set_error("vx_style_register_custom: slot %u out of range (max %u)", slot, VX_MAX_CUSTOM_STYLES - 1u);
        return false;
    }
    if (!dxil || dxil_len < 28u || dxil[0] != 'D' || dxil[1] != 'X' || dxil[2] != 'B' || dxil[3] != 'C') {
        vx_set_error("vx_style_register_custom: bytecode is not a DXBC/DXIL container");
        return false;
    }
    if (!a->has_post || !a->post_root_sig) {
        vx_set_error("vx_style_register_custom: post pipeline unavailable");
        return false;
    }
    if (!ensure_custom_root_sig(a)) return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    memset(&d, 0, sizeof(d));
    d.pRootSignature = a->custom_root_sig;
    // custom_vs (uv @0, SV_Position @1) matches the minimal user PS input `float2 uv : TEXCOORD0`.
    d.VS.pShaderBytecode = vx_dxil_custom_vs;
    d.VS.BytecodeLength = sizeof(vx_dxil_custom_vs);
    d.PS.pShaderBytecode = dxil;
    d.PS.BytecodeLength = dxil_len;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = FALSE;
    d.DepthStencilState.DepthEnable = FALSE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1u;
    d.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM; // raw UNORM view of ldr_styled (RTV slot 12)
    d.SampleDesc.Count = 1u;
    d.SampleDesc.Quality = 0u;
    ID3D12PipelineState *pso = NULL;
    HRESULT hr = ID3D12Device_CreateGraphicsPipelineState(a->device, &d, &IID_ID3D12PipelineState,
                                                          (void **)&pso);
    if (a->custom_pso[slot]) wait_gpu_idle(a);
    COM_RELEASE(a->custom_pso[slot]);
    if (FAILED(hr) || !pso) {
        vx_set_error("vx_style_register_custom: CreateGraphicsPipelineState failed (0x%08lX)", (unsigned long)hr);
        pt_log_debug_messages(a, "custom-style");
        COM_RELEASE(pso);
        return false;
    }
    a->custom_pso[slot] = pso;
    vx_log("custom effect card registered in slot %u (%zu DXIL bytes)", slot, dxil_len);
    return true;
}

bool vx_style_clear_custom(uint64_t handle) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device) {
        vx_set_error("vx_style_clear_custom: invalid app handle");
        return false;
    }
    bool any = false;
    for (uint32_t i = 0u; i < VX_MAX_CUSTOM_STYLES; i++) {
        if (a->custom_pso[i]) any = true;
    }
    if (any) wait_gpu_idle(a);
    for (uint32_t i = 0u; i < VX_MAX_CUSTOM_STYLES; i++) COM_RELEASE(a->custom_pso[i]);
    COM_RELEASE(a->custom_root_sig);
    if (a->scene_custom_slot >= 0) a->scene_custom_slot = -1;
    return true;
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

static void release_app(VxApp *a) {
    pt_release(a);
    vx_win32_destroy_window(a);
    COM_RELEASE(a->cmd);
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        VxMesh *m = &a->meshes[i];
        if (m->vb_owner) {
            m->vb = NULL; // shared arena block released below
        } else {
            COM_RELEASE(m->vb);
        }
        if (m->ib_shared || m->ib_owner) {
            m->ib = NULL;
        } else {
            COM_RELEASE(m->ib);
        }
        m->vb_off = 0u;
        m->ib_off = 0u;
        m->vb_owner = NULL;
        m->ib_owner = NULL;
        m->ib_shared = false;
        m->alive = false;
    }
    {
        VxUploadArena *ar = a->upload_arenas;
        while (ar) {
            VxUploadArena *nx = ar->next;
            COM_RELEASE(ar->res);
            free(ar);
            ar = nx;
        }
        a->upload_arenas = NULL;
        a->batch_cur_vb_arena = NULL;
        a->batch_cur_ib_arena = NULL;
    }
    for (uint32_t i = 0u; i < VX_MAX_TEXARRAYS; i++) {
        COM_RELEASE(a->texarrays[i].res);
        a->texarrays[i].alive = false;
    }
    batch_temp_release_all(a);
    free(a->batch_temp_res);
    a->batch_temp_res = NULL;
    a->batch_temp_cap = 0u;
    batch_staging_release_all(a);
    free(a->batch_staging);
    a->batch_staging = NULL;
    a->batch_staging_cap = 0u;
    COM_RELEASE(a->upload_cmd);
    COM_RELEASE(a->upload_alloc);
    for (uint32_t i = 0u; i < VX_SWAPCHAIN_BUFFERS; i++) {
        COM_RELEASE(a->allocs[i]);
        COM_RELEASE(a->sc_bufs[i]);
    }
    COM_RELEASE(a->scene_depth);
    COM_RELEASE(a->hdr_scene);
    COM_RELEASE(a->scene_copy);
    COM_RELEASE(a->ldr_color);
    COM_RELEASE(a->ldr_styled);
    COM_RELEASE(a->bloom_half[0]);
    COM_RELEASE(a->bloom_half[1]);
    COM_RELEASE(a->bloom_quarter[0]);
    COM_RELEASE(a->bloom_quarter[1]);
    COM_RELEASE(a->godray_target);
    COM_RELEASE(a->shadow_map);
    COM_RELEASE(a->dsv_heap);
    COM_RELEASE(a->pso);
    COM_RELEASE(a->root_sig);
    COM_RELEASE(a->world_pso);
    COM_RELEASE(a->world_blend_pso);
    COM_RELEASE(a->world_root_sig);
    COM_RELEASE(a->water_pso);
    COM_RELEASE(a->water_root_sig);
    COM_RELEASE(a->fx_pso);
    COM_RELEASE(a->fx_root_sig);
    COM_RELEASE(a->post_bright_pso);
    COM_RELEASE(a->post_down_pso);
    COM_RELEASE(a->post_blur_pso);
    COM_RELEASE(a->post_godray_pso);
    COM_RELEASE(a->post_composite_pso);
    COM_RELEASE(a->post_fxaa_pso);
    COM_RELEASE(a->post_style_pso);
    COM_RELEASE(a->post_root_sig);
    for (uint32_t i = 0u; i < VX_MAX_CUSTOM_STYLES; i++) COM_RELEASE(a->custom_pso[i]);
    COM_RELEASE(a->custom_root_sig);
    COM_RELEASE(a->lut_tex);
    COM_RELEASE(a->overlay_tex);
    COM_RELEASE(a->ui_image_tex);
    a->ui_image_w = 0u;
    a->ui_image_h = 0u;
    COM_RELEASE(a->sky_pso);
    COM_RELEASE(a->sky_root_sig);
    COM_RELEASE(a->shadow_pso);
    COM_RELEASE(a->shadow_root_sig);
    if (a->scene_cb && a->scene_cb_mapped) {
        ID3D12Resource_Unmap(a->scene_cb, 0u, NULL);
        a->scene_cb_mapped = NULL;
    }
    COM_RELEASE(a->scene_cb);
    if (a->lights_cb && a->lights_cb_mapped) {
        ID3D12Resource_Unmap(a->lights_cb, 0u, NULL);
        a->lights_cb_mapped = NULL;
    }
    COM_RELEASE(a->lights_cb);
    if (a->text) {
        vx_text_destroy(a->text);
        a->text = NULL;
    }
    for (uint32_t i = 0u; i < VX_SWAPCHAIN_BUFFERS; i++) {
        if (a->ui_atlas_upload[i] && a->ui_atlas_mapped[i]) {
            ID3D12Resource_Unmap(a->ui_atlas_upload[i], 0u, NULL);
            a->ui_atlas_mapped[i] = NULL;
        }
        COM_RELEASE(a->ui_atlas_upload[i]);
    }
    free(a->ui_atlas_cpu);
    a->ui_atlas_cpu = NULL;
    COM_RELEASE(a->ui_atlas);
    if (a->ui_vb && a->ui_vb_mapped) {
        ID3D12Resource_Unmap(a->ui_vb, 0u, NULL);
        a->ui_vb_mapped = NULL;
    }
    COM_RELEASE(a->ui_vb);
    COM_RELEASE(a->ui_ib);
    COM_RELEASE(a->world_quad_ib);
    COM_RELEASE(a->ui_pso);
    COM_RELEASE(a->ui_root_sig);
    COM_RELEASE(a->ui_image_pso);
    COM_RELEASE(a->ui_image_root_sig);
    COM_RELEASE(a->srv_heap);
    COM_RELEASE(a->rtv_heap);
    COM_RELEASE(a->swapchain);
    if (a->frame_waitable) {
        (void)CloseHandle(a->frame_waitable);
        a->frame_waitable = NULL;
    }
    COM_RELEASE(a->fence);
    if (a->fence_event) {
        (void)CloseHandle(a->fence_event);
        a->fence_event = NULL;
    }
    COM_RELEASE(a->queue);
    COM_RELEASE(a->device);
}

uint64_t vx_app_create(const char *title_utf8, uint32_t width, uint32_t height, int32_t adapter_index,
                       uint32_t flags) {
    g_last_error[0] = '\0';
    if (!title_utf8) title_utf8 = "Voxel";
    if (width == 0u) width = 1280u;
    if (height == 0u) height = 720u;

    VxApp **slot = NULL;
    for (uint32_t i = 0u; i < VX_MAX_APPS; i++) {
        if (g_apps[i] == NULL) {
            slot = &g_apps[i];
            break;
        }
    }
    if (!slot) {
        vx_set_error("too many live Voxel GPU apps (max %u)", VX_MAX_APPS);
        return 0u;
    }

    VxApp *a = (VxApp *)calloc(1u, sizeof(VxApp));
    if (!a) {
        vx_set_error("out of memory allocating app state");
        return 0u;
    }
    a->width = width;
    a->height = height;
    a->scene_custom_slot = -1;
    *slot = a;

    if (!vx_win32_create_window(a, title_utf8, width, height)) {
        *slot = NULL;
        release_app(a);
        free(a);
        return 0u;
    }
    // Match the swapchain to the real client area (DPI may have adjusted the outer rect).
    a->width = a->client_w;
    a->height = a->client_h;

    if (!init_gpu(a, adapter_index, flags)) {
        *slot = NULL;
        release_app(a);
        free(a);
        return 0u;
    }

    // VX_APP_HIDDEN (headless CLI render/batch): the window stays hidden/unfocused; the frame
    // pump, swapchain presents and offscreen still paths are otherwise unchanged.
    if ((flags & VX_APP_HIDDEN) == 0u) vx_win32_show_window(a);
    return (uint64_t)(uintptr_t)a;
}

void vx_app_destroy(uint64_t handle) {
    VxApp *a = app_from_handle(handle);
    if (!a) return;
    bool removed = a->device_removed || (a->device && ID3D12Device_GetDeviceRemovedReason(a->device) != S_OK);
    if (!removed) wait_gpu_idle(a);
    pt_log_debug_summary(a);
    pt_release(a);
    VxApp **slot = app_slot(a);
    if (slot) *slot = NULL;
    release_app(a);
    free(a);
}

// ---------------------------------------------------------------------------
// Events / window
// ---------------------------------------------------------------------------

uint32_t vx_app_poll(uint64_t handle, VxEvent *out, uint32_t cap) {
    VxApp *a = app_from_handle(handle);
    if (!a) return 0u;
    return vx_win32_poll(a, out, cap);
}

bool vx_app_should_quit(uint64_t handle) {
    VxApp *a = app_from_handle(handle);
    return a ? a->quit_requested : false;
}

bool vx_app_set_title(uint64_t handle, const char *title_utf8) {
    VxApp *a = app_from_handle(handle);
    if (!a) return false;
    return vx_win32_set_title(a, title_utf8);
}

bool vx_app_set_title_n(uint64_t handle, const char *title_utf8, size_t title_len) {
    char buf[256];
    if (!title_utf8) return false;
    size_t n = title_len < sizeof(buf) - 1u ? title_len : sizeof(buf) - 1u;
    if (n > 0u) {
        size_t start = n;
        while (start > 0u && ((unsigned char)title_utf8[start - 1u] & 0xC0u) == 0x80u) {
            start--;
        }
        if (start == 0u) {
            n = 0u;
        } else {
            unsigned char lead = (unsigned char)title_utf8[start - 1u];
            size_t expected = 1u;
            if ((lead & 0x80u) == 0u) expected = 1u;
            else if ((lead & 0xE0u) == 0xC0u) expected = 2u;
            else if ((lead & 0xF0u) == 0xE0u) expected = 3u;
            else if ((lead & 0xF8u) == 0xF0u) expected = 4u;
            else {
                n = start - 1u;
                expected = 0u;
            }
            if (expected > 0u && n - (start - 1u) < expected) n = start - 1u;
        }
    }
    memcpy(buf, title_utf8, n);
    buf[n] = '\0';
    return vx_app_set_title(handle, buf);
}

bool vx_app_resize(uint64_t handle, uint32_t width, uint32_t height) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->swapchain || !a->device) return false;
    if (width == 0u || height == 0u) return false;
    if (width == a->width && height == a->height) return true;
    if (a->in_frame || a->device_removed) return false;
    if (ID3D12Device_GetDeviceRemovedReason(a->device) != S_OK) {
        mark_device_removed(a, ID3D12Device_GetDeviceRemovedReason(a->device));
        return false;
    }

    wait_gpu_idle(a);
    pt_targets_release(a); // release cached PT still targets on resize
    for (uint32_t i = 0u; i < a->buffer_count; i++) COM_RELEASE(a->sc_bufs[i]);

    HRESULT hr = IDXGISwapChain3_ResizeBuffers(a->swapchain, 0u, width, height, DXGI_FORMAT_UNKNOWN,
                                               a->swapchain_flags);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            mark_device_removed(a, hr);
        } else {
            vx_set_error("ResizeBuffers(%ux%u) failed (0x%08lX)", width, height, (unsigned long)hr);
        }
        return false;
    }
    a->width = width;
    a->height = height;
    if (!create_rtvs(a)) return false;
    if (!create_depth(a)) return false;
    if (a->has_post) {
        if (!create_scene_targets(a)) {
            a->has_post = false;
            a->has_bloom = false;
            a->has_water = false;
            vx_set_error("vx_app_resize: HDR scene targets recreation failed");
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Frame loop
// ---------------------------------------------------------------------------

bool vx_frame_begin(uint64_t handle) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device || !a->swapchain || !a->cmd || a->in_frame) return false;
    if (a->device_removed) return false;
    HRESULT reason = ID3D12Device_GetDeviceRemovedReason(a->device);
    if (reason != S_OK) {
        mark_device_removed(a, reason);
        return false;
    }

    // Frame pacing: wait until DXGI is ready for the next frame (also required for the first).
    if (a->frame_waitable) {
        DWORD wr = WaitForSingleObjectEx(a->frame_waitable, 1000u, TRUE);
        if (wr != WAIT_OBJECT_0 && a->frame_count < 3u) vx_log("waitable wait returned %lu", (unsigned long)wr);
    }

    UINT bi = IDXGISwapChain3_GetCurrentBackBufferIndex(a->swapchain);
    if (bi >= a->buffer_count) bi = 0u;
    if (bi >= VX_SWAPCHAIN_BUFFERS) return false;

    wait_fence_value(a, a->fence_values[bi]);
    reason = ID3D12Device_GetDeviceRemovedReason(a->device);
    if (reason != S_OK) {
        mark_device_removed(a, reason);
        return false;
    }

    HRESULT hr = ID3D12CommandAllocator_Reset(a->allocs[bi]);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("CommandAllocator::Reset failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    hr = ID3D12GraphicsCommandList_Reset(a->cmd, a->allocs[bi], NULL);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("GraphicsCommandList::Reset failed (0x%08lX)", (unsigned long)hr);
        return false;
    }

    a->frame_buffer_index = bi;
    a->frame_drew = false;
    a->frame_pass_started = false;
    a->scene_active = false;
    a->scene_pass_started = false;
    a->scene_copied = false;
    a->overlay_pass_started = false;
    a->post_done = false;
    a->shadow_active = false;
    a->frame_shadow_valid = false;
    a->world_bound_mode = 0u;
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    a->sky_drawn = false;
    a->ui_vb_used[bi] = 0u;
    a->in_frame = true;
    QueryPerformanceCounter(&a->frame_ts);
    return true;
}

// ---------------------------------------------------------------------------
// Pass state: HDR scene pass (sky -> opaque -> copy -> translucent) + swapchain overlay pass
// (post output, gradient, 2D UI)
// ---------------------------------------------------------------------------

// A shadow pass left open by the caller ends here so another pass never starts with the shadow
// DSV still bound.
static void close_open_shadow(VxApp *a) {
    if (!a || !a->shadow_active) return;
    a->shadow_active = false;
    a->world_bound_mode = 0u;
    if (a->shadow_map && !a->shadow_in_psr) {
        barrier_transition(a->cmd, a->shadow_map, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        a->shadow_in_psr = true;
    }
    a->frame_shadow_valid = true;
}

static void set_viewport(VxApp *a, uint32_t w, uint32_t h) {
    if (w == 0u) w = 1u;
    if (h == 0u) h = 1u;
    D3D12_VIEWPORT vp;
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = (float)w;
    vp.Height = (float)h;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    D3D12_RECT sc;
    sc.left = 0;
    sc.top = 0;
    sc.right = (LONG)w;
    sc.bottom = (LONG)h;
    ID3D12GraphicsCommandList_RSSetViewports(a->cmd, 1u, &vp);
    ID3D12GraphicsCommandList_RSSetScissorRects(a->cmd, 1u, &sc);
}

static void set_full_viewport(VxApp *a) { set_viewport(a, a->width, a->height); }

// Starts the HDR scene pass once: transitions hdr_scene to RENDER_TARGET, clears it (linear
// dark clear) + the scene depth, binds the HDR RTV + writable depth DSV, sets the viewport.
static bool begin_scene_pass(VxApp *a, bool transparent) {
    if (!a || !a->in_frame || !a->cmd) return false;
    if (a->scene_pass_started) return true;
    if (!a->hdr_scene || !a->scene_depth || !a->dsv_heap || !a->has_post || !a->post_composite_pso) {
        vx_set_error("vx_scene_begin: HDR scene/post pipeline unavailable");
        return false;
    }
    close_open_shadow(a);
    ID3D12GraphicsCommandList *cmd = a->cmd;
    if (a->hdr_is_psr) {
        barrier_transition(cmd, a->hdr_scene, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_RENDER_TARGET);
        a->hdr_is_psr = false;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, VX_RTV_HDR_SLOT);
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = dsv_handle(a);
    // Linear HDR clear; alpha 0 for the Transparent backdrop matte (the sky PSO also writes
    // alpha 0 and the world/water coverage alpha 1 on top).
    const float clear[4] = { 0.020f, 0.026f, 0.045f, transparent ? 0.0f : 1.0f };
    ID3D12GraphicsCommandList_ClearRenderTargetView(cmd, rtv, clear, 0u, NULL);
    ID3D12GraphicsCommandList_ClearDepthStencilView(cmd, dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0u, 0u, NULL);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, &dsv);
    set_full_viewport(a);
    a->scene_pass_started = true;
    a->frame_pass_started = true;
    return true;
}

// Early-Z sky pass: drawn lazily AFTER opaque draws (so occluded pixels skip the sky/cloud
// shader), BEFORE depth becomes read-only / the scene copy / FX / translucent draws. The sky VS
// writes z = 1.0 (far plane) and the PSO tests LESS_EQUAL with depth write off against the
// writable scene DSV.
static bool ensure_sky_drawn(VxApp *a) {
    if (!a || !a->scene_pass_started || !a->cmd) return true;
    if (a->sky_drawn) return true;
    a->sky_drawn = true;
    if (!a->sky_pso || !a->sky_root_sig) return true;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    ID3D12GraphicsCommandList_SetPipelineState(cmd, a->sky_pso);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->sky_root_sig);
    ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 0u, a->scene_cb_va);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
    a->world_bound_mode = 0u; // PSO/root signature switched to the sky
    a->frame_drew = true;
    return true;
}

// RTV slot that post/composite and the overlay pass render into: the current swapchain back
// buffer for live frames, or the temporary still target while vx_still_render is active.
static uint32_t overlay_rtv_slot(VxApp *a) { return a->still_active ? VX_RTV_STILL_SLOT : a->frame_buffer_index; }

// Starts the overlay pass (RTV only, no DSV): the swapchain back buffer (PRESENT ->
// RENDER_TARGET) for live frames, or the offscreen still target (PIXEL_SHADER_RESOURCE ->
// RENDER_TARGET) during vx_still_render. Called by post (no clear: it overwrites every pixel),
// by the gradient demo and by the 2D UI.
static bool begin_overlay_pass(VxApp *a, bool clear) {
    if (!a || !a->in_frame || !a->cmd) return false;
    if (a->overlay_pass_started) return true;
    close_open_shadow(a);
    a->world_bound_mode = 0u;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    ID3D12Resource *rt = NULL;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    if (a->still_active) {
        rt = a->still_target;
        if (!rt) return false;
        rtv = rtv_handle(a, VX_RTV_STILL_SLOT);
        barrier_transition(cmd, rt, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else {
        uint32_t bi = a->frame_buffer_index;
        if (bi >= a->buffer_count || !a->sc_bufs[bi]) return false;
        rt = a->sc_bufs[bi];
        rtv = rtv_handle(a, bi);
        barrier_transition(cmd, rt, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    if (clear) {
        const float clear_rgba[4] = { 0.020f, 0.026f, 0.045f, 1.0f };
        ID3D12GraphicsCommandList_ClearRenderTargetView(cmd, rtv, clear_rgba, 0u, NULL);
    }
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, NULL);
    set_full_viewport(a);
    a->overlay_pass_started = true;
    a->frame_pass_started = true;
    return true;
}

// Copies the HDR scene into scene_copy and flips the scene depth to read-only PSR state, once per
// scene, right before the first translucent draw. Re-binds the HDR RTV with the read-only DSV.
static bool ensure_scene_copy(VxApp *a) {
    if (!a || !a->scene_pass_started || a->scene_copied) return true;
    if (!a->hdr_scene || !a->scene_copy || !a->scene_depth || !a->dsv_heap) return false;
    // Opaque geometry is complete here: draw Early-Z sky before depth turns read-only.
    if (!ensure_sky_drawn(a)) return false;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    D3D12_RESOURCE_BARRIER bars[5];
    uint32_t nb = 0u;
    nb = barrier_push(bars, nb, a->hdr_scene, D3D12_RESOURCE_STATE_RENDER_TARGET,
                      D3D12_RESOURCE_STATE_COPY_SOURCE);
    nb = barrier_push(bars, nb, a->scene_copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                      D3D12_RESOURCE_STATE_COPY_DEST);
    if (nb) ID3D12GraphicsCommandList_ResourceBarrier(cmd, nb, bars);
    D3D12_TEXTURE_COPY_LOCATION src;
    memset(&src, 0, sizeof(src));
    src.pResource = a->hdr_scene;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.SubresourceIndex = 0u;
    D3D12_TEXTURE_COPY_LOCATION dst;
    memset(&dst, 0, sizeof(dst));
    dst.pResource = a->scene_copy;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0u;
    ID3D12GraphicsCommandList_CopyTextureRegion(cmd, &dst, 0u, 0u, 0u, &src, NULL);
    nb = 0u;
    nb = barrier_push(bars, nb, a->hdr_scene, D3D12_RESOURCE_STATE_COPY_SOURCE,
                      D3D12_RESOURCE_STATE_RENDER_TARGET);
    nb = barrier_push(bars, nb, a->scene_copy, D3D12_RESOURCE_STATE_COPY_DEST,
                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    nb = barrier_push(bars, nb, a->scene_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                      D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (nb) ID3D12GraphicsCommandList_ResourceBarrier(cmd, nb, bars);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, VX_RTV_HDR_SLOT);
    D3D12_CPU_DESCRIPTOR_HANDLE ro = dsv_ro_handle(a);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, &ro);
    a->world_bound_mode = 0u; // read-only DSV / render-target rebind: next world draw rebinds
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    a->scene_copied = true;
    return true;
}

static void post_draw_fullscreen(VxApp *a, ID3D12PipelineState *pso, uint32_t rtv_slot, ID3D12Resource *target,
                                 const float p2[4], uint32_t t0_slot, uint32_t t1_slot, uint32_t t2_slot,
                                 uint32_t t3_slot, uint32_t t4_slot) {
    ID3D12GraphicsCommandList *cmd = a->cmd;
    a->world_bound_mode = 0u; // post PSO/root signature switch
    if (target) {
        // Bloom target: idle in PIXEL_SHADER_RESOURCE, render target only for this pass.
        barrier_transition(cmd, target, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, rtv_slot);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, NULL);
    ID3D12GraphicsCommandList_SetPipelineState(cmd, pso);
    float pc[VX_POST_CONST_DWORDS];
    memcpy(&pc[0], a->scene_bloom, 4u * sizeof(float));
    memcpy(&pc[4], a->scene_grade, 4u * sizeof(float));
    memcpy(&pc[8], p2, 4u * sizeof(float));
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, VX_POST_CONST_DWORDS, pc, 0u);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 1u, srv_gpu_handle(a, t0_slot));
    if (t1_slot != UINT32_MAX) ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 2u, srv_gpu_handle(a, t1_slot));
    if (t2_slot != UINT32_MAX) ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 3u, srv_gpu_handle(a, t2_slot));
    if (t3_slot != UINT32_MAX) ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 4u, srv_gpu_handle(a, t3_slot));
    if (t4_slot != UINT32_MAX) ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 5u, srv_gpu_handle(a, t4_slot));
    // t5 (LUT strip) and t6 (overlay image) are always bound: the 1x1 dummy texels when a pass
    // does not use them, the real textures (SRV 77 / SRV 78) for composite_ps.
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 6u, srv_gpu_handle(a, VX_SRV_LUT_SLOT));
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 7u, srv_gpu_handle(a, VX_SRV_OVERLAY_SLOT));
    ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 8u, a->scene_cb_va);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
    if (target) {
        barrier_transition(cmd, target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
}

// Custom .vxshader effect-card pass: binds the custom root signature (root constants b0 = 24
// dwords: g_res, g_time_amt, g_p0, g_p1, g_col, g_extra; t0 table = graded LDR intermediate SRV
// 75; static linear clamp s0), targets ldr_styled through its raw UNORM RTV view (slot 12) so
// the shader's sRGB-encoded output bytes land untouched, then restores the post root signature.
// The caller then runs fxaa_ps from SRV 76 to the swapchain/still target.
static void post_draw_custom(VxApp *a, uint32_t slot, ID3D12PipelineState *pso) {
    ID3D12GraphicsCommandList *cmd = a->cmd;
    a->world_bound_mode = 0u; // custom root signature/PSO switch
    float w = (float)(a->width > 0u ? a->width : 1u);
    float h = (float)(a->height > 0u ? a->height : 1u);
    float cc[24];
    memset(cc, 0, sizeof(cc));
    cc[0] = w;
    cc[1] = h;
    cc[2] = 1.0f / w;
    cc[3] = 1.0f / h;
    cc[4] = a->scene_style_time;
    cc[5] = a->scene_style_amount;
    cc[6] = 0.0f;
    cc[7] = 0.0f;
    cc[8] = a->scene_style_p[0];
    cc[9] = a->scene_style_p[1];
    cc[10] = a->scene_style_p[2];
    cc[11] = a->scene_style_p[3];
    cc[12] = 0.0f;
    cc[13] = 0.0f;
    cc[14] = 0.0f;
    cc[15] = 0.0f;
    cc[16] = a->scene_style_col[0];
    cc[17] = a->scene_style_col[1];
    cc[18] = a->scene_style_col[2];
    cc[19] = 1.0f; // custom flag
    cc[20] = w / h;
    cc[21] = 0.0f;
    cc[22] = 0.0f;
    cc[23] = 0.0f;
    (void)slot;
    barrier_transition(cmd, a->ldr_styled, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                       D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, VX_RTV_LDR_STYLED_UNORM_SLOT);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, NULL);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->custom_root_sig);
    ID3D12GraphicsCommandList_SetPipelineState(cmd, pso);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, 24u, cc, 0u);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 1u, srv_gpu_handle(a, VX_SRV_LDR_COLOR_SLOT));
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
    barrier_transition(cmd, a->ldr_styled, D3D12_RESOURCE_STATE_RENDER_TARGET,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    // Restore the post layout for the following fxaa_ps draw (overlay_rtv is already bound; the
    // caller re-binds the RTV before drawing fxaa).
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->post_root_sig);
}

// Bloom + composite: hdr_scene (PSR) -> half bright -> half blur H/V -> quarter down -> quarter
// blur H/V -> composite to the swapchain sRGB RTV. Called once per scene at scene_end.
static bool run_post(VxApp *a) {
    if (!a || !a->has_post || !a->post_root_sig || !a->post_composite_pso) return false;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    if (!a->hdr_is_psr) {
        barrier_transition(cmd, a->hdr_scene, D3D12_RESOURCE_STATE_RENDER_TARGET,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        a->hdr_is_psr = true;
    }
    if (!begin_overlay_pass(a, false)) return false;
    set_full_viewport(a);
    ID3D12DescriptorHeap *heaps[1] = { a->srv_heap };
    ID3D12GraphicsCommandList_SetDescriptorHeaps(cmd, 1u, heaps);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->post_root_sig);

    float inv_w = 1.0f / (float)(a->width > 0u ? a->width : 1u);
    float inv_h = 1.0f / (float)(a->height > 0u ? a->height : 1u);
    float hw = (float)(a->bloom_half_w > 0u ? a->bloom_half_w : 1u);
    float hh = (float)(a->bloom_half_h > 0u ? a->bloom_half_h : 1u);
    float qw = (float)(a->bloom_quarter_w > 0u ? a->bloom_quarter_w : 1u);
    float qh = (float)(a->bloom_quarter_h > 0u ? a->bloom_quarter_h : 1u);

    // 1-6b. Bloom + god-ray chain, skipped entirely when every bloom/halation/flare/star/god-ray
    //       consumer is off for this scene (composite gates the corresponding texture reads on
    //       the same params, so the idle PSR bloom targets are never sampled stale).
    if (a->scene_need_bloom) {
        // 1. Bright-pass + half-res downsample of the HDR scene.
        set_viewport(a, a->bloom_half_w, a->bloom_half_h);
        float p_bright[4] = { 0.0f, 0.0f, inv_w, inv_h };
        post_draw_fullscreen(a, a->post_bright_pso, VX_RTV_BLOOM_HALF_A_SLOT, a->bloom_half[0], p_bright,
                             VX_SRV_HDR_SCENE_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        // 2-3. Half-res separable blur (H: half[0] -> half[1], V: half[1] -> half[0]).
        float p_h[4] = { 1.0f / hw, 0.0f, 0.0f, 0.0f };
        float p_v[4] = { 0.0f, 1.0f / hh, 0.0f, 0.0f };
        post_draw_fullscreen(a, a->post_blur_pso, VX_RTV_BLOOM_HALF_B_SLOT, a->bloom_half[1], p_h,
                             VX_SRV_BLOOM_HALF_A_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        post_draw_fullscreen(a, a->post_blur_pso, VX_RTV_BLOOM_HALF_A_SLOT, a->bloom_half[0], p_v,
                             VX_SRV_BLOOM_HALF_B_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        // 4. Quarter-res downsample of the half-res bloom.
        set_viewport(a, a->bloom_quarter_w, a->bloom_quarter_h);
        float p_down[4] = { 0.0f, 0.0f, 1.0f / hw, 1.0f / hh };
        post_draw_fullscreen(a, a->post_down_pso, VX_RTV_BLOOM_QUARTER_A_SLOT, a->bloom_quarter[0], p_down,
                             VX_SRV_BLOOM_HALF_A_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        // 5-6. Quarter-res separable blur.
        float p_qh[4] = { 1.0f / qw, 0.0f, 0.0f, 0.0f };
        float p_qv[4] = { 0.0f, 1.0f / qh, 0.0f, 0.0f };
        post_draw_fullscreen(a, a->post_blur_pso, VX_RTV_BLOOM_QUARTER_B_SLOT, a->bloom_quarter[1], p_qh,
                             VX_SRV_BLOOM_QUARTER_A_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        post_draw_fullscreen(a, a->post_blur_pso, VX_RTV_BLOOM_QUARTER_A_SLOT, a->bloom_quarter[0], p_qv,
                             VX_SRV_BLOOM_QUARTER_B_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        // 6b. God rays: radial march through the bright quarter bloom toward the sun's screen pos
        //     (p2 = sun_uv.x, sun_uv.y, sun_visible, screen_aspect) -> quarter-res god-ray target.
        if (a->scene_need_godray) {
            float p_ray[4] = { a->scene_godray[0], a->scene_godray[1], a->scene_godray[2],
                               a->scene_godray[3] };
            post_draw_fullscreen(a, a->post_godray_pso, VX_RTV_GODRAY_SLOT, a->godray_target, p_ray,
                                 VX_SRV_BLOOM_QUARTER_A_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        }
    }
    // 7. Composite: HDR (DOF/tilt-shift, sharpen/clarity) + particles + finishing FX + bloom
    set_full_viewport(a);
    //    (halation) + god rays -> exposure -> ACES -> grade -> split tone -> warmth/tint ->
    //    underwater -> LUT -> vignette -> leaks -> grain. With FXAA, a built-in style card or a
    //    custom card on, composite writes the LDR intermediate (sRGB RTV 10).
    //    - Built-in card (style_ps): reads SRV 75, writes the styled LDR target sRGB RTV 11 when
    //      FXAA is on, or the swapchain/still sRGB RTV directly when FXAA is off; fxaa_ps then
    //      reads SRV 76 (styled) or SRV 75 (no card).
    //    - Custom .vxshader card (precedence over built-in): post_draw_custom writes the styled
    //      LDR target through its raw UNORM RTV view 12 (g_src = SRV 75, sRGB-encoded bytes
    //      straight through), and fxaa_ps ALWAYS runs from SRV 76 to the swapchain/still target
    //      (even when the FXAA setting is off) so the custom pass has a single output path.
    //    - No card and FXAA off: composite writes the sRGB RTV directly (unchanged path).
    float p_comp[4] = { 0.0f, 0.0f, inv_w, inv_h };
    bool use_fxaa = a->scene_fxaa && a->ldr_color && a->post_fxaa_pso;
    int cslot = a->scene_custom_slot;
    bool use_custom = cslot >= 0 && (uint32_t)cslot < VX_MAX_CUSTOM_STYLES && a->custom_root_sig &&
                      a->custom_pso[cslot] && a->ldr_color && a->ldr_styled && a->post_fxaa_pso;
    bool use_style = !use_custom && a->scene_style && a->ldr_color && a->post_style_pso;
    bool styled_mid = use_style && a->ldr_styled;
    if (use_custom) {
        post_draw_fullscreen(a, a->post_composite_pso, VX_RTV_LDR_SLOT, a->ldr_color, p_comp,
                             VX_SRV_HDR_SCENE_SLOT, VX_SRV_BLOOM_HALF_A_SLOT, VX_SRV_BLOOM_QUARTER_A_SLOT,
                             VX_SRV_SCENE_DEPTH_SLOT, VX_SRV_GODRAY_SLOT);
        post_draw_custom(a, (uint32_t)cslot, a->custom_pso[cslot]);
        float p_fxaa[4] = { inv_w, inv_h, 0.0f, 0.0f };
        post_draw_fullscreen(a, a->post_fxaa_pso, overlay_rtv_slot(a), NULL, p_fxaa,
                             VX_SRV_LDR_STYLED_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
    } else if (use_style || use_fxaa) {
        post_draw_fullscreen(a, a->post_composite_pso, VX_RTV_LDR_SLOT, a->ldr_color, p_comp,
                             VX_SRV_HDR_SCENE_SLOT, VX_SRV_BLOOM_HALF_A_SLOT, VX_SRV_BLOOM_QUARTER_A_SLOT,
                             VX_SRV_SCENE_DEPTH_SLOT, VX_SRV_GODRAY_SLOT);
        if (use_style) {
            float p_style[4] = { inv_w, inv_h, 0.0f, 0.0f };
            if (use_fxaa && styled_mid) {
                post_draw_fullscreen(a, a->post_style_pso, VX_RTV_LDR_STYLED_SLOT, a->ldr_styled, p_style,
                                     VX_SRV_LDR_COLOR_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
            } else {
                post_draw_fullscreen(a, a->post_style_pso, overlay_rtv_slot(a), NULL, p_style,
                                     VX_SRV_LDR_COLOR_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
            }
        }
        if (use_fxaa) {
            float p_fxaa[4] = { inv_w, inv_h, 0.0f, 0.0f };
            uint32_t fxaa_src = (styled_mid) ? VX_SRV_LDR_STYLED_SLOT : VX_SRV_LDR_COLOR_SLOT;
            post_draw_fullscreen(a, a->post_fxaa_pso, overlay_rtv_slot(a), NULL, p_fxaa,
                                 fxaa_src, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
        }
    } else {
        post_draw_fullscreen(a, a->post_composite_pso, overlay_rtv_slot(a), NULL, p_comp,
                             VX_SRV_HDR_SCENE_SLOT, VX_SRV_BLOOM_HALF_A_SLOT, VX_SRV_BLOOM_QUARTER_A_SLOT,
                             VX_SRV_SCENE_DEPTH_SLOT, VX_SRV_GODRAY_SLOT);
    }
    a->post_done = true;
    return true;
}

// Ends the active scene: restores the scene depth to DEPTH_WRITE if the translucent copy flipped
// it, transitions the HDR target to PSR and runs the post chain onto the swapchain.
static void finish_scene(VxApp *a) {
    if (!a) return;
    a->scene_active = false;
    if (!a->scene_pass_started) return;
    // Frames with no opaque geometry (or no blend draw) still need the sky behind everything.
    (void)ensure_sky_drawn(a);
    bool had_copy = a->scene_copied;
    a->scene_pass_started = false;
    a->scene_copied = false;
    a->world_bound_mode = 0u;
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    a->sky_drawn = false;
    if (!a->post_done) {
        // Composite samples the scene depth for DOF, so the depth buffer must be readable.
        if (a->scene_depth && !had_copy) {
            barrier_transition(a->cmd, a->scene_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                               D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        (void)run_post(a);
        if (a->scene_depth) {
            barrier_transition(a->cmd, a->scene_depth,
                               D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_DEPTH_WRITE);
        }
    } else if (had_copy && a->scene_depth) {
        barrier_transition(a->cmd, a->scene_depth,
                           D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_DEPTH_WRITE);
    }
}

bool vx_frame_draw(uint64_t handle, float time_seconds) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) return false;
    if (!begin_overlay_pass(a, true)) return false;

    ID3D12GraphicsCommandList *cmd = a->cmd;
    a->world_bound_mode = 0u; // gradient PSO/root signature
    if (a->pso && a->root_sig) {
        ID3D12GraphicsCommandList_SetPipelineState(cmd, a->pso);
        ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->root_sig);
        float aspect = a->height > 0u ? (float)a->width / (float)a->height : 1.0f;
        float params[4];
        params[0] = time_seconds;
        params[1] = (float)a->width;
        params[2] = (float)a->height;
        params[3] = aspect;
        ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, 4u, params, 0u);
        ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
    }
    a->frame_drew = true;
    return true;
}

// ---------------------------------------------------------------------------
// Shadow pass + scene (sky -> world) begin
// ---------------------------------------------------------------------------

bool vx_shadow_begin(uint64_t handle, const float *light_view_proj16) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_shadow_begin: no frame is open");
        return false;
    }
    if (!a->has_shadow || !a->shadow_pso || !a->shadow_root_sig || !a->shadow_map) {
        vx_set_error("vx_shadow_begin: shadow pipeline unavailable");
        return false;
    }
    if (a->frame_pass_started || a->scene_pass_started || a->overlay_pass_started) {
        vx_set_error("vx_shadow_begin: shadow pass must run before the main pass (before vx_scene_begin / vx_frame_draw)");
        return false;
    }
    if (a->shadow_active) {
        vx_set_error("vx_shadow_begin: a shadow pass is already active");
        return false;
    }
    if (!light_view_proj16) {
        vx_set_error("vx_shadow_begin: null light_view_proj pointer");
        return false;
    }

    ID3D12GraphicsCommandList *cmd = a->cmd;
    a->world_bound_mode = 0u; // shadow PSO/root signature
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    a->shadow_cache_valid = false;
    if (a->shadow_in_psr) {
        barrier_transition(cmd, a->shadow_map, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_DEPTH_WRITE);
        a->shadow_in_psr = false;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE sdsv = shadow_dsv_handle(a);
    ID3D12GraphicsCommandList_ClearDepthStencilView(cmd, sdsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0u, 0u, NULL);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 0u, NULL, FALSE, &sdsv);

    D3D12_VIEWPORT vp;
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = (float)VX_SHADOW_MAP_SIZE;
    vp.Height = (float)VX_SHADOW_MAP_SIZE;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    D3D12_RECT sc;
    sc.left = 0;
    sc.top = 0;
    sc.right = (LONG)VX_SHADOW_MAP_SIZE;
    sc.bottom = (LONG)VX_SHADOW_MAP_SIZE;
    ID3D12GraphicsCommandList_RSSetViewports(cmd, 1u, &vp);
    ID3D12GraphicsCommandList_RSSetScissorRects(cmd, 1u, &sc);

    ID3D12GraphicsCommandList_SetPipelineState(cmd, a->shadow_pso);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->shadow_root_sig);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, VX_SHADOW_LIGHT_DWORDS, light_view_proj16, 0u);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    memcpy(a->shadow_pending_vp, light_view_proj16, 16u * sizeof(float));
    a->shadow_active = true;
    return true;
}

// Reuses the shadow map rendered by an earlier frame when the caster geometry (mesh_revision)
// and the light view-projection are unchanged. The map is left in PIXEL_SHADER_RESOURCE state
// by vx_shadow_end, so the world shader can sample it immediately and the whole 1089-chunk
// shadow rasterization pass is skipped (static sun / orbit / pan / UI frames).
bool vx_shadow_reuse(uint64_t handle, const float *light_view_proj16) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_shadow_reuse: no frame is open");
        return false;
    }
    if (!a->has_shadow || !a->shadow_map || !light_view_proj16) return false;
    if (a->frame_pass_started || a->scene_pass_started || a->overlay_pass_started) return false;
    if (a->shadow_active) return false;
    if (!a->shadow_cache_valid || a->shadow_cache_rev != a->mesh_revision) return false;
    if (!a->shadow_in_psr) return false;
    if (memcmp(a->shadow_cache_vp, light_view_proj16, 16u * sizeof(float)) != 0) return false;
    a->frame_shadow_valid = true;
    return true;
}

static void bind_mesh_ib(VxApp *a, ID3D12GraphicsCommandList *cmd, const VxMesh *m) {
    if (m->ib == a->bound_ib && m->ib_off == a->bound_ib_off) return;
    D3D12_INDEX_BUFFER_VIEW ib;
    ib.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->ib) + m->ib_off;
    ib.SizeInBytes = m->ib_shared
                         ? (UINT)((uint64_t)(VX_SHARED_QUAD_MAX_VERTS / 4u) * 6u * sizeof(uint32_t))
                         : (UINT)((uint64_t)m->index_count * sizeof(uint32_t));
    ib.Format = DXGI_FORMAT_R32_UINT;
    ID3D12GraphicsCommandList_IASetIndexBuffer(cmd, &ib);
    a->bound_ib = m->ib;
    a->bound_ib_off = m->ib_off;
}

bool vx_shadow_draw_mesh(uint64_t handle, uint64_t mesh_id, const float *model16) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_shadow_draw_mesh: no frame is open");
        return false;
    }
    if (!a->shadow_active) {
        vx_set_error("vx_shadow_draw_mesh: call vx_shadow_begin first");
        return false;
    }
    VxMesh *m = mesh_from_id(a, mesh_id);
    if (!m) {
        vx_set_error("vx_shadow_draw_mesh: invalid or stale mesh id");
        return false;
    }
    if (!model16) {
        vx_set_error("vx_shadow_draw_mesh: null model pointer");
        return false;
    }
    ID3D12GraphicsCommandList *cmd = a->cmd;
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 1u, VX_SHADOW_MODEL_DWORDS, model16, 0u);

    D3D12_VERTEX_BUFFER_VIEW vb;
    vb.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->vb) + m->vb_off;
    vb.SizeInBytes = (UINT)((uint64_t)m->vertex_count * sizeof(VxWorldVertex));
    vb.StrideInBytes = (UINT)sizeof(VxWorldVertex);
    ID3D12GraphicsCommandList_IASetVertexBuffers(cmd, 0u, 1u, &vb);
    bind_mesh_ib(a, cmd, m);
    ID3D12GraphicsCommandList_DrawIndexedInstanced(cmd, m->index_count, 1u, 0u, 0, 0);
    return true;
}

bool vx_shadow_end(uint64_t handle) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_shadow_end: no frame is open");
        return false;
    }
    if (!a->shadow_active) {
        vx_set_error("vx_shadow_end: no shadow pass is active");
        return false;
    }
    a->shadow_active = false;
    a->world_bound_mode = 0u;
    if (a->shadow_map && !a->shadow_in_psr) {
        barrier_transition(a->cmd, a->shadow_map, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        a->shadow_in_psr = true;
    }
    memcpy(a->shadow_cache_vp, a->shadow_pending_vp, 16u * sizeof(float));
    a->shadow_cache_rev = a->mesh_revision;
    a->shadow_cache_valid = true;
    a->frame_shadow_valid = true;
    return true;
}

static float clampf(float x, float lo, float hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

// Binds the root state shared by the world and water PSOs: pipeline, root signature, SRV heap,
// camera root constants, scene CBV and the albedo/shadow SRV tables (plus the scene_copy and
// scene_depth tables for the water PSO).
static void bind_world_state(VxApp *a, ID3D12PipelineState *pso, ID3D12RootSignature *rs, bool water) {
    ID3D12GraphicsCommandList *cmd = a->cmd;
    ID3D12GraphicsCommandList_SetPipelineState(cmd, pso);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, rs);
    ID3D12DescriptorHeap *heaps[1] = { a->srv_heap };
    ID3D12GraphicsCommandList_SetDescriptorHeaps(cmd, 1u, heaps);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, VX_WORLD_CAMERA_DWORDS, a->scene_cam, 0u);
    ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 2u, a->scene_cb_va);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 3u, srv_gpu_handle(a, a->scene_tex_slot));
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 4u, srv_gpu_handle(a, VX_SRV_SHADOW_SLOT));
    if (water) {
        ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 5u, srv_gpu_handle(a, VX_SRV_SCENE_COPY_SLOT));
        ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 6u, srv_gpu_handle(a, VX_SRV_SCENE_DEPTH_SLOT));
        ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 7u, a->scene_lights_va);
    } else {
        // b3: local light buffer for the world PSO (root CBV, pixel visibility).
        ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 5u, a->scene_lights_va);
    }
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

// Packs VxSceneParams into the current back buffer's 768-byte VxSceneGpu CB slot (720-byte
// struct, zero-padded) and the per-frame light slot, and records the post/god-ray bindings.
// Shared by vx_scene_begin (raster live/still, pt_mode = false) and the DXR path-traced still
// path (pt_mode = true: shadow map validity off, DOF/tilt-shift off, FXAA off, pt flag set).
static void pack_scene_state(VxApp *a, const VxSceneParams *params, bool shadow_valid, bool pt_mode) {
    uint32_t bi = a->frame_buffer_index;
    if (bi >= VX_SCENE_CB_SLOTS) bi = 0u;
    VxSceneGpu g;
    memset(&g, 0, sizeof(g));
    memcpy(g.light_view_proj, params->light_view_proj, 16u * sizeof(float));
    if (!mat4_invert(params->view_proj, g.inv_view_proj)) {
        memset(g.inv_view_proj, 0, sizeof(g.inv_view_proj));
        g.inv_view_proj[0] = 1.0f;
        g.inv_view_proj[5] = 1.0f;
        g.inv_view_proj[10] = 1.0f;
        g.inv_view_proj[15] = 1.0f;
    }
    g.camera_pos[0] = params->camera_pos[0];
    g.camera_pos[1] = params->camera_pos[1];
    g.camera_pos[2] = params->camera_pos[2];
    g.sun_dir[0] = params->sun_dir[0];
    g.sun_dir[1] = params->sun_dir[1];
    g.sun_dir[2] = params->sun_dir[2];
    g.sun_color[0] = params->sun_color[0];
    g.sun_color[1] = params->sun_color[1];
    g.sun_color[2] = params->sun_color[2];
    g.sky_zenith[0] = params->sky_zenith[0];
    g.sky_zenith[1] = params->sky_zenith[1];
    g.sky_zenith[2] = params->sky_zenith[2];
    g.sky_horizon[0] = params->sky_horizon[0];
    g.sky_horizon[1] = params->sky_horizon[1];
    g.sky_horizon[2] = params->sky_horizon[2];
    g.ground_color[0] = params->ground_color[0];
    g.ground_color[1] = params->ground_color[1];
    g.ground_color[2] = params->ground_color[2];
    g.fog[0] = params->fog_color[0];
    g.fog[1] = params->fog_color[1];
    g.fog[2] = params->fog_color[2];
    g.fog[3] = params->fog_start;
    // Shadow term only applies when a shadow map is valid for this frame.
    float shadow_strength = params->shadow_strength;
    if (shadow_strength < 0.0f) shadow_strength = 0.0f;
    if (shadow_strength > 1.0f) shadow_strength = 1.0f;
    if (!shadow_valid) shadow_strength = 0.0f;
    g.params[0] = params->exposure;
    g.params[1] = params->ambient_strength;
    g.params[2] = shadow_strength;
    g.params[3] = params->fog_end;

    // Post chain + sky/water extras (clamped to sane ranges).
    float bloom_threshold = clampf(params->bloom_threshold, 0.0f, 32.0f);
    float bloom_intensity = clampf(params->bloom_intensity, 0.0f, 4.0f);
    float saturation = clampf(params->saturation, 0.0f, 2.0f);
    float contrast = clampf(params->contrast, 0.0f, 2.0f);
    float warmth = clampf(params->warmth, -0.5f, 0.5f);
    float vignette = clampf(params->vignette, 0.0f, 0.9f);
    float cloud_cover = clampf(params->cloud_cover, 0.0f, 1.0f);
    float cloud_speed = clampf(params->cloud_speed, -4.0f, 4.0f);
    float moon_intensity = clampf(params->moon_intensity, 0.0f, 4.0f);
    float stars = clampf(params->stars, 0.0f, 4.0f);
    float aspect = a->height > 0u ? (float)a->width / (float)a->height : 1.0f;
    g.post[0] = bloom_threshold;
    g.post[1] = bloom_intensity;
    g.post[2] = saturation;
    g.post[3] = contrast;
    g.post2[0] = warmth;
    g.post2[1] = vignette;
    g.post2[2] = cloud_cover;
    g.post2[3] = cloud_speed;
    g.moon[0] = params->moon_dir[0];
    g.moon[1] = params->moon_dir[1];
    g.moon[2] = params->moon_dir[2];
    g.moon[3] = moon_intensity;
    g.sky_extra[0] = stars;
    g.sky_extra[1] = params->time_seconds;
    g.sky_extra[2] = (float)a->width;
    g.sky_extra[3] = (float)a->height;

    // Backdrop, mist band, camera filters and DOF/tilt-shift (clamped to sane ranges).
    // 4 = Transparent alpha-matte backdrop.
    uint32_t backdrop_kind = params->backdrop_kind;
    if (backdrop_kind > 4u) backdrop_kind = 0u;
    g.backdrop_a[0] = params->backdrop_a[0];
    g.backdrop_a[1] = params->backdrop_a[1];
    g.backdrop_a[2] = params->backdrop_a[2];
    g.backdrop_b[0] = params->backdrop_b[0];
    g.backdrop_b[1] = params->backdrop_b[1];
    g.backdrop_b[2] = params->backdrop_b[2];
    g.mist_color[0] = params->mist_color[0];
    g.mist_color[1] = params->mist_color[1];
    g.mist_color[2] = params->mist_color[2];
    g.mist_color[3] = clampf(params->mist_density, 0.0f, 1.2f);
    g.mist[0] = params->mist_base_y;
    g.mist[1] = clampf(params->mist_falloff, 0.01f, 512.0f);
    g.mist[2] = (float)backdrop_kind;
    g.mist[3] = 0.0f;
    g.filters[0] = clampf(params->mono, 0.0f, 1.0f);
    g.filters[1] = clampf(params->lift, 0.0f, 0.5f);
    g.filters[2] = clampf(params->gamma, 0.25f, 4.0f);
    g.filters[3] = clampf(params->halation, 0.0f, 1.0f);
    float tr = params->tint_rgb[0];
    float tg = params->tint_rgb[1];
    float tb = params->tint_rgb[2];
    // A zeroed tint would black out the image: treat an all-zero triple as neutral (1,1,1).
    if (tr <= 0.0f && tg <= 0.0f && tb <= 0.0f) {
        tr = 1.0f;
        tg = 1.0f;
        tb = 1.0f;
    }
    g.tint[0] = clampf(tr, 0.25f, 4.0f);
    g.tint[1] = clampf(tg, 0.25f, 4.0f);
    g.tint[2] = clampf(tb, 0.25f, 4.0f);
    g.tint[3] = clampf(params->grain, 0.0f, 1.0f);
    g.dof[0] = params->dof_enabled > 0.5f ? 1.0f : 0.0f;
    g.dof[1] = params->dof_focus > 0.01f ? params->dof_focus : 0.01f;
    g.dof[2] = clampf(params->dof_aperture, 0.0f, 4.0f);
    g.dof[3] = clampf(params->dof_max_blur, 0.0f, 64.0f);
    g.tilt[0] = clampf(params->tilt_shift, 0.0f, 1.0f);
    g.tilt[1] = 0.0f;
    g.tilt[2] = 0.0f;
    g.tilt[3] = 0.0f;
    // Emissive / foliage / god-ray extras.
    g.extra[0] = clampf(params->emissive_gain, 0.0f, 8.0f);
    g.extra[1] = clampf(params->leaf_translucency, 0.0f, 2.0f);
    g.extra[2] = clampf(params->godray_intensity, 0.0f, 1.0f);
    g.extra[3] = clampf(params->godray_decay, 0.5f, 0.995f);
    // Realism pass 5: water depth / micro-PBR / FXAA tail (all clamped to sane ranges).
    g.water[0] = clampf(params->micro_pbr, 0.0f, 2.0f);
    g.water[1] = clampf(params->water_wave, 0.0f, 3.0f);
    g.water[2] = clampf(params->water_reflection, 0.0f, 2.0f);
    g.water[3] = clampf(params->caustics, 0.0f, 1.5f);
    g.water2[0] = clampf(params->foam, 0.0f, 1.0f);
    g.water2[1] = params->water_level;
    g.water2[2] = clampf(params->fxaa, 0.0f, 1.0f);
    g.water2[3] = 0.0f;
    a->scene_fxaa = g.water2[2] > 0.5f;
    // Atmosphere pass: volumetric cloud slab (altitude/thickness) + weather/atmosphere particles.
    g.clouds[0] = clampf(params->cloud_altitude, 0.0f, 512.0f);
    g.clouds[1] = clampf(params->cloud_thickness, 0.0f, 512.0f);
    uint32_t pkind = (uint32_t)(clampf(params->particle_kind, 0.0f, 3.0f) + 0.5f);
    if (pkind > 3u) pkind = 3u;
    g.clouds[2] = (float)pkind;
    g.clouds[3] = clampf(params->particle_amount, 0.0f, 1.0f);
    g.particles[0] = clampf(params->particle_size, 0.25f, 4.0f);
    g.particles[1] = clampf(params->particle_speed, 0.05f, 4.0f);
    g.particles[2] = clampf(params->particle_bokeh, 0.0f, 1.0f);
    g.particles[3] = 0.0f;
    // Finishing FX tail: lens flare, light leak (+ phase) and star filter (0..1.5, phase 0..1).
    g.fx[0] = clampf(params->lens_flare, 0.0f, 1.5f);
    g.fx[1] = clampf(params->leak, 0.0f, 1.5f);
    g.fx[2] = clampf(params->leak_phase, 0.0f, 1.0f);
    g.fx[3] = clampf(params->star_filter, 0.0f, 1.5f);
    // DXR path-traced still tail (appended after the 512-byte record).
    g.pt[0] = clampf(params->pt_samples, 0.0f, (float)VX_PT_MAX_SAMPLES);
    g.pt[1] = clampf(params->pt_bounces, 1.0f, (float)VX_PT_MAX_BOUNCES);
    g.pt[2] = pt_mode ? 1.0f : 0.0f;
    g.pt[3] = 0.0f;
    // Stylised effect-card tail: kind rounded + clamped 0..8, amount 0..1, ink rgb clamped 0..1.
    // Custom .vxshader cards: style_custom_slot = slot + 1 (rounded + clamped 0..16, 0 = none);
    // they take precedence over the built-in card, and their 4 params are actual values clamped
    // to -64..64. Built-in cards clamp param/param2 to 0..1.
    {
        uint32_t skind = (uint32_t)(clampf(params->style_kind, 0.0f, 8.0f) + 0.5f);
        if (skind > 8u) skind = 8u;
        uint32_t cslot1 = (uint32_t)(clampf(params->style_custom_slot, 0.0f, (float)VX_MAX_CUSTOM_STYLES) + 0.5f);
        if (cslot1 > VX_MAX_CUSTOM_STYLES) cslot1 = VX_MAX_CUSTOM_STYLES;
        float amt = clampf(params->style_amount, 0.0f, 1.0f);
        float pc0 = params->style_param;
        float pc1 = params->style_param2;
        float pc2 = params->style_param3;
        float pc3 = params->style_param4;
        if (cslot1 > 0u) {
            pc0 = clampf(pc0, -64.0f, 64.0f);
            pc1 = clampf(pc1, -64.0f, 64.0f);
            pc2 = clampf(pc2, -64.0f, 64.0f);
            pc3 = clampf(pc3, -64.0f, 64.0f);
        } else {
            pc0 = clampf(pc0, 0.0f, 1.0f);
            pc1 = clampf(pc1, 0.0f, 1.0f);
            pc2 = clampf(pc2, 0.0f, 1.0f);
            pc3 = clampf(pc3, 0.0f, 1.0f);
        }
        g.style[0] = (float)skind;
        g.style[1] = amt;
        g.style[2] = pc0;
        g.style[3] = pc1;
        g.style_rgb[0] = clampf(params->style_rgb[0], 0.0f, 1.0f);
        g.style_rgb[1] = clampf(params->style_rgb[1], 0.0f, 1.0f);
        g.style_rgb[2] = clampf(params->style_rgb[2], 0.0f, 1.0f);
        g.style_rgb[3] = cslot1 > 0u ? 1.0f : 0.0f;
        g.style2[0] = pc2;
        g.style2[1] = pc3;
        g.style2[2] = (float)cslot1;
        g.style2[3] = clampf(params->lut_strength, 0.0f, 1.0f);
        a->scene_custom_slot = -1;
        if (cslot1 > 0u) {
            int cs = (int)cslot1 - 1;
            if (cs >= 0 && (uint32_t)cs < VX_MAX_CUSTOM_STYLES && a->custom_pso[cs] && amt > 0.0005f) {
                a->scene_custom_slot = cs;
            }
            a->scene_style = false; // custom cards take precedence over the built-in card
        } else {
            a->scene_style = skind >= 1u && amt > 0.0005f;
        }
        a->scene_style_time = g.sky_extra[1];
        a->scene_style_amount = amt;
        a->scene_style_p[0] = pc0;
        a->scene_style_p[1] = pc1;
        a->scene_style_p[2] = pc2;
        a->scene_style_p[3] = pc3;
        a->scene_style_col[0] = g.style_rgb[0];
        a->scene_style_col[1] = g.style_rgb[1];
        a->scene_style_col[2] = g.style_rgb[2];
    }
    // Requested grade tail: split toning (strength 0..1, balance 0.05..0.95, tint colours 0..1
    // with 0.5 neutral), sharpen / clarity 0..1.
    g.grade2[0] = clampf(params->split_strength, 0.0f, 1.0f);
    g.grade2[1] = clampf(params->split_balance, 0.05f, 0.95f);
    g.grade2[2] = clampf(params->sharpen, 0.0f, 1.0f);
    g.grade2[3] = clampf(params->clarity, 0.0f, 1.0f);
    g.split_sh[0] = clampf(params->shadow_tint[0], 0.0f, 1.0f);
    g.split_sh[1] = clampf(params->shadow_tint[1], 0.0f, 1.0f);
    g.split_sh[2] = clampf(params->shadow_tint[2], 0.0f, 1.0f);
    g.split_sh[3] = 0.0f;
    g.split_hi[0] = clampf(params->highlight_tint[0], 0.0f, 1.0f);
    g.split_hi[1] = clampf(params->highlight_tint[1], 0.0f, 1.0f);
    g.split_hi[2] = clampf(params->highlight_tint[2], 0.0f, 1.0f);
    g.split_hi[3] = 0.0f;
    // Branding / display effects tail: overlay image (opacity 0..1, blend 0..5, fit 0..2, enabled)
    // and lens dirt (strength 0..1.2) + overlay source aspect (w/h) for fit/fill sampling.
    {
        uint32_t oblend = (uint32_t)(clampf(params->overlay_blend, 0.0f, 5.0f) + 0.5f);
        if (oblend > 5u) oblend = 5u;
        uint32_t ofit = (uint32_t)(clampf(params->overlay_fit, 0.0f, 2.0f) + 0.5f);
        if (ofit > 2u) ofit = 2u;
        float oop = clampf(params->overlay_opacity, 0.0f, 1.0f);
        float oen = params->overlay_enabled > 0.5f ? 1.0f : 0.0f;
        g.overlay[0] = oop;
        g.overlay[1] = (float)oblend;
        g.overlay[2] = (float)ofit;
        g.overlay[3] = oen;
        g.lens_dirt[0] = clampf(params->lens_dirt, 0.0f, 1.2f);
        g.lens_dirt[1] = clampf(params->overlay_aspect, 0.01f, 100.0f);
        g.lens_dirt[2] = 0.0f;
        g.lens_dirt[3] = 0.0f;
    }
    if (pt_mode) {
        // Path-traced stills: the post chain runs on the resolved PT image; DOF/tilt-shift need
        // the raster depth buffer (unavailable) so they are disabled, and FXAA is skipped
        // (pt_samples accumulation already anti-aliases).
        g.dof[0] = 0.0f;
        g.dof[1] = 1.0f;
        g.dof[2] = 0.0f;
        g.dof[3] = 0.0f;
        g.tilt[0] = 0.0f;
        g.water2[2] = 0.0f;
    }

    // Sun screen projection, shared by the god-ray pass (p2) and the lens flare (g.lens_sun):
    // project a far point along sun_dir through view_proj into uv. ok stays 0 when the sun is
    // below the horizon (sun_dir.y <= 0.005), behind the camera, or outside [-0.8, 1.8] uv.
    // The flare gates on ok alone; the god-ray pass additionally requires godray_intensity > 0
    // (scene_godray[2] = 0 when god rays are off).
    float gsu = 0.5f;
    float gsv = 0.5f;
    float gok = 0.0f;
    if (params->sun_dir[1] > 0.005f) {
        float px = params->camera_pos[0] + params->sun_dir[0] * 500.0f;
        float py = params->camera_pos[1] + params->sun_dir[1] * 500.0f;
        float pz = params->camera_pos[2] + params->sun_dir[2] * 500.0f;
        const float *vp = params->view_proj;
        float cx = vp[0] * px + vp[4] * py + vp[8] * pz + vp[12];
        float cy = vp[1] * px + vp[5] * py + vp[9] * pz + vp[13];
        float cw = vp[3] * px + vp[7] * py + vp[11] * pz + vp[15];
        if (cw > 1e-4f) {
            gsu = (cx / cw) * 0.5f + 0.5f;
            gsv = 0.5f - (cy / cw) * 0.5f;
            if (gsu > -0.8f && gsu < 1.8f && gsv > -0.8f && gsv < 1.8f) gok = 1.0f;
        }
    }
    g.lens_sun[0] = gsu;
    g.lens_sun[1] = gsv;
    g.lens_sun[2] = gok;
    g.lens_sun[3] = aspect;
    // Local lights: copy the pending list into this back buffer's light slot (frame_begin
    // already waited on that slot's fence). params->light_count, when > 0, caps the active count.
    uint32_t lc = a->pending_light_count;
    if (lc > VX_MAX_LIGHTS) lc = VX_MAX_LIGHTS;
    if (params->light_count > 0.0f) {
        float lcf = params->light_count + 0.5f;
        uint32_t cap = lcf >= (float)VX_MAX_LIGHTS ? VX_MAX_LIGHTS : (uint32_t)lcf;
        if (cap < lc) lc = cap;
    }
    g.light_info[0] = (float)lc;

    uint8_t *scene_slot = a->scene_cb_mapped + (size_t)bi * VX_SCENE_CB_BYTES;
    // Full 720-byte struct written (g was zeroed on the stack); 48 B slot pad is never read.
    memcpy(scene_slot, &g, sizeof(g));
    D3D12_GPU_VIRTUAL_ADDRESS cb_va =
        ID3D12Resource_GetGPUVirtualAddress(a->scene_cb) + (uint64_t)bi * VX_SCENE_CB_BYTES;

    // Pack the active local lights into this back buffer's light CB slot; entries beyond lc are
    // never read by the shaders (they loop to g_light_info.x), so no padding memset is needed.
    uint8_t *lights_slot = a->lights_cb_mapped + (size_t)bi * VX_LIGHT_CB_BYTES;
    if (lc > 0u) memcpy(lights_slot, a->pending_lights, (size_t)lc * sizeof(VxLight));
    D3D12_GPU_VIRTUAL_ADDRESS lights_va =
        ID3D12Resource_GetGPUVirtualAddress(a->lights_cb) + (uint64_t)bi * VX_LIGHT_CB_BYTES;

    // Save the scene bindings for the opaque/translucent draw helpers.
    memcpy(a->scene_cam, params->view_proj, 16u * sizeof(float));
    a->scene_cam[16] = params->camera_pos[0];
    a->scene_cam[17] = params->camera_pos[1];
    a->scene_cam[18] = params->camera_pos[2];
    a->scene_cam[19] = 0.0f;
    a->scene_cb_va = cb_va;
    a->scene_lights_va = lights_va;
    // Camera basis for fx.hlsl billboards: the upper 3x3 of inverse(view_proj) = V^-1 * P^-1
    // has columns along world-space camera right / up / backward for perspective and ortho
    // projections, so right = normalize(col0), up = normalize(col1), forward = up x right.
    {
        float rx = g.inv_view_proj[0], ry = g.inv_view_proj[1], rz = g.inv_view_proj[2];
        float ux = g.inv_view_proj[4], uy = g.inv_view_proj[5], uz = g.inv_view_proj[6];
        float rl = sqrtf(rx * rx + ry * ry + rz * rz);
        float ul = sqrtf(ux * ux + uy * uy + uz * uz);
        if (rl > 1e-6f) {
            rx /= rl; ry /= rl; rz /= rl;
        } else {
            rx = 1.0f; ry = 0.0f; rz = 0.0f;
        }
        if (ul > 1e-6f) {
            ux /= ul; uy /= ul; uz /= ul;
        } else {
            ux = 0.0f; uy = 1.0f; uz = 0.0f;
        }
        // forward = cross(up, right)
        float fx = uy * rz - uz * ry;
        float fy = uz * rx - ux * rz;
        float fz = ux * ry - uy * rx;
        float fl = sqrtf(fx * fx + fy * fy + fz * fz);
        if (fl > 1e-6f) {
            fx /= fl; fy /= fl; fz /= fl;
        } else {
            fx = 0.0f; fy = 0.0f; fz = -1.0f;
        }
        a->scene_cam_right[0] = rx;
        a->scene_cam_right[1] = ry;
        a->scene_cam_right[2] = rz;
        a->scene_cam_up[0] = ux;
        a->scene_cam_up[1] = uy;
        a->scene_cam_up[2] = uz;
        a->scene_cam_fwd[0] = fx;
        a->scene_cam_fwd[1] = fy;
        a->scene_cam_fwd[2] = fz;
    }
    a->scene_exposure = params->exposure;
    a->scene_bloom[0] = bloom_threshold;
    a->scene_bloom[1] = bloom_intensity;
    a->scene_bloom[2] = saturation;
    a->scene_bloom[3] = contrast;
    a->scene_grade[0] = warmth;
    a->scene_grade[1] = vignette;
    a->scene_grade[2] = aspect;
    a->scene_grade[3] = params->exposure;

    // God rays: reuse the sun projection computed above; zero visibility when god-ray intensity
    // is off so the pass returns 0 without changing the flare's own sun gate.
    a->scene_godray[0] = gsu;
    a->scene_godray[1] = gsv;
    a->scene_godray[2] = g.extra[2] > 0.0005f ? gok : 0.0f;
    a->scene_godray[3] = aspect;

    // Post pass scheduling: the bloom/quarter chain is needed when bloom itself, halation, lens
    // flare, star filter or god rays can consume the bright/bloom textures; the god-ray pass
    // additionally requires the sun to be visible (scene_godray[2] is 0 when god rays are off).
    a->scene_need_bloom = bloom_intensity > 0.0005f || g.filters[3] > 0.0005f || g.fx[0] > 0.0005f ||
                          g.fx[3] > 0.0005f || g.extra[2] > 0.0005f;
    a->scene_need_godray = a->scene_godray[2] > 0.0005f;
}

bool vx_scene_begin(uint64_t handle, uint64_t tex_id, const VxSceneParams *params) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_scene_begin: no frame is open");
        return false;
    }
    if (!a->world_pso || !a->world_root_sig || !a->srv_heap) {
        vx_set_error("vx_scene_begin: world pipeline unavailable");
        return false;
    }
    if (!a->has_post || !a->hdr_scene || !a->post_root_sig) {
        vx_set_error("vx_scene_begin: HDR scene/post pipeline unavailable");
        return false;
    }
    VxTexArray *t = texarray_from_id(a, tex_id);
    if (!t) {
        vx_set_error("vx_scene_begin: invalid or stale texture array id");
        return false;
    }
    if (!params) {
        vx_set_error("vx_scene_begin: null params pointer");
        return false;
    }
    if (!begin_scene_pass(a, params->backdrop_kind == 4u)) return false;

    pack_scene_state(a, params, a->frame_shadow_valid, false);
    a->scene_tex_slot = t->srv_slot;
    a->sky_drawn = false;
    a->world_bound_mode = 0u;
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;

    // Sky is deferred until opaque draws complete (ensure_sky_drawn: Early-Z against the
    // writable scene depth). Bind the world state for the first opaque draw now.
    bind_world_state(a, a->world_pso, a->world_root_sig, false);
    a->world_bound_mode = 1u;
    a->scene_active = true;
    a->frame_drew = true;
    return true;
}

static bool draw_world_mesh(VxApp *a, VxMesh *m, const float *model16, bool blend) {
    ID3D12GraphicsCommandList *cmd = a->cmd;
    if (!blend) {
        // Once the scene copy flipped depth read-only, opaque draws are not representable
        // (the caller must issue all opaque draws before translucent draws); skip defensively.
        if (a->scene_copied) return true;
        if (a->world_bound_mode != 1u) {
            bind_world_state(a, a->world_pso, a->world_root_sig, false);
            a->world_bound_mode = 1u;
        }
    } else {
        // Opaque draws are complete: draw the Early-Z sky once before any translucent/copy path.
        if (!ensure_sky_drawn(a)) return false;
        bool use_water = a->has_water && a->water_pso && a->water_root_sig && a->hdr_scene &&
                         a->scene_copy && a->scene_depth;
        if (use_water) {
            if (!ensure_scene_copy(a)) return false;
            if (a->world_bound_mode != 2u) {
                bind_world_state(a, a->water_pso, a->water_root_sig, true);
                a->world_bound_mode = 2u;
            }
        } else {
            uint32_t mode = a->world_blend_pso ? 3u : 1u;
            if (a->world_bound_mode != mode) {
                ID3D12PipelineState *pso = a->world_blend_pso ? a->world_blend_pso : a->world_pso;
                bind_world_state(a, pso, a->world_root_sig, false);
                a->world_bound_mode = mode;
            }
        }
    }
    float draw[VX_WORLD_MODEL_DWORDS];
    memcpy(draw, model16, 16u * sizeof(float));
    draw[16] = 1.0f; // tint RGBA (multiplied with the vertex tint)
    draw[17] = 1.0f;
    draw[18] = 1.0f;
    draw[19] = 1.0f;
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 1u, VX_WORLD_MODEL_DWORDS, draw, 0u);

    D3D12_VERTEX_BUFFER_VIEW vb;
    vb.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->vb) + m->vb_off;
    vb.SizeInBytes = (UINT)((uint64_t)m->vertex_count * sizeof(VxWorldVertex));
    vb.StrideInBytes = (UINT)sizeof(VxWorldVertex);
    ID3D12GraphicsCommandList_IASetVertexBuffers(cmd, 0u, 1u, &vb);
    bind_mesh_ib(a, cmd, m);
    ID3D12GraphicsCommandList_DrawIndexedInstanced(cmd, m->index_count, 1u, 0u, 0, 0);
    a->frame_drew = true;
    return true;
}

bool vx_draw_mesh(uint64_t handle, uint64_t mesh_id, const float *model16) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_draw_mesh: no frame is open");
        return false;
    }
    if (!a->scene_active) {
        vx_set_error("vx_draw_mesh: call vx_scene_begin first");
        return false;
    }
    VxMesh *m = mesh_from_id(a, mesh_id);
    if (!m) {
        vx_set_error("vx_draw_mesh: invalid or stale mesh id");
        return false;
    }
    if (!model16) {
        vx_set_error("vx_draw_mesh: null model pointer");
        return false;
    }
    return draw_world_mesh(a, m, model16, false);
}

bool vx_draw_mesh_blend(uint64_t handle, uint64_t mesh_id, const float *model16) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_draw_mesh_blend: no frame is open");
        return false;
    }
    if (!a->scene_active) {
        vx_set_error("vx_draw_mesh_blend: call vx_scene_begin first");
        return false;
    }
    VxMesh *m = mesh_from_id(a, mesh_id);
    if (!m) {
        vx_set_error("vx_draw_mesh_blend: invalid or stale mesh id");
        return false;
    }
    if (!model16) {
        vx_set_error("vx_draw_mesh_blend: null model pointer");
        return false;
    }
    return draw_world_mesh(a, m, model16, true);
}

bool vx_scene_end(uint64_t handle) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->scene_active) return false;
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    finish_scene(a);
    return true;
}

bool vx_set_lights(uint64_t handle, const VxLight *lights, uint32_t count) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a) {
        vx_set_error("vx_set_lights: invalid app handle");
        return false;
    }
    if (count > VX_MAX_LIGHTS) {
        vx_set_error("vx_set_lights: count %u exceeds VX_MAX_LIGHTS (%u)", count, VX_MAX_LIGHTS);
        return false;
    }
    if (count > 0u && !lights) {
        vx_set_error("vx_set_lights: null lights pointer");
        return false;
    }
    a->pending_light_count = count;
    if (count > 0u) memcpy(a->pending_lights, lights, (size_t)count * sizeof(VxLight));
    return true;
}

bool vx_set_fx_emitters(uint64_t handle, const VxFxEmitter *emitters, uint32_t count) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a) {
        vx_set_error("vx_set_fx_emitters: invalid app handle");
        return false;
    }
    if (count > VX_MAX_FX_EMITTERS) {
        vx_set_error("vx_set_fx_emitters: count %u exceeds VX_MAX_FX_EMITTERS (%u)", count,
                     VX_MAX_FX_EMITTERS);
        return false;
    }
    if (count > 0u && !emitters) {
        vx_set_error("vx_set_fx_emitters: null emitters pointer");
        return false;
    }
    // Sanitize into the pending list: kind rounded to 0..1, count-0 emitters dropped, per-emitter
    // count clamped to VX_FX_MAX_PER_EMITTER and the running total capped at VX_FX_MAX_PARTICLES.
    uint32_t out_n = 0u;
    uint32_t total = 0u;
    for (uint32_t i = 0u; i < count && out_n < VX_MAX_FX_EMITTERS; i++) {
        VxFxEmitter e = emitters[i];
        if (e.kind > 1u) e.kind = 0u;
        if (e.count == 0u) continue;
        if (e.count > VX_FX_MAX_PER_EMITTER) e.count = VX_FX_MAX_PER_EMITTER;
        uint32_t rem = VX_FX_MAX_PARTICLES - total;
        if (rem == 0u) break;
        if (e.count > rem) e.count = rem;
        total += e.count;
        a->pending_fx[out_n++] = e;
    }
    a->pending_fx_count = out_n;
    return true;
}

bool vx_fx_draw(uint64_t handle, float time_seconds) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_fx_draw: no frame is open");
        return false;
    }
    if (!a->scene_active || !a->scene_pass_started || a->post_done) {
        vx_set_error("vx_fx_draw: call between vx_scene_begin and vx_scene_end");
        return false;
    }
    // No emitters: no PSO, no state change, no draw call.
    if (a->pending_fx_count == 0u) return true;
    if (!ensure_fx_pipeline(a)) return false;
    if (!(time_seconds > -1.0e9f && time_seconds < 1.0e9f)) time_seconds = 0.0f;
    if (!ensure_sky_drawn(a)) return false;

    ID3D12GraphicsCommandList *cmd = a->cmd;
    a->world_bound_mode = 0u; // FX PSO/root signature switch
    ID3D12GraphicsCommandList_SetPipelineState(cmd, a->fx_pso);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->fx_root_sig);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    float aspect = a->height > 0u ? (float)a->width / (float)a->height : 1.0f;
    float vp_h = (float)(a->height > 0u ? a->height : 1u);
    for (uint32_t i = 0u; i < a->pending_fx_count; i++) {
        const VxFxEmitter *e = &a->pending_fx[i];
        float c[VX_FX_CONST_DWORDS];
        memset(c, 0, sizeof(c));
        c[0] = e->pos[0];
        c[1] = e->pos[1];
        c[2] = e->pos[2];
        c[3] = e->spread;
        c[4] = e->color[0];
        c[5] = e->color[1];
        c[6] = e->color[2];
        c[7] = e->intensity;
        c[8] = (float)e->kind;
        c[9] = e->seed;
        c[10] = e->speed;
        c[11] = e->gravity;
        c[12] = e->lifetime;
        c[13] = e->size;
        c[14] = e->spread;
        c[15] = e->wander;
        c[16] = e->twinkle;
        c[17] = e->streak;
        c[18] = 0.0f;
        c[19] = time_seconds;
        c[20] = a->scene_cam_right[0];
        c[21] = a->scene_cam_right[1];
        c[22] = a->scene_cam_right[2];
        c[23] = aspect;
        c[24] = a->scene_cam_up[0];
        c[25] = a->scene_cam_up[1];
        c[26] = a->scene_cam_up[2];
        c[27] = vp_h;
        c[28] = a->scene_cam[16];
        c[29] = a->scene_cam[17];
        c[30] = a->scene_cam[18];
        c[31] = 0.0f;
        c[32] = a->scene_cam_fwd[0];
        c[33] = a->scene_cam_fwd[1];
        c[34] = a->scene_cam_fwd[2];
        c[35] = 0.0f;
        memcpy(&c[36], a->scene_cam, 16u * sizeof(float));
        ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, VX_FX_CONST_DWORDS, c, 0u);
        ID3D12GraphicsCommandList_DrawInstanced(cmd, 6u, e->count, 0u, 0u);
    }
    a->frame_drew = true;
    return true;
}

uint64_t vx_frame_end(uint64_t handle) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) return 0ull;
    uint32_t bi = a->frame_buffer_index;
    if (bi >= a->buffer_count) {
        a->in_frame = false;
        return 0ull;
    }
    // Finish any open scene (post chain), then make sure the swapchain overlay pass started
    // (clear for empty/UI-only frames) before transitioning the back buffer to PRESENT.
    if (a->scene_active || a->scene_pass_started) finish_scene(a);
    if (!a->overlay_pass_started) (void)begin_overlay_pass(a, true);
    if (a->overlay_pass_started && a->sc_bufs[bi]) {
        barrier_transition(a->cmd, a->sc_bufs[bi], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    }
    a->in_frame = false;
    a->scene_active = false;
    a->scene_pass_started = false;
    a->scene_copied = false;
    a->overlay_pass_started = false;
    a->post_done = false;
    a->shadow_active = false;
    a->frame_pass_started = false;
    a->world_bound_mode = 0u;
    a->sky_drawn = false;

    HRESULT hr = ID3D12GraphicsCommandList_Close(a->cmd);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("GraphicsCommandList::Close failed (0x%08lX)", (unsigned long)hr);
        return 0ull;
    }

    ID3D12CommandList *lists[1] = { (ID3D12CommandList *)a->cmd };
    ID3D12CommandQueue_ExecuteCommandLists(a->queue, 1u, lists);
    a->gpu_idle_since_submit = false;

    uint64_t sig = ++a->fence_next;
    hr = ID3D12CommandQueue_Signal(a->queue, a->fence, sig);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("CommandQueue::Signal failed (0x%08lX)", (unsigned long)hr);
        return 0ull;
    }
    a->fence_values[bi] = sig;

    UINT sync_interval = a->vsync ? 1u : 0u;
    UINT present_flags = (a->tearing_present && !a->vsync) ? (UINT)DXGI_PRESENT_ALLOW_TEARING : 0u;
    hr = IDXGISwapChain3_Present(a->swapchain, sync_interval, present_flags);
    if (a->frame_count < 3u) {
        vx_log("present hr=0x%08lX sync=%u flags=0x%X", (unsigned long)hr, sync_interval, present_flags);
    }

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (a->qpc_freq.QuadPart > 0) {
        a->last_frame_cpu_ms = (double)(now.QuadPart - a->frame_ts.QuadPart) * 1000.0 / (double)a->qpc_freq.QuadPart;
    }

    bool ok = SUCCEEDED(hr);
    bool removed = false;
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        removed = true;
        mark_device_removed(a, hr);
    } else if (FAILED(hr)) {
        vx_set_error("IDXGISwapChain3::Present failed (0x%08lX)", (unsigned long)hr);
    }
    if (ok) a->frame_count++;

    uint64_t packed = 0ull;
    if (ok) packed |= VX_FRAME_OK;
    if (removed) packed |= VX_FRAME_DEVICE_REMOVED;
    packed |= ((uint64_t)a->frame_count) << VX_FRAME_INDEX_SHIFT;
    return packed;
}

// ---------------------------------------------------------------------------
// 2D UI batch, text, and relative mouse input
// ---------------------------------------------------------------------------

// Copies glyph rows rasterized since the last UI draw from the CPU mirror into the current
// frame's dedicated UPLOAD buffer, then records CopyTextureRegion into the atlas texture.
static void ui_upload_dirty_atlas(VxApp *a) {
    if (!a || !a->cmd) return;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    uint32_t dy0 = 0u;
    uint32_t dy1 = 0u;
    uint32_t bi = a->frame_buffer_index;
    if (bi >= VX_SWAPCHAIN_BUFFERS) bi = 0u;
    if (a->text && vx_text_take_dirty(a->text, &dy0, &dy1) && dy1 > dy0 && a->ui_atlas && a->ui_atlas_cpu &&
        a->ui_atlas_upload[bi] && a->ui_atlas_mapped[bi]) {
        if (dy1 > VX_UI_ATLAS_DIM) dy1 = VX_UI_ATLAS_DIM;
        size_t row_pitch = (size_t)align_up_u64(VX_UI_ATLAS_DIM, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        size_t off = (size_t)dy0 * row_pitch;
        size_t bytes = (size_t)(dy1 - dy0) * row_pitch;
        memcpy(a->ui_atlas_mapped[bi] + off, a->ui_atlas_cpu + off, bytes);
        barrier_transition(cmd, a->ui_atlas, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION src;
        memset(&src, 0, sizeof(src));
        src.pResource = a->ui_atlas_upload[bi];
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = 0u;
        src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UNORM;
        src.PlacedFootprint.Footprint.Width = VX_UI_ATLAS_DIM;
        src.PlacedFootprint.Footprint.Height = VX_UI_ATLAS_DIM;
        src.PlacedFootprint.Footprint.Depth = 1u;
        src.PlacedFootprint.Footprint.RowPitch = (UINT)row_pitch;
        D3D12_TEXTURE_COPY_LOCATION dst;
        memset(&dst, 0, sizeof(dst));
        dst.pResource = a->ui_atlas;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = 0u;
        D3D12_BOX box;
        box.left = 0u;
        box.top = dy0;
        box.front = 0u;
        box.right = VX_UI_ATLAS_DIM;
        box.bottom = dy1;
        box.back = 1u;
        ID3D12GraphicsCommandList_CopyTextureRegion(cmd, &dst, 0u, dy0, 0u, &src, &box);
        barrier_transition(cmd, a->ui_atlas, D3D12_RESOURCE_STATE_COPY_DEST,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
}

// Copies one UI vertex batch into `ring_slot` of the mapped vertex ring at that slot's per-frame
// cursor (recorded draw calls read the same UPLOAD memory, so consecutive batches in one frame
// must not overwrite each other's vertices) and draws it with the UI PSO on the currently bound
// overlay RTV (viewport = a->width x a->height, so still renders use the still size), sampling
// SRV heap slot `srv_slot`: VX_SRV_UI_SLOT = the glyph/fill atlas, VX_SRV_STILL_IMAGE_SLOT = a
// still's logo image (full 0..1 UV, sRGB texture).
static bool ui_draw_batch(VxApp *a, uint32_t ring_slot, const VxUiVertex *verts, size_t vertex_count,
                          uint32_t srv_slot) {
    if (!a || !a->cmd || !a->ui_pso || !a->ui_root_sig || !a->ui_vb || !a->ui_ib || !a->ui_vb_mapped) return false;
    if (!verts || vertex_count == 0u || (vertex_count % 4u) != 0u || vertex_count > VX_MAX_UI_VERTICES) return false;
    if (ring_slot >= VX_SWAPCHAIN_BUFFERS) ring_slot = 0u;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    size_t slot_bytes = (size_t)VX_UI_SLOT_VERTICES * sizeof(VxUiVertex);
    uint32_t used = a->ui_vb_used[ring_slot];
    if ((uint64_t)used + (uint64_t)vertex_count > (uint64_t)VX_UI_SLOT_VERTICES) {
        vx_set_error("vx_ui_draw: per-frame UI vertex budget exceeded (%u + %zu > %u)", (unsigned)used,
                     vertex_count, (unsigned)VX_UI_SLOT_VERTICES);
        return false;
    }
    size_t off_bytes = (size_t)used * sizeof(VxUiVertex);
    size_t bytes = vertex_count * sizeof(VxUiVertex);
    memcpy(a->ui_vb_mapped + (size_t)ring_slot * slot_bytes + off_bytes, verts, bytes);
    a->ui_vb_used[ring_slot] = used + (uint32_t)vertex_count;

    // Full-target viewport/scissor (the world pass uses the same rect; reset defensively).
    D3D12_VIEWPORT vp;
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = (float)a->width;
    vp.Height = (float)a->height;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    D3D12_RECT sc;
    sc.left = 0;
    sc.top = 0;
    sc.right = (LONG)a->width;
    sc.bottom = (LONG)a->height;
    ID3D12GraphicsCommandList_RSSetViewports(cmd, 1u, &vp);
    ID3D12GraphicsCommandList_RSSetScissorRects(cmd, 1u, &sc);

    a->world_bound_mode = 0u; // UI PSO/root signature switch
    ID3D12GraphicsCommandList_SetPipelineState(cmd, a->ui_pso);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->ui_root_sig);
    ID3D12DescriptorHeap *heaps[1] = { a->srv_heap };
    ID3D12GraphicsCommandList_SetDescriptorHeaps(cmd, 1u, heaps);
    float rc[4];
    rc[0] = (float)a->width;
    rc[1] = (float)a->height;
    rc[2] = 0.0f;
    rc[3] = 0.0f;
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, 4u, rc, 0u);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 1u, srv_gpu_handle(a, srv_slot));

    D3D12_VERTEX_BUFFER_VIEW vb;
    vb.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(a->ui_vb) + (uint64_t)ring_slot * (uint64_t)slot_bytes + (uint64_t)off_bytes;
    vb.SizeInBytes = (UINT)bytes;
    vb.StrideInBytes = (UINT)sizeof(VxUiVertex);
    ID3D12GraphicsCommandList_IASetVertexBuffers(cmd, 0u, 1u, &vb);
    D3D12_INDEX_BUFFER_VIEW ib;
    ib.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(a->ui_ib);
    ib.SizeInBytes = (UINT)(((uint64_t)vertex_count / 4u) * 6u * sizeof(uint32_t));
    ib.Format = DXGI_FORMAT_R32_UINT;
    ID3D12GraphicsCommandList_IASetIndexBuffer(cmd, &ib);
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawIndexedInstanced(cmd, (UINT)((vertex_count / 4u) * 6u), 1u, 0u, 0, 0);
    a->frame_drew = true;
    return true;
}

bool vx_ui_draw(uint64_t handle, const VxUiVertex *verts, size_t vertex_count) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) {
        vx_set_error("vx_ui_draw: no frame is open");
        return false;
    }
    if (!a->has_ui || !a->ui_pso || !a->ui_root_sig || !a->ui_atlas || !a->ui_vb || !a->ui_ib) {
        vx_set_error("vx_ui_draw: UI pipeline unavailable");
        return false;
    }
    if (!verts || vertex_count == 0u || (vertex_count % 4u) != 0u) {
        vx_set_error("vx_ui_draw: vertex_count must be a non-zero multiple of 4");
        return false;
    }
    if (vertex_count > VX_MAX_UI_VERTICES) {
        vx_set_error("vx_ui_draw: vertex_count %zu exceeds VX_MAX_UI_VERTICES (%u)", vertex_count,
                     (unsigned)VX_MAX_UI_VERTICES);
        return false;
    }
    // UI draws on the swapchain overlay pass (after post); a still-open scene finishes first.
    if (a->scene_active || a->scene_pass_started) finish_scene(a);
    if (!begin_overlay_pass(a, true)) return false;
    ui_upload_dirty_atlas(a);
    uint32_t bi = a->frame_buffer_index;
    if (bi >= VX_SWAPCHAIN_BUFFERS) bi = 0u;
    if (!ui_draw_batch(a, bi, verts, vertex_count, VX_SRV_UI_SLOT)) {
        vx_set_error("vx_ui_draw: UI vertex buffer unavailable");
        return false;
    }
    return true;
}

bool vx_ui_image_draw(uint64_t handle, float x, float y, float w, float h, float opacity) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd || a->still_active) {
        vx_set_error("vx_ui_image_draw: no frame is open");
        return false;
    }
    // Empty / non-finite rect: nothing to draw (success, no pass change).
    if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h) || !(w > 0.0f) || !(h > 0.0f)) {
        return true;
    }
    if (!(opacity > 0.0f)) return true; // opacity <= 0 (or NaN): nothing to draw
    if (opacity > 1.0f) opacity = 1.0f;
    // Missing pipeline / texture: draw nothing gracefully (the dummy makes this a no-op normally).
    if (!a->has_ui_image || !a->ui_image_pso || !a->ui_image_root_sig || !a->ui_image_tex || !a->srv_heap) {
        return true;
    }
    // UI images draw on the swapchain overlay pass (after post); a still-open scene finishes first.
    if (a->scene_active || a->scene_pass_started) finish_scene(a);
    if (!begin_overlay_pass(a, true)) return false;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    set_viewport(a, a->width, a->height);
    a->world_bound_mode = 0u; // ui_image PSO/root signature switch
    ID3D12GraphicsCommandList_SetPipelineState(cmd, a->ui_image_pso);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->ui_image_root_sig);
    ID3D12DescriptorHeap *heaps[1] = { a->srv_heap };
    ID3D12GraphicsCommandList_SetDescriptorHeaps(cmd, 1u, heaps);
    float rc[8];
    rc[0] = x;
    rc[1] = y;
    rc[2] = w;
    rc[3] = h;
    rc[4] = opacity;
    rc[5] = (float)(a->width > 0u ? a->width : 1u);
    rc[6] = (float)(a->height > 0u ? a->height : 1u);
    rc[7] = 0.0f;
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, 8u, rc, 0u);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(cmd, 1u, srv_gpu_handle(a, VX_SRV_UI_IMAGE_SLOT));
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawInstanced(cmd, 6u, 1u, 0u, 0u);
    a->frame_drew = true;
    return true;
}

// ---------------------------------------------------------------------------
// Offscreen still renderer (vx_still_render): one complete frame at width x height using the
// live pass chain, temporary offscreen targets, synchronous readback to tightly packed RGBA8.
// ---------------------------------------------------------------------------

typedef struct StillSort {
    float dist2;
    size_t idx;
} StillSort;

// qsort comparator: farthest translucent mesh first (descending distance squared).
static int still_sort_cmp(const void *pa, const void *pb) {
    const StillSort *a = (const StillSort *)pa;
    const StillSort *b = (const StillSort *)pb;
    if (a->dist2 < b->dist2) return 1;
    if (a->dist2 > b->dist2) return -1;
    return 0;
}

// Creates the temporary BGRA8 output target (initial PIXEL_SHADER_RESOURCE, RTV in the fixed
// still slot with an _SRGB view). Returns NULL on failure (error set).
static ID3D12Resource *create_still_target(VxApp *a, uint32_t w, uint32_t h) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv;
    memset(&cv, 0, sizeof(cv));
    cv.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    cv.Color[0] = 0.020f;
    cv.Color[1] = 0.026f;
    cv.Color[2] = 0.045f;
    cv.Color[3] = 1.0f;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("vx_still_render: CreateCommittedResource(still target %ux%u) failed (0x%08lX)", w, h,
                     (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    D3D12_RENDER_TARGET_VIEW_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    ID3D12Device_CreateRenderTargetView(a->device, res, &rd, rtv_handle(a, VX_RTV_STILL_SLOT));
    return res;
}

// Creates the temporary RGBA8 sRGB logo texture (initial COPY_DEST) and its SRV in
// VX_SRV_STILL_IMAGE_SLOT. Returns NULL on failure (error set).
static ID3D12Resource *create_still_image(VxApp *a, uint32_t w, uint32_t h) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_NONE;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource,
                                                      (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("vx_still_render: CreateCommittedResource(still image %ux%u) failed (0x%08lX)", w, h,
                     (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_STILL_IMAGE_SLOT));
    return res;
}

// ---------------------------------------------------------------------------
// DXR path-traced still helpers: unified geometry cache, acceleration structures, dispatch rays,
// resolve. Everything recorded here runs inside the still's command list; transient resources
// (BLAS/TLAS/scratch/instances/records/acc) are returned in VxPtStill and released by the caller
// after the GPU fence wait, so repeated stills never grow memory.
// ---------------------------------------------------------------------------

typedef struct VxPtStill {
    ID3D12Resource **blas;     // per unique mesh bottom-level AS (cached-borrowed or newly built)
    uint32_t *blas_slot;       // mesh table slot per unique mesh (BLAS cache key)
    uint32_t *blas_vc;         // vertex count per unique mesh (cache validation)
    uint32_t *blas_ic;         // index count per unique mesh (cache validation)
    uint32_t *blas_gen;        // mesh slot generation per unique mesh (cache validation)
    uint8_t *blas_is_new;      // 1 = built by this still (committed to the app cache on success)
    uint32_t blas_count;
    uint32_t blas_reused;
    uint32_t blas_built;
    uint32_t samples;
    uint32_t bounces;
    bool denoise;
} VxPtStill;

// Per-still GPU targets (acc/guides/denoise ping-pong/TLAS/scratch/instances/records) live in
// VxApp->pt_tgt and are reused across same-resolution stills; VxPtStill only owns transient BLAS
// references (borrowed cache entries are addref'd, newly built ones committed on success).
static void pt_still_release(VxPtStill *pf) {
    if (!pf) return;
    if (pf->blas) {
        for (uint32_t i = 0u; i < pf->blas_count; i++) {
            if (pf->blas[i]) COM_RELEASE(pf->blas[i]);
        }
        free(pf->blas);
        pf->blas = NULL;
    }
    free(pf->blas_slot); pf->blas_slot = NULL;
    free(pf->blas_vc); pf->blas_vc = NULL;
    free(pf->blas_ic); pf->blas_ic = NULL;
    free(pf->blas_gen); pf->blas_gen = NULL;
    free(pf->blas_is_new); pf->blas_is_new = NULL;
    pf->blas_count = 0u;
}

// Transfers newly built BLAS from a completed still into the app's per-mesh BLAS cache (keyed by
// mesh slot + generation + vertex/index counts; incremental unified-cache updates only flush the
// changed slots, layout rebuilds flush the whole cache). Called only after the still's GPU work
// has completed.
static void pt_blas_commit(VxApp *a, VxPtStill *pf) {
    if (!a || !pf || !pf->blas || !pf->blas_is_new) return;
    for (uint32_t u = 0u; u < pf->blas_count; u++) {
        if (!pf->blas_is_new[u] || !pf->blas[u]) continue;
        uint32_t slot = pf->blas_slot[u];
        if (slot >= VX_MAX_MESHES) continue;
        if (a->pt_blas[slot]) {
            IUnknown_Release((IUnknown *)a->pt_blas[slot]);
            a->pt_blas[slot] = NULL;
        }
        a->pt_blas[slot] = pf->blas[u]; // cache takes ownership of the reference
        a->pt_blas_vc[slot] = pf->blas_vc[u];
        a->pt_blas_ic[slot] = pf->blas_ic[u];
        a->pt_blas_gen[slot] = pf->blas_gen[u];
        pf->blas[u] = NULL; // pt_still_release must not release it
        pf->blas_is_new[u] = 0u;
    }
}

static ID3D12Resource *pt_create_uav_buffer(VxApp *a, uint64_t bytes, D3D12_RESOURCE_STATES init_state,
                                            const char *what) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes;
    d.Height = 1u;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    // D3D12 DEFAULT-heap buffers always start in COMMON and promote implicitly on first use.
    (void)init_state;
    ID3D12Resource *r = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_COMMON, NULL,
                                                      &IID_ID3D12Resource, (void **)&r);
    if (FAILED(hr) || !r) {
        vx_set_error("pt: %s buffer allocation (%llu bytes) failed (0x%08lX)", what ? what : "UAV",
                     (unsigned long long)bytes, (unsigned long)hr);
        COM_RELEASE(r);
        return NULL;
    }
    return r;
}

static ID3D12Resource *pt_create_as_buffer(VxApp *a, uint64_t bytes) {
    D3D12_HEAP_PROPERTIES hp;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1u;
    hp.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC d;
    memset(&d, 0, sizeof(d));
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes;
    d.Height = 1u;
    d.DepthOrArraySize = 1u;
    d.MipLevels = 1u;
    d.Format = DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE;
    ID3D12Resource *r = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, NULL,
                                                      &IID_ID3D12Resource, (void **)&r);
    if (FAILED(hr) || !r) {
        vx_set_error("pt: acceleration structure buffer allocation (%llu bytes) failed (0x%08lX)",
                     (unsigned long long)bytes, (unsigned long)hr);
        pt_log_debug_messages(a, "pt-as");
        COM_RELEASE(r);
        return NULL;
    }
    return r;
}

static bool pt_state_to(ID3D12GraphicsCommandList *cmd, ID3D12Resource *res, D3D12_RESOURCE_STATES *state,
                        D3D12_RESOURCE_STATES to) {
    if (!res) return false;
    if (*state == to) return true;
    barrier_transition(cmd, res, *state, to);
    *state = to;
    return true;
}

// Ensures the cached per-resolution targets (acc +, when denoise is on, guides/ping-pong) exist.
// They are released and reallocated when the still resolution changes.
static bool pt_targets_ensure_geom(VxApp *a, uint32_t w, uint32_t h, bool denoise) {
    VxPtTargets *t = &a->pt_tgt;
    if (t->w != w || t->h != h) {
        pt_targets_release(a);
        t->w = w;
        t->h = h;
    }
    uint64_t buf_bytes = (uint64_t)w * (uint64_t)h * 16u;
    if (!t->acc) {
        t->acc = pt_create_uav_buffer(a, buf_bytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "accumulation");
        t->acc_state = D3D12_RESOURCE_STATE_COMMON;
        if (!t->acc) return false;
    }
    if (denoise && !t->has_dn) {
        t->guide0 = pt_create_uav_buffer(a, buf_bytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "guide0");
        t->guide1 = pt_create_uav_buffer(a, buf_bytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "guide1");
        t->dn_a = pt_create_uav_buffer(a, buf_bytes, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, "denoise A");
        t->dn_b = pt_create_uav_buffer(a, buf_bytes, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, "denoise B");
        t->guide0_state = D3D12_RESOURCE_STATE_COMMON;
        t->guide1_state = D3D12_RESOURCE_STATE_COMMON;
        t->dna_state = D3D12_RESOURCE_STATE_COMMON;
        t->dnb_state = D3D12_RESOURCE_STATE_COMMON;
        if (!t->guide0 || !t->guide1 || !t->dn_a || !t->dn_b) return false;
        t->has_dn = true;
    }
    return true;
}

// Ensures the cached UPLOAD instance/record buffers (capacity-grown; released on mesh revision
// change because they are sized for a specific TLAS scene).
static bool pt_targets_ensure_inst(VxApp *a, uint64_t inst_bytes, uint64_t rec_bytes) {
    VxPtTargets *t = &a->pt_tgt;
    if (t->mesh_rev != a->mesh_revision) {
        pt_targets_release_as(a);
        t->mesh_rev = a->mesh_revision;
    }
    if (!t->instances || t->inst_cap < inst_bytes) {
        COM_RELEASE(t->instances);
        t->instances = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                              inst_bytes);
        t->inst_cap = t->instances ? inst_bytes : 0u;
        if (!t->instances) return false;
    }
    if (!t->records || t->rec_cap < rec_bytes) {
        COM_RELEASE(t->records);
        t->records = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                            rec_bytes);
        t->rec_cap = t->records ? rec_bytes : 0u;
        if (!t->records) return false;
    }
    return true;
}

// Ensures the cached TLAS + scratch buffers are large enough for this still's prebuild sizes.
static bool pt_targets_ensure_as(VxApp *a, uint64_t tlas_bytes, uint64_t scratch_bytes) {
    VxPtTargets *t = &a->pt_tgt;
    if (!t->tlas || t->tlas_cap < tlas_bytes) {
        COM_RELEASE(t->tlas);
        t->tlas = pt_create_as_buffer(a, tlas_bytes);
        t->tlas_cap = t->tlas ? tlas_bytes : 0u;
        if (!t->tlas) return false;
    }
    if (!t->scratch || t->scratch_cap < scratch_bytes) {
        COM_RELEASE(t->scratch);
        uint64_t sz = scratch_bytes > 256u ? scratch_bytes : 256u;
        // D3D12 requires acceleration-structure scratch buffers to carry ALLOW_UNORDERED_ACCESS.
        t->scratch = pt_create_uav_buffer(a, sz, D3D12_RESOURCE_STATE_COMMON, "BLAS/TLAS scratch");
        t->scratch_cap = t->scratch ? scratch_bytes : 0u;
        if (!t->scratch) return false;
    }
    return true;
}

static void pt_cache_release(VxApp *a) {
    COM_RELEASE(a->pt_cache_vb);
    COM_RELEASE(a->pt_cache_ib);
    pt_blas_cache_release_all(a);
    a->pt_cache_valid = false;
    a->pt_cache_rev = 0u;
}

// Builds (or reuses when mesh_revision is unchanged) the unified vertex/index cache holding every
// live mesh concatenated at 256-byte aligned offsets. Must run between frames with the GPU idle
// (it uses the upload command list and waits on its fence).
static bool pt_cache_ensure(VxApp *a) {
    if (a->pt_cache_valid && a->pt_cache_rev == a->mesh_revision) return true;
    wait_gpu_idle(a);
    LARGE_INTEGER ts0;
    QueryPerformanceCounter(&ts0);
    uint32_t *nvoff = (uint32_t *)calloc(VX_MAX_MESHES, sizeof(uint32_t));
    uint32_t *nioff = (uint32_t *)calloc(VX_MAX_MESHES, sizeof(uint32_t));
    uint32_t *nvc = (uint32_t *)calloc(VX_MAX_MESHES, sizeof(uint32_t));
    uint32_t *nic = (uint32_t *)calloc(VX_MAX_MESHES, sizeof(uint32_t));
    if (!nvoff || !nioff || !nvc || !nic) {
        free(nvoff); free(nioff); free(nvc); free(nic);
        vx_set_error("pt: out of memory");
        return false;
    }
    uint64_t vbytes = 0u;
    uint64_t ibytes = 0u;
    bool ok = true;
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        VxMesh *m = &a->meshes[i];
        if (!m->alive || !m->vb || !m->ib || m->vertex_count == 0u || m->index_count == 0u) continue;
        uint64_t vo = align_up_u64(vbytes, 256u);
        uint64_t io = align_up_u64(ibytes, 256u);
        uint64_t vb = (uint64_t)m->vertex_count * sizeof(VxWorldVertex);
        uint64_t ib = (uint64_t)m->index_count * sizeof(uint32_t);
        if (vo + vb > 0x7FFFFFFFull || io + ib > 0x7FFFFFFFull) {
            vx_set_error("pt: geometry cache exceeds 2 GiB");
            ok = false;
            break;
        }
        nvoff[i] = (uint32_t)(vo / sizeof(VxWorldVertex));
        nioff[i] = (uint32_t)(io / sizeof(uint32_t));
        nvc[i] = m->vertex_count;
        nic[i] = m->index_count;
        vbytes = vo + vb;
        ibytes = io + ib;
    }
    if (!ok) {
        free(nvoff); free(nioff); free(nvc); free(nic);
        return false;
    }
    if (vbytes == 0u || ibytes == 0u) {
        pt_cache_release(a);
        for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
            a->pt_cache_voff[i] = 0u;
            a->pt_cache_ioff[i] = 0u;
        }
        a->pt_cache_rev = a->mesh_revision;
        a->pt_cache_valid = true;
        free(nvoff); free(nioff); free(nvc); free(nic);
        return true;
    }

    // Incremental path: if the per-slot layout (live set, counts, offsets) is unchanged, keep the
    // unified buffers and all cached BLAS, copy only meshes whose slot generation changed via GPU
    // CopyBufferRegion, and invalidate only those meshes' BLAS.
    bool layout_same = a->pt_cache_valid && a->pt_cache_vb && a->pt_cache_ib;
    if (layout_same) {
        for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
            if (nvoff[i] != a->pt_cache_voff[i] || nioff[i] != a->pt_cache_ioff[i] ||
                nvc[i] != a->pt_cache_vc[i] || nic[i] != a->pt_cache_ic[i]) {
                layout_same = false;
                break;
            }
        }
    }
    if (layout_same) {
        uint32_t changed = 0u;
        for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
            VxMesh *m = &a->meshes[i];
            if (nvc[i] == 0u || !m->alive) continue;
            if (m->gen != a->pt_cache_gen[i]) changed++;
        }
        if (changed > 0u) {
            ID3D12Resource **vsrc = (ID3D12Resource **)calloc(VX_MAX_MESHES, sizeof(*vsrc));
            ID3D12Resource **isrc = (ID3D12Resource **)calloc(VX_MAX_MESHES, sizeof(*isrc));
            if (!vsrc || !isrc) {
                free(vsrc); free(isrc);
                free(nvoff); free(nioff); free(nvc); free(nic);
                vx_set_error("pt: out of memory");
                return false;
            }
            if (!upload_begin(a)) {
                free(vsrc); free(isrc);
                free(nvoff); free(nioff); free(nvc); free(nic);
                pt_cache_release(a);
                return false;
            }
            ID3D12GraphicsCommandList *cmd = a->upload_cmd;
            barrier_transition(cmd, a->pt_cache_vb, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_DEST);
            barrier_transition(cmd, a->pt_cache_ib, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_DEST);
            uint32_t nvs = 0u;
            uint32_t nis = 0u;
            for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
                VxMesh *m = &a->meshes[i];
                if (nvc[i] == 0u || !m->alive || m->gen == a->pt_cache_gen[i]) continue;
                uint64_t vo = (uint64_t)a->pt_cache_voff[i] * sizeof(VxWorldVertex);
                uint64_t io = (uint64_t)a->pt_cache_ioff[i] * sizeof(uint32_t);
                bool vseen = false;
                for (uint32_t k = 0u; k < nvs; k++) {
                    if (vsrc[k] == m->vb) { vseen = true; break; }
                }
                if (!vseen) {
                    barrier_transition(cmd, m->vb, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                                       D3D12_RESOURCE_STATE_COPY_SOURCE);
                    vsrc[nvs++] = m->vb;
                }
                bool iseen = false;
                for (uint32_t k = 0u; k < nis; k++) {
                    if (isrc[k] == m->ib) { iseen = true; break; }
                }
                if (!iseen) {
                    barrier_transition(cmd, m->ib, D3D12_RESOURCE_STATE_INDEX_BUFFER,
                                       D3D12_RESOURCE_STATE_COPY_SOURCE);
                    isrc[nis++] = m->ib;
                }
                ID3D12GraphicsCommandList_CopyBufferRegion(cmd, a->pt_cache_vb, vo, m->vb, m->vb_off,
                                                            (UINT64)m->vertex_count * sizeof(VxWorldVertex));
                ID3D12GraphicsCommandList_CopyBufferRegion(cmd, a->pt_cache_ib, io, m->ib, m->ib_off,
                                                            (UINT64)m->index_count * sizeof(uint32_t));
            }
            for (uint32_t k = 0u; k < nvs; k++) {
                barrier_transition(cmd, vsrc[k], D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
            }
            for (uint32_t k = 0u; k < nis; k++) {
                barrier_transition(cmd, isrc[k], D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_INDEX_BUFFER);
            }
            free(vsrc);
            free(isrc);
            barrier_transition(cmd, a->pt_cache_vb, D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            barrier_transition(cmd, a->pt_cache_ib, D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            bool up_ok = upload_end(a);
            if (!up_ok) {
                pt_cache_release(a);
                free(nvoff); free(nioff); free(nvc); free(nic);
                return false;
            }
            for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
                VxMesh *m = &a->meshes[i];
                if (nvc[i] == 0u || !m->alive) continue;
                if (m->gen != a->pt_cache_gen[i]) {
                    if (a->pt_blas[i]) {
                        IUnknown_Release((IUnknown *)a->pt_blas[i]);
                        a->pt_blas[i] = NULL;
                    }
                    a->pt_blas_vc[i] = 0u;
                    a->pt_blas_ic[i] = 0u;
                    a->pt_blas_gen[i] = 0u;
                    a->pt_cache_gen[i] = m->gen;
                }
            }
        }
        a->pt_cache_rev = a->mesh_revision;
        LARGE_INTEGER ts1;
        QueryPerformanceCounter(&ts1);
        double ms = (a->qpc_freq.QuadPart > 0)
                        ? (double)(ts1.QuadPart - ts0.QuadPart) * 1000.0 / (double)a->qpc_freq.QuadPart
                        : 0.0;
        vx_log("pt: geometry cache updated in-place: %u mesh(es) copied (%.1f MB vertex + %.1f MB index) in %.2f ms",
               (unsigned)changed, (double)vbytes / 1048576.0, (double)ibytes / 1048576.0, ms);
        free(nvoff); free(nioff); free(nvc); free(nic);
        return true;
    }

    // Full rebuild when the mesh layout changed.
    pt_cache_release(a);
    uint64_t valloc = align_up_u64(vbytes, 256u);
    uint64_t ialloc = align_up_u64(ibytes, 256u);
    a->pt_cache_vb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, valloc);
    a->pt_cache_ib = create_buffer_resource(a->device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, ialloc);
    if (!a->pt_cache_vb || !a->pt_cache_ib) {
        vx_set_error("pt: geometry cache buffer allocation failed");
        pt_cache_release(a);
        free(nvoff); free(nioff); free(nvc); free(nic);
        return false;
    }
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        a->pt_cache_voff[i] = nvoff[i];
        a->pt_cache_ioff[i] = nioff[i];
        a->pt_cache_vc[i] = nvc[i];
        a->pt_cache_ic[i] = nic[i];
        VxMesh *m = &a->meshes[i];
        a->pt_cache_gen[i] = (nvc[i] > 0u && m->alive) ? m->gen : 0u;
    }
    // Source buffers can be shared upload arenas (many meshes reference the same resource), so
    // transition each distinct source buffer to COPY_SOURCE once, copy each mesh's offset range
    // into the unified cache, then restore each distinct buffer to its VB/IB state once.
    ID3D12Resource **vsrc = (ID3D12Resource **)calloc(VX_MAX_MESHES, sizeof(*vsrc));
    ID3D12Resource **isrc = (ID3D12Resource **)calloc(VX_MAX_MESHES, sizeof(*isrc));
    if (!vsrc || !isrc) {
        free(vsrc);
        free(isrc);
        vx_set_error("pt: out of memory");
        pt_cache_release(a);
        free(nvoff); free(nioff); free(nvc); free(nic);
        return false;
    }
    if (!upload_begin(a)) {
        free(vsrc);
        free(isrc);
        pt_cache_release(a);
        free(nvoff); free(nioff); free(nvc); free(nic);
        return false;
    }
    ID3D12GraphicsCommandList *cmd = a->upload_cmd;
    uint32_t nvs = 0u;
    uint32_t nis = 0u;
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        VxMesh *m = &a->meshes[i];
        if (nvc[i] == 0u || !m->alive) continue;
        uint64_t vo = (uint64_t)a->pt_cache_voff[i] * sizeof(VxWorldVertex);
        uint64_t io = (uint64_t)a->pt_cache_ioff[i] * sizeof(uint32_t);
        bool vseen = false;
        for (uint32_t k = 0u; k < nvs; k++) {
            if (vsrc[k] == m->vb) {
                vseen = true;
                break;
            }
        }
        if (!vseen) {
            barrier_transition(cmd, m->vb, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
            vsrc[nvs++] = m->vb;
        }
        bool iseen = false;
        for (uint32_t k = 0u; k < nis; k++) {
            if (isrc[k] == m->ib) {
                iseen = true;
                break;
            }
        }
        if (!iseen) {
            barrier_transition(cmd, m->ib, D3D12_RESOURCE_STATE_INDEX_BUFFER,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
            isrc[nis++] = m->ib;
        }
        ID3D12GraphicsCommandList_CopyBufferRegion(cmd, a->pt_cache_vb, vo, m->vb, m->vb_off,
                                                    (UINT64)m->vertex_count * sizeof(VxWorldVertex));
        ID3D12GraphicsCommandList_CopyBufferRegion(cmd, a->pt_cache_ib, io, m->ib, m->ib_off,
                                                    (UINT64)m->index_count * sizeof(uint32_t));
    }
    for (uint32_t k = 0u; k < nvs; k++) {
        barrier_transition(cmd, vsrc[k], D3D12_RESOURCE_STATE_COPY_SOURCE,
                           D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    }
    for (uint32_t k = 0u; k < nis; k++) {
        barrier_transition(cmd, isrc[k], D3D12_RESOURCE_STATE_COPY_SOURCE,
                           D3D12_RESOURCE_STATE_INDEX_BUFFER);
    }
    free(vsrc);
    free(isrc);
    barrier_transition(cmd, a->pt_cache_vb, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    barrier_transition(cmd, a->pt_cache_ib, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    bool up_ok = upload_end(a);
    if (!up_ok) {
        pt_cache_release(a);
        free(nvoff); free(nioff); free(nvc); free(nic);
        return false;
    }
    a->pt_cache_rev = a->mesh_revision;
    a->pt_cache_valid = true;
    LARGE_INTEGER ts1;
    QueryPerformanceCounter(&ts1);
    double ms = (a->qpc_freq.QuadPart > 0)
                    ? (double)(ts1.QuadPart - ts0.QuadPart) * 1000.0 / (double)a->qpc_freq.QuadPart
                    : 0.0;
    vx_log("pt: geometry cache built: %.1f MB vertex + %.1f MB index (%llu + %llu bytes) in %.2f ms",
           (double)valloc / 1048576.0, (double)ialloc / 1048576.0, (unsigned long long)vbytes,
           (unsigned long long)ibytes, ms);
    free(nvoff); free(nioff); free(nvc); free(nic);
    return true;
}

static void pt_global_uav_barrier(ID3D12GraphicsCommandList *cmd) {
    D3D12_RESOURCE_BARRIER b;
    memset(&b, 0, sizeof(b));
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = NULL; // global UAV barrier (all prior UAV / AS writes complete)
    ID3D12GraphicsCommandList_ResourceBarrier(cmd, 1u, &b);
}

// Records the whole path-traced still (BLAS/TLAS builds, per-sample DispatchRays, accumulation
// resolve into the still HDR target). Caller has already reset a->cmd, pointed a->hdr_scene at the
// temporary still HDR target, and packed the scene constants in vx_scene_begin's CB slot 0 via
// pack_scene_state(..., pt_mode = true).
static bool pt_still_record(VxApp *a, uint64_t tex_id, uint32_t width, uint32_t height, const VxSceneParams *params,
                            const VxStillDraw *opaque, size_t opaque_count, const VxStillDraw *translucent,
                            size_t translucent_count, uint32_t samples, uint32_t bounces, VxPtStill *pf) {
    memset(pf, 0, sizeof(*pf));
    a->world_bound_mode = 0u; // PT binds its compute/raytracing state
    if (!a->pt_ready || !a->pt_state || !a->pt_global_rs || !a->pt_resolve_pso || !a->pt_resolve_rs || !a->pt_heap ||
        !a->pt_sbt || !a->pt_cb_mapped || !a->pt_lights_cb_mapped || !a->pt_cache_valid || !a->pt_cache_vb ||
        !a->pt_cache_ib) {
        vx_set_error("pt: path tracing pipeline unavailable");
        return false;
    }
    if (samples < 1u) samples = 1u;
    if (samples > VX_PT_MAX_SAMPLES) samples = VX_PT_MAX_SAMPLES;
    if (bounces < 1u) bounces = 1u;
    if (bounces > VX_PT_MAX_BOUNCES) bounces = VX_PT_MAX_BOUNCES;
    pf->samples = samples;
    pf->bounces = bounces;
    bool denoise = params->pt_denoise > 0.5f;
    pf->denoise = denoise;
    VxTexArray *t = texarray_from_id(a, tex_id);
    if (!t) {
        vx_set_error("pt: invalid or stale texture array id");
        return false;
    }
    if (!pt_targets_ensure_geom(a, width, height, denoise)) {
        vx_set_error("pt: render target allocation failed");
        pt_targets_release(a);
        return false;
    }
    VxPtTargets *tg = &a->pt_tgt;
    // Batch samples per DispatchRays: up to 16, reduced at large resolutions so one dispatch
    // stays well below the TDR budget (~16M sample-pixels per dispatch).
    uint32_t batch = 16u;
    uint64_t px_count = (uint64_t)width * (uint64_t)height;
    if (px_count > 0u) {
        uint64_t lim = (16ull * 1024ull * 1024ull + px_count - 1u) / px_count;
        if (lim < 1ull) lim = 1ull;
        if ((uint64_t)batch > lim) batch = (uint32_t)lim;
    }
    if (batch < 1u) batch = 1u;
    uint32_t dispatch_count = (samples + batch - 1u) / batch;
    // BVH instances: all opaque draws + all translucent draws (water/glass/ice are traced as
    // approximated dielectrics in ClosestHit; shadow rays pass through them). InstanceID == index
    // into the mesh-record buffer in the same order.
    uint32_t opaque_n = (uint32_t)opaque_count;
    uint32_t n = (uint32_t)(opaque_count + translucent_count);
    if (n == 0u) {
        vx_set_error("pt: empty draw list");
        return false;
    }
    ID3D12GraphicsCommandList *cmd = a->cmd;
    ID3D12GraphicsCommandList4 *cmd4 = NULL;
    ID3D12Device5 *dev5 = NULL;
    HRESULT hr = ID3D12GraphicsCommandList_QueryInterface(cmd, &IID_ID3D12GraphicsCommandList4, (void **)&cmd4);
    if (FAILED(hr) || !cmd4) {
        vx_set_error("pt: ID3D12GraphicsCommandList4 unavailable (0x%08lX)", (unsigned long)hr);
        return false;
    }
    hr = ID3D12Device_QueryInterface(a->device, &IID_ID3D12Device5, (void **)&dev5);
    if (FAILED(hr) || !dev5) {
        vx_set_error("pt: ID3D12Device5 unavailable (0x%08lX)", (unsigned long)hr);
        COM_RELEASE(cmd4);
        return false;
    }

    bool ok = true;
    VxMesh **uniq = (VxMesh **)calloc(n, sizeof(VxMesh *));
    uint32_t *uniq_slot = (uint32_t *)calloc(n, sizeof(uint32_t));
    uint32_t *draw_blas = (uint32_t *)calloc(n, sizeof(uint32_t));
    uint64_t *blas_sizes = (uint64_t *)calloc(n, sizeof(uint64_t));
    uint64_t *blas_scratch = (uint64_t *)calloc(n, sizeof(uint64_t));
    if (!uniq || !uniq_slot || !draw_blas || !blas_sizes || !blas_scratch) {
        vx_set_error("pt: out of memory");
        ok = false;
    }
    uint32_t uniq_n = 0u;
    if (ok) {
        // Unique meshes referenced by the opaque draw list + per-draw BLAS index.
        for (uint32_t i = 0u; i < n; i++) {
            const VxStillDraw *dr = (i < opaque_n) ? &opaque[i] : &translucent[i - opaque_n];
            uint32_t slot = 0u;
            uint32_t gen = 0u;
            if (!res_id_decode(dr->mesh_id, &slot, &gen) || slot >= VX_MAX_MESHES) {
                vx_set_error("pt: draw %u has an invalid mesh id", i);
                ok = false;
                break;
            }
            VxMesh *m = mesh_from_id(a, dr->mesh_id);
            if (!m || m->vertex_count == 0u || m->index_count == 0u || !m->vb || !m->ib) {
                vx_set_error("pt: draw %u mesh unavailable", i);
                ok = false;
                break;
            }
            uint32_t found = UINT32_MAX;
            for (uint32_t u = 0u; u < uniq_n; u++) {
                if (uniq_slot[u] == slot) {
                    found = u;
                    break;
                }
            }
            if (found == UINT32_MAX) {
                found = uniq_n;
                uniq[uniq_n] = m;
                uniq_slot[uniq_n] = slot;
                uniq_n++;
            }
            draw_blas[i] = found;
        }
    }

    // --- Upload buffers (cached in a->pt_tgt): TLAS instances + hit-shader mesh records ---
    uint64_t inst_bytes = (uint64_t)n * sizeof(D3D12_RAYTRACING_INSTANCE_DESC);
    uint64_t rec_bytes = (uint64_t)n * sizeof(VxPtMeshRecord);
    if (ok) {
        if (!pt_targets_ensure_inst(a, inst_bytes, rec_bytes)) {
            vx_set_error("pt: instance/record upload buffer allocation failed");
            ok = false;
        }
    }
    if (ok) {
        D3D12_RAYTRACING_INSTANCE_DESC *inst = NULL;
        VxPtMeshRecord *recs = NULL;
        if (FAILED(ID3D12Resource_Map(tg->instances, 0u, NULL, (void **)&inst)) || !inst ||
            FAILED(ID3D12Resource_Map(tg->records, 0u, NULL, (void **)&recs)) || !recs) {
            vx_set_error("pt: instance/record upload map failed");
            ok = false;
        } else {
            // Every descriptor field is written below (records via a zeroed local struct); no
            // full-buffer memset on the write-combined staging memory.
            for (uint32_t i = 0u; i < n; i++) {
                uint32_t slot = uniq_slot[draw_blas[i]];
                VxMesh *m = uniq[draw_blas[i]];
                VxPtMeshRecord r;
                memset(&r, 0, sizeof(r));
                r.index_offset = a->pt_cache_ioff[slot];
                r.vertex_offset = a->pt_cache_voff[slot];
                r.tri_count = m->index_count / 3u;
                const VxStillDraw *dr = (i < opaque_n) ? &opaque[i] : &translucent[i - opaque_n];
                const float *M = dr->model;
                r.r0[0] = M[0]; r.r0[1] = M[4]; r.r0[2] = M[8]; r.r0[3] = M[12];
                r.r1[0] = M[1]; r.r1[1] = M[5]; r.r1[2] = M[9]; r.r1[3] = M[13];
                r.r2[0] = M[2]; r.r2[1] = M[6]; r.r2[2] = M[10]; r.r2[3] = M[14];
                recs[i] = r;
                D3D12_RAYTRACING_INSTANCE_DESC *d = &inst[i];
                d->Transform[0][0] = M[0]; d->Transform[0][1] = M[4]; d->Transform[0][2] = M[8]; d->Transform[0][3] = M[12];
                d->Transform[1][0] = M[1]; d->Transform[1][1] = M[5]; d->Transform[1][2] = M[9]; d->Transform[1][3] = M[13];
                d->Transform[2][0] = M[2]; d->Transform[2][1] = M[6]; d->Transform[2][2] = M[10]; d->Transform[2][3] = M[14];
                d->InstanceID = i & 0xFFFFFFu;
                d->InstanceMask = 0xFFu;
                d->InstanceContributionToHitGroupIndex = 0u;
                d->Flags = (uint8_t)D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
                d->AccelerationStructure = 0u; // patched after BLAS resources exist
            }
            ID3D12Resource_Unmap(tg->instances, 0u, NULL);
            ID3D12Resource_Unmap(tg->records, 0u, NULL);
        }
    }

    uint64_t vb_va = ID3D12Resource_GetGPUVirtualAddress(a->pt_cache_vb);
    uint64_t ib_va = ID3D12Resource_GetGPUVirtualAddress(a->pt_cache_ib);
    uint64_t inst_va = ID3D12Resource_GetGPUVirtualAddress(tg->instances);
    uint64_t rec_va = ID3D12Resource_GetGPUVirtualAddress(tg->records);

    // --- BLAS prebuild info for each unique mesh ---
    uint64_t scratch_total = 0u;
    if (ok) {
        pf->blas = (ID3D12Resource **)calloc(uniq_n, sizeof(ID3D12Resource *));
        pf->blas_slot = (uint32_t *)calloc(uniq_n, sizeof(uint32_t));
        pf->blas_vc = (uint32_t *)calloc(uniq_n, sizeof(uint32_t));
        pf->blas_ic = (uint32_t *)calloc(uniq_n, sizeof(uint32_t));
        pf->blas_gen = (uint32_t *)calloc(uniq_n, sizeof(uint32_t));
        pf->blas_is_new = (uint8_t *)calloc(uniq_n, sizeof(uint8_t));
        if (!pf->blas || !pf->blas_slot || !pf->blas_vc || !pf->blas_ic || !pf->blas_gen || !pf->blas_is_new) {
            vx_set_error("pt: out of memory");
            ok = false;
        } else {
            pf->blas_count = uniq_n;
        }
    }
    for (uint32_t u = 0u; ok && u < uniq_n; u++) {
        uint32_t slot = uniq_slot[u];
        VxMesh *m = uniq[u];
        pf->blas_slot[u] = slot;
        pf->blas_vc[u] = m->vertex_count;
        pf->blas_ic[u] = m->index_count;
        pf->blas_gen[u] = (uint32_t)m->gen;
        // Reuse the per-mesh cached BLAS when the unified geometry cache still holds this mesh
        // at the same offsets (slot generation + vertex/index counts; incremental cache updates
        // flush only changed slots, layout rebuilds flush everything).
        if (a->pt_blas[slot] && a->pt_blas_vc[slot] == m->vertex_count && a->pt_blas_ic[slot] == m->index_count &&
            a->pt_blas_gen[slot] == (uint32_t)m->gen) {
            pf->blas[u] = a->pt_blas[slot];
            IUnknown_AddRef((IUnknown *)pf->blas[u]);
            pf->blas_is_new[u] = 0u;
            pf->blas_reused++;
            continue;
        }
        D3D12_RAYTRACING_GEOMETRY_DESC gd;
        memset(&gd, 0, sizeof(gd));
        gd.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        // Only meshes proven free of cutout/translucent vertices use OPAQUE (skips AnyHit).
        gd.Flags = m->pt_opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
        gd.Triangles.Transform3x4 = 0u;
        gd.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
        gd.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        gd.Triangles.IndexCount = m->index_count;
        gd.Triangles.VertexCount = m->vertex_count;
        gd.Triangles.IndexBuffer = ib_va + (uint64_t)a->pt_cache_ioff[slot] * sizeof(uint32_t);
        gd.Triangles.VertexBuffer.StartAddress = vb_va + (uint64_t)a->pt_cache_voff[slot] * sizeof(VxWorldVertex);
        gd.Triangles.VertexBuffer.StrideInBytes = sizeof(VxWorldVertex);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in;
        memset(&in, 0, sizeof(in));
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        in.NumDescs = 1u;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        in.pGeometryDescs = &gd;
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info;
        memset(&info, 0, sizeof(info));
        ID3D12Device5_GetRaytracingAccelerationStructurePrebuildInfo(dev5, &in, &info);
        if (info.ResultDataMaxSizeInBytes == 0u) {
            vx_set_error("pt: BLAS prebuild info is zero (mesh %u)", u);
            ok = false;
            break;
        }
        blas_sizes[u] = align_up_u64(info.ResultDataMaxSizeInBytes, 256u);
        blas_scratch[u] = scratch_total;
        scratch_total += align_up_u64(info.ScratchDataSizeInBytes, 256u);
        uint64_t aligned = align_up_u64(info.ResultDataMaxSizeInBytes, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT);
        pf->blas[u] = pt_create_as_buffer(a, aligned);
        if (!pf->blas[u]) {
            ok = false;
            break;
        }
        pf->blas_is_new[u] = 1u;
        pf->blas_built++;
    }

    // --- TLAS prebuild info + patch instance acceleration structure addresses ---
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO tinfo;
    memset(&tinfo, 0, sizeof(tinfo));
    uint64_t tlas_scratch_off = scratch_total;
    if (ok) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in;
        memset(&in, 0, sizeof(in));
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        in.NumDescs = n;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        in.InstanceDescs = inst_va;
        ID3D12Device5_GetRaytracingAccelerationStructurePrebuildInfo(dev5, &in, &tinfo);
        if (tinfo.ResultDataMaxSizeInBytes == 0u) {
            vx_set_error("pt: TLAS prebuild info is zero");
            ok = false;
        } else {
            scratch_total += align_up_u64(tinfo.ScratchDataSizeInBytes, 256u);
        }
    }
    if (ok) {
        D3D12_RAYTRACING_INSTANCE_DESC *inst = NULL;
        if (FAILED(ID3D12Resource_Map(tg->instances, 0u, NULL, (void **)&inst)) || !inst) {
            vx_set_error("pt: instance patch map failed");
            ok = false;
        } else {
            for (uint32_t i = 0u; i < n; i++) {
                inst[i].AccelerationStructure = ID3D12Resource_GetGPUVirtualAddress(pf->blas[draw_blas[i]]);
            }
            ID3D12Resource_Unmap(tg->instances, 0u, NULL);
        }
    }
    if (ok) {
        uint64_t aligned = align_up_u64(tinfo.ResultDataMaxSizeInBytes, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT);
        if (!pt_targets_ensure_as(a, aligned, scratch_total)) {
            vx_set_error("pt: TLAS/scratch buffer allocation failed (%llu bytes)", (unsigned long long)scratch_total);
            ok = false;
        }
    }

    // --- Record BLAS builds (one scratch slice each) ---
    uint64_t scratch_va = ok ? ID3D12Resource_GetGPUVirtualAddress(tg->scratch) : 0u;
    for (uint32_t u = 0u; ok && u < uniq_n; u++) {
        if (!pf->blas_is_new[u]) continue; // reused from the per-mesh BLAS cache
        uint32_t slot = uniq_slot[u];
        VxMesh *m = uniq[u];
        D3D12_RAYTRACING_GEOMETRY_DESC gd;
        memset(&gd, 0, sizeof(gd));
        gd.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        gd.Flags = m->pt_opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
        gd.Triangles.Transform3x4 = 0u;
        gd.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
        gd.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        gd.Triangles.IndexCount = m->index_count;
        gd.Triangles.VertexCount = m->vertex_count;
        gd.Triangles.IndexBuffer = ib_va + (uint64_t)a->pt_cache_ioff[slot] * sizeof(uint32_t);
        gd.Triangles.VertexBuffer.StartAddress = vb_va + (uint64_t)a->pt_cache_voff[slot] * sizeof(VxWorldVertex);
        gd.Triangles.VertexBuffer.StrideInBytes = sizeof(VxWorldVertex);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bd;
        memset(&bd, 0, sizeof(bd));
        bd.DestAccelerationStructureData = ID3D12Resource_GetGPUVirtualAddress(pf->blas[u]);
        bd.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        bd.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        bd.Inputs.NumDescs = 1u;
        bd.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        bd.Inputs.pGeometryDescs = &gd;
        bd.SourceAccelerationStructureData = 0u;
        bd.ScratchAccelerationStructureData = scratch_va + blas_scratch[u];
        ID3D12GraphicsCommandList4_BuildRaytracingAccelerationStructure(cmd4, &bd, 0u, NULL);
    }
    if (ok) {
        // Ensure all BLAS builds are complete before the TLAS build references them.
        pt_global_uav_barrier(cmd);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC td;
        memset(&td, 0, sizeof(td));
        td.DestAccelerationStructureData = ID3D12Resource_GetGPUVirtualAddress(tg->tlas);
        td.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        td.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        td.Inputs.NumDescs = n;
        td.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        td.Inputs.InstanceDescs = inst_va;
        td.SourceAccelerationStructureData = 0u;
        td.ScratchAccelerationStructureData = scratch_va + tlas_scratch_off;
        ID3D12GraphicsCommandList4_BuildRaytracingAccelerationStructure(cmd4, &td, 0u, NULL);
        pt_global_uav_barrier(cmd);
    }

    // --- Per-sample constants (VxPtGpu) + local-light copy ---
    if (ok) {
        uint32_t lc = a->pending_light_count;
        if (lc > VX_MAX_LIGHTS) lc = VX_MAX_LIGHTS;
        if (params->light_count > 0.0f) {
            float lcf = params->light_count + 0.5f;
            uint32_t cap = lcf >= (float)VX_MAX_LIGHTS ? VX_MAX_LIGHTS : (uint32_t)lcf;
            if (cap < lc) lc = cap;
        }
        // Trailing light entries beyond lc are never read (the shader loops to pt2[0]); only
        // write the active entries.
        if (lc > 0u) memcpy(a->pt_lights_cb_mapped, a->pending_lights, (size_t)lc * sizeof(VxLight));
        VxPtGpu b;
        memset(&b, 0, sizeof(b));
        if (!mat4_invert(params->view_proj, b.inv_view_proj)) {
            memset(b.inv_view_proj, 0, sizeof(b.inv_view_proj));
            b.inv_view_proj[0] = 1.0f;
            b.inv_view_proj[5] = 1.0f;
            b.inv_view_proj[10] = 1.0f;
            b.inv_view_proj[15] = 1.0f;
        }
        for (int k = 0; k < 3; k++) {
            b.camera_pos[k] = params->camera_pos[k];
            b.sun_dir[k] = params->sun_dir[k];
            b.sun_color[k] = params->sun_color[k];
            b.sky_zenith[k] = params->sky_zenith[k];
            b.sky_horizon[k] = params->sky_horizon[k];
            b.ground_color[k] = params->ground_color[k];
            b.fog[k] = params->fog_color[k];
            b.mist_color[k] = params->mist_color[k];
            b.moon[k] = params->moon_dir[k];
            b.backdrop_a[k] = params->backdrop_a[k];
            b.backdrop_b[k] = params->backdrop_b[k];
        }
        b.fog[3] = params->fog_start;
        b.fog2[0] = params->fog_end;
        b.mist_color[3] = clampf(params->mist_density, 0.0f, 1.2f);
        b.mist[0] = params->mist_base_y;
        b.mist[1] = clampf(params->mist_falloff, 0.01f, 512.0f);
        uint32_t kind = params->backdrop_kind;
        if (kind > 4u) kind = 0u;
        b.mist[2] = (float)kind;
        b.mist[3] = fabsf(params->view_proj[11]) < 0.5f ? 1.0f : 0.0f; // orthographic projection
        b.moon[3] = clampf(params->moon_intensity, 0.0f, 4.0f);
        b.sky_extra[0] = clampf(params->stars, 0.0f, 4.0f);
        b.sky_extra[1] = params->time_seconds;
        b.sky_extra[2] = height > 0u ? (float)width / (float)height : 1.0f;
        b.extra[0] = clampf(params->emissive_gain, 0.0f, 8.0f);
        b.extra[1] = clampf(params->leaf_translucency, 0.0f, 2.0f);
        b.extra[2] = params->ambient_strength;
        b.extra[3] = params->water_level;
        b.pt[0] = (float)width;
        b.pt[1] = (float)height;
        b.pt[2] = (float)bounces;
        b.pt[3] = 0.0f;
        b.pt2[0] = (float)lc;
        b.pt2[1] = cosf(VX_PT_SUN_CONE_RAD);
        b.pt2[2] = clampf(params->water_wave, 0.0f, 3.0f);
        b.pt2[3] = clampf(params->cloud_cover, 0.0f, 1.0f);
        b.clouds[0] = clampf(params->cloud_altitude, 0.0f, 512.0f);
        b.clouds[1] = clampf(params->cloud_thickness, 0.0f, 512.0f);
        b.clouds[2] = clampf(params->cloud_speed, -4.0f, 4.0f);
        b.clouds[3] = denoise ? 1.0f : 0.0f;
        for (uint32_t s = 0u; s < dispatch_count; s++) {
            uint32_t base = s * batch;
            uint32_t count = samples - base;
            if (count > batch) count = batch;
            b.pt[3] = (float)base;          // batch base sample index
            b.sky_extra[3] = (float)count;  // samples per batch for this dispatch
            uint8_t *slot = a->pt_cb_mapped + (size_t)s * VX_PT_CB_BYTES;
            memcpy(slot, &b, sizeof(b)); // 352 B struct fully initialized; slot padding unread
        }
    }

    // --- Descriptors (pt_heap: 0 albedo Texture2DArray, 1 TLAS) + DispatchRays loop ---
    if (ok) {
        D3D12_CPU_DESCRIPTOR_HANDLE h0;
        ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(a->pt_heap, &h0);
        UINT inc = ID3D12Device_GetDescriptorHandleIncrementSize(a->device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_CPU_DESCRIPTOR_HANDLE h1 = h0;
        h1.ptr += inc;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv;
        memset(&srv, 0, sizeof(srv));
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2DArray.MostDetailedMip = 0u;
        srv.Texture2DArray.MipLevels = t->mips;
        srv.Texture2DArray.FirstArraySlice = 0u;
        srv.Texture2DArray.ArraySize = t->layers;
        srv.Texture2DArray.PlaneSlice = 0u;
        srv.Texture2DArray.ResourceMinLODClamp = 0.0f;
        ID3D12Device_CreateShaderResourceView(a->device, t->res, &srv, h0);
        D3D12_SHADER_RESOURCE_VIEW_DESC tsrv;
        memset(&tsrv, 0, sizeof(tsrv));
        tsrv.Format = DXGI_FORMAT_UNKNOWN;
        tsrv.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        tsrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        tsrv.RaytracingAccelerationStructure.Location = ID3D12Resource_GetGPUVirtualAddress(tg->tlas);
        ID3D12Device_CreateShaderResourceView(a->device, NULL, &tsrv, h1);

        D3D12_GPU_DESCRIPTOR_HANDLE hg;
        ID3D12DescriptorHeap_GetGPUDescriptorHandleForHeapStart(a->pt_heap, &hg);
        ID3D12DescriptorHeap *heaps[1] = { a->pt_heap };
        uint64_t acc_va = ID3D12Resource_GetGPUVirtualAddress(tg->acc);
        uint64_t lights_va = ID3D12Resource_GetGPUVirtualAddress(a->pt_lights_cb);
        // Cached targets may be in PIXEL/NON_PIXEL SRV states from the previous still.
        pt_state_to(cmd, tg->acc, &tg->acc_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (denoise) {
            pt_state_to(cmd, tg->guide0, &tg->guide0_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            pt_state_to(cmd, tg->guide1, &tg->guide1_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
        ID3D12GraphicsCommandList4_SetPipelineState1(cmd4, a->pt_state);
        ID3D12GraphicsCommandList_SetDescriptorHeaps(cmd, 1u, heaps);
        ID3D12GraphicsCommandList_SetComputeRootSignature(cmd, a->pt_global_rs);
        ID3D12GraphicsCommandList_SetComputeRootDescriptorTable(cmd, 5u, hg);
        ID3D12GraphicsCommandList_SetComputeRootConstantBufferView(cmd, 1u, lights_va);
        ID3D12GraphicsCommandList_SetComputeRootShaderResourceView(cmd, 2u, vb_va);
        ID3D12GraphicsCommandList_SetComputeRootShaderResourceView(cmd, 3u, ib_va);
        ID3D12GraphicsCommandList_SetComputeRootShaderResourceView(cmd, 4u, rec_va);
        ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(cmd, 6u, acc_va);
        // Denoiser guide UAVs (u1/u2): bound to the acc buffer as a harmless dummy when the
        // denoiser is off (the shaders gate all guide writes on g_clouds.w > 0.5).
        uint64_t g0_va = (denoise && tg->guide0) ? ID3D12Resource_GetGPUVirtualAddress(tg->guide0) : acc_va;
        uint64_t g1_va = (denoise && tg->guide1) ? ID3D12Resource_GetGPUVirtualAddress(tg->guide1) : acc_va;
        ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(cmd, 7u, g0_va);
        ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(cmd, 8u, g1_va);

        uint64_t sbt_va = ID3D12Resource_GetGPUVirtualAddress(a->pt_sbt);
        D3D12_DISPATCH_RAYS_DESC drd;
        memset(&drd, 0, sizeof(drd));
        drd.RayGenerationShaderRecord.StartAddress = sbt_va;
        drd.RayGenerationShaderRecord.SizeInBytes = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
        drd.MissShaderTable.StartAddress = sbt_va + 64u;
        drd.MissShaderTable.SizeInBytes = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
        drd.MissShaderTable.StrideInBytes = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
        drd.HitGroupTable.StartAddress = sbt_va + 128u;
        drd.HitGroupTable.SizeInBytes = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
        drd.HitGroupTable.StrideInBytes = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
        drd.CallableShaderTable.StartAddress = 0u;
        drd.CallableShaderTable.SizeInBytes = 0u;
        drd.CallableShaderTable.StrideInBytes = 0u;
        drd.Width = width;
        drd.Height = height;
        drd.Depth = 1u;
        uint64_t pt_cb_va = ID3D12Resource_GetGPUVirtualAddress(a->pt_cb);
        for (uint32_t s = 0u; ok && s < dispatch_count; s++) {
            ID3D12GraphicsCommandList_SetComputeRootConstantBufferView(cmd, 0u, pt_cb_va + (uint64_t)s * VX_PT_CB_BYTES);
            ID3D12GraphicsCommandList4_DispatchRays(cmd4, &drd);
            if (s + 1u < dispatch_count) {
                D3D12_RESOURCE_BARRIER ub;
                memset(&ub, 0, sizeof(ub));
                ub.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                ub.UAV.pResource = tg->acc;
                ID3D12GraphicsCommandList_ResourceBarrier(cmd, 1u, &ub);
            }
        }
    }

    // --- A-trous edge-avoiding wavelet denoise: 5 passes, steps 1 / 2 / 4 / 8 / 16 ---
    // Pass 0 reads the accumulation buffer (scaled by 1/samples) and writes dn_a; passes 1..4
    // ping-pong dn_a <-> dn_b; the final filtered result lands in dn_a (NON_PIXEL -> PIXEL below).
    if (ok && denoise) {
        uint64_t acc_va_d = ID3D12Resource_GetGPUVirtualAddress(tg->acc);
        uint64_t g0_d = ID3D12Resource_GetGPUVirtualAddress(tg->guide0);
        uint64_t g1_d = ID3D12Resource_GetGPUVirtualAddress(tg->guide1);
        uint64_t dna_d = ID3D12Resource_GetGPUVirtualAddress(tg->dn_a);
        uint64_t dnb_d = ID3D12Resource_GetGPUVirtualAddress(tg->dn_b);
        pt_state_to(cmd, tg->acc, &tg->acc_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        pt_state_to(cmd, tg->guide0, &tg->guide0_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        pt_state_to(cmd, tg->guide1, &tg->guide1_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ID3D12GraphicsCommandList_SetComputeRootSignature(cmd, a->pt_denoise_rs);
        ID3D12GraphicsCommandList_SetPipelineState(cmd, a->pt_denoise_pso);
        uint32_t gx = (width + 7u) / 8u;
        uint32_t gy = (height + 7u) / 8u;
        for (uint32_t k = 0u; k < 5u; k++) {
            bool to_a = (k & 1u) == 0u;
            ID3D12Resource *dst = to_a ? tg->dn_a : tg->dn_b;
            D3D12_RESOURCE_STATES *dst_state = to_a ? &tg->dna_state : &tg->dnb_state;
            uint64_t dst_va = to_a ? dna_d : dnb_d;
            uint64_t src_va = (k == 0u) ? acc_va_d : (to_a ? dnb_d : dna_d);
            pt_state_to(cmd, dst, dst_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            // c0 = (scale, width, height, step px); c1 = (k_normal, k_depth, k_albedo, k_luma).
            float dc[8];
            dc[0] = (k == 0u) ? (1.0f / (float)samples) : 1.0f;
            dc[1] = (float)width;
            dc[2] = (float)height;
            dc[3] = (float)(1u << k);
            dc[4] = 24.0f; // normal exponent
            dc[5] = 16.0f; // relative depth exponent
            dc[6] = 6.0f;  // albedo difference exponent
            dc[7] = 0.75f; // luminance edge-stopping exponent
            ID3D12GraphicsCommandList_SetComputeRoot32BitConstants(cmd, 0u, 8u, dc, 0u);
            ID3D12GraphicsCommandList_SetComputeRootShaderResourceView(cmd, 1u, src_va);
            ID3D12GraphicsCommandList_SetComputeRootShaderResourceView(cmd, 2u, g0_d);
            ID3D12GraphicsCommandList_SetComputeRootShaderResourceView(cmd, 3u, g1_d);
            ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(cmd, 4u, dst_va);
            ID3D12GraphicsCommandList_Dispatch(cmd, gx, gy, 1u);
            pt_state_to(cmd, dst, dst_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        pt_state_to(cmd, tg->dn_a, &tg->dna_state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }

    // --- Resolve: accumulation (or denoised buffer) -> still HDR target (RGBA16F), then post ---
    if (ok) {
        uint64_t acc_va = ID3D12Resource_GetGPUVirtualAddress(tg->acc);
        pt_state_to(cmd, tg->acc, &tg->acc_state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        barrier_transition(cmd, a->hdr_scene, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, VX_RTV_HDR_SLOT);
        ID3D12GraphicsCommandList_SetPipelineState(cmd, a->pt_resolve_pso);
        ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, NULL);
        ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->pt_resolve_rs);
        set_full_viewport(a);
        float rc[4] = { 1.0f / (float)samples, (float)width, (float)height, denoise ? 1.0f : 0.0f };
        ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 0u, 4u, rc, 0u);
        ID3D12GraphicsCommandList_SetGraphicsRootShaderResourceView(cmd, 1u, acc_va);
        uint64_t dn_va = denoise ? ID3D12Resource_GetGPUVirtualAddress(tg->dn_a) : acc_va;
        ID3D12GraphicsCommandList_SetGraphicsRootShaderResourceView(cmd, 2u, dn_va);
        ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
        barrier_transition(cmd, a->hdr_scene, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        a->hdr_is_psr = true;
    }

    free(uniq);
    free(uniq_slot);
    free(draw_blas);
    free(blas_sizes);
    free(blas_scratch);
    COM_RELEASE(cmd4);
    COM_RELEASE(dev5);
    if (!ok) {
        pt_still_release(pf);
        pt_targets_release(a);
        return false;
    }
    return true;
}

uint64_t vx_still_render(uint64_t handle, uint64_t tex_id, uint32_t width, uint32_t height,
                         const VxSceneParams *params, const VxStillDraw *opaque, size_t opaque_count,
                         const VxStillDraw *translucent, size_t translucent_count,
                         const VxUiVertex *overlay, size_t overlay_count,
                         const VxUiVertex *image_quads, size_t image_quad_count, uint32_t image_w,
                         uint32_t image_h, const uint8_t *image_rgba, size_t image_rgba_len,
                         uint8_t *out_rgba, size_t out_capacity) {
    g_last_error[0] = '\0';
    VxApp *a = app_from_handle(handle);
    if (!a || !a->device || !a->queue || !a->cmd || !a->allocs[0]) {
        vx_set_error("vx_still_render: invalid app handle");
        return 0ull;
    }
    if (a->in_frame) {
        vx_set_error("vx_still_render: call between frames (not while a frame is open)");
        return 0ull;
    }
    if (a->device_removed) {
        vx_set_error("vx_still_render: D3D12 device removed/reset");
        return 0ull;
    }
    if (width == 0u || height == 0u || width > VX_STILL_MAX_EDGE || height > VX_STILL_MAX_EDGE) {
        vx_set_error("vx_still_render: size %ux%u out of range (1..%u per side)", width, height,
                     (unsigned)VX_STILL_MAX_EDGE);
        return 0ull;
    }
    if (!params) {
        vx_set_error("vx_still_render: null params pointer");
        return 0ull;
    }
    size_t need = (size_t)width * (size_t)height * 4u;
    if (!out_rgba) {
        vx_set_error("vx_still_render: null output buffer");
        return 0ull;
    }
    if (out_capacity < need) {
        vx_set_error("vx_still_render: output buffer too small (%zu bytes needed, %zu given)", need, out_capacity);
        return 0ull;
    }
    if (!a->world_pso || !a->world_root_sig || !a->srv_heap || !a->rtv_heap || !a->has_post || !a->post_root_sig ||
        !a->post_composite_pso || !a->scene_cb_mapped) {
        vx_set_error("vx_still_render: world/HDR post pipeline unavailable");
        return 0ull;
    }
    VxTexArray *t = texarray_from_id(a, tex_id);
    if (!t) {
        vx_set_error("vx_still_render: invalid or stale texture array id");
        return 0ull;
    }
    if (opaque_count > 0u && !opaque) {
        vx_set_error("vx_still_render: null opaque draw list");
        return 0ull;
    }
    if (translucent_count > 0u && !translucent) {
        vx_set_error("vx_still_render: null translucent draw list");
        return 0ull;
    }
    for (size_t i = 0u; i < opaque_count; i++) {
        if (!mesh_from_id(a, opaque[i].mesh_id)) {
            vx_set_error("vx_still_render: opaque draw %zu has an invalid or stale mesh id", i);
            return 0ull;
        }
    }
    for (size_t i = 0u; i < translucent_count; i++) {
        if (!mesh_from_id(a, translucent[i].mesh_id)) {
            vx_set_error("vx_still_render: translucent draw %zu has an invalid or stale mesh id", i);
            return 0ull;
        }
    }
    if (overlay_count > 0u) {
        if (!overlay || (overlay_count % 4u) != 0u || overlay_count > VX_MAX_UI_VERTICES) {
            vx_set_error("vx_still_render: overlay vertex count must be a multiple of 4 up to %u",
                         (unsigned)VX_MAX_UI_VERTICES);
            return 0ull;
        }
        if (!a->has_ui || !a->ui_pso || !a->ui_root_sig || !a->ui_atlas || !a->ui_vb || !a->ui_ib) {
            vx_set_error("vx_still_render: UI pipeline unavailable for the overlay batch");
            return 0ull;
        }
    }
    if (image_quad_count > 0u) {
        if (!image_quads || (image_quad_count % 4u) != 0u || image_quad_count > VX_MAX_UI_VERTICES) {
            vx_set_error("vx_still_render: image vertex count must be a multiple of 4 up to %u",
                         (unsigned)VX_MAX_UI_VERTICES);
            return 0ull;
        }
        if (image_w == 0u || image_h == 0u || image_w > 16384u || image_h > 16384u) {
            vx_set_error("vx_still_render: image size %ux%u out of range (1..16384 per side)", image_w, image_h);
            return 0ull;
        }
        if (!image_rgba || image_rgba_len != (size_t)image_w * (size_t)image_h * 4u) {
            vx_set_error("vx_still_render: image_rgba must be width*height*4 bytes");
            return 0ull;
        }
        if (!a->has_ui || !a->ui_pso || !a->ui_root_sig || !a->ui_vb || !a->ui_ib) {
            vx_set_error("vx_still_render: UI pipeline unavailable for the logo image");
            return 0ull;
        }
    }
    HRESULT reason = ID3D12Device_GetDeviceRemovedReason(a->device);
    if (reason != S_OK) {
        mark_device_removed(a, reason);
        return 0ull;
    }

    // DXR path-traced still decision: pt_samples >= 1 requests the path tracer; it silently falls
    // back to the raster still path (with a log note) when DXR 1.1 is unavailable (no DXR, tier
    // < 1.1, pipeline init failed, VX_NO_DXR=1) or there are no opaque draws to trace.
    uint32_t pt_samples = 0u;
    uint32_t pt_bounces = 2u;
    bool pt_denoise = params->pt_denoise > 0.5f;
    if (params->pt_samples >= 0.5f) {
        float ps = params->pt_samples;
        if (ps < 1.0f) ps = 1.0f;
        if (ps > (float)VX_PT_MAX_SAMPLES) ps = (float)VX_PT_MAX_SAMPLES;
        pt_samples = (uint32_t)(ps + 0.5f);
        float pb = params->pt_bounces;
        if (pb < 1.0f) pb = 1.0f;
        if (pb > (float)VX_PT_MAX_BOUNCES) pb = (float)VX_PT_MAX_BOUNCES;
        pt_bounces = (uint32_t)(pb + 0.5f);
    }
    bool want_pt = pt_samples >= 1u;
    bool use_pt = want_pt && a->dxr_ok && a->pt_ready && opaque_count > 0u;
    if (want_pt && !use_pt) {
        vx_log("still: path tracing unavailable (%s); falling back to raster",
               !a->dxr_ok ? "DXR 1.1 not available" : "no opaque meshes");
    }

    wait_gpu_idle(a);
    if (use_pt && !pt_cache_ensure(a)) {
        vx_log("still: path trace geometry cache failed (%s); falling back to raster", vx_last_error());
        g_last_error[0] = '\0';
        use_pt = false;
    }
    VxPtStill pt_frame;
    memset(&pt_frame, 0, sizeof(pt_frame));
    LARGE_INTEGER ts0;
    QueryPerformanceCounter(&ts0);

    uint32_t hw = width > 1u ? (width >> 1) : 1u;
    uint32_t hh = height > 1u ? (height >> 1) : 1u;
    uint32_t qw = width > 3u ? (width >> 2) : 1u;
    uint32_t qh = height > 3u ? (height >> 2) : 1u;
    size_t row_pitch = (size_t)align_up_u64((uint64_t)width * 4u, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);

    ID3D12Resource *s_depth = NULL;
    ID3D12Resource *s_hdr = NULL;
    ID3D12Resource *s_copy = NULL;
    ID3D12Resource *s_ldr = NULL;
    ID3D12Resource *s_ldr2 = NULL;
    ID3D12Resource *s_bh[2] = { NULL, NULL };
    ID3D12Resource *s_bq[2] = { NULL, NULL };
    ID3D12Resource *s_god = NULL;
    ID3D12Resource *s_target = NULL;
    ID3D12Resource *s_readback = NULL;
    ID3D12Resource *s_logo_tex = NULL;
    ID3D12Resource *s_logo_up = NULL;
    bool ok = true;

    bool need_depth = !use_pt;
    bool need_copy = !use_pt && translucent_count > 0u;
    if (need_depth) s_depth = create_depth_texture(a, width, height);
    s_hdr = create_hdr_texture_a(a, width, height, params->backdrop_kind == 4u ? 0.0f : 1.0f);
    if (need_copy) s_copy = create_hdr_texture(a, width, height);
    s_ldr = create_ldr_texture(a, width, height);
    s_ldr2 = create_ldr_texture(a, width, height);
    s_bh[0] = create_bloom_texture(a, hw, hh);
    s_bh[1] = create_bloom_texture(a, hw, hh);
    s_bq[0] = create_bloom_texture(a, qw, qh);
    s_bq[1] = create_bloom_texture(a, qw, qh);
    s_god = create_bloom_texture(a, qw, qh);
    s_target = create_still_target(a, width, height);
    s_readback = create_buffer_resource(a->device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST,
                                        (uint64_t)row_pitch * (uint64_t)height);
    if ((need_depth && !s_depth) || !s_hdr || (need_copy && !s_copy) || !s_ldr || !s_ldr2 || !s_bh[0] || !s_bh[1] ||
        !s_bq[0] || !s_bq[1] || !s_god || !s_target || !s_readback) {
        ok = false;
        if (s_readback == NULL) vx_set_error("vx_still_render: readback buffer allocation failed");
    }
    if (ok && image_quad_count > 0u) {
        s_logo_tex = create_still_image(a, image_w, image_h);
        size_t img_pitch = (size_t)align_up_u64((uint64_t)image_w * 4u, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        s_logo_up = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                           (uint64_t)img_pitch * (uint64_t)image_h);
        if (s_logo_tex && s_logo_up) {
            uint8_t *mapped = NULL;
            if (SUCCEEDED(ID3D12Resource_Map(s_logo_up, 0u, NULL, (void **)&mapped)) && mapped) {
                for (uint32_t y = 0u; y < image_h; y++) {
                    memcpy(mapped + (size_t)y * img_pitch, image_rgba + (size_t)y * (size_t)image_w * 4u,
                           (size_t)image_w * 4u);
                }
                ID3D12Resource_Unmap(s_logo_up, 0u, NULL);
            } else {
                vx_set_error("vx_still_render: logo upload buffer map failed");
                ok = false;
            }
        } else {
            ok = false;
            if (!s_logo_tex) vx_set_error("vx_still_render: logo texture allocation failed");
            if (!s_logo_up) vx_set_error("vx_still_render: logo upload buffer allocation failed");
        }
    }

    // Save live scene state, then point the shared scene fields at the temporary targets and
    // rewrite the fixed descriptors (RTV 3..7 + 9, DSV 0/2, SRV 66..72 + 74) for them.
    uint32_t save_w = a->width;
    uint32_t save_h = a->height;
    ID3D12Resource *save_hdr = a->hdr_scene;
    ID3D12Resource *save_copy = a->scene_copy;
    ID3D12Resource *save_ldr = a->ldr_color;
    ID3D12Resource *save_ldr2 = a->ldr_styled;
    ID3D12Resource *save_depth = a->scene_depth;
    ID3D12Resource *save_bh0 = a->bloom_half[0];
    ID3D12Resource *save_bh1 = a->bloom_half[1];
    ID3D12Resource *save_bq0 = a->bloom_quarter[0];
    ID3D12Resource *save_bq1 = a->bloom_quarter[1];
    ID3D12Resource *save_god = a->godray_target;
    uint32_t save_hw = a->bloom_half_w;
    uint32_t save_hh = a->bloom_half_h;
    uint32_t save_qw = a->bloom_quarter_w;
    uint32_t save_qh = a->bloom_quarter_h;
    bool save_psr = a->hdr_is_psr;
    uint32_t save_bi = a->frame_buffer_index;
    bool cmd_open = false;

    if (ok) {
        a->width = width;
        a->height = height;
        a->hdr_scene = s_hdr;
        a->scene_copy = s_copy;
        a->ldr_color = s_ldr;
        a->ldr_styled = s_ldr2;
        a->scene_depth = s_depth;
        a->bloom_half[0] = s_bh[0];
        a->bloom_half[1] = s_bh[1];
        a->bloom_quarter[0] = s_bq[0];
        a->bloom_quarter[1] = s_bq[1];
        a->godray_target = s_god;
        a->bloom_half_w = hw;
        a->bloom_half_h = hh;
        a->bloom_quarter_w = qw;
        a->bloom_quarter_h = qh;
        a->hdr_is_psr = true;
        a->still_active = true;
        a->still_target = s_target;
        if (s_depth) {
            create_depth_views(a, s_depth);
        } else if (a->srv_heap) {
            D3D12_SHADER_RESOURCE_VIEW_DESC nsrv;
            memset(&nsrv, 0, sizeof(nsrv));
            nsrv.Format = DXGI_FORMAT_R32_FLOAT;
            nsrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            nsrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            nsrv.Texture2D.MipLevels = 1u;
            ID3D12Device_CreateShaderResourceView(a->device, NULL, &nsrv,
                                                  srv_cpu_handle(a, VX_SRV_SCENE_DEPTH_SLOT));
        }
        create_scene_views(a);

        // Reuse back-buffer 0's allocator/list + scene CB slot (the GPU is idle).
        HRESULT hr = ID3D12CommandAllocator_Reset(a->allocs[0]);
        if (SUCCEEDED(hr)) hr = ID3D12GraphicsCommandList_Reset(a->cmd, a->allocs[0], NULL);
        if (FAILED(hr)) {
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
            else vx_set_error("vx_still_render: command list reset failed (0x%08lX)", (unsigned long)hr);
            ok = false;
        } else {
            cmd_open = true;
            a->frame_buffer_index = 0u;
            a->in_frame = true;
            a->frame_drew = false;
            a->frame_pass_started = false;
            a->scene_active = false;
            a->scene_pass_started = false;
            a->scene_copied = false;
            a->overlay_pass_started = false;
            a->post_done = false;
            a->shadow_active = false;
            a->frame_shadow_valid = false;
            a->world_bound_mode = 0u;
            a->bound_ib = NULL;
            a->bound_ib_off = 0u;
            a->sky_drawn = false;
            a->ui_vb_used[0] = 0u;
            a->ui_vb_used[1] = 0u;

            // Logo image upload: UPLOAD staging -> sRGB texture, then to PIXEL_SHADER_RESOURCE.
            if (image_quad_count > 0u) {
                size_t img_pitch = (size_t)align_up_u64((uint64_t)image_w * 4u, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
                D3D12_TEXTURE_COPY_LOCATION src;
                memset(&src, 0, sizeof(src));
                src.pResource = s_logo_up;
                src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint.Offset = 0u;
                src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                src.PlacedFootprint.Footprint.Width = image_w;
                src.PlacedFootprint.Footprint.Height = image_h;
                src.PlacedFootprint.Footprint.Depth = 1u;
                src.PlacedFootprint.Footprint.RowPitch = (UINT)img_pitch;
                D3D12_TEXTURE_COPY_LOCATION dst;
                memset(&dst, 0, sizeof(dst));
                dst.pResource = s_logo_tex;
                dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.SubresourceIndex = 0u;
                ID3D12GraphicsCommandList_CopyTextureRegion(a->cmd, &dst, 0u, 0u, 0u, &src, NULL);
                barrier_transition(a->cmd, s_logo_tex, D3D12_RESOURCE_STATE_COPY_DEST,
                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            }

            // 1-4. Either the DXR 1.1 path-traced still (pt_samples >= 1 + DXR available): pack
            //      scene constants (PT mode), build AS, dispatch rays, resolve into the still HDR
            //      target, then run the same post chain; or the untouched raster chain
            //      (shadow -> HDR scene -> translucent -> post).
            if (ok && use_pt) {
                pack_scene_state(a, params, false, true);
                a->scene_tex_slot = t->srv_slot;
                if (!pt_still_record(a, tex_id, width, height, params, opaque, opaque_count, translucent,
                                     translucent_count, pt_samples, pt_bounces, &pt_frame)) {
                    ok = false;
                }
                if (ok && !run_post(a)) ok = false;
            } else if (ok) {
                // 1. Shadow pass: opaque + cutout casters only (translucent excluded, like the app).
                if (a->has_shadow && a->shadow_pso && a->shadow_root_sig && opaque_count > 0u) {
                    if (!vx_shadow_begin(handle, params->light_view_proj)) ok = false;
                    for (size_t i = 0u; ok && i < opaque_count; i++) {
                        if (!vx_shadow_draw_mesh(handle, opaque[i].mesh_id, opaque[i].model)) ok = false;
                    }
                    if (ok && !vx_shadow_end(handle)) ok = false;
                    // Stills may render a custom/culled draw subset; never reuse their map in live frames.
                    a->shadow_cache_valid = false;
                }
                // 2. HDR scene: opaque meshes then Early-Z sky (drawn by ensure_sky_drawn after
                //    the opaque list, before any translucent/copy/post step).
                if (ok && !vx_scene_begin(handle, tex_id, params)) ok = false;
                for (size_t i = 0u; ok && i < opaque_count; i++) {
                    if (!vx_draw_mesh(handle, opaque[i].mesh_id, opaque[i].model)) ok = false;
                }
                if (ok && !ensure_sky_drawn(a)) ok = false;
                // 3. Translucent meshes sorted back-to-front by world-space mesh-center distance to
                //    the still camera (descending), then drawn with the water/glass PSO.
                if (ok && translucent_count > 0u) {
                StillSort *order = (StillSort *)malloc(translucent_count * sizeof(StillSort));
                if (!order) {
                    vx_set_error("vx_still_render: out of memory sorting translucent meshes");
                    ok = false;
                } else {
                    for (size_t i = 0u; i < translucent_count; i++) {
                        VxMesh *m = mesh_from_id(a, translucent[i].mesh_id);
                        const float *M = translucent[i].model;
                        float cx = M[0] * m->center[0] + M[4] * m->center[1] + M[8] * m->center[2] + M[12];
                        float cy = M[1] * m->center[0] + M[5] * m->center[1] + M[9] * m->center[2] + M[13];
                        float cz = M[2] * m->center[0] + M[6] * m->center[1] + M[10] * m->center[2] + M[14];
                        float dx = cx - params->camera_pos[0];
                        float dy = cy - params->camera_pos[1];
                        float dz = cz - params->camera_pos[2];
                        order[i].dist2 = dx * dx + dy * dy + dz * dz;
                        order[i].idx = i;
                    }
                    qsort(order, translucent_count, sizeof(StillSort), still_sort_cmp);
                    for (size_t i = 0u; ok && i < translucent_count; i++) {
                        const VxStillDraw *d = &translucent[order[i].idx];
                        if (!vx_draw_mesh_blend(handle, d->mesh_id, d->model)) ok = false;
                    }
                    free(order);
                }
                }
                // 3b. 3D FX emitters (pending vx_set_fx_emitters list): HDR additive particles into
                //     the same still scene pass at the still's deterministic clock (params->time_seconds).
                if (ok && a->pending_fx_count > 0u) {
                    if (!vx_fx_draw(handle, params->time_seconds)) ok = false;
                }
                // 4. Post chain -> temporary sRGB target (overlay pass left open on it).
                if (ok && !vx_scene_end(handle)) ok = false;
            }
            // 5. Overlay batch (atlas) then logo image quads (sRGB texture), same UI PSO.
            if (ok && overlay_count > 0u) {
                if (!a->overlay_pass_started) {
                    vx_set_error("vx_still_render: overlay pass was not started");
                    ok = false;
                } else {
                    ui_upload_dirty_atlas(a);
                    if (!ui_draw_batch(a, 0u, overlay, overlay_count, VX_SRV_UI_SLOT)) {
                        vx_set_error("vx_still_render: overlay draw failed");
                        ok = false;
                    }
                }
            }
            if (ok && image_quad_count > 0u) {
                if (!a->overlay_pass_started ||
                    !ui_draw_batch(a, 1u, image_quads, image_quad_count, VX_SRV_STILL_IMAGE_SLOT)) {
                    vx_set_error("vx_still_render: logo image draw failed");
                    ok = false;
                }
            }
            // 6. Copy the sRGB target into the readback buffer.
            if (ok) {
                barrier_transition(a->cmd, s_target, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                   D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src;
                memset(&src, 0, sizeof(src));
                src.pResource = s_target;
                src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                src.SubresourceIndex = 0u;
                D3D12_TEXTURE_COPY_LOCATION dst;
                memset(&dst, 0, sizeof(dst));
                dst.pResource = s_readback;
                dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint.Offset = 0u;
                dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                dst.PlacedFootprint.Footprint.Width = width;
                dst.PlacedFootprint.Footprint.Height = height;
                dst.PlacedFootprint.Footprint.Depth = 1u;
                dst.PlacedFootprint.Footprint.RowPitch = (UINT)row_pitch;
                ID3D12GraphicsCommandList_CopyTextureRegion(a->cmd, &dst, 0u, 0u, 0u, &src, NULL);
            }
            // 7. Submit and wait for the fence before reading pixels back.
            if (ok) {
                HRESULT hr2 = ID3D12GraphicsCommandList_Close(a->cmd);
                cmd_open = false;
                if (FAILED(hr2)) {
                    if (hr2 == DXGI_ERROR_DEVICE_REMOVED || hr2 == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr2);
                    else vx_set_error("vx_still_render: command list close failed (0x%08lX)", (unsigned long)hr2);
                    ok = false;
                }
            }
            if (ok) {
                ID3D12CommandList *lists[1] = { (ID3D12CommandList *)a->cmd };
                ID3D12CommandQueue_ExecuteCommandLists(a->queue, 1u, lists);
                a->gpu_idle_since_submit = false;
                uint64_t sig = ++a->fence_next;
                HRESULT hr2 = ID3D12CommandQueue_Signal(a->queue, a->fence, sig);
                if (FAILED(hr2)) {
                    if (hr2 == DXGI_ERROR_DEVICE_REMOVED || hr2 == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr2);
                    else vx_set_error("vx_still_render: command queue signal failed (0x%08lX)", (unsigned long)hr2);
                    ok = false;
                } else {
                    a->fence_values[0] = sig;
                    wait_fence_value(a, sig);
                    a->gpu_idle_since_submit = true;
                    reason = ID3D12Device_GetDeviceRemovedReason(a->device);
                    if (reason != S_OK) {
                        mark_device_removed(a, reason);
                        ok = false;
                    }
                }
            }
            if (ok) {
                void *mapped = NULL;
                D3D12_RANGE read_range;
                read_range.Begin = 0u;
                read_range.End = (SIZE_T)(row_pitch * (size_t)height);
                HRESULT hr2 = ID3D12Resource_Map(s_readback, 0u, &read_range, &mapped);
                if (FAILED(hr2) || !mapped) {
                    vx_set_error("vx_still_render: readback map failed (0x%08lX)", (unsigned long)hr2);
                    ok = false;
                } else {
                    for (uint32_t y = 0u; y < height; y++) {
                        const uint8_t *src = (const uint8_t *)mapped + (size_t)y * row_pitch;
                        uint8_t *dst = out_rgba + (size_t)y * (size_t)width * 4u;
                        for (uint32_t x = 0u; x < width; x++) {
                            dst[0] = src[2]; // B G R A -> R G B A
                            dst[1] = src[1];
                            dst[2] = src[0];
                            dst[3] = src[3];
                            src += 4;
                            dst += 4;
                        }
                    }
                    D3D12_RANGE written;
                    written.Begin = 0u;
                    written.End = 0u;
                    ID3D12Resource_Unmap(s_readback, 0u, &written);
                }
            }
        }
    }

    // Persist newly built per-mesh BLAS into the app cache only after the still's GPU work has
    // completed successfully (borrowed cache entries were addref'd and are released by pt_still_release).
    if (use_pt && ok) pt_blas_commit(a, &pt_frame);

    if (cmd_open) {
        // Failed mid-recording: close the list so the next live frame can reset it cleanly.
        (void)ID3D12GraphicsCommandList_Close(a->cmd);
        cmd_open = false;
    }
    a->in_frame = false;
    a->scene_active = false;
    a->scene_pass_started = false;
    a->scene_copied = false;
    a->overlay_pass_started = false;
    a->post_done = false;
    a->shadow_active = false;
    a->frame_pass_started = false;
    a->world_bound_mode = 0u;
    a->bound_ib = NULL;
    a->bound_ib_off = 0u;
    a->sky_drawn = false;
    a->still_active = false;
    a->still_target = NULL;
    a->width = save_w;
    a->height = save_h;
    a->hdr_scene = save_hdr;
    a->scene_copy = save_copy;
    a->ldr_color = save_ldr;
    a->ldr_styled = save_ldr2;
    a->scene_depth = save_depth;
    a->bloom_half[0] = save_bh0;
    a->bloom_half[1] = save_bh1;
    a->bloom_quarter[0] = save_bq0;
    a->bloom_quarter[1] = save_bq1;
    a->godray_target = save_god;
    a->bloom_half_w = save_hw;
    a->bloom_half_h = save_hh;
    a->bloom_quarter_w = save_qw;
    a->bloom_quarter_h = save_qh;
    a->hdr_is_psr = save_psr;
    a->frame_buffer_index = save_bi;
    // Restore the fixed descriptors to the live scene targets (the still resources are about to
    // be released).
    if (a->dsv_heap) create_depth_views(a, a->scene_depth);
    if (a->srv_heap && a->rtv_heap) create_scene_views(a);

    pt_still_release(&pt_frame);
    COM_RELEASE(s_depth);
    COM_RELEASE(s_hdr);
    COM_RELEASE(s_copy);
    COM_RELEASE(s_ldr);
    COM_RELEASE(s_ldr2);
    COM_RELEASE(s_bh[0]);
    COM_RELEASE(s_bh[1]);
    COM_RELEASE(s_bq[0]);
    COM_RELEASE(s_bq[1]);
    COM_RELEASE(s_god);
    COM_RELEASE(s_target);
    COM_RELEASE(s_readback);
    COM_RELEASE(s_logo_tex);
    COM_RELEASE(s_logo_up);

    if (!ok) return 0ull;
    LARGE_INTEGER ts1;
    QueryPerformanceCounter(&ts1);
    double ms = (a->qpc_freq.QuadPart > 0)
                    ? (double)(ts1.QuadPart - ts0.QuadPart) * 1000.0 / (double)a->qpc_freq.QuadPart
                    : 0.0;
    a->last_still_ms = ms;
    a->still_count++;
    if (use_pt) {
        char extras[128];
        snprintf(extras, sizeof(extras), "%s (blas %u reused, %u built)", pt_denoise ? " + denoise" : "",
                 (unsigned)pt_frame.blas_reused, (unsigned)pt_frame.blas_built);
        vx_log("still: %ux%u, pathtrace %u spp %u bounces%s, %zu opaque -> %zu bytes in %.2f ms", width, height,
               pt_samples, pt_bounces, extras, opaque_count, need, ms);
    } else {
        vx_log("still: %ux%u, %zu opaque, %zu translucent, %zu overlay verts, %zu image verts -> %zu bytes in %.2f ms",
               width, height, opaque_count, translucent_count, overlay_count, image_quad_count, need, ms);
    }
    return (uint64_t)need;
}

uint32_t vx_text_emit(uint64_t handle, float x, float y, const char *text_utf8, float size_px, uint32_t weight,
                      uint32_t rgba, VxUiVertex *out, uint32_t cap) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->text) return 0u;
    return vx_text_emit_line(a->text, x, y, text_utf8, size_px, weight, rgba, out, cap);
}

uint64_t vx_text_measure(uint64_t handle, const char *text_utf8, float size_px, uint32_t weight) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->text) return 0ull;
    return vx_text_measure_line(a->text, text_utf8, size_px, weight);
}

uint32_t vx_text_emit_n(uint64_t handle, float x, float y, const char *text_utf8, size_t text_len,
                        float size_px, uint32_t weight, uint32_t rgba, VxUiVertex *out, uint32_t cap) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->text) return 0u;
    return vx_text_emit_line_n(a->text, x, y, text_utf8, text_len, size_px, weight, rgba, out, cap);
}

uint64_t vx_text_measure_n(uint64_t handle, const char *text_utf8, size_t text_len, float size_px,
                           uint32_t weight) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->text) return 0ull;
    return vx_text_measure_line_n(a->text, text_utf8, text_len, size_px, weight);
}

uint32_t vx_icon_emit(uint64_t handle, float x, float y, float size_px, uint32_t icon_id,
                      uint32_t rgba, VxUiVertex *out, uint32_t cap) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->text) return 0u;
    return vx_text_icon_emit(x, y, size_px, icon_id, rgba, out, cap);
}

bool vx_set_mouse_capture(uint64_t handle, bool on) {
    VxApp *a = app_from_handle(handle);
    if (!a) return false;
    return vx_win32_set_mouse_capture(a, on);
}

bool vx_mouse_delta(uint64_t handle, float *out_dx_dy) {
    VxApp *a = app_from_handle(handle);
    if (!a) return false;
    return vx_win32_mouse_delta(a, out_dx_dy);
}

bool vx_stats(uint64_t handle, VxStats *out) {
    VxApp *a = app_from_handle(handle);
    if (!a || !out) return false;
    memset(out, 0, sizeof(*out));
    memcpy(out->adapter_name, a->adapter_name, sizeof(out->adapter_name));
    out->adapter_name[sizeof(out->adapter_name) - 1u] = 0u;
    out->width = a->width;
    out->height = a->height;
    out->frame_count = a->frame_count;
    out->device_removed_count = a->device_removed_count;
    out->present_mode = a->tearing_present ? VX_PRESENT_TEARING : VX_PRESENT_VSYNC;
    bool blend_on = a->has_water || a->has_world_blend;
    out->flags = (a->has_gradient ? VX_STATS_FLAG_GRADIENT : 0u) | (a->has_world ? VX_STATS_FLAG_WORLD : 0u) |
                 (a->has_sky ? VX_STATS_FLAG_SKY : 0u) | (a->has_shadow ? VX_STATS_FLAG_SHADOWS : 0u) |
                 (blend_on ? VX_STATS_FLAG_WORLD_BLEND : 0u) | (a->has_ui ? VX_STATS_FLAG_UI : 0u) |
                 (a->has_post ? VX_STATS_FLAG_POST : 0u) | (a->has_bloom ? VX_STATS_FLAG_BLOOM : 0u) |
                 (a->still_count > 0u ? VX_STATS_FLAG_STILL : 0u) | (a->dxr_ok ? VX_STATS_FLAG_DXR : 0u) |
                 (a->has_fx ? VX_STATS_FLAG_FX : 0u);
    out->dxr_tier = a->dxr_tier;
    out->last_frame_cpu_ms = (float)a->last_frame_cpu_ms;
    out->last_frame_gpu_ms = 0.0f;
    return true;
}
