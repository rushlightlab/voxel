// Voxel world shader (gpu/shaders/world.hlsl): textured block meshes sampled from a
// Texture2DArray with linear-space lighting: directional sun (3x3 PCF shadow map), hemisphere
// ambient (sky -> ground bounce), per-vertex ambient occlusion, biome tints, distance fog toward
// the horizon haze color. Outputs LINEAR HDR into the RGBA16F scene target; exposure, bloom,
// ACES tone mapping and grading happen in the post pass (post.hlsl).
//
// One pixel shader serves both opaque/cutout and translucent world PSOs (translucent water/glass
// uses water.hlsl + its own PSO when available; the translucent world PSO remains the fallback):
//   * Vertex `flags` (R8_UINT, byte 3 of the normal): bits 0..1 = AO level (0 darkest .. 3
//     unoccluded), bit 2 = alpha cutout (clip alpha below 0.5), bit 3 = translucent (PS scales
//     the sampled alpha for blending), bit 4 = water (used by water.hlsl), bit 5 = emissive
//     (adds HDR surface emission = albedo * EMISSIVE_SURFACE_GAIN * g_extra.x), bit 6 = foliage
//     (backlit sun translucency + small sky-ambient floor), bit 7 = 0.
//   * Local lights: cbuffer b3 holds up to 64 world-space coloured point lights (pos.xyz +
//     radius, color.rgb + intensity); g_light_info.x = active count. Diffuse attenuation
//     (1 - d^2/r^2)^2 with Lambert ndl, added to the lit colour before fog.
//   * Vertex `tint` RGB is an sRGB-encoded color multiplier (biome grass/foliage/water tints,
//     or white); the PS decodes sRGB -> linear (pow 2.2) before multiplying the linear albedo.
//
// Conventions (kept in sync with gpu/native/vx_gpu.c and gpu/README.md):
//   * Matrices are column-major 4x4: element (row r, col c) lives at float index c*4 + r, so
//     the translation sits at indices 12..14. HLSL's default `column_major` float4x4 in a
//     cbuffer has the same layout, and `mul(M, v)` computes M * v (column vector).
//   * Clip space is Direct3D (z in [0, 1]); world space is right-handed, +Y up.
//   * Front faces are wound counter-clockwise when viewed from outside.
//   * Color: albedo = _SRGB texture sample (hardware decodes to linear) * linear tints. Fog color
//     and all light colors in SceneConstants are linear HDR (pre-exposure).
//
// Root signature (see create_world_pipeline in vx_gpu.c):
//   b0 root constants: 20 dwords = view_proj[16] + camera.xyz + reserve
//   b1 root constants: 20 dwords = model[16] + tint RGBA (multiplied with vertex tint)
//   b2 root CBV:       512 B SceneConstants (light/camera/sun/sky/ground/fog/post/sky extras)
//   t0 descriptor table: 1 SRV = Texture2DArray albedo (R8G8B8A8_UNORM_SRGB, full mip chain)
//   t1 descriptor table: 1 SRV = shadow map (R32_FLOAT view of D32_FLOAT, fixed heap slot 0)
//   b3 root CBV:       2048 B local light buffer = 64 x (float4 pos+radius, float4 color+intensity)
//   s0 static sampler:  trilinear, wrap UV, clamp W (array slice)
//   s1 static sampler:  comparison (LESS_EQUAL), border OPAQUE_WHITE (outside map = lit), pixel
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/world_dxil.inc.

cbuffer WorldCamera : register(b0) {
    column_major float4x4 g_view_proj;
    float4 g_camera; // xyz = world-space camera position, w = reserved
};

cbuffer WorldModel : register(b1) {
    column_major float4x4 g_model;
    float4 g_tint; // per-draw linear tint multiplied with the vertex tint
};

// Must match VxSceneGpu in gpu/native/vx_internal.h (512 bytes, float4-aligned fields).
cbuffer WorldScene : register(b2) {
    column_major float4x4 g_light_view_proj; // sun orthographic view-proj (light clip space)
    column_major float4x4 g_inv_view_proj;   // inverse camera view-proj (sky/water rays)
    float4 g_camera_pos;  // xyz = eye position (world)
    float4 g_sun_dir;     // xyz = unit vector pointing TOWARD the sun
    float4 g_sun_color;   // rgb = linear sun radiance (color * intensity)
    float4 g_sky_zenith;  // rgb = linear zenith radiance
    float4 g_sky_horizon; // rgb = linear horizon radiance
    float4 g_ground_color;// rgb = linear ground-bounce ambient
    float4 g_fog;         // rgb = linear fog color (pre-tonemap), w = fog start (world blocks)
    float4 g_params;      // x exposure, y ambient_strength, z shadow_strength, w fog end
    float4 g_post;        // x bloom_threshold, y bloom_intensity, z saturation, w contrast
    float4 g_post2;       // x warmth, y vignette, z cloud_cover, w cloud_speed
    float4 g_moon;        // xyz = unit vector toward the moon, w = moon_intensity
    float4 g_sky_extra;   // x stars, y time_seconds, z screen_w, w screen_h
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
    float4 g_reserved[8];
};

