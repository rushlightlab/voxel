// Voxel translucent shader (gpu/shaders/water.hlsl): one PSO for the translucent pass, with two
// per-pixel material branches selected by the vertex `flags` byte:
//   * WATER (bit 4, 0x10): animated procedural ripple normals on top faces (scaled by
//     g_water.y = water_wave), Schlick fresnel (F0 = 0.03), analytic sky reflection + SSR
//     (screen-space reflection ray-march through scene depth t3 with linear/binary refinement,
//     sampling the opaque scene copy t2; combined via g_water.z = water_reflection), sun
//     glint/specular (3x3 PCF shadowed), screen-space refraction of the scene copy offset by the
//     ripple normal, depth-aware Beer-Lambert absorption, underwater caustics boost (g_water.w),
//     animated shoreline foam rim (g_water2.x) where the scene depth is close behind the surface,
//     fog + mist, alpha = 1.
//   * GLASS / ICE / other translucents (no WATER bit): fresnel sky reflection + tinted
//     transmission of the scene copy (small normal-offset refraction) blended with a frosted
//     albedo term from the texture alpha; alpha = 1.
//
// Outputs LINEAR HDR into the RGBA16F scene target (post.hlsl owns exposure/bloom/ACES/grade).
//
// Root signature (see create_water_pipeline in vx_gpu.c):
//   b0 root constants: 20 dwords = view_proj[16] + camera.xyz + reserve
//   b1 root constants: 20 dwords = model[16] + tint RGBA
//   b2 root CBV:       512 B SceneConstants (camera, sun/sky/ground/fog, light_view_proj,
//                      inv_view_proj, g_sky_extra.y = time_seconds, .zw = screen size,
//                      g_water / g_water2 = micro_pbr/water_wave/water_reflection/caustics,
//                      foam/water_level/fxaa)
//   t0 descriptor table: 1 SRV = Texture2DArray albedo (R8G8B8A8_UNORM_SRGB)
//   t1 descriptor table: 1 SRV = shadow map (R32_FLOAT view of D32_FLOAT, heap slot 0)
//   t2 descriptor table: 1 SRV = scene_copy (RGBA16F, opaque scene copy for refraction + SSR)
//   t3 descriptor table: 1 SRV = scene depth (R32_FLOAT view of D32_FLOAT, heap slot 67)
//   b3 root CBV:       2048 B local light buffer (same 64-light layout as world.hlsl b3)
//   s0 static sampler: trilinear, wrap UV, clamp W (albedo; scene copy is clamped manually)
//   s1 static sampler: comparison LESS_EQUAL, border OPAQUE_WHITE (shadow map), pixel
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/water_dxil.inc.

cbuffer WaterCamera : register(b0) {
    column_major float4x4 g_view_proj;
    float4 g_camera; // xyz = world-space camera position, w = reserved
};

cbuffer WaterModel : register(b1) {
    column_major float4x4 g_model;
    float4 g_tint;
};

// Must match VxSceneGpu in gpu/native/vx_internal.h (544 bytes).
cbuffer WaterScene : register(b2) {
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
    float4 g_moon;      // xyz = unit direction toward the moon, w = moon_intensity
    float4 g_sky_extra; // x stars, y time_seconds, z screen_w, w screen_h
    float4 g_backdrop_a;  // rgb = backdrop colour A (linear HDR)
    float4 g_backdrop_b;  // rgb = backdrop colour B (linear HDR)
    float4 g_mist_color;  // rgb = mist colour (linear HDR), w = mist density
    float4 g_mist;        // x = mist base Y, y = mist falloff, z = backdrop kind, w = reserved
    float4 g_filters;     // x mono, y lift, z gamma, w halation
    float4 g_grade_tint;        // rgb = camera filter tint multiplier, w = grain
    float4 g_dof;         // x dof_enabled, y dof_focus, z dof_aperture, w dof_max_blur
    float4 g_tilt;        // x tilt_shift, yzw reserved
    float4 g_extra;       // x emissive_gain, y leaf_translucency, z godray_intensity, w godray_decay
    float4 g_light_info;  // x active light count (0..64)
    float4 g_water;       // x micro_pbr, y water_wave, z water_reflection, w caustics
    float4 g_water2;      // x foam, y water_level (<= -900 = none), z fxaa, w reserved
    float4 g_clouds;      // x cloud_altitude, y cloud_thickness, z particle_kind, w particle_amount (unused here)
    float4 g_particles;   // x particle_size, y particle_speed, z particle_bokeh, w reserved (unused here)
};

