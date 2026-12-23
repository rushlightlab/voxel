// Voxel HDR post chain (gpu/shaders/post.hlsl): fullscreen passes that turn the linear HDR
// RGBA16F scene target into the final graded image on the swapchain _SRGB RTV (the 2D UI is
// drawn on top afterwards, unaffected by bloom/DOF/tonemap/grain).
//
// Pass chain (all share one root signature + fullscreen VS):
//   1. bright_ps    hdr_scene (t0) -> half-res bloom target: 4-tap downsample + soft-knee
//                   bright-pass above threshold (p0.x), firefly clamp.
//   2. blur_ps      separable 5-tap gaussian (linear-sampled offsets along p2.xy = dir * texel)
//                   ping-pong at half res (H, V) and again at quarter res (H, V).
//   3. down_ps      half-res bloom -> quarter-res bloom: 4-tap box downsample.
//   4. composite_ps hdr_scene (t0) + half bloom (t1) + quarter bloom (t2) + scene depth (t3)
//                   -> swapchain:
//                   DOF + tilt-shift scatter blur (depth-reconstructed view distance from the
//                   scene CB b1: inv_view_proj + camera_pos + g_dof/g_tilt), bloom add tinted by
//                   halation (warm red-orange), exposure, ACES (Narkowicz), contrast around 0.5,
//                   lift + gamma, saturation around luma + mono desaturate, warmth + RGB tint,
//                   vignette, animated film grain (stronger in shadows).
//
// Root signature (see create_post_pipeline in vx_gpu.c):
//   b0 root constants: 12 dwords = float4 p0, float4 p1, float4 p2
//     p0 = (bloom_threshold, bloom_intensity, saturation, contrast)
//     p1 = (warmth, vignette, aspect, exposure)
//     p2 = (blur dir x, blur dir y, src texel x, src texel y)
//   b1 root CBV: 512 B SceneConstants (inv_view_proj, camera_pos, g_filters, g_grade_tint, g_dof,
//                g_tilt, g_sky_extra.zw = screen size)
//   t0 / t1 / t2 / t3 descriptor tables: 1 SRV each (pixel visibility) — HDR scene, half bloom,
//     quarter bloom, scene depth (R32_FLOAT view of D32_FLOAT, heap slot 67)
//   s0 static sampler: linear, clamp, pixel visibility
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/post_dxil.inc.

cbuffer PostConstants : register(b0) {
    float4 p0; // threshold, intensity, saturation, contrast
    float4 p1; // warmth, vignette, aspect, exposure
    float4 p2; // blur dir x/y, source texel x/y
};

// Must match VxSceneGpu in gpu/native/vx_internal.h (512 bytes, float4-aligned fields).
cbuffer PostScene : register(b1) {
    column_major float4x4 g_light_view_proj;
    column_major float4x4 g_inv_view_proj;
    float4 g_camera_pos;
    float4 g_sun_dir;
    float4 g_sun_color;
    float4 g_sky_zenith;
    float4 g_sky_horizon;
    float4 g_ground_color;
    float4 g_fog;
    float4 g_params;
    float4 g_post;
    float4 g_post2;
    float4 g_moon;
    float4 g_sky_extra; // x stars, y time_seconds, z screen_w, w screen_h
    float4 g_backdrop_a;
    float4 g_backdrop_b;
    float4 g_mist_color;
    float4 g_mist;
    float4 g_filters; // x mono, y lift, z gamma, w halation
    float4 g_grade_tint;    // rgb = tint multiplier, w = grain
    float4 g_dof;     // x dof_enabled, y dof_focus, z dof_aperture, w dof_max_blur (px @720p)
    float4 g_tilt;    // x tilt_shift, yzw reserved
};

Texture2D<float4> t_src : register(t0);
Texture2D<float4> t_bloom_half : register(t1);
Texture2D<float4> t_bloom_quarter : register(t2);
Texture2D<float> t_depth : register(t3);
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

static const float GOLDEN_ANGLE = 2.39996323;
static const int DOF_TAPS = 12;