// 64 world-space local lights: each light is two float4s (pos.xyz + radius, color.rgb + intensity).
cbuffer WorldLights : register(b3) {
    float4 g_lights[128];
};

Texture2DArray g_albedo : register(t0);
Texture2D<float> g_shadow : register(t1);
SamplerState g_sampler : register(s0);
SamplerComparisonState g_shadow_sampler : register(s1);

static const float SHADOW_MAP_SIZE = 2048.0;

static const uint FLAG_AO_MASK = 3u;
static const uint FLAG_CUTOUT = 4u;
static const uint FLAG_TRANSLUCENT = 8u;
static const uint FLAG_EMISSIVE = 32u;
static const uint FLAG_LEAF = 64u;
static const uint MAX_LIGHTS = 64u;
static const float EMISSIVE_SURFACE_GAIN = 3.0;
static const float LEAF_AMBIENT_FLOOR = 0.08;
static const float LEAF_TRANSLUCENCY_GAIN = 2.4;
static const float TRANSLUCENT_ALPHA = 0.72;

struct WorldVSIn {
    float3 pos   : POSITION;   // f32x3, offset 0
    float4 normal : NORMAL;    // R8G8B8A8_SNORM, offset 12 (xyz, w = flags as snorm, unused)
    float2 uv    : TEXCOORD0;  // f32x2, offset 16
    uint layer   : TEXLAYER0;  // u32, offset 24
    float4 tint  : COLOR0;     // R8G8B8A8_UNORM, offset 28 (RGB sRGB multiplier, A opacity)
    uint flags   : TEXFLAGS0;  // R8_UINT, offset 15 (AO bits + cutout/translucent/water flags)
};

struct WorldVSOut {
    float4 pos              : SV_Position;
    float3 normal           : NORMAL;
    float2 uv               : TEXCOORD0;
    nointerpolation uint layer : TEXLAYER0;
    float4 tint             : COLOR0;
    float3 world_pos        : TEXCOORD1;
    nointerpolation uint flags : TEXFLAGS0;
};

WorldVSOut world_vs(WorldVSIn i) {
    WorldVSOut o;
    float4 world = mul(g_model, float4(i.pos, 1.0));
    o.pos = mul(g_view_proj, world);
    // Rigid/uniform-scale models only: normals go through the model's 3x3 as-is.
    o.normal = normalize(mul((float3x3)g_model, i.normal.xyz));
    o.uv = i.uv;
    o.layer = i.layer;
    o.tint = i.tint * g_tint;
    o.world_pos = world.xyz;
    o.flags = i.flags;
    return o;
}

// 3x3 PCF shadow lookup (manual taps, hardware comparison filter via SampleCmpLevelZero).
// Light-space depth is orthographic z in [0,1] (~520 world blocks deep), so bias is expressed
// in those normalized depth units: a small constant plus a grazing-angle slope term; the
// lookup point is also nudged along the normal ~half a texel to avoid self-shadow acne.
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

// Height fog / cloud sea: exponential falloff above g_mist.x (base Y), density from g_mist_color.w,
// scale height g_mist.y, with subtle drifting xz noise for wispiness. Applied pre-exposure.
float3 apply_mist(float3 color, float3 world_pos, float density, float base_y, float falloff,
                  float time_s, float3 mist_col) {
    if (density <= 0.0001) return color;
    float h = max(world_pos.y - base_y, 0.0);
    float f = density * exp(-h / max(falloff, 0.01));
    float wisp = 0.78 + 0.44 * mist_noise(world_pos.xz * 0.11 + float2(time_s * 0.05, -time_s * 0.035));
    f = clamp(f * wisp, 0.0, 0.97);
    return lerp(color, mist_col, f);
}

