// Voxel sky shader (gpu/shaders/sky.hlsl): fullscreen triangle drawn at z = 1.0 AFTER opaque
// terrain in the HDR scene pass (Early-Z LESS_EQUAL, depth write off, so occluded terrain
// pixels skip the sky & volumetric cloud raymarch completely). Vertical horizon -> zenith gradient
// with a warm sun-side tint, soft sun halo + disc, a below-horizon blend into the fog color so
// distant terrain edges melt into the haze, a pale moon + glow opposite the sun, a stronger
// multi-tier hash starfield at night, and a ray-marched VOLUMETRIC cloud slab (3D value-noise
// fbm density shaped by coverage/height, wind drift from time_seconds * cloud_speed, 16 jittered
// primary steps, 3 sun-transmittance taps per lit sample with Beer-Lambert falloff + powder +
// sky ambient + sun-side silver lining, front-to-back transmittance).
//
// Outputs LINEAR HDR; exposure, bloom, ACES tone mapping and grading run in post.hlsl.
//
// Root signature (see create_sky_pipeline in vx_gpu.c):
//   b0 root CBV: 544 B SceneConstants (same layout as world.hlsl's WorldScene; g_inv_view_proj
//                + g_camera_pos reconstruct rays, g_sky_extra.y = time_seconds, g_moon = moon,
//                g_post2.z/w = cloud cover/speed, g_clouds.xy = cloud altitude/thickness).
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
    float4 g_grade_tint;  // rgb = camera filter tint multiplier, w = grain
    float4 g_dof;         // x dof_enabled, y dof_focus, z dof_aperture, w dof_max_blur
    float4 g_tilt;        // x tilt_shift, yzw reserved
    float4 g_extra;       // x emissive_gain, y leaf_translucency, z godray_intensity, w godray_decay
    float4 g_light_info;  // x active light count (0..64)
    float4 g_water;       // x micro_pbr, y water_wave, z water_reflection, w caustics
    float4 g_water2;      // x foam, y water_level, z fxaa, w reserved
    float4 g_clouds;      // x cloud_altitude, y cloud_thickness, z particle_kind, w particle_amount
    float4 g_particles;   // x particle_size, y particle_speed, z particle_bokeh, w reserved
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

// Trilinear 3D value noise (8 corner hashes, smoothstep interpolation), 0..1.
float value_noise3(float3 p) {
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i);
    float n100 = hash31(i + float3(1.0, 0.0, 0.0));
    float n010 = hash31(i + float3(0.0, 1.0, 0.0));
    float n110 = hash31(i + float3(1.0, 1.0, 0.0));
    float n001 = hash31(i + float3(0.0, 0.0, 1.0));
    float n101 = hash31(i + float3(1.0, 0.0, 1.0));
    float n011 = hash31(i + float3(0.0, 1.0, 1.0));
    float n111 = hash31(i + float3(1.0, 1.0, 1.0));
    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    return lerp(lerp(nx00, nx10, f.y), lerp(nx01, nx11, f.y), f.z);
}

// 3-octave 3D fbm, normalized to roughly 0..1 (primary cloud density field).
float cloud_fbm3(float3 p) {
    float sum = 0.0;
    float amp = 0.5;
    [unroll] for (int i = 0; i < 3; i++) {
        sum += amp * value_noise3(p);
        p = p * 2.03 + float3(17.3, 9.1, 5.7);
        amp *= 0.5;
    }
    return sum / 0.875;
}

// Cheaper 2-octave variant for the sun-transmittance taps (same density shaping).
float cloud_fbm2(float3 p) {
    float sum = 0.0;
    float amp = 0.6;
    [unroll] for (int i = 0; i < 2; i++) {
        sum += amp * value_noise3(p);
        p = p * 2.07 + float3(11.9, 23.3, 7.1);
        amp *= 0.4;
    }
    return sum / 0.84;
}

// Cloud slab height profile: soft base, rounded top (h in 0..1).
float cloud_height_profile(float h) {
    return smoothstep(0.0, 0.18, h) * (1.0 - smoothstep(0.50, 0.96, h));
}

// Coverage threshold: cover 0.1 -> few wisps, 0.45 -> scattered puffs, 0.8 -> overcast.
float cloud_threshold(float cover) {
    return lerp(0.74, 0.24, cover);
}

float cloud_spread(float cover) {
    return lerp(0.26, 0.10, saturate(cover));
}

float cloud_density(float3 p, float base, float thick, float cover, float2 wind) {
    float h = (p.y - base) / max(thick, 1.0);
    if (h <= 0.0 || h >= 1.0) return 0.0;
    float hp = cloud_height_profile(h);
    if (hp <= 0.001) return 0.0;
    float3 q = float3(p.x + wind.x, p.y * 0.78, p.z + wind.y) * 0.024;
    float n = cloud_fbm3(q);
    float thr = cloud_threshold(cover);
    float d = smoothstep(thr, thr + cloud_spread(cover), n);
    return d * hp;
}

float cloud_density_light(float3 p, float base, float thick, float cover, float2 wind) {
    float h = (p.y - base) / max(thick, 1.0);
    if (h <= 0.0 || h >= 1.0) return 0.0;
    float hp = cloud_height_profile(h);
    if (hp <= 0.001) return 0.0;
    float3 q = float3(p.x + wind.x, p.y * 0.78, p.z + wind.y) * 0.024;
    float n = cloud_fbm2(q);
    float thr = cloud_threshold(cover);
    float d = smoothstep(thr, thr + cloud_spread(cover), n);
    return d * hp;
}

