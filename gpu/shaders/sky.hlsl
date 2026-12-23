// Voxel sky shader (gpu/shaders/sky.hlsl): fullscreen triangle drawn first in the HDR scene
// pass (depth test/write off, so it sits behind the world). Vertical horizon -> zenith gradient
// with a warm sun-side tint, soft sun halo + disc, a below-horizon blend into the fog color so
// distant terrain edges melt into the haze, a pale moon + glow opposite the sun, a stronger
// multi-tier hash starfield at night, and a procedural FBM cloud deck projected onto a virtual
// plane at altitude (wind drift driven by time_seconds * cloud_speed, coverage from
// cloud_cover, lit by the sun + sky ambient).
//
// Outputs LINEAR HDR; exposure, bloom, ACES tone mapping and grading run in post.hlsl.
//
// Root signature (see create_sky_pipeline in vx_gpu.c):
//   b0 root CBV: 512 B SceneConstants (same layout as world.hlsl's WorldScene; g_inv_view_proj
//                + g_camera_pos reconstruct rays, g_sky_extra.y = time_seconds, g_moon = moon,
//                g_post2.zw = cloud cover/speed).
// No samplers, no descriptors, no vertex/index buffers (SV_VertexID fullscreen triangle).
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/sky_dxil.inc.

cbuffer SkyScene : register(b0) {
    column_major float4x4 g_light_view_proj;
    column_major float4x4 g_inv_view_proj;
    float4 g_camera_pos;
    float4 g_sun_dir;
    float4 g_sun_color;
    float4 g_sky_zenith;
    float4 g_sky_horizon;
    float4 g_ground_color;
    float4 g_fog;       // rgb = fog color, w = fog start
    float4 g_params;    // x exposure, y ambient_strength, z shadow_strength, w fog end
    float4 g_post;      // x bloom_threshold, y bloom_intensity, z saturation, w contrast
    float4 g_post2;     // x warmth, y vignette, z cloud_cover, w cloud_speed
    float4 g_moon;      // xyz = unit vector toward the moon, w = moon_intensity
    float4 g_sky_extra; // x stars, y time_seconds, z screen_w, w screen_h
    float4 g_backdrop_a;  // rgb = backdrop colour A (linear HDR; Solid fill / Gradient top)
    float4 g_backdrop_b;  // rgb = backdrop colour B (linear HDR; Gradient bottom)
    float4 g_mist_color;  // rgb = mist band colour, w = mist density
    float4 g_mist;        // x = mist base Y, y = mist falloff, z = backdrop kind, w = reserved
    float4 g_filters;     // x mono, y lift, z gamma, w halation
    float4 g_grade_tint;        // rgb = camera filter tint multiplier, w = grain
    float4 g_dof;         // x dof_enabled, y dof_focus, z dof_aperture, w dof_max_blur
    float4 g_tilt;        // x tilt_shift, yzw reserved
    float4 g_extra;       // x emissive_gain, y leaf_translucency, z godray_intensity, w godray_decay
    float4 g_light_info;  // x active light count (0..64)
    float4 g_reserved[8];
};

struct SkyVSOut {
    float4 pos : SV_Position;
    float2 ndc : TEXCOORD0;
};

SkyVSOut sky_vs(uint vid : SV_VertexID) {
    float2 uv = float2((float)((vid << 1u) & 2u), (float)(vid & 2u)); // (0,0) (2,0) (0,2)
    SkyVSOut o;
    o.ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    o.pos = float4(o.ndc, 1.0, 1.0);
    return o;
}

