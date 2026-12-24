// Voxel shared scene shader code (gpu/shaders/scene_common.hlsli).
//
// Shared between world.hlsl, water.hlsl, sky.hlsl and post.hlsl so the per-frame scene
// constants and the common math helpers have a single definition:
//
//   * VX_SCENE_COMMON_CB_FIELDS - the 34-float4 (544 B) common prefix of cbuffer SceneConstants
//     that every scene shader binds. It must match VxSceneGpu in gpu/native/vx_internal.h
//     byte-for-byte (offsets in bytes):
//
//       0   g_light_view_proj   float4x4  sun orthographic world -> light clip
//       64  g_inv_view_proj     float4x4  inverse camera view-proj (sky/water/main rays)
//       128 g_camera_pos        float4    xyz = eye position (world)
//       144 g_sun_dir           float4    xyz = unit vector pointing TOWARD the sun
//       160 g_sun_color         float4    rgb = linear sun radiance (color * intensity)
//       176 g_sky_zenith        float4    rgb = linear zenith radiance
//       192 g_sky_horizon       float4    rgb = linear horizon radiance
//       208 g_ground_color      float4    rgb = linear ground-bounce ambient
//       224 g_fog               float4    rgb = linear fog color, w = fog start (blocks)
//       240 g_params            float4    x exposure, y ambient_strength, z shadow_strength,
//                                         w fog end
//       256 g_post              float4    x bloom_threshold, y bloom_intensity, z saturation,
//                                         w contrast
//       272 g_post2             float4    x warmth, y vignette, z cloud_cover, w cloud_speed
//       288 g_moon              float4    xyz = unit vector toward the moon, w = moon_intensity
//       304 g_sky_extra         float4    x stars, y time_seconds, z screen_w, w screen_h
//       320 g_backdrop_a        float4    rgb = backdrop colour A (linear HDR)
//       336 g_backdrop_b        float4    rgb = backdrop colour B (linear HDR)
//       352 g_mist_color        float4    rgb = mist colour (linear HDR), w = mist density
//       368 g_mist              float4    x = mist base Y, y = mist falloff, z = backdrop kind,
//                                         w = reserved
//       384 g_filters           float4    x mono, y lift, z gamma, w halation
//       400 g_grade_tint        float4    rgb = camera filter tint multiplier, w = grain
//       416 g_dof               float4    x dof_enabled, y dof_focus, z dof_aperture,
//                                         w dof_max_blur
//       432 g_tilt              float4    x tilt_shift, yzw reserved
//       448 g_extra             float4    x emissive_gain, y leaf_translucency,
//                                         z godray_intensity, w godray_decay
//       464 g_light_info        float4    x active light count (0..64)
//       480 g_water             float4    x micro_pbr, y water_wave, z water_reflection,
//                                         w caustics
//       496 g_water2            float4    x foam, y water_level (<= -900 = none), z fxaa,
//                                         w reserved
//       512 g_clouds            float4    x cloud_altitude, y cloud_thickness,
//                                         z particle_kind, w particle_amount
//       528 g_particles         float4    x particle_size, y particle_speed, z particle_bokeh,
//                                         w reserved
//
//     world.hlsl / water.hlsl bind it as b2 (544 B in use), sky.hlsl as b0 (544 B in use) and
//     post.hlsl as b1 (the common 544 B plus its 11-float4 finishing tail = 720 B = the full
//     VxSceneGpu record). Field names and order are identical across all four shaders.
//
//   * Pure helper functions: srgb_to_linear, mist_hash, mist_noise, caustic_pattern.
//
//   * shadow_visibility: optional (world/water only). A shader that has already declared its
//     scene cbuffer (g_light_view_proj), `g_shadow` (t1) and `g_shadow_sampler` (s1) defines
//     VX_SHADOW_COMMON and includes this file again; the shadow section is emitted once.

#ifndef VX_SCENE_COMMON_HLSLI
#define VX_SCENE_COMMON_HLSLI

// Common prefix of the per-frame SceneConstants cbuffer (34 float4-aligned fields, 544 bytes).
// Must match VxSceneGpu in gpu/native/vx_internal.h (field table above).
#define VX_SCENE_COMMON_CB_FIELDS \
    column_major float4x4 g_light_view_proj; \
    column_major float4x4 g_inv_view_proj; \
    float4 g_camera_pos; \
    float4 g_sun_dir; \
    float4 g_sun_color; \
    float4 g_sky_zenith; \
    float4 g_sky_horizon; \
    float4 g_ground_color; \
    float4 g_fog; \
    float4 g_params; \
    float4 g_post; \
    float4 g_post2; \
    float4 g_moon; \
    float4 g_sky_extra; \
    float4 g_backdrop_a; \
    float4 g_backdrop_b; \
    float4 g_mist_color; \
    float4 g_mist; \
    float4 g_filters; \
    float4 g_grade_tint; \
    float4 g_dof; \
    float4 g_tilt; \
    float4 g_extra; \
    float4 g_light_info; \
    float4 g_water; \
    float4 g_water2; \
    float4 g_clouds; \
    float4 g_particles;

// Exact IEC 61966-2-1 sRGB -> linear decode (vertex biome tints, LUT, FXAA, composite).
float3 srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((max(c, float3(0.0, 0.0, 0.0)) + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

// Cheap 2D value noise for the mist band wisps (hash + smooth bilinear interpolation).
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

// Shared procedural caustics: two domain-warped wave layers whose near-zero contours form a
// bright web of light filaments on submerged surfaces; 0..1. Drives the water-side boost of
// transmitted light + world submerged beds.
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

#endif // VX_SCENE_COMMON_HLSLI

// Optional 3x3 PCF shadow lookup (world.hlsl / water.hlsl). Requires the including shader to
// have declared g_light_view_proj (scene cbuffer), g_shadow (t1) and g_shadow_sampler (s1).
// Manual taps with hardware comparison filtering via SampleCmpLevelZero; light-space depth is
// orthographic z in [0,1] (~520 world blocks deep), so the bias is a small constant plus a
// grazing-angle slope term and the lookup point is nudged along the normal ~half a texel to
// avoid self-shadow acne.
#if defined(VX_SHADOW_COMMON) && !defined(VX_SCENE_COMMON_SHADOW_HLSLI)
#define VX_SCENE_COMMON_SHADOW_HLSLI

static const float SHADOW_MAP_SIZE = 2048.0;

float shadow_visibility(float3 world_pos, float3 n, float ndl) {
    float3 offset_pos = world_pos + n * (0.04 + 0.04 * (1.0 - ndl));
    float4 lp = mul(g_light_view_proj, float4(offset_pos, 1.0));
    float3 ndc = lp.xyz / lp.w;
    float2 uv = ndc.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) {
        return 1.0; // outside the shadow frustum: fully lit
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

#endif // VX_SHADOW_COMMON