cbuffer WaterLights : register(b3) {
    float4 g_lights[128]; // 64 x (pos.xyz, radius), (color.rgb, intensity)
};

Texture2DArray g_albedo : register(t0);
Texture2D<float> g_shadow : register(t1);
Texture2D<float4> g_scene_copy : register(t2);
Texture2D<float> g_scene_depth : register(t3);
SamplerState g_sampler : register(s0);
SamplerComparisonState g_shadow_sampler : register(s1);

static const float SHADOW_MAP_SIZE = 2048.0;
static const uint FLAG_AO_MASK = 3u;
static const uint FLAG_CUTOUT = 4u;
static const uint FLAG_TRANSLUCENT = 8u;
static const uint FLAG_WATER = 16u;
static const int SSR_STEPS = 26;
static const float SSR_MAX_DIST = 26.0;
static const float WATER_WAVE_BASE = 0.135;

struct WaterVSIn {
    float3 pos   : POSITION;
    float4 normal : NORMAL;
    float2 uv    : TEXCOORD0;
    uint layer   : TEXLAYER0;
    float4 tint  : COLOR0;
    uint flags   : TEXFLAGS0;
};

struct WaterVSOut {
    float4 pos              : SV_Position;
    float3 normal           : NORMAL;
    float2 uv               : TEXCOORD0;
    nointerpolation uint layer : TEXLAYER0;
    float4 tint             : COLOR0;
    float3 world_pos        : TEXCOORD1;
    nointerpolation uint flags : TEXFLAGS0;
};

WaterVSOut water_vs(WaterVSIn i) {
    WaterVSOut o;
    float4 world = mul(g_model, float4(i.pos, 1.0));
    o.pos = mul(g_view_proj, world);
    o.normal = normalize(mul((float3x3)g_model, i.normal.xyz));
    o.uv = i.uv;
    o.layer = i.layer;
    o.tint = i.tint * g_tint;
    o.world_pos = world.xyz;
    o.flags = i.flags;
    return o;
}

// 3x3 PCF shadow lookup (same bias/taps as world.hlsl).
float shadow_visibility(float3 world_pos, float3 n, float ndl) {
    float3 offset_pos = world_pos + n * (0.04 + 0.04 * (1.0 - ndl));
    float4 lp = mul(g_light_view_proj, float4(offset_pos, 1.0));
    float3 ndc = lp.xyz / lp.w;
    float2 uv = ndc.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) {
        return 1.0;
    }
    float bias = 0.00022 + 0.00080 * (1.0 - ndl);
    float ref_depth = ndc.z - bias;
    float2 texel = 1.0 / SHADOW_MAP_SIZE;
    float sum = 0.0;
    [unroll] for (int y = -1; y <= 1; y++) {
        [unroll] for (int x = -1; x <= 1; x++) {
            sum += g_shadow.SampleCmpLevelZero(g_shadow_sampler, uv + float2((float)x, (float)y) * texel, ref_depth);
        }
    }
    return sum * (1.0 / 9.0);
}

