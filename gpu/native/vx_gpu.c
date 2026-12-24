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
#include "water_dxil.inc"
#include "post_dxil.inc"
#include <math.h>

_Static_assert(sizeof(VxAdapterInfo) == 144u, "VxAdapterInfo ABI size");
_Static_assert(offsetof(VxAdapterInfo, name) == 16u, "VxAdapterInfo.name offset");
_Static_assert(sizeof(VxEvent) == 32u, "VxEvent ABI size");
_Static_assert(sizeof(VxStats) == 160u, "VxStats ABI size");
_Static_assert(sizeof(VxWorldVertex) == 32u, "VxWorldVertex ABI size");
_Static_assert(offsetof(VxWorldVertex, normal) == 12u, "VxWorldVertex.normal offset");
_Static_assert(offsetof(VxWorldVertex, flags) == 15u, "VxWorldVertex.flags offset");
_Static_assert(offsetof(VxWorldVertex, uv) == 16u, "VxWorldVertex.uv offset");
_Static_assert(offsetof(VxWorldVertex, layer) == 24u, "VxWorldVertex.layer offset");
_Static_assert(offsetof(VxWorldVertex, tint) == 28u, "VxWorldVertex.tint offset");
_Static_assert(sizeof(VxSceneParams) == 512u, "VxSceneParams ABI size");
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
_Static_assert(sizeof(VxSceneGpu) == 576u, "VxSceneGpu matches 576-byte cbuffer struct");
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
_Static_assert(sizeof(VxLight) == 32u, "VxLight ABI size");
_Static_assert(VX_MAX_LIGHTS * sizeof(VxLight) == VX_LIGHT_CB_BYTES, "light buffer holds VX_MAX_LIGHTS");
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
_Static_assert(VX_SRV_UI_IMAGE_SLOT + 1u == VX_SRV_GODRAY_SLOT, "god-ray SRV slot follows the still image slot");
_Static_assert(VX_SRV_GODRAY_SLOT + 1u == VX_SRV_LDR_COLOR_SLOT, "LDR SRV slot follows the god-ray slot");
_Static_assert(VX_SRV_LDR_COLOR_SLOT + 1u == VX_SRV_HEAP_CAP, "SRV heap ends with the LDR slot");

static uint32_t overlay_rtv_slot(VxApp *a);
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
static void barrier_transition(ID3D12GraphicsCommandList *cmd, ID3D12Resource *res, D3D12_RESOURCE_STATES before,
                               D3D12_RESOURCE_STATES after);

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
    // s0: albedo trilinear sampler (wrap UV, clamp array slice).
    samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].MipLODBias = 0.0f;
    samplers[0].MaxAnisotropy = 1u;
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
    samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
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

