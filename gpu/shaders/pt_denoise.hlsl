// Voxel path-trace à-trous edge-avoiding wavelet denoiser (gpu/shaders/pt_denoise.hlsl ->
// native/pt_denoise_dxil.inc). Compiled as cs_6_0, dispatched by pt_still_record in vx_gpu.c
// five times over the accumulated radiance buffer with step sizes 1, 2, 4, 8, 16.
//
// Inputs (root SRVs t0..t2) + output (root UAV u0) are RGBA32F StructuredBuffer<float4> of
// W*H texels:
//   g_src    : accumulation (pass 0, scaled by inv_samples) or previous denoise ping-pong buffer
//   g_guide0 : primary hit world geometric normal xyz + hit distance (miss: 0, 1e5)
//   g_guide1 : primary hit linear albedo rgb + coverage (miss: cloud-alpha feature, 0)
// Kernel: 5x5 separable à-trous (B3-spline [1,4,6,4,1]/16) with edge-stopping weights:
//   w = spatial * normal * depth * albedo * luma * coverage
//   normal   : exp(-k_normal * (1 - dot(n0, n1)))    (0 when hit vs miss)
//   depth    : exp(-k_depth * |d1 - d0| / min(d0, d1))  (relative depth difference)
//   albedo   : exp(-k_albedo * |a1 - a0|)
//   luma     : exp(-k_luma * |L1 - L0| / (max(L0, L1) + eps))  (relative luminance edge stop;
//              protects bright emissives/lights/cloud edges from bleeding into darker pixels)
//   coverage : 1 - smoothstep(0.15, 0.6, |cov1 - cov0|)   (keeps the transparent matte clean)
// Albedo demodulation/remodulation: hit pixels (coverage 1, normal guide present) are filtered
// in irradiance space (radiance / max(albedo, 0.05)), then multiplied back by the center albedo.
// Sky/miss pixels (coverage 0) skip demodulation and keep their raw radiance. Alpha/coverage
// passes through untouched (center coverage), only RGB is filtered.
//
// Root signature (pt_denoise_rs in vx_gpu.c): b0 root constants 8 dwords:
//   c0 = (scale, width, height, step_px), c1 = (k_normal, k_depth, k_albedo, k_luma).

cbuffer DenoiseConsts : register(b0) {
    float4 c0; // x scale (inv_samples on pass 0, else 1), y width, z height, w step px
    float4 c1; // x k_normal, y k_depth, z k_albedo, w k_luma
};

StructuredBuffer<float4> g_src : register(t0);
StructuredBuffer<float4> g_guide0 : register(t1);
StructuredBuffer<float4> g_guide1 : register(t2);
RWStructuredBuffer<float4> g_dst : register(u0);

static const float ATROUS_KERNEL[5] = { 1.0, 4.0, 6.0, 4.0, 1.0 };
static const float3 DN_LUMA = float3(0.2126, 0.7152, 0.0722);
static const float DN_ALBEDO_MIN = 0.05;
static const float DN_LUMA_EPS = 0.05;

float dn_luma(float3 c) { return dot(c, DN_LUMA); }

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
    float kL = c1.w;

    uint idx = tid.y * w + tid.x;
    float4 center = g_src[idx] * scale;
    float4 g0c = g_guide0[idx];
    float4 g1c = g_guide1[idx];
    float3 n0 = g0c.xyz;
    float d0 = max(g0c.w, 0.001);
    float3 a0 = g1c.rgb;
    float cov0 = g1c.a;
    float n0sq = dot(n0, n0);
    bool dem0 = (cov0 > 0.5 && n0sq > 0.25);
    float3 inv_alb0 = rcp(max(a0, float3(DN_ALBEDO_MIN, DN_ALBEDO_MIN, DN_ALBEDO_MIN)));
    float3 center_dem = dem0 ? (center.rgb * inv_alb0) : center.rgb;
    float l0 = dn_luma(center.rgb);
    // Sky/miss pixels on the wide passes (step > 4) keep their raw radiance untouched (the loop
    // below zeroes every non-centre weight for them), so copy straight through and skip 25 taps.
    if (n0sq <= 0.25 && step > 4) {
        g_dst[idx] = float4(max(center.rgb, float3(0.0, 0.0, 0.0)), saturate(center.a));
        return;
    }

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

            // Luminance edge-stopping weight (symmetric relative difference).
            float l1 = dn_luma(s.rgb);
            float dl = abs(l1 - l0) / (max(l0, l1) + DN_LUMA_EPS);
            wgt *= exp(-kL * dl);

            // Coverage weight: never filter across the alpha-matte boundary.
            wgt *= 1.0 - smoothstep(0.15, 0.6, abs(g1.a - cov0));

            // Sky / miss pixels (normal 0) carry cloud detail in radiance, not in the guides:
            // filter them only with the small steps (1/2/4 px) so the wide passes do not smear
            // cloud edges; the big steps leave sky radiance untouched.
            if (n0sq <= 0.25 && step > 4 && !(kx == 0 && ky == 0)) wgt = 0.0;

            // Albedo demodulation for hit pixels; sky/miss neighbours stay in radiance space.
            bool dem1 = (g1.a > 0.5 && n1sq > 0.25);
            float3 s_rgb = s.rgb;
            if (dem1) {
                float3 inv_alb1 = rcp(max(g1.rgb, float3(DN_ALBEDO_MIN, DN_ALBEDO_MIN, DN_ALBEDO_MIN)));
                s_rgb = s.rgb * inv_alb1;
            }
            acc += s_rgb * wgt;
            wsum += wgt;
        }
    }
    float3 rgb = (wsum > 1e-6) ? (acc / wsum) : center_dem;
    if (dem0) rgb *= max(a0, float3(DN_ALBEDO_MIN, DN_ALBEDO_MIN, DN_ALBEDO_MIN));
    rgb = max(rgb, float3(0.0, 0.0, 0.0));
    g_dst[idx] = float4(rgb, saturate(center.a));
}