// 4. Composite: DOF/tilt-shift -> bloom + halation -> exposure -> ACES -> contrast -> lift/gamma
// -> saturation/mono -> warmth/tint -> vignette -> grain. Output is display-linear 0..1; the
// _SRGB RTV encodes it.
float4 composite_ps(PostVSOut i) : SV_Target {
    float3 hdr = t_src.SampleLevel(s_linear, i.uv, 0).rgb;

    // --- Depth of field + tilt-shift (scatter blur over the linear HDR scene) ---
    float2 screen_sz = max(float2(g_sky_extra.z, g_sky_extra.w), float2(1.0, 1.0));
    float max_blur_px = max(g_dof.w, 0.0) * (screen_sz.y / 720.0);
    float coc = 0.0;
    if (g_dof.x > 0.5 && max_blur_px > 0.0) {
        int2 px = int2(clamp(i.uv * screen_sz, float2(0.0, 0.0), screen_sz - float2(1.0, 1.0)));
        float dz = t_depth.Load(int3(px, 0));
        float2 ndc = float2(i.uv.x * 2.0 - 1.0, 1.0 - i.uv.y * 2.0);
        float4 wph = mul(g_inv_view_proj, float4(ndc, dz, 1.0));
        float3 world = wph.xyz / max(abs(wph.w), 1e-5) * (wph.w < 0.0 ? -1.0 : 1.0);
        float dist = length(world - g_camera_pos.xyz);
        coc = clamp(abs(dist - g_dof.y) * g_dof.z, 0.0, max_blur_px);
    }
    // Tilt-shift: sharp band |uv.y - 0.5| <= 0.18, smooth ramp to max_blur * tilt_shift.
    float edge = smoothstep(0.18, 0.50, abs(i.uv.y - 0.5));
    float tilt_blur = edge * max_blur_px * saturate(g_tilt.x);
    coc = max(coc, tilt_blur);
    if (coc > 0.35) {
        float radius = min(coc, 64.0);
        float2 inv_screen = 1.0 / screen_sz;
        float3 acc = hdr;
        float wsum = 1.0;
        [unroll] for (int k = 1; k <= DOF_TAPS; k++) {
            float fk = (float)k;
            float r = sqrt(fk / (float)DOF_TAPS);
            float ang = fk * GOLDEN_ANGLE;
            float2 off = float2(cos(ang), sin(ang)) * (r * radius) * inv_screen;
            float2 suv = clamp(i.uv + off, float2(0.001, 0.001), float2(0.999, 0.999));
            acc += t_src.SampleLevel(s_linear, suv, 0).rgb;
            wsum += 1.0;
        }
        hdr = acc / wsum;
    }

    // --- Bloom (halation tints the bloom warm red-orange before adding) ---
    float3 bh = t_bloom_half.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 bq = t_bloom_quarter.SampleLevel(s_linear, i.uv, 0).rgb;
    float halation = saturate(g_filters.w);
    float3 bloom_col = lerp(float3(1.0, 1.0, 1.0), float3(1.0, 0.35, 0.12), halation);
    float3 bloom = (bh * 0.50 + bq * 0.70) * bloom_col;
    float3 c = hdr + bloom * max(p0.y, 0.0);

    // --- Exposure + ACES tone mapping ---
    c = aces_narkowicz(c * max(p1.w, 0.0));

    // --- Contrast around mid-grey ---
    c = max((c - 0.5) * p0.w + 0.5, 0.0);

    // --- Shadow lift + gamma power curve ---
    float lift = clamp(g_filters.y, 0.0, 0.5);
    c = c + lift * (1.0 - c);
    float gamma = clamp(g_filters.z, 0.25, 4.0);
    c = pow(max(c, 1e-5), 1.0 / gamma);

    // --- Saturation around luma, then mono desaturation ---
    float luma = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(lerp(float3(luma, luma, luma), c, p0.z), 0.0);
    float mono = saturate(g_filters.x);
    float luma2 = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = lerp(c, float3(luma2, luma2, luma2), mono);

    // --- Warmth channel gains + RGB tint multiplier ---
    c.r *= 1.0 + p1.x;
    c.b *= 1.0 - p1.x;
    c *= g_grade_tint.rgb;

    // --- Vignette: soft falloff from the center, aspect-corrected so it stays circular-ish ---
    float2 q = (i.uv - 0.5) * float2(p1.z, 1.0);
    float r = length(q);
    c *= 1.0 - p1.y * smoothstep(0.22, 1.0, r);

    // --- Film grain: animated hash noise at pixel + time, stronger in shadows ---
    float grain = saturate(g_grade_tint.w);
    if (grain > 0.0001) {
        float2 px = floor(i.uv * screen_sz);
        float t = floor(g_sky_extra.y * 24.0);
        float n = frac(sin(dot(px + float2(t * 17.13, t * 31.71), float2(12.9898, 78.233))) * 43758.5453);
        float lum = dot(c, float3(0.2126, 0.7152, 0.0722));
        float shade = 1.20 - 0.70 * saturate(lum);
        c += (n - 0.5) * 2.0 * grain * 0.16 * shade;
    }

    return float4(saturate(c), 1.0);
}