float4 sky_ps(SkyVSOut i) : SV_Target {
    // Reconstruct the world-space view ray: far-plane clip corner -> world -> minus eye.
    float4 far_pt = mul(g_inv_view_proj, float4(i.ndc, 1.0, 1.0));
    float3 dir = normalize(far_pt.xyz / far_pt.w - g_camera_pos.xyz);

    // Backdrop override (studio / solid / gradient / transparent): skip atmosphere, sun, moon,
    // stars, clouds. 0 = Sky (procedural atmosphere below), 1 = StudioWhite, 2 = Solid,
    // 3 = Gradient, 4 = Transparent (alpha matte: black RGB + alpha 0 so compositing the RGBA
    // still over another background has no fringe; world/water fragments write alpha 1).
    uint backdrop_kind = (uint)(g_mist.z + 0.5);
    if (backdrop_kind != 0u) {
        if (backdrop_kind == 4u) {
            return float4(0.0, 0.0, 0.0, 0.0);
        }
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

    // --- Volumetric cloud slab (ray-marched): fast path when cover <= 0.01 or thickness <= 1 ---
    float cover = saturate(g_post2.z);
    float cloud_base = g_clouds.x;
    float cloud_thick = g_clouds.y;
    if (cover > 0.01 && cloud_thick > 1.0 && abs(dir.y) > 0.0005) {
        float cam_y = g_camera_pos.y;
        float cloud_top = cloud_base + cloud_thick;
        float inv_y = 1.0 / dir.y;
        float t0 = (cloud_base - cam_y) * inv_y;
        float t1 = (cloud_top - cam_y) * inv_y;
        if (t0 > t1) {
            float tmp = t0;
            t0 = t1;
            t1 = tmp;
        }
        t0 = max(t0, 0.0);
        float tmax = 720.0;
        if (t1 > t0 + 0.01 && t0 < tmax) {
            t1 = min(t1, tmax);
            float horizon_fade = smoothstep(0.0, 0.075, abs(up));
            float dist_fade = 1.0 - smoothstep(tmax * 0.74, tmax, t0);
            float fade = horizon_fade * dist_fade;
            if (fade > 0.001) {
                float slab = t1 - t0;
                int steps = 20;
                float dt = slab / (float)steps;

                // Lighting setup: sun by day, moon (plus dim sky ambient) at night.
                float moon_k = saturate(g_moon.w);
                float day_gate = smoothstep(-0.04, 0.05, sun_dir.y);
                float3 L = sun_dir;
                float3 Lcol = sun_col;
                if (sun_dir.y < 0.03 && moon_k > 0.001) {
                    L = normalize(g_moon.xyz);
                    Lcol = sun_col * 0.8 + float3(0.42, 0.52, 0.85) * (0.35 * moon_k);
                }
                float3 amb_sky = lerp(horizon, zenith, 0.70);
                float3 ambient = amb_sky * 0.62 + g_ground_color.rgb * 0.09;

                float wind_s = time_s * g_post2.w * 12.0;
                float2 wind = float2(0.90, 0.40) * wind_s;
                float sun_step = max(cloud_thick * 0.16, 5.0);
                float sun_cos_c = saturate(dot(dir, sun_dir));

                // Interleaved Gradient Noise jitter breaks step banding cleanly.
                float2 px = floor(i.pos.xy);
                float jitter = frac(52.9829189 * frac(dot(px, float2(0.06711056, 0.00583715))));
                float tcur = t0 + dt * jitter;
                float trans = 1.0;
                float3 acc = float3(0.0, 0.0, 0.0);

                [loop] for (int s = 0; s < 20; s++) {
                    float3 p = g_camera_pos.xyz + dir * tcur;
                    float dens = cloud_density(p, cloud_base, cloud_thick, cover, wind);
                    if (dens > 0.002) {
                        float h = saturate((p.y - cloud_base) / cloud_thick);
                        // Sun transmittance: 3 secondary density taps toward the light.
                        float tau = 0.0;
                        [unroll] for (int k = 1; k <= 3; k++) {
                            float3 lp = p + L * (sun_step * (float)k);
                            tau += cloud_density_light(lp, cloud_base, cloud_thick, cover, wind);
                        }
                        tau *= sun_step;
                        float sun_t = exp(-tau * 0.075);
                        float powder = 1.0 - exp(-dens * 4.0);
                        float3 lit = ambient * (0.58 + 0.42 * h)
                                   + Lcol * (sun_t * (0.45 + 0.55 * powder) * 1.05);
                        // Forward-scatter silver lining on thin sun-facing edges.
                        lit += sun_tint * (pow(sun_cos_c, 3.0) * 0.55 * (1.0 - sun_t) * (0.35 + 0.65 * powder) * day_gate);
                        float a = 1.0 - exp(-dens * dt * 0.048);
                        acc += (trans * a) * lit;
                        trans *= (1.0 - a);
                        if (trans < 0.015) break;
                    }
                    tcur += dt;
                }
                float cloud_a = (1.0 - trans) * fade;
                col = col * (1.0 - cloud_a) + acc * fade;
            }
        }
    }

    // Linear HDR output (pre-exposure, pre-tonemap); the post pass applies exposure + ACES.
    return float4(col, 1.0);
}