// HDR post chain: root constants b0 (12 dwords: threshold/intensity/sat/contrast, warmth/
// vignette/aspect/exposure, blur dir + source texel), five 1-SRV tables (t0 source, t1 half
// bloom, t2 quarter bloom, t3 scene depth for DOF/particles, t4 god rays), root CBV b1 (scene
// constants for DOF/filters/particles) and one linear clamp sampler s0. Passes that write the
// RGBA16F targets use bright/down/blur/godray PSOs; composite_ps also composites the procedural
// atmosphere particles in linear HDR (after DOF, pre-exposure); the final composite targets the
// swapchain (or still) sRGB RTV.
static bool create_post_pipeline(VxApp *a) {
    D3D12_ROOT_PARAMETER params[7];
    memset(params, 0, sizeof(params));
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0u;
    params[0].Constants.RegisterSpace = 0u;
    params[0].Constants.Num32BitValues = VX_POST_CONST_DWORDS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_DESCRIPTOR_RANGE ranges[5];
    memset(ranges, 0, sizeof(ranges));
    for (uint32_t i = 0u; i < 5u; i++) {
        ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ranges[i].NumDescriptors = 1u;
        ranges[i].BaseShaderRegister = i; // t0 source, t1 half bloom, t2 quarter bloom, t3 depth, t4 god rays
        ranges[i].RegisterSpace = 0u;
        ranges[i].OffsetInDescriptorsFromTableStart = 0u;
        params[1u + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1u + i].DescriptorTable.NumDescriptorRanges = 1u;
        params[1u + i].DescriptorTable.pDescriptorRanges = &ranges[i];
        params[1u + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[6].Descriptor.ShaderRegister = 1u;
    params[6].Descriptor.RegisterSpace = 0u;
    params[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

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
    rsd.NumParameters = 7u;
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
    } passes[6] = {
        { vx_dxil_bright_ps, sizeof(vx_dxil_bright_ps), DXGI_FORMAT_R16G16B16A16_FLOAT, &a->post_bright_pso },
        { vx_dxil_down_ps, sizeof(vx_dxil_down_ps), DXGI_FORMAT_R16G16B16A16_FLOAT, &a->post_down_pso },
        { vx_dxil_blur_ps, sizeof(vx_dxil_blur_ps), DXGI_FORMAT_R16G16B16A16_FLOAT, &a->post_blur_pso },
        { vx_dxil_godray_ps, sizeof(vx_dxil_godray_ps), DXGI_FORMAT_R16G16B16A16_FLOAT, &a->post_godray_pso },
        { vx_dxil_composite_ps, sizeof(vx_dxil_composite_ps), DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, &a->post_composite_pso },
        { vx_dxil_fxaa_ps, sizeof(vx_dxil_fxaa_ps), DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, &a->post_fxaa_pso },
    };
    for (uint32_t i = 0u; i < 6u; i++) {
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

// Sky PSO: SV_VertexID fullscreen triangle, one root CBV (b0 = SceneConstants), depth test and
// write disabled so it fills the cleared HDR scene behind the world.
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
    d.DepthStencilState.DepthEnable = FALSE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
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

// Creates the UI atlas texture (1024x1024 RGBA8 UNORM, initial upload of opaque RGB / transparent
// alpha with texel (0,0) opaque white), its SRV in heap slot VX_SRV_UI_SLOT, the mapped 4 MB
// atlas UPLOAD mirror, the per-back-buffer vertex ring and the shared quad index pattern.
// Requires the upload path and the SRV heap (called from init_gpu after the world pipelines).
static bool create_ui_resources(VxApp *a) {
    if (!a || !a->device || !a->srv_heap) return false;

    a->ui_atlas_upload = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD,
                                                D3D12_RESOURCE_STATE_GENERIC_READ, (uint64_t)VX_UI_ATLAS_BYTES);
    if (!a->ui_atlas_upload) {
        vx_set_error("UI atlas upload buffer allocation failed");
        return false;
    }
    void *mapped = NULL;
    if (FAILED(ID3D12Resource_Map(a->ui_atlas_upload, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("UI atlas upload buffer map failed");
        return false;
    }
    a->ui_atlas_mapped = (uint8_t *)mapped;
    memset(a->ui_atlas_mapped, 0xFF, VX_UI_ATLAS_BYTES);
    for (size_t i = 0u; i < (size_t)VX_UI_ATLAS_DIM * (size_t)VX_UI_ATLAS_DIM; i++) {
        a->ui_atlas_mapped[i * 4u + 3u] = 0u;
    }
    a->ui_atlas_mapped[3] = 0xFFu; // solid-fill texel (0,0): white, opaque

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
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    td.Flags = D3D12_RESOURCE_FLAG_NONE;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &td,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource,
                                                      (void **)&a->ui_atlas);
    if (FAILED(hr) || !a->ui_atlas) {
        vx_set_error("CreateCommittedResource(ui atlas) failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, a->ui_atlas, &srv, srv_cpu_handle(a, VX_SRV_UI_SLOT));

    // Full initial upload (COPY_DEST -> PIXEL_SHADER_RESOURCE for the atlas lifetime).
    if (!upload_begin(a)) return false;
    D3D12_TEXTURE_COPY_LOCATION src;
    memset(&src, 0, sizeof(src));
    src.pResource = a->ui_atlas_upload;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0u;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = VX_UI_ATLAS_DIM;
    src.PlacedFootprint.Footprint.Height = VX_UI_ATLAS_DIM;
    src.PlacedFootprint.Footprint.Depth = 1u;
    src.PlacedFootprint.Footprint.RowPitch = VX_UI_ATLAS_DIM * 4u;
    D3D12_TEXTURE_COPY_LOCATION dst;
    memset(&dst, 0, sizeof(dst));
    dst.pResource = a->ui_atlas;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0u;
    ID3D12GraphicsCommandList_CopyTextureRegion(a->upload_cmd, &dst, 0u, 0u, 0u, &src, NULL);
    barrier_transition(a->upload_cmd, a->ui_atlas, D3D12_RESOURCE_STATE_COPY_DEST,
                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (!upload_end(a)) return false;

    // Per-back-buffer UI vertex ring: VX_MAX_UI_VERTICES * 20 B per swapchain buffer, mapped.
    a->ui_vb = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                      (uint64_t)VX_SWAPCHAIN_BUFFERS * (uint64_t)VX_MAX_UI_VERTICES *
                                          VX_UI_VERTEX_BYTES);
    if (!a->ui_vb) {
        vx_set_error("UI vertex ring allocation failed");
        return false;
    }
    mapped = NULL;
    if (FAILED(ID3D12Resource_Map(a->ui_vb, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("UI vertex ring map failed");
        return false;
    }
    a->ui_vb_mapped = (uint8_t *)mapped;

    // Shared quad index pattern 0,1,2, 0,2,3 repeated up to VX_MAX_UI_VERTICES / 4 quads.
    size_t quad_cap = (size_t)VX_MAX_UI_VERTICES / 4u;
    size_t ib_bytes = quad_cap * 6u * sizeof(uint32_t);
    a->ui_ib = create_buffer_resource(a->device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                      (uint64_t)ib_bytes);
    if (!a->ui_ib) {
        vx_set_error("UI index buffer allocation failed");
        return false;
    }
    mapped = NULL;
    if (FAILED(ID3D12Resource_Map(a->ui_ib, 0u, NULL, &mapped)) || !mapped) {
        vx_set_error("UI index buffer map failed");
        return false;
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
    ID3D12Resource_Unmap(a->ui_ib, 0u, NULL);

    a->text = vx_text_create(a->ui_atlas_mapped);
    if (!a->text) {
        vx_set_error("UI text engine initialization failed");
        return false;
    }
    return true;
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

// Creates one RGBA16F render-target texture (initial PIXEL_SHADER_RESOURCE) for the HDR scene,
// scene copy or bloom chain. Returns NULL on failure.
static ID3D12Resource *create_hdr_texture(VxApp *a, uint32_t w, uint32_t h) {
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
    d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    d.SampleDesc.Count = 1u;
    d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("CreateCommittedResource(HDR %ux%u) failed (0x%08lX)", w, h, (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    return res;
}

static void create_hdr_rtv_srv(VxApp *a, ID3D12Resource *res, uint32_t rtv_slot, uint32_t srv_slot) {
    D3D12_RENDER_TARGET_VIEW_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    ID3D12Device_CreateRenderTargetView(a->device, res, &rd, rtv_handle(a, rtv_slot));
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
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
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL,
                                                      &IID_ID3D12Resource, (void **)&res);
    if (FAILED(hr) || !res) {
        vx_set_error("CreateCommittedResource(LDR %ux%u) failed (0x%08lX)", w, h, (unsigned long)hr);
        COM_RELEASE(res);
        return NULL;
    }
    return res;
}

static void create_ldr_views(VxApp *a, ID3D12Resource *res) {
    D3D12_RENDER_TARGET_VIEW_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    ID3D12Device_CreateRenderTargetView(a->device, res, &rd, rtv_handle(a, VX_RTV_LDR_SLOT));
    D3D12_SHADER_RESOURCE_VIEW_DESC srv;
    memset(&srv, 0, sizeof(srv));
    srv.Format = DXGI_FORMAT_B8G8R8A8_UNORM; // raw sRGB-encoded 0..1 values for perceptual FXAA
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0u;
    srv.Texture2D.MipLevels = 1u;
    srv.Texture2D.PlaneSlice = 0u;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_LDR_COLOR_SLOT));
}

// Creates the fixed RTVs/SRVs for the current scene targets: hdr_scene (RTV 3, SRV 68),
// bloom half A/B (RTV 4/5, SRV 69/70), bloom quarter A/B (RTV 6/7, SRV 71/72), scene_copy
// (SRV 66, no RTV) and ldr_color (RTV 10 + SRV 75). Shared by the live targets and the still
// renderer (and to restore the live descriptors after a still).
static void create_scene_views(VxApp *a) {
    if (!a || !a->device || !a->rtv_heap || !a->srv_heap) return;
    if (a->ldr_color) create_ldr_views(a, a->ldr_color);
    if (a->hdr_scene) create_hdr_rtv_srv(a, a->hdr_scene, VX_RTV_HDR_SLOT, VX_SRV_HDR_SCENE_SLOT);
    if (a->bloom_half[0]) create_hdr_rtv_srv(a, a->bloom_half[0], VX_RTV_BLOOM_HALF_A_SLOT, VX_SRV_BLOOM_HALF_A_SLOT);
    if (a->bloom_half[1]) create_hdr_rtv_srv(a, a->bloom_half[1], VX_RTV_BLOOM_HALF_B_SLOT, VX_SRV_BLOOM_HALF_B_SLOT);
    if (a->bloom_quarter[0])
        create_hdr_rtv_srv(a, a->bloom_quarter[0], VX_RTV_BLOOM_QUARTER_A_SLOT, VX_SRV_BLOOM_QUARTER_A_SLOT);
    if (a->bloom_quarter[1])
        create_hdr_rtv_srv(a, a->bloom_quarter[1], VX_RTV_BLOOM_QUARTER_B_SLOT, VX_SRV_BLOOM_QUARTER_B_SLOT);
    if (a->godray_target)
        create_hdr_rtv_srv(a, a->godray_target, VX_RTV_GODRAY_SLOT, VX_SRV_GODRAY_SLOT);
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
    a->bloom_half[0] = create_hdr_texture(a, a->bloom_half_w, a->bloom_half_h);
    a->bloom_half[1] = create_hdr_texture(a, a->bloom_half_w, a->bloom_half_h);
    a->bloom_quarter[0] = create_hdr_texture(a, a->bloom_quarter_w, a->bloom_quarter_h);
    a->bloom_quarter[1] = create_hdr_texture(a, a->bloom_quarter_w, a->bloom_quarter_h);
    a->godray_target = create_hdr_texture(a, a->bloom_quarter_w, a->bloom_quarter_h);
    if (!a->hdr_scene || !a->scene_copy || !a->ldr_color || !a->bloom_half[0] || !a->bloom_half[1] ||
        !a->bloom_quarter[0] || !a->bloom_quarter[1] || !a->godray_target) {
        COM_RELEASE(a->hdr_scene);
        COM_RELEASE(a->scene_copy);
        COM_RELEASE(a->ldr_color);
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
        (void)IDXGISwapChain2_SetMaximumFrameLatency(sc2, 1u);
        a->frame_waitable = IDXGISwapChain2_GetFrameLatencyWaitableObject(sc2);
        COM_RELEASE(sc2);
    }
    vx_log("frame-latency waitable: %s", a->frame_waitable ? "yes" : "no (no frame pacing)");

    D3D12_DESCRIPTOR_HEAP_DESC rhd;
    memset(&rhd, 0, sizeof(rhd));
    rhd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rhd.NumDescriptors = VX_SWAPCHAIN_BUFFERS + 8u; // back buffers + HDR scene + 4 bloom + still + god-ray + LDR targets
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

    if (create_ui_pipeline(a) && create_ui_resources(a)) {
        a->has_ui = true;
    } else {
        COM_RELEASE(a->ui_pso);
        COM_RELEASE(a->ui_root_sig);
        a->has_ui = false;
        vx_log("UI pipeline unavailable; 2D UI draws are disabled");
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

    vx_log("adapter \"%s\" (%ux%u): vsync=%d tearing=%d gradient=%d world=%d sky=%d shadow=%d ui=%d water=%d post=%d", (const char *)a->adapter_name,
           a->width, a->height, (int)a->vsync, (int)a->tearing_present, (int)a->has_gradient, (int)a->has_world,
           (int)a->has_sky, (int)a->has_shadow, (int)a->has_ui, (int)a->has_water, (int)a->has_post);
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
    uint64_t sig = ++a->fence_next;
    if (SUCCEEDED(ID3D12CommandQueue_Signal(a->queue, a->fence, sig))) {
        wait_fence_value(a, sig);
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

// ---------------------------------------------------------------------------
// Upload path: reset the dedicated upload allocator/list, record copies, execute on the shared
// queue, signal the shared fence and wait for it. Only valid between frames.
// ---------------------------------------------------------------------------

static bool upload_begin(VxApp *a) {
    if (!a || !a->upload_alloc || !a->upload_cmd) {
        vx_set_error("upload path unavailable");
        return false;
    }
    if (a->in_frame) {
        vx_set_error("GPU uploads must happen between frames");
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
    wait_fence_value(a, a->upload_fence_value);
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
    HRESULT hr = ID3D12GraphicsCommandList_Close(a->upload_cmd);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("upload GraphicsCommandList::Close failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    ID3D12CommandList *lists[1] = { (ID3D12CommandList *)a->upload_cmd };
    ID3D12CommandQueue_ExecuteCommandLists(a->queue, 1u, lists);
    uint64_t sig = ++a->fence_next;
    hr = ID3D12CommandQueue_Signal(a->queue, a->fence, sig);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("upload CommandQueue::Signal failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    a->upload_fence_value = sig;
    wait_fence_value(a, sig);
    return true;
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
    ID3D12Resource *r = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(dev, &hp, D3D12_HEAP_FLAG_NONE, &d, initial, NULL,
                                                      &IID_ID3D12Resource, (void **)&r);
    if (FAILED(hr) || !r) return NULL;
    return r;
}

// ---------------------------------------------------------------------------
// Meshes: DEFAULT-heap vertex/index buffers uploaded through UPLOAD staging + fence wait
// ---------------------------------------------------------------------------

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
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        if (!a->meshes[i].alive) {
            slot = i;
            break;
        }
    }
    if (slot >= VX_MAX_MESHES) {
        vx_set_error("vx_mesh_upload: mesh table full (max %u live meshes)", VX_MAX_MESHES);
        return 0u;
    }

    uint64_t vb_bytes = (uint64_t)vertex_count * sizeof(VxWorldVertex);
    uint64_t ib_bytes = (uint64_t)index_count * sizeof(uint32_t);
    uint64_t vb_alloc = align_up_u64(vb_bytes, 256u);
    uint64_t ib_alloc = align_up_u64(ib_bytes, 256u);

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
    ID3D12Resource_Map(vb_up, 0u, NULL, &p);
    if (p) memcpy(p, vertices, (size_t)vb_bytes);
    ID3D12Resource_Unmap(vb_up, 0u, NULL);
    p = NULL;
    ID3D12Resource_Map(ib_up, 0u, NULL, &p);
    if (p) memcpy(p, indices, (size_t)ib_bytes);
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

    VxMesh *m = &a->meshes[slot];
    m->gen = (uint16_t)((m->gen + 1u) & 0xFFFFu);
    if (m->gen == 0u) m->gen = 1u;
    m->vb = vb;
    m->ib = ib;
    m->vertex_count = (uint32_t)vertex_count;
    m->index_count = (uint32_t)index_count;
    m->center[0] = (bmin[0] + bmax[0]) * 0.5f;
    m->center[1] = (bmin[1] + bmax[1]) * 0.5f;
    m->center[2] = (bmin[2] + bmax[2]) * 0.5f;
    m->alive = true;
    return res_id_make(slot, m->gen);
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
    COM_RELEASE(m->vb);
    COM_RELEASE(m->ib);
    m->vertex_count = 0u;
    m->index_count = 0u;
    m->alive = false;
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
    memset(dst_base, 0, (size_t)total);

    // Box-filter each layer's mip chain on the CPU (in stored sRGB-encoded space) and scatter
    // every subresource into the staging layout (256-byte row pitch, 512-byte slice pitch).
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
                    const uint8_t *p00 = cur + ((uint64_t)sy0 * lw + sx0) * 4u;
                    const uint8_t *p10 = cur + ((uint64_t)sy0 * lw + sx1) * 4u;
                    const uint8_t *p01 = cur + ((uint64_t)sy1 * lw + sx0) * 4u;
                    const uint8_t *p11 = cur + ((uint64_t)sy1 * lw + sx1) * 4u;
                    uint8_t *q = nxt + ((uint64_t)dy * nlw + dx) * 4u;
                    for (uint32_t c = 0u; c < 4u; c++) {
                        uint32_t sum = (uint32_t)p00[c] + (uint32_t)p10[c] + (uint32_t)p01[c] + (uint32_t)p11[c];
                        q[c] = (uint8_t)((sum + 2u) / 4u);
                    }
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

    if (!upload_begin(a)) {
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

    bool ok = upload_end(a);
    COM_RELEASE(staging);
    if (!ok) {
        COM_RELEASE(res);
        return 0u;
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
// Lifecycle
// ---------------------------------------------------------------------------

static void release_app(VxApp *a) {
    vx_win32_destroy_window(a);
    COM_RELEASE(a->cmd);
    for (uint32_t i = 0u; i < VX_MAX_MESHES; i++) {
        COM_RELEASE(a->meshes[i].vb);
        COM_RELEASE(a->meshes[i].ib);
        a->meshes[i].alive = false;
    }
    for (uint32_t i = 0u; i < VX_MAX_TEXARRAYS; i++) {
        COM_RELEASE(a->texarrays[i].res);
        a->texarrays[i].alive = false;
    }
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
    COM_RELEASE(a->post_bright_pso);
    COM_RELEASE(a->post_down_pso);
    COM_RELEASE(a->post_blur_pso);
    COM_RELEASE(a->post_godray_pso);
    COM_RELEASE(a->post_composite_pso);
    COM_RELEASE(a->post_fxaa_pso);
    COM_RELEASE(a->post_root_sig);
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
    if (a->ui_atlas_upload && a->ui_atlas_mapped) {
        ID3D12Resource_Unmap(a->ui_atlas_upload, 0u, NULL);
        a->ui_atlas_mapped = NULL;
    }
    COM_RELEASE(a->ui_atlas_upload);
    COM_RELEASE(a->ui_atlas);
    if (a->ui_vb && a->ui_vb_mapped) {
        ID3D12Resource_Unmap(a->ui_vb, 0u, NULL);
        a->ui_vb_mapped = NULL;
    }
    COM_RELEASE(a->ui_vb);
    COM_RELEASE(a->ui_ib);
    COM_RELEASE(a->ui_pso);
    COM_RELEASE(a->ui_root_sig);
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
    VxApp **slot = app_slot(a);
    if (slot) *slot = NULL;

    bool removed = a->device_removed || (a->device && ID3D12Device_GetDeviceRemovedReason(a->device) != S_OK);
    if (!removed) wait_gpu_idle(a);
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
    if (a->shadow_map && !a->shadow_in_psr) {
        barrier_transition(a->cmd, a->shadow_map, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        a->shadow_in_psr = true;
    }
    a->frame_shadow_valid = true;
}

static void set_full_viewport(VxApp *a) {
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
    ID3D12GraphicsCommandList_RSSetViewports(a->cmd, 1u, &vp);
    ID3D12GraphicsCommandList_RSSetScissorRects(a->cmd, 1u, &sc);
}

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
    ID3D12GraphicsCommandList *cmd = a->cmd;
    barrier_transition(cmd, a->hdr_scene, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    barrier_transition(cmd, a->scene_copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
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
    barrier_transition(cmd, a->hdr_scene, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    barrier_transition(cmd, a->scene_copy, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    barrier_transition(cmd, a->scene_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                       D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, VX_RTV_HDR_SLOT);
    D3D12_CPU_DESCRIPTOR_HANDLE ro = dsv_ro_handle(a);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, &ro);
    a->scene_copied = true;
    return true;
}

static void post_draw_fullscreen(VxApp *a, ID3D12PipelineState *pso, uint32_t rtv_slot, ID3D12Resource *target,
                                 const float p2[4], uint32_t t0_slot, uint32_t t1_slot, uint32_t t2_slot,
                                 uint32_t t3_slot, uint32_t t4_slot) {
    ID3D12GraphicsCommandList *cmd = a->cmd;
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
    ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 6u, a->scene_cb_va);
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
    if (target) {
        barrier_transition(cmd, target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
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

    // 1. Bright-pass + half-res downsample of the HDR scene.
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
    float p_ray[4] = { a->scene_godray[0], a->scene_godray[1], a->scene_godray[2], a->scene_godray[3] };
    post_draw_fullscreen(a, a->post_godray_pso, VX_RTV_GODRAY_SLOT, a->godray_target, p_ray,
                         VX_SRV_BLOOM_QUARTER_A_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
    // 7. Composite: HDR (DOF/tilt-shift) + bloom (halation) + god rays -> exposure -> ACES ->
    //    grade -> vignette -> grain. With FXAA on, composite writes the LDR intermediate (sRGB
    //    RTV 10) and fxaa_ps (t0 = SRV 75, raw sRGB bytes) resolves edges onto the swapchain
    //    (or still) sRGB RTV; with FXAA off composite writes that sRGB RTV directly.
    float p_comp[4] = { 0.0f, 0.0f, inv_w, inv_h };
    bool use_fxaa = a->scene_fxaa && a->ldr_color && a->post_fxaa_pso;
    if (use_fxaa) {
        post_draw_fullscreen(a, a->post_composite_pso, VX_RTV_LDR_SLOT, a->ldr_color, p_comp,
                             VX_SRV_HDR_SCENE_SLOT, VX_SRV_BLOOM_HALF_A_SLOT, VX_SRV_BLOOM_QUARTER_A_SLOT,
                             VX_SRV_SCENE_DEPTH_SLOT, VX_SRV_GODRAY_SLOT);
        float p_fxaa[4] = { inv_w, inv_h, 0.0f, 0.0f };
        post_draw_fullscreen(a, a->post_fxaa_pso, overlay_rtv_slot(a), NULL, p_fxaa,
                             VX_SRV_LDR_COLOR_SLOT, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX);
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
    bool had_copy = a->scene_copied;
    a->scene_pass_started = false;
    a->scene_copied = false;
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
    a->shadow_active = true;
    return true;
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
    vb.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->vb);
    vb.SizeInBytes = (UINT)((uint64_t)m->vertex_count * sizeof(VxWorldVertex));
    vb.StrideInBytes = (UINT)sizeof(VxWorldVertex);
    ID3D12GraphicsCommandList_IASetVertexBuffers(cmd, 0u, 1u, &vb);
    D3D12_INDEX_BUFFER_VIEW ib;
    ib.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->ib);
    ib.SizeInBytes = (UINT)((uint64_t)m->index_count * sizeof(uint32_t));
    ib.Format = DXGI_FORMAT_R32_UINT;
    ID3D12GraphicsCommandList_IASetIndexBuffer(cmd, &ib);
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
    if (a->shadow_map && !a->shadow_in_psr) {
        barrier_transition(a->cmd, a->shadow_map, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        a->shadow_in_psr = true;
    }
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

    // Pack the per-frame SceneConstants into this back buffer's 768-byte CB slot (576-byte
    // struct, zero-padded). frame_begin already waited on this slot's fence.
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
    if (!a->frame_shadow_valid || !a->has_shadow || !a->shadow_map) shadow_strength = 0.0f;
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
    memset(scene_slot, 0, VX_SCENE_CB_BYTES);
    memcpy(scene_slot, &g, sizeof(g));
    D3D12_GPU_VIRTUAL_ADDRESS cb_va =
        ID3D12Resource_GetGPUVirtualAddress(a->scene_cb) + (uint64_t)bi * VX_SCENE_CB_BYTES;

    // Pack the active local lights into this back buffer's light CB slot (zero-pad the rest).
    uint8_t *lights_slot = a->lights_cb_mapped + (size_t)bi * VX_LIGHT_CB_BYTES;
    memset(lights_slot, 0, VX_LIGHT_CB_BYTES);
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
    a->scene_tex_slot = t->srv_slot;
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

    ID3D12GraphicsCommandList *cmd = a->cmd;

    // 1. Sky: fullscreen triangle first (depth test/write off), behind the world.
    if (a->sky_pso && a->sky_root_sig) {
        ID3D12GraphicsCommandList_SetPipelineState(cmd, a->sky_pso);
        ID3D12GraphicsCommandList_SetGraphicsRootSignature(cmd, a->sky_root_sig);
        ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cmd, 0u, cb_va);
        ID3D12GraphicsCommandList_IASetPrimitiveTopology(cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D12GraphicsCommandList_DrawInstanced(cmd, 3u, 1u, 0u, 0u);
    }

    // 2. World: camera root constants, scene CBV, albedo + shadow SRV tables.
    bind_world_state(a, a->world_pso, a->world_root_sig, false);
    a->scene_active = true;
    a->frame_drew = true;
    return true;
}

static bool draw_world_mesh(VxApp *a, VxMesh *m, const float *model16, bool blend) {
    ID3D12GraphicsCommandList *cmd = a->cmd;
    if (blend) {
        bool use_water = a->has_water && a->water_pso && a->water_root_sig && a->hdr_scene &&
                         a->scene_copy && a->scene_depth;
        if (use_water) {
            if (!ensure_scene_copy(a)) return false;
            bind_world_state(a, a->water_pso, a->water_root_sig, true);
        } else {
            ID3D12PipelineState *pso = a->world_blend_pso ? a->world_blend_pso : a->world_pso;
            bind_world_state(a, pso, a->world_root_sig, false);
        }
    } else {
        bind_world_state(a, a->world_pso, a->world_root_sig, false);
    }
    float draw[VX_WORLD_MODEL_DWORDS];
    memcpy(draw, model16, 16u * sizeof(float));
    draw[16] = 1.0f; // tint RGBA (multiplied with the vertex tint)
    draw[17] = 1.0f;
    draw[18] = 1.0f;
    draw[19] = 1.0f;
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(cmd, 1u, VX_WORLD_MODEL_DWORDS, draw, 0u);

    D3D12_VERTEX_BUFFER_VIEW vb;
    vb.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->vb);
    vb.SizeInBytes = (UINT)((uint64_t)m->vertex_count * sizeof(VxWorldVertex));
    vb.StrideInBytes = (UINT)sizeof(VxWorldVertex);
    ID3D12GraphicsCommandList_IASetVertexBuffers(cmd, 0u, 1u, &vb);
    D3D12_INDEX_BUFFER_VIEW ib;
    ib.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(m->ib);
    ib.SizeInBytes = (UINT)((uint64_t)m->index_count * sizeof(uint32_t));
    ib.Format = DXGI_FORMAT_R32_UINT;
    ID3D12GraphicsCommandList_IASetIndexBuffer(cmd, &ib);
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

    HRESULT hr = ID3D12GraphicsCommandList_Close(a->cmd);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr);
        else vx_set_error("GraphicsCommandList::Close failed (0x%08lX)", (unsigned long)hr);
        return 0ull;
    }

    ID3D12CommandList *lists[1] = { (ID3D12CommandList *)a->cmd };
    ID3D12CommandQueue_ExecuteCommandLists(a->queue, 1u, lists);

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

// Copies glyph rows rasterized since the last UI draw into the atlas texture (full-width rows).
static void ui_upload_dirty_atlas(VxApp *a) {
    if (!a || !a->cmd) return;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    uint32_t dy0 = 0u;
    uint32_t dy1 = 0u;
    if (a->text && vx_text_take_dirty(a->text, &dy0, &dy1) && dy1 > dy0 && a->ui_atlas && a->ui_atlas_upload) {
        barrier_transition(cmd, a->ui_atlas, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION src;
        memset(&src, 0, sizeof(src));
        src.pResource = a->ui_atlas_upload;
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = 0u;
        src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        src.PlacedFootprint.Footprint.Width = VX_UI_ATLAS_DIM;
        src.PlacedFootprint.Footprint.Height = VX_UI_ATLAS_DIM;
        src.PlacedFootprint.Footprint.Depth = 1u;
        src.PlacedFootprint.Footprint.RowPitch = VX_UI_ATLAS_DIM * 4u;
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

// Copies one UI vertex batch into `ring_slot` of the mapped vertex ring and draws it with the
// UI PSO on the currently bound overlay RTV (viewport = a->width x a->height, so still renders
// use the still size), sampling SRV heap slot `srv_slot`: VX_SRV_UI_SLOT = the glyph/fill atlas,
// VX_SRV_UI_IMAGE_SLOT = a still's logo image (full 0..1 UV, sRGB texture).
static bool ui_draw_batch(VxApp *a, uint32_t ring_slot, const VxUiVertex *verts, size_t vertex_count,
                          uint32_t srv_slot) {
    if (!a || !a->cmd || !a->ui_pso || !a->ui_root_sig || !a->ui_vb || !a->ui_ib || !a->ui_vb_mapped) return false;
    if (!verts || vertex_count == 0u || (vertex_count % 4u) != 0u || vertex_count > VX_MAX_UI_VERTICES) return false;
    if (ring_slot >= VX_SWAPCHAIN_BUFFERS) ring_slot = 0u;
    ID3D12GraphicsCommandList *cmd = a->cmd;
    size_t slot_bytes = (size_t)VX_MAX_UI_VERTICES * sizeof(VxUiVertex);
    size_t bytes = vertex_count * sizeof(VxUiVertex);
    memcpy(a->ui_vb_mapped + (size_t)ring_slot * slot_bytes, verts, bytes);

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
    vb.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(a->ui_vb) + (uint64_t)ring_slot * (uint64_t)slot_bytes;
    vb.SizeInBytes = (UINT)bytes;
    vb.StrideInBytes = (UINT)sizeof(VxUiVertex);
    ID3D12GraphicsCommandList_IASetVertexBuffers(cmd, 0u, 1u, &vb);
    D3D12_INDEX_BUFFER_VIEW ib;
    ib.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(a->ui_ib);
    ib.SizeInBytes = (UINT)(((uint64_t)vertex_count / 4u) * 6u * sizeof(uint32_t));
    ib.Format = DXGI_FORMAT_R32_UINT;
    ID3D12GraphicsCommandList_IASetIndexBuffer(cmd, &ib);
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
    ID3D12Resource *res = NULL;
    HRESULT hr = ID3D12Device_CreateCommittedResource(a->device, &hp, D3D12_HEAP_FLAG_NONE, &d,
                                                      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL,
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
// VX_SRV_UI_IMAGE_SLOT. Returns NULL on failure (error set).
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
    ID3D12Device_CreateShaderResourceView(a->device, res, &srv, srv_cpu_handle(a, VX_SRV_UI_IMAGE_SLOT));
    return res;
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

    wait_gpu_idle(a);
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
    ID3D12Resource *s_bh[2] = { NULL, NULL };
    ID3D12Resource *s_bq[2] = { NULL, NULL };
    ID3D12Resource *s_god = NULL;
    ID3D12Resource *s_target = NULL;
    ID3D12Resource *s_readback = NULL;
    ID3D12Resource *s_logo_tex = NULL;
    ID3D12Resource *s_logo_up = NULL;
    bool ok = true;

    s_depth = create_depth_texture(a, width, height);
    s_hdr = create_hdr_texture(a, width, height);
    s_copy = create_hdr_texture(a, width, height);
    s_ldr = create_ldr_texture(a, width, height);
    s_bh[0] = create_hdr_texture(a, hw, hh);
    s_bh[1] = create_hdr_texture(a, hw, hh);
    s_bq[0] = create_hdr_texture(a, qw, qh);
    s_bq[1] = create_hdr_texture(a, qw, qh);
    s_god = create_hdr_texture(a, qw, qh);
    s_target = create_still_target(a, width, height);
    s_readback = create_buffer_resource(a->device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST,
                                        (uint64_t)row_pitch * (uint64_t)height);
    if (!s_depth || !s_hdr || !s_copy || !s_ldr || !s_bh[0] || !s_bh[1] || !s_bq[0] || !s_bq[1] || !s_god ||
        !s_target || !s_readback) {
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
        create_depth_views(a, s_depth);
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

            // 1. Shadow pass: opaque + cutout casters only (translucent excluded, like the app).
            if (ok && a->has_shadow && a->shadow_pso && a->shadow_root_sig && opaque_count > 0u) {
                if (!vx_shadow_begin(handle, params->light_view_proj)) ok = false;
                for (size_t i = 0u; ok && i < opaque_count; i++) {
                    if (!vx_shadow_draw_mesh(handle, opaque[i].mesh_id, opaque[i].model)) ok = false;
                }
                if (ok && !vx_shadow_end(handle)) ok = false;
            }
            // 2. HDR scene: sky + opaque meshes.
            if (ok && !vx_scene_begin(handle, tex_id, params)) ok = false;
            for (size_t i = 0u; ok && i < opaque_count; i++) {
                if (!vx_draw_mesh(handle, opaque[i].mesh_id, opaque[i].model)) ok = false;
            }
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
            // 4. Post chain -> temporary sRGB target (overlay pass left open on it).
            if (ok && !vx_scene_end(handle)) ok = false;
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
                    !ui_draw_batch(a, 1u, image_quads, image_quad_count, VX_SRV_UI_IMAGE_SLOT)) {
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
                uint64_t sig = ++a->fence_next;
                HRESULT hr2 = ID3D12CommandQueue_Signal(a->queue, a->fence, sig);
                if (FAILED(hr2)) {
                    if (hr2 == DXGI_ERROR_DEVICE_REMOVED || hr2 == DXGI_ERROR_DEVICE_RESET) mark_device_removed(a, hr2);
                    else vx_set_error("vx_still_render: command queue signal failed (0x%08lX)", (unsigned long)hr2);
                    ok = false;
                } else {
                    a->fence_values[0] = sig;
                    wait_fence_value(a, sig);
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
    a->still_active = false;
    a->still_target = NULL;
    a->width = save_w;
    a->height = save_h;
    a->hdr_scene = save_hdr;
    a->scene_copy = save_copy;
    a->ldr_color = save_ldr;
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

    COM_RELEASE(s_depth);
    COM_RELEASE(s_hdr);
    COM_RELEASE(s_copy);
    COM_RELEASE(s_ldr);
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
    vx_log("still: %ux%u, %zu opaque, %zu translucent, %zu overlay verts, %zu image verts -> %zu bytes in %.2f ms",
           width, height, opaque_count, translucent_count, overlay_count, image_quad_count, need, ms);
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
                 (a->still_count > 0u ? VX_STATS_FLAG_STILL : 0u);
    out->last_frame_cpu_ms = (float)a->last_frame_cpu_ms;
    out->last_frame_gpu_ms = 0.0f;
    return true;
}