// Analytic sky radiance along direction d (same gradient / haze / sun-side scatter as sky.hlsl,
// without the cloud/moon/star layers). Used for water and glass sky reflections.
float3 sky_radiance(float3 d, float3 sun_dir, float3 sun_col, float3 zenith, float3 horizon, float3 fog) {
    float up = d.y;
    float t = pow(saturate(up), 0.32);
    float3 c = lerp(horizon, zenith, t);
    float below = saturate(-up * 1.8);
    below = below * below * (3.0 - 2.0 * below);
    c = lerp(c, fog, below);
    float sun_cos = saturate(dot(d, sun_dir));
    float2 dh = normalize(d.xz + float2(1e-5, 0.0));
    float2 sh = normalize(sun_dir.xz + float2(1e-5, 0.0));
    float az = saturate(dot(dh, sh));
    float hb = pow(1.0 - saturate(abs(up)), 3.0);
    float3 sun_tint = sun_col / max(max(sun_col.r, sun_col.g), max(sun_col.b, 1e-4));
    c += sun_tint * (pow(az, 3.0) * hb * 0.42);
    return c;
}

float3 apply_fog(float3 color, float dist) {
    float fog_t = saturate((dist - g_fog.w) / max(g_params.w - g_fog.w, 0.001));
    fog_t = fog_t * fog_t * (3.0 - 2.0 * fog_t);
    return lerp(color, g_fog.rgb, fog_t);
}

