// Voxel HDR post chain (gpu/shaders/post.hlsl): fullscreen passes that turn the linear HDR
// RGBA16F scene target into the final graded image on the swapchain _SRGB RTV (the 2D UI is
// drawn on top afterwards, unaffected by bloom/tonemap).
//
// Pass chain (all share one root signature + fullscreen VS):
//   1. bright_ps    hdr_scene (t0) -> half-res bloom target: 4-tap downsample + soft-knee
//                   bright-pass above threshold (p0.x), firefly clamp.
//   2. blur_ps      separable 5-tap gaussian (linear-sampled offsets along p2.xy = dir * texel)
//                   ping-pong at half res (H, V) and again at quarter res (H, V).
//   3. down_ps      half-res bloom -> quarter-res bloom: 4-tap box downsample.
//   4. composite_ps hdr_scene (t0) + half bloom (t1) + quarter bloom (t2) -> swapchain:
//                   add intensity * bloom, exposure, ACES (Narkowicz), contrast around 0.5,
//                   saturation around luma, warmth channel gain (r up / b down), vignette.
//
// Root signature (see create_post_pipeline in vx_gpu.c):
//   b0 root constants: 12 dwords = float4 p0, float4 p1, float4 p2
//     p0 = (bloom_threshold, bloom_intensity, saturation, contrast)
//     p1 = (warmth, vignette, aspect, exposure)
//     p2 = (blur dir x, blur dir y, src texel x, src texel y)
//   t0 / t1 / t2 descriptor tables: 1 SRV each (pixel visibility)
//   s0 static sampler: linear, clamp, pixel visibility
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/post_dxil.inc.

cbuffer PostConstants : register(b0) {
    float4 p0; // threshold, intensity, saturation, contrast
    float4 p1; // warmth, vignette, aspect, exposure
    float4 p2; // blur dir x/y, source texel x/y
};

Texture2D<float4> t_src : register(t0);
Texture2D<float4> t_bloom_half : register(t1);
Texture2D<float4> t_bloom_quarter : register(t2);
SamplerState s_linear : register(s0);

struct PostVSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

PostVSOut post_vs(uint vid : SV_VertexID) {
    float2 uv = float2((float)((vid << 1u) & 2u), (float)(vid & 2u)); // (0,0) (2,0) (0,2)
    PostVSOut o;
    o.uv = uv;
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    return o;
}

float3 aces_narkowicz(float3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// 1. Bright-pass + 4-tap half-res downsample of the HDR scene. Soft-knee threshold keeps a
// gentle transition instead of a hard cutoff; samples are clamped to tame fireflies.
float4 bright_ps(PostVSOut i) : SV_Target {
    float2 d = p2.zw * 0.5;
    float3 c = t_src.SampleLevel(s_linear, i.uv + float2(-d.x, -d.y), 0).rgb
             + t_src.SampleLevel(s_linear, i.uv + float2(d.x, -d.y), 0).rgb
             + t_src.SampleLevel(s_linear, i.uv + float2(-d.x, d.y), 0).rgb
             + t_src.SampleLevel(s_linear, i.uv + float2(d.x, d.y), 0).rgb;
    c = min(c * 0.25, float3(16.0, 16.0, 16.0));
    float br = max(max(c.r, c.g), c.b);
    float thr = max(p0.x, 0.0);
    float knee = max(thr * 0.5, 0.001);
    float soft = clamp(br - thr + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 1e-4);
    float contribution = max(soft, br - thr) / max(br, 1e-4);
    return float4(c * contribution, 1.0);
}

// 2. 4-tap box downsample (half -> quarter bloom, taps at one source texel).
float4 down_ps(PostVSOut i) : SV_Target {
    float2 d = p2.zw;
    float3 c = t_src.SampleLevel(s_linear, i.uv + float2(-d.x, -d.y), 0).rgb
             + t_src.SampleLevel(s_linear, i.uv + float2(d.x, -d.y), 0).rgb
             + t_src.SampleLevel(s_linear, i.uv + float2(-d.x, d.y), 0).rgb
             + t_src.SampleLevel(s_linear, i.uv + float2(d.x, d.y), 0).rgb;
    return float4(c * 0.25, 1.0);
}

// 3. Separable 5-tap gaussian using bilinear taps (linear-sampling gaussian weights).
float4 blur_ps(PostVSOut i) : SV_Target {
    float2 dir = p2.xy;
    float3 c = t_src.SampleLevel(s_linear, i.uv, 0).rgb * 0.2270270270;
    c += t_src.SampleLevel(s_linear, i.uv + dir * 1.3846153846, 0).rgb * 0.3162162162;
    c += t_src.SampleLevel(s_linear, i.uv - dir * 1.3846153846, 0).rgb * 0.3162162162;
    c += t_src.SampleLevel(s_linear, i.uv + dir * 3.2307692308, 0).rgb * 0.0702702703;
    c += t_src.SampleLevel(s_linear, i.uv - dir * 3.2307692308, 0).rgb * 0.0702702703;
    return float4(c, 1.0);
}

// 4. Composite: hdr scene + bloom -> exposure -> ACES -> contrast/saturation/warmth/vignette.
// Output is display-linear 0..1; the _SRGB RTV encodes it.
float4 composite_ps(PostVSOut i) : SV_Target {
    float3 hdr = t_src.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 bh = t_bloom_half.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 bq = t_bloom_quarter.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 bloom = bh * 0.50 + bq * 0.70;
    float3 c = hdr + bloom * max(p0.y, 0.0);

    c = aces_narkowicz(c * max(p1.w, 0.0));

    // Contrast around mid-grey, then saturation around luma, then warmth channel gains.
    c = max((c - 0.5) * p0.w + 0.5, 0.0);
    float luma = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(lerp(float3(luma, luma, luma), c, p0.z), 0.0);
    c.r *= 1.0 + p1.x;
    c.b *= 1.0 - p1.x;

    // Vignette: soft falloff from the center, aspect-corrected so it stays circular-ish.
    float2 q = (i.uv - 0.5) * float2(p1.z, 1.0);
    float r = length(q);
    c *= 1.0 - p1.y * smoothstep(0.22, 1.0, r);

    return float4(saturate(c), 1.0);
}
