// Voxel DXGI/D3D12 backend (gpu/native/vx_gpu.c).
// First-light slice: adapter enumeration, one window + device + flip-model swapchain (triple
// buffered, waitable object, ALLOW_TEARING when supported), per-back-buffer allocators and
// fences, and one offline-compiled DXIL fullscreen-gradient PSO (clear-only fallback).
// No runtime shader compilation, no callbacks into Blood during a frame, no stdout output.
#include "vx_internal.h"
#include "first_light_dxil.inc"

_Static_assert(sizeof(VxAdapterInfo) == 144u, "VxAdapterInfo ABI size");
_Static_assert(offsetof(VxAdapterInfo, name) == 16u, "VxAdapterInfo.name offset");
_Static_assert(sizeof(VxEvent) == 32u, "VxEvent ABI size");
_Static_assert(sizeof(VxStats) == 160u, "VxStats ABI size");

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
    rhd.NumDescriptors = VX_SWAPCHAIN_BUFFERS;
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

    if (!create_rtvs(a)) return false;

    vx_log("adapter \"%s\" (%ux%u): vsync=%d tearing=%d gradient=%d", (const char *)a->adapter_name, a->width,
           a->height, (int)a->vsync, (int)a->tearing_present, (int)a->has_gradient);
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
// Lifecycle
// ---------------------------------------------------------------------------

static void release_app(VxApp *a) {
    vx_win32_destroy_window(a);
    COM_RELEASE(a->cmd);
    for (uint32_t i = 0u; i < VX_SWAPCHAIN_BUFFERS; i++) {
        COM_RELEASE(a->allocs[i]);
        COM_RELEASE(a->sc_bufs[i]);
    }
    COM_RELEASE(a->pso);
    COM_RELEASE(a->root_sig);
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

    vx_win32_show_window(a);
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
    return create_rtvs(a);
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
    a->in_frame = true;
    QueryPerformanceCounter(&a->frame_ts);
    return true;
}

bool vx_frame_draw(uint64_t handle, float time_seconds) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) return false;
    uint32_t bi = a->frame_buffer_index;
    if (bi >= a->buffer_count || !a->sc_bufs[bi]) return false;

    ID3D12GraphicsCommandList *cmd = a->cmd;
    ID3D12Resource *rt = a->sc_bufs[bi];
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(a, bi);

    barrier_transition(cmd, rt, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);

    const float clear[4] = { 0.020f, 0.026f, 0.045f, 1.0f };
    ID3D12GraphicsCommandList_ClearRenderTargetView(cmd, rtv, clear, 0u, NULL);
    ID3D12GraphicsCommandList_OMSetRenderTargets(cmd, 1u, &rtv, FALSE, NULL);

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

    barrier_transition(cmd, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    a->frame_drew = true;
    return true;
}

uint64_t vx_frame_end(uint64_t handle) {
    VxApp *a = app_from_handle(handle);
    if (!a || !a->in_frame || !a->cmd) return 0ull;
    a->in_frame = false;
    uint32_t bi = a->frame_buffer_index;
    if (bi >= a->buffer_count) return 0ull;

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
    out->flags = a->has_gradient ? VX_STATS_FLAG_GRADIENT : 0u;
    out->last_frame_cpu_ms = (float)a->last_frame_cpu_ms;
    out->last_frame_gpu_ms = 0.0f;
    return true;
}