float4 world_ps(WorldVSOut i) : SV_Target {
    // _SRGB texture array sample -> linear albedo. Cutout geometry discards texels below 0.5
    // alpha (leaves, plants, flowers); opaque/cutout/translucent compare alpha exactly here.
    float4 tex = g_albedo.Sample(g_sampler, float3(i.uv, (float)i.layer));
    uint flags = i.flags;
    if ((flags & FLAG_CUTOUT) != 0u) {
        clip(tex.a - 0.5);
    }
    // Vertex tint RGB is sRGB-encoded (biome colormap bytes / white); decode to a linear
    // multiplier so the product with the linear albedo matches sRGB-space color multiplication.
    float3 vtint = pow(saturate(i.tint.rgb), 2.2);
    float3 albedo = tex.rgb * vtint;
    float3 n = normalize(i.normal);

    float3 sun_dir = normalize(g_sun_dir.xyz);
    float ndl = saturate(dot(n, sun_dir));

    // Shadow factor darkens only the direct sun term; ambient keeps shaded faces readable.
    float shadow = lerp(1.0, shadow_visibility(i.world_pos, n, ndl), saturate(g_params.z));
    float3 sun = g_sun_color.rgb * (ndl * shadow);

    // Hemisphere ambient: ground bounce at the bottom, sky dome above. The ambient sky color
    // leans on the zenith (the horizon is only a thin band), keeping shaded faces cool/blue.
    float hemi = n.y * 0.5 + 0.5;
    float3 sky_amb = lerp(g_sky_horizon.rgb, g_sky_zenith.rgb, 0.85);
    float3 ambient = lerp(g_ground_color.rgb, sky_amb, hemi) * g_params.y;

    // Per-vertex ambient occlusion from the mesher (0 darkest .. 3 unoccluded), applied to
    // both the sun and ambient terms so crevices stay readable.
    float ao = lerp(0.55, 1.0, saturate((float)(flags & FLAG_AO_MASK) / 3.0));
    float3 color = albedo * (sun + ambient) * ao;

    // --- Emissive blocks (torches, lanterns, glowstone, sea lanterns, froglights, lava, ...):
    // HDR surface emission on top of the normal lit result. g_extra.x is the rig multiplier
    // (around 1.0); EMISSIVE_SURFACE_GAIN lifts it into bloom/ACES range so the block itself
    // glows white-hot at its bright texels while still showing its texture.
    float emissive_gain = max(g_extra.x, 0.0);
    if ((flags & FLAG_EMISSIVE) != 0u) {
        color += albedo * (emissive_gain * EMISSIVE_SURFACE_GAIN);
    }

    // --- Coloured local point lights (block centers): quadratic smooth falloff
    // att = saturate(1 - d^2/r^2)^2, Lambert diffuse, AO-weighted. World space, pre-fog.
    uint light_count = (uint)clamp(g_light_info.x + 0.5, 0.0, (float)MAX_LIGHTS);
    [loop] for (uint li = 0u; li < light_count; li++) {
        float4 lp = g_lights[li * 2u];
        float4 lc = g_lights[li * 2u + 1u];
        float3 ld = lp.xyz - i.world_pos;
        float d2 = dot(ld, ld);
        float r2 = max(lp.w * lp.w, 1e-4);
        float att = saturate(1.0 - d2 / r2);
        att *= att;
        float3 ldir = ld * rsqrt(max(d2, 1e-4));
        float lndl = saturate(dot(n, ldir));
        color += albedo * lc.rgb * (lc.w * att * lndl * ao);
    }

    // --- Backlit foliage translucency: leaves/plants transmit sun light that hits their back
    // face, so a low sun behind a canopy lights the leaves warm green instead of leaving them
    // as dark silhouettes. A small sky-horizon floor keeps shadowed canopy readable at night.
    if ((flags & FLAG_LEAF) != 0u) {
        float leaf_t = clamp(g_extra.y, 0.0, 2.0) * LEAF_TRANSLUCENCY_GAIN;
        float back = saturate(dot(-n, sun_dir) * 0.8 + 0.2);
        // Canopies shadow themselves: soft-transmit half the shadowed sun so camera-facing
        // leaves on the shade side still glow warm green backlit instead of reading black.
        float trans_shadow = lerp(1.0, shadow, 0.5);
        color += albedo * g_sun_color.rgb * (leaf_t * back * trans_shadow);
        color += albedo * g_sky_horizon.rgb * (LEAF_AMBIENT_FLOOR * (0.5 + 0.5 * back));
    }

    // Distance fog toward the linear (pre-tonemap) haze color so distant terrain melts into the
    // sky shader's below-horizon color (both stay linear HDR until the post pass).
    float dist = length(i.world_pos - g_camera_pos.xyz);
    float fog_t = saturate((dist - g_fog.w) / max(g_params.w - g_fog.w, 0.001));
    fog_t = fog_t * fog_t * (3.0 - 2.0 * fog_t);
    color = lerp(color, g_fog.rgb, fog_t);

    // Mist band / cloud sea around the build base.
    color = apply_mist(color, i.world_pos, g_mist_color.w, g_mist.x, g_mist.y, g_sky_extra.y, g_mist_color.rgb);

    // Translucent fallback geometry: blend factor from sampled alpha scaled so it reads as clear
    // glass instead of opaque; opaque/cutout output alpha is ignored (blend off).
    float alpha = tex.a;
    if ((flags & FLAG_TRANSLUCENT) != 0u) {
        alpha = saturate(tex.a) * TRANSLUCENT_ALPHA;
    }

    // Linear HDR output (pre-exposure, pre-tonemap): the post pass owns exposure + ACES + grade.
    return float4(color, alpha);
}
