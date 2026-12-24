// Voxel path-trace à-trous edge-avoiding wavelet denoiser (gpu/shaders/pt_denoise.hlsl ->
// native/pt_denoise_dxil.inc). Compiled as cs_6_0, dispatched by pt_still_record in vx_gpu.c
// five times over the accumulated radiance buffer with step sizes 1, 2, 4, 8, 16.
//
// Inputs (root SRVs t0..t2) + output (root UAV u0) are RGBA32F StructuredBuffer<float4> of
// W*H texels:
//   g_src    : accumulation (pass 0, scaled by inv_samples) or previous denoise ping-pong buffer
//   g_guide0 : primary hit world geometric normal xyz + hit distance (miss: 0, 1e5)
//   g_guide1 : primary hit linear albedo rgb + coverage (miss: 0, 0)
// Kernel: 5x5 separable à-trous (B3-spline [1,4,6,4,1]/16) with edge-stopping weights:
//   w = spatial * normal * depth * albedo * coverage
//   normal   : exp(-k_normal * (1 - dot(n0, n1)))    (0 when hit vs miss)
//   depth    : exp(-k_depth * |d1 - d0| / min(d0, d1))  (relative depth difference)
//   albedo   : exp(-k_albedo * |a1 - a0|)
//   coverage : 1 - smoothstep(0.15, 0.6, |cov1 - cov0|)   (keeps the transparent matte clean)
// Alpha/coverage passes through untouched (center coverage), only RGB is filtered.
//
// Root signature (pt_denoise_rs in vx_gpu.c): b0 root constants 8 dwords:
//   c0 = (scale, width, height, step_px), c1 = (k_normal, k_depth, k_albedo, unused).

cbuffer DenoiseConsts : register(b0) {
    float4 c0; // x scale (inv_samples on pass 0, else 1), y width, z height, w step px
    float4 c1; // x k_normal, y k_depth, z k_albedo, w unused
};

StructuredBuffer<float4> g_src : register(t0);
StructuredBuffer<float4> g_guide0 : register(t1);
StructuredBuffer<float4> g_guide1 : register(t2);
RWStructuredBuffer<float4> g_dst : register(u0);

static const float ATROUS_KERNEL[5] = { 1.0, 4.0, 6.0, 4.0, 1.0 };

[numthreads(8, 8, 1)]
void pt_denoise_cs(uint3 tid : SV_DispatchThreadID) {
    uint w = (uint)c0.y;
    uint h = (uint)c0.z;
    if (tid.x >= w || tid.y >= h) return;
    int2 px = int2((int)tid.x, (int)tid.y);
    int2 maxpx = int2((int)w - 1, (int)h - 1);
    int step = (int)(c0.w + 0.5);
    float scale = c0.x;
    float kN = c1.x;
    float kD = c1.y;
    float kA = c1.z;

    uint idx = tid.y * w + tid.x;
    float4 center = g_src[idx] * scale;
    float4 g0c = g_guide0[idx];
    float4 g1c = g_guide1[idx];
    float3 n0 = g0c.xyz;
    float d0 = max(g0c.w, 0.001);
    float3 a0 = g1c.rgb;
    float cov0 = g1c.a;
    float n0sq = dot(n0, n0);

    float3 acc = float3(0.0, 0.0, 0.0);
    float wsum = 0.0;
    [unroll] for (int ky = -2; ky <= 2; ky++) {
        [unroll] for (int kx = -2; kx <= 2; kx++) {
            int2 q = clamp(px + int2(kx, ky) * step, int2(0, 0), maxpx);
            uint qi = (uint)q.y * w + (uint)q.x;
            float4 s = g_src[qi] * scale;
            float4 g0 = g_guide0[qi];
            float4 g1 = g_guide1[qi];
            float wgt = ATROUS_KERNEL[ky + 2] * ATROUS_KERNEL[kx + 2];

            // Normal weight (hits only; miss/miss = 1, hit/miss = 0).
            float n1sq = dot(g0.xyz, g0.xyz);
            if (n0sq > 0.25 && n1sq > 0.25) {
                float dn = saturate(dot(n0, g0.xyz) / sqrt(n0sq * n1sq));
                wgt *= exp(-kN * (1.0 - dn));
            } else if ((n0sq > 0.25) != (n1sq > 0.25)) {
                wgt = 0.0;
            }

            // Relative depth weight.
            float d1 = max(g0.w, 0.001);
            float rd = abs(d1 - d0) / max(min(d0, d1), 0.001);
            wgt *= exp(-kD * rd);

            // Albedo difference weight.
            float3 da = g1.rgb - a0;
            wgt *= exp(-kA * sqrt(dot(da, da)));

            // Coverage weight: never filter across the alpha-matte boundary.
            wgt *= 1.0 - smoothstep(0.15, 0.6, abs(g1.a - cov0));

            // Sky / miss pixels (normal 0) carry cloud detail in radiance, not in the guides:
            // filter them only with the small steps (1/2/4 px) so the wide passes do not smear
            // cloud edges; the big steps leave sky radiance untouched.
            if (n0sq <= 0.25 && step > 4 && !(kx == 0 && ky == 0)) wgt = 0.0;

            acc += s.rgb * wgt;
            wsum += wgt;
        }
    }
    float3 rgb = (wsum > 1e-6) ? (acc / wsum) : center.rgb;
    rgb = max(rgb, float3(0.0, 0.0, 0.0));
    g_dst[idx] = float4(rgb, saturate(center.a));
}