float hash31(float3 p) {
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float hash21(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float value_noise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

// 4-octave value-noise fbm, normalized to 0..1.
float fbm_clouds(float2 p) {
    float sum = 0.0;
    float amp = 0.5;
    [unroll] for (int i = 0; i < 4; i++) {
        sum += amp * value_noise(p);
        p = p * 2.03 + float2(17.3, 9.1);
        amp *= 0.5;
    }
    return sum / 0.9375;
}

float4 sky_ps(SkyVSOut i) : SV_Target {
    // Reconstruct the world-space view ray: far-plane clip corner -> world -> minus eye.
    float4 far_pt = mul(g_inv_view_proj, float4(i.ndc, 1.0, 1.0));
    float3 dir = normalize(far_pt.xyz / far_pt.w - g_camera_pos.xyz);

    // Backdrop override (studio / solid / gradient): skip atmosphere, sun, moon, stars, clouds.
    //   0 = Sky (procedural atmosphere below), 1 = StudioWhite, 2 = Solid, 3 = Gradient.
    uint backdrop_kind = (uint)(g_mist.z + 0.5);
    if (backdrop_kind != 0u) {
        float3 back = g_backdrop_a.rgb;
        if (backdrop_kind == 1u) {
            back = float3(2.05, 2.05, 2.10); // bright neutral studio white (linear HDR)
        } else if (backdrop_kind == 3u) {
            // Gradient: mix colour B (bottom, dir.y = -1) -> colour A (top, dir.y = +1).
            float gy = saturate(dir.y * 0.5 + 0.5);
            gy = gy * gy * (3.0 - 2.0 * gy);
            back = lerp(g_backdrop_b.rgb, g_backdrop_a.rgb, gy);
        }
        return float4(back, 1.0);
    }

    float3 sun_dir = normalize(g_sun_dir.xyz);
    float3 sun_col = g_sun_color.rgb;
    float3 zenith = g_sky_zenith.rgb;
    float3 horizon = g_sky_horizon.rgb;
    float time_s = g_sky_extra.y;

    float up = dir.y;
    // Vertical gradient: horizon -> zenith, compressed so the warm band hugs the horizon and
    // the blue shows up within the first ~15 degrees of elevation.
    float t = pow(saturate(up), 0.32);
    float3 col = lerp(horizon, zenith, t);

    // Below the horizon: ease into the warm haze / fog color that world fog also uses (slow
    // transition so the visible below-horizon band still carries the gradient).
    float below = saturate(-up * 1.8);
    below = below * below * (3.0 - 2.0 * below);
    col = lerp(col, g_fog.rgb, below);

    // Sun-side warm scatter along the horizon band (azimuth only, all elevations).
    float sun_cos = saturate(dot(dir, sun_dir));
    float2 dh = normalize(dir.xz + float2(1e-5, 0.0));
    float2 sh = normalize(sun_dir.xz + float2(1e-5, 0.0));
    float az = saturate(dot(dh, sh));
    float horizon_band = pow(1.0 - saturate(abs(up)), 3.0);
    float3 sun_tint = sun_col / max(max(sun_col.r, sun_col.g), max(sun_col.b, 1e-4));
    col += sun_tint * (pow(az, 3.0) * horizon_band * 0.42);

    // Broad sun halo + tight bright core near the sun direction.
    float halo = pow(sun_cos, 12.0) * 0.10 + pow(sun_cos, 90.0) * 0.45;
    col += sun_col * halo;

    // Soft sun disc (~1.4 degrees across).
    float disc = smoothstep(0.99975, 0.99993, sun_cos);
    col += sun_col * disc * 6.0;

    // Moon: pale blue-white disc + broad glow opposite the sun (only when moon_intensity > 0
    // and above the horizon). Drawn before clouds so the cloud deck occludes it.
    float moon_intensity = saturate(g_moon.w);
    if (moon_intensity > 0.001) {
        float3 moon_dir = normalize(g_moon.xyz);
        float mcos = saturate(dot(dir, moon_dir));
        float moon_vis = smoothstep(-0.015, 0.05, up);
        float mdisc = smoothstep(0.99958, 0.99986, mcos);
        // Subtle maria shading inside the disc so the moon reads as a sphere, not a flat dot.
        float3 mq = floor(dir * 420.0);
        float maria = 0.80 + 0.20 * hash31(mq + 3.0);
        float mglow = pow(mcos, 120.0) * 0.20 + pow(mcos, 22.0) * 0.025;
        col += float3(0.80, 0.87, 1.0) * (mdisc * 2.5 * maria + mglow) * moon_intensity * moon_vis;
    }

    // Starfield: two brightness tiers of hashed cells with a round sub-cell falloff (so stars read
    // as small points, not squares), gentle twinkle, gated by the sun's elevation (night) and
    // scaled by the `stars` strength param; hidden below the horizon.
    float night = smoothstep(0.06, -0.12, sun_dir.y);
    float stars_k = saturate(g_sky_extra.x);
    if (night * stars_k > 0.001) {
        float above = saturate(up * 5.0);
        float3 q1 = dir * 300.0;
        float3 i1 = floor(q1);
        float3 f1 = frac(q1) - 0.5;
        float h1 = hash31(i1);
        float spot1 = smoothstep(0.50, 0.06, length(f1));
        float star1 = step(0.9875, h1) * (0.35 + 0.65 * hash31(i1 + 17.0)) * spot1;
        float3 q2 = dir * 125.0;
        float3 i2 = floor(q2);
        float3 f2 = frac(q2) - 0.5;
        float h2 = hash31(i2 + 5.0);
        float spot2 = smoothstep(0.46, 0.05, length(f2));
        float star2 = step(0.9915, h2) * (1.1 + 0.9 * hash31(i2 + 29.0)) * spot2;
        float tw1 = 0.78 + 0.22 * sin(time_s * 1.7 + h1 * 61.0);
        float tw2 = 0.82 + 0.18 * sin(time_s * 1.1 + h2 * 43.0);
        float3 star_col = lerp(float3(0.72, 0.82, 1.0), float3(1.0, 0.92, 0.82), hash31(i1 + 41.0));
        col += star_col * (star1 * tw1 * 0.80 + star2 * tw2 * 1.55) * night * stars_k * above;
    }

    // Procedural cloud deck: project the view ray onto a virtual plane above the camera and
    // sample 4-octave fbm; coverage opens the threshold, wind drifts the pattern with time.
    float cover = saturate(g_post2.z);
    if (cover > 0.002 && up > 0.0) {
        float horizon_fade = smoothstep(0.0, 0.10, up);
        float2 base = dir.xz / max(up, 0.045);
        float2 wind = float2(0.90, 0.40) * time_s * g_post2.w;
        float2 p = base * 1.05 + wind;
        float n = fbm_clouds(p);
        float thr = 1.0 - cover;
        float density = smoothstep(thr - 0.04, thr + 0.15, n) * horizon_fade;
        if (density > 0.001) {
            // Lighting: warm sun-lit side / silver lining, cool shaded base from sky ambient.
            float3 flat_dir = normalize(float3(dir.x, 0.22, dir.z) + float3(1e-5, 0.0, 0.0));
            float3 flat_sun = normalize(float3(sun_dir.x, 0.22, sun_dir.z) + float3(1e-5, 0.0, 0.0));
            float sun_side = saturate(dot(flat_dir, flat_sun) * 0.5 + 0.5);
            float day = saturate(sun_dir.y * 3.0 + 0.45);
            float3 ambient_sky = lerp(horizon, zenith, 0.35);
            float3 shade = ambient_sky * 0.62 + g_ground_color.rgb * 0.10;
            float3 lit = ambient_sky * 0.95 + sun_col * (0.20 * day + 0.38 * day * sun_side);
            float lit_t = saturate(0.35 + 0.50 * sun_side + (n - thr) * 1.0);
            float3 ccol = lerp(shade, lit, lit_t);
            ccol += sun_tint * (pow(sun_cos, 6.0) * 0.32 * day * (1.0 - density * 0.5));
            float a = density * (0.74 + 0.24 * cover);
            col = lerp(col, ccol, a);
        }
    }

    // Linear HDR output (pre-exposure, pre-tonemap); the post pass applies exposure + ACES.
    return float4(col, 1.0);
}