// Mist band / cloud sea (same formula as world.hlsl; applied after fog, pre-exposure).
float mist_hash(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float mist_noise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mist_hash(i);
    float b = mist_hash(i + float2(1.0, 0.0));
    float c = mist_hash(i + float2(0.0, 1.0));
    float d = mist_hash(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float3 apply_mist(float3 color, float3 world_pos) {
    float density = g_mist_color.w;
    if (density <= 0.0001) return color;
    float h = max(world_pos.y - g_mist.x, 0.0);
    float f = density * exp(-h / max(g_mist.y, 0.01));
    float wisp = 0.78 + 0.44 * mist_noise(world_pos.xz * 0.11 + float2(g_sky_extra.y * 0.05, -g_sky_extra.y * 0.035));
    f = clamp(f * wisp, 0.0, 0.97);
    return lerp(color, g_mist_color.rgb, f);
}

// Shared procedural caustics (identical to world.hlsl): bright filaments where two warped wave
// layers cancel; 0..1. Drives the water-side boost of transmitted light + world submerged beds.
float caustic_pattern(float2 p, float t) {
    float2 w1 = float2(sin(p.y * 1.7 + t * 0.85), cos(p.x * 1.5 - t * 0.70)) * 0.45;
    float2 q1 = p * 1.10 + w1;
    float a = sin(q1.x * 3.1 + t * 1.10) + sin(q1.y * 2.9 - t * 0.90) + sin((q1.x + q1.y) * 2.3 + t * 0.60);
    float2 w2 = float2(cos(p.y * 1.9 - t * 0.60), sin(p.x * 2.1 + t * 0.75)) * 0.35;
    float2 q2 = p * 1.70 + w2;
    float b = sin(q2.x * 2.7 - t * 0.80) + sin(q2.y * 3.3 + t * 0.95) + sin((q2.x - q2.y) * 2.1 - t * 0.50);
    float n1 = pow(saturate(1.0 - abs(a) * 0.42), 6.0);
    float n2 = pow(saturate(1.0 - abs(b) * 0.42), 5.0);
    return saturate(n1 * 0.9 + n2 * 0.5);
}

// Projects a world point through the camera view-proj into screen (u, v, ndc_z) (w <= 0 => behind camera).
float3 world_to_uvz(float3 wp, out float w) {
    float4 c = mul(g_view_proj, float4(wp, 1.0));
    w = c.w;
    if (c.w <= 1e-4) return float3(-1.0, -1.0, 1.0);
    float inv_w = rcp(c.w);
    float2 ndc = c.xy * inv_w;
    return float3(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5, c.z * inv_w);
}

// Reconstructs the world-space point behind a screen uv with hardware depth z (D3D 0..1).
float3 scene_world_at(float2 uv, float depth) {
    float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float4 wph = mul(g_inv_view_proj, float4(ndc, depth, 1.0));
    return wph.xyz / wph.w;
}

// Screen-space reflection trace: world-space march along R growing the step each iteration,
// projecting into screen space and comparing ray NDC z directly against the hardware depth
// buffer (no inv_view_proj mat4 mul or length() calls inside the march/refinement loops).
// Accepts hits behind the water surface within a depth thickness band, refines with 4 binary
// steps, and fades at screen edges / far hits.
float4 ssr_trace(float3 origin, float3 R, float3 N, float surf_y, float surf_z, float2 screen) {
    float3 p0 = origin + N * 0.04;
    float t = 0.25;
    float prev_t = t;
    float prev_z = surf_z;
    float step_t = 0.16;
    float hit_t = -1.0;
    [loop] for (int i = 0; i < SSR_STEPS; i++) {
        prev_t = t;
        t += step_t;
        step_t = step_t * 1.16 + 0.02;
        if (t > SSR_MAX_DIST) break;
        float3 wp = p0 + R * t;
        if (wp.y < surf_y - 0.20) break; // reflections never see submerged geometry
        float w;
        float3 uvz = world_to_uvz(wp, w);
        if (w <= 1e-4) break;
        if (uvz.x < 0.0 || uvz.x > 1.0 || uvz.y < 0.0 || uvz.y > 1.0) break;
        if (uvz.z < 0.0 || uvz.z > 1.0) break;
        int2 px = int2(clamp(uvz.xy * screen, float2(0.0, 0.0), screen - float2(1.0, 1.0)));
        float sz = g_scene_depth.Load(int3(px, 0));
        if (sz >= 0.999999) {
            prev_z = uvz.z;
            continue; // sky: nothing to hit yet
        }
        if (uvz.z > sz) {
            float thick = max(0.015, (uvz.z - prev_z) * 1.5);
            if (sz > surf_z + 1e-5 && (uvz.z - sz) < thick) {
                hit_t = t;
            }
            break;
        }
        prev_z = uvz.z;
    }
    if (hit_t < 0.0) return float4(0.0, 0.0, 0.0, 0.0);
    float lo = prev_t;
    float hi = hit_t;
    [unroll] for (int j = 0; j < 4; j++) {
        float mid = 0.5 * (lo + hi);
        float3 wp = p0 + R * mid;
        float w;
        float3 uvz = world_to_uvz(wp, w);
        if (w <= 1e-4) { hi = mid; continue; }
        int2 px = int2(clamp(uvz.xy * screen, float2(0.0, 0.0), screen - float2(1.0, 1.0)));
        float sz = g_scene_depth.Load(int3(px, 0));
        if (sz >= 0.999999) { lo = mid; continue; }
        if (uvz.z > sz) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    float wf;
    float3 fuvz = world_to_uvz(p0 + R * hi, wf);
    if (wf <= 1e-4 || fuvz.x < 0.0 || fuvz.x > 1.0 || fuvz.y < 0.0 || fuvz.y > 1.0) return float4(0.0, 0.0, 0.0, 0.0);
    float2 e2 = min(fuvz.xy, 1.0 - fuvz.xy);
    float edge = min(e2.x, e2.y);
    float edge_fade = smoothstep(0.0, 0.06, edge);
    float dist_fade = 1.0 - smoothstep(SSR_MAX_DIST * 0.62, SSR_MAX_DIST, hi);
    float near_fade = smoothstep(0.15, 0.60, hi);
    float weight = edge_fade * dist_fade * near_fade;
    float3 col = g_scene_copy.SampleLevel(g_sampler, clamp(fuvz.xy, float2(0.002, 0.002), float2(0.998, 0.998)), 0).rgb;
    return float4(col, weight);
}

float3 srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((max(c, float3(0.0, 0.0, 0.0)) + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

float4 water_ps(WaterVSOut i) : SV_Target {
    float4 tex = g_albedo.Sample(g_sampler, float3(i.uv, (float)i.layer));
    if ((i.flags & FLAG_CUTOUT) != 0u) {
        clip(tex.a - 0.5);
    }
    uint flags = i.flags;
    float3 vtint = srgb_to_linear(saturate(i.tint.rgb));
    float3 albedo = tex.rgb * vtint;

    float3 cam = g_camera_pos.xyz;
    float3 world_pos = i.world_pos;
    float3 to_cam = cam - world_pos;
    float dist = length(to_cam);
    float3 V = to_cam / max(dist, 1e-4);
    float3 N0 = normalize(i.normal);
    float3 sun_dir = normalize(g_sun_dir.xyz);
    float3 sun_col = g_sun_color.rgb;
    float time_s = g_sky_extra.y;
    float2 screen = g_sky_extra.zw;
    float2 screen_uv = i.pos.xy / screen;

    float shadow_strength = saturate(g_params.z);

    if ((flags & FLAG_WATER) != 0u) {
        // ---- Water: ripples only bend top faces; side faces keep the geometric normal ----
        float top = smoothstep(0.55, 0.92, N0.y);
        float wave_amp = WATER_WAVE_BASE * clamp(g_water.y, 0.0, 3.0);
        float3 N = N0;
        if (top > 0.001 && wave_amp > 0.0001) {
            float2 p = world_pos.xz;
            float t = time_s;
            // Three scrolling directional wave trains: gradients of soft sines (lake / pond).
            // Frequencies are tuned so a 4-block pond shows several ripples, not one long swell.
            float2 g1 = float2(0.80, 0.60) * cos(dot(p, float2(0.55, 0.35)) * 1.15 + t * 1.35);
            float2 g2 = float2(-0.50, 0.86) * cos(dot(p, float2(-0.32, 0.61)) * 2.60 + t * 1.95 + 1.3);
            float2 g3 = float2(0.30, -0.95) * cos(dot(p, float2(0.92, -0.71)) * 4.70 + t * 2.70 + 4.1);
            float2 wg = g1 * 0.46 + g2 * 0.34 + g3 * 0.20;
            N = normalize(N0 + float3(wg.x, 0.0, wg.y) * (wave_amp * top));
        }

        float ndv = saturate(dot(N, V));
        float F0 = 0.03;
        float F = F0 + (1.0 - F0) * pow(1.0 - ndv, 4.0);

        float ndl_sun = saturate(dot(N, sun_dir));
        float shadow = (shadow_strength > 0.001)
                     ? lerp(1.0, shadow_visibility(world_pos, N, ndl_sun), shadow_strength)
                     : 1.0;

        // Reflection: analytic sky along the mirrored view vector + shadowed sun glint/spec.
        float3 R = reflect(-V, N);
        float3 R2 = normalize(float3(R.x, max(R.y, 0.06), R.z));
        float3 sky = sky_radiance(R2, sun_dir, sun_col, g_sky_zenith.rgb, g_sky_horizon.rgb, g_fog.rgb);
        float rcos = saturate(dot(R2, sun_dir));
        float3 H = normalize(V + sun_dir);
        float nh = saturate(dot(N, H));
        float glint = pow(rcos, 90.0) * 0.40 + pow(rcos, 12.0) * 0.08 + smoothstep(0.99975, 0.99993, rcos) * 2.0;
        float spec = pow(nh, 420.0) * 3.2 + pow(nh, 56.0) * 0.12;
        float3 analytic = sky + sun_col * ((glint + spec) * shadow);

        // SSR: march the reflected ray through scene depth and blend its hit colour over the
        // analytic sky (skipped when water_reflection <= 0.001).
        float refl_gain = clamp(g_water.z, 0.0, 1.5);
        float3 reflection = float3(0.0, 0.0, 0.0);
        if (refl_gain > 0.001) {
            float4 ssr = ssr_trace(world_pos, R, N, world_pos.y, i.pos.z, screen);
            float ssr_w = saturate(ssr.a * refl_gain);
            reflection = lerp(analytic, ssr.rgb, ssr_w) * refl_gain;
        }

        // Coloured local lights: tight specular glints + a soft diffuse lift so lanterns and
        // glowstone sparkle on ponds at night (same falloff as world.hlsl: (1 - d^2/r^2)^2).
        uint light_count = (uint)clamp(g_light_info.x + 0.5, 0.0, 64.0);
        [loop] for (uint li = 0u; li < light_count; li++) {
            float4 lp = g_lights[li * 2u];
            float3 ld = lp.xyz - world_pos;
            float d2 = dot(ld, ld);
            float r2 = max(lp.w * lp.w, 1e-4);
            if (d2 >= r2) continue;
            float4 lc = g_lights[li * 2u + 1u];
            float att = 1.0 - d2 / r2;
            att *= att;
            float3 ldir = ld * rsqrt(max(d2, 1e-4));
            float3 Hl = normalize(ldir + V);
            float ndh = saturate(dot(N, Hl));
            float lspec = pow(ndh, 160.0) * 2.2 + pow(ndh, 24.0) * 0.18;
            float ldiff = saturate(dot(N, ldir)) * 0.20;
            reflection += lc.rgb * (lc.w * att * (lspec + ldiff));
        }

        // Refraction: sample scene depth at the ripple-perturbed uv first; if a foreground
        // object sits in front of the water surface there (sz <= water_z), fall back to the
        // un-offset screen_uv to prevent foreground halos bleeding into the water.
        float2 offs = N.xz * (0.032 * clamp(26.0 / max(dist, 1.0), 0.35, 1.8));
        float2 ruv = clamp(screen_uv + offs, float2(0.002, 0.002), float2(0.998, 0.998));
        int2 px = int2(clamp(ruv * screen, float2(0.0, 0.0), screen - float2(1.0, 1.0)));
        float sz = g_scene_depth.Load(int3(px, 0));
        if (sz <= i.pos.z) {
            ruv = clamp(screen_uv, float2(0.002, 0.002), float2(0.998, 0.998));
            px = int2(clamp(ruv * screen, float2(0.0, 0.0), screen - float2(1.0, 1.0)));
            sz = g_scene_depth.Load(int3(px, 0));
        }
        float3 refr = g_scene_copy.SampleLevel(g_sampler, ruv, 0).rgb;

        // Depth behind the water: reconstruct the scene point at ruv from scene depth and
        // compare its view-ray distance to the water surface distance.
        float delta = 48.0;
        float3 swp = world_pos;
        if (sz < 0.999999) {
            swp = scene_world_at(ruv, sz);
            delta = max(length(swp - cam) - dist, 0.0);
        }
        // Beer-Lambert absorption (red fastest): shallow water stays clear, deep water turns
        // blue-teal. Tint with the sampled biome/water colour so the pond reads cool even when
        // it is only a block or two deep.
        float3 absorb = exp(-float3(1.15, 0.36, 0.22) * delta);
        float3 tint_mod = lerp(float3(1.0, 1.0, 1.0), saturate(albedo * 1.5 + 0.12), 0.42);
        float3 transmitted = refr * absorb * tint_mod;

        // Caustics boost: animated web on the submerged scene point, fading with depth below
        // the surface (world.hlsl already adds caustics to the opaque bed; this lifts the
        // transmitted colour a little more so shallow beds ripple with light).
        float caustics = clamp(g_water.w, 0.0, 1.5);
        if (caustics > 0.001 && delta < 24.0 && swp.y < g_water2.y - 0.05) {
            float dfade = exp(-delta * 0.28);
            float ca = caustic_pattern(swp.xz, time_s);
            transmitted += refr * sun_col * (ca * caustics * dfade * shadow * 0.25);
        }

        float3 color = lerp(transmitted, reflection, F);

        // Shoreline foam: where the scene depth sits just behind the water surface (delta <
        // ~0.85 blocks), add a broken animated white-ish rim that fades with delta.
        float foam = clamp(g_water2.x, 0.0, 1.0);
        if (foam > 0.001) {
            float rim = 1.0 - smoothstep(0.0, 0.85, delta);
            if (rim > 0.001) {
                float2 fp = world_pos.xz * 2.4 + float2(time_s * 0.25, -time_s * 0.18);
                float fn = mist_noise(fp) * 0.65 + mist_noise(fp * 2.1 - float2(time_s * 0.30, time_s * 0.20)) * 0.35;
                float mask = saturate((rim * 1.55 - 0.55) + (fn - 0.5) * 0.9);
                mask = smoothstep(0.08, 0.75, mask) * foam * 0.62;
                float3 sky_amb = lerp(g_sky_horizon.rgb, g_sky_zenith.rgb, 0.85);
                float3 foam_lit = (sky_amb * (0.8 * g_params.y) + sun_col * (0.45 * shadow + 0.12)) * 0.62;
                color = lerp(color, foam_lit, mask);
            }
        }

        color = apply_fog(color, dist);
        color = apply_mist(color, world_pos);
        return float4(color, 1.0);
    }

    // ---- Glass / stained glass / ice / slime / honey (non-water translucents) ----
    float3 N = N0;
    float ndv = saturate(dot(N, V));
    float F = 0.04 + 0.96 * pow(1.0 - ndv, 5.0);
    float ndl_sun = saturate(dot(N, sun_dir));
    float shadow = (shadow_strength > 0.001)
                 ? lerp(1.0, shadow_visibility(world_pos, N, ndl_sun), shadow_strength)
                 : 1.0;

    float3 R = reflect(-V, N);
    float3 R2 = normalize(float3(R.x, max(R.y, 0.08), R.z));
    float3 sky = sky_radiance(R2, sun_dir, sun_col, g_sky_zenith.rgb, g_sky_horizon.rgb, g_fog.rgb);
    float3 H = normalize(V + sun_dir);
    float nh = saturate(dot(N, H));
    float spec = pow(nh, 240.0) * 2.4 + pow(nh, 36.0) * 0.08;
    float3 reflection = sky + sun_col * (spec * shadow);

    float2 ruv = clamp(screen_uv + N.xy * 0.012, float2(0.002, 0.002), float2(0.998, 0.998));
    int2 gpx = int2(clamp(ruv * screen, float2(0.0, 0.0), screen - float2(1.0, 1.0)));
    if (g_scene_depth.Load(int3(gpx, 0)) <= i.pos.z) {
        ruv = clamp(screen_uv, float2(0.002, 0.002), float2(0.998, 0.998));
    }
    float3 refr = g_scene_copy.SampleLevel(g_sampler, ruv, 0).rgb;
    float3 tinted = refr * lerp(float3(1.0, 1.0, 1.0), saturate(albedo * 1.9 + 0.05), 0.55);

    // Frosted / opaque part from the texture alpha (ice, slime, honey, stained glass borders).
    float hemi = N.y * 0.5 + 0.5;
    float3 sky_amb = lerp(g_sky_horizon.rgb, g_sky_zenith.rgb, 0.85);
    float3 ambient = lerp(g_ground_color.rgb, sky_amb, hemi) * g_params.y;
    float3 lit = albedo * (ambient + sun_col * (ndl_sun * shadow));
    float frost = saturate(tex.a) * 0.32;
    float3 transmitted = lerp(tinted, lit, frost);

    float3 color = lerp(transmitted, reflection, F);
    color = apply_fog(color, dist);
    color = apply_mist(color, world_pos);
    return float4(color, 1.0);
}
