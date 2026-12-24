// Voxel path-trace resolve pass (gpu/shaders/pathtrace_resolve.hlsl -> native/pathtrace_resolve_dxil.inc).
// Fullscreen triangle: reads either the RGBA32F accumulation buffer (summed radiance + coverage
// over pt_samples dispatches; divided by the sample count) or the denoised RGBA32F buffer written
// by pt_denoise.hlsl (already averaged + edge-filtered), and writes linear HDR (RGBA16F) into the
// still's scene target (RTV slot 3). The regular post chain (run_post) then applies bloom, FX,
// exposure/ACES and grading and the still's overlay/readback tail draws UI + logo on top.
//
// Root signature (see create_pt_pipeline in vx_gpu.c):
//   b0 root constants (4 dwords): x = 1 / samples, y = width, z = height, w = denoise flag
//   t0 root SRV: StructuredBuffer<float4> accumulation buffer (W*H)
//   t1 root SRV: StructuredBuffer<float4> denoised buffer (W*H; bound to acc when denoise is off)
//
// cbuffer ResolveConstants : register(b0) } r0 = inv_samples, width, height, denoise.

cbuffer ResolveConstants : register(b0) {
    float4 r0; // inv_samples, width, height, denoise flag
};

StructuredBuffer<float4> g_acc : register(t0);
StructuredBuffer<float4> g_dn : register(t1);

struct ResolveVSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

ResolveVSOut resolve_vs(uint vid : SV_VertexID) {
    float2 uv = float2((float)((vid << 1u) & 2u), (float)(vid & 2u)); // (0,0) (2,0) (0,2)
    ResolveVSOut o;
    o.uv = uv;
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    return o;
}

float4 resolve_ps(ResolveVSOut i) : SV_Target {
    uint w = (uint)r0.y;
    uint h = (uint)r0.z;
    int2 px = clamp(int2(i.pos.xy), int2(0, 0), int2((int)w - 1, (int)h - 1));
    uint idx = (uint)px.y * w + (uint)px.x;
    float4 a = (r0.w > 0.5) ? g_dn[idx] : (g_acc[idx] * r0.x);
    return float4(max(a.rgb, float3(0.0, 0.0, 0.0)), saturate(a.a));
}
