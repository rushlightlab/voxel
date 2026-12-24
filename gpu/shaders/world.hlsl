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
//     (backlit sun translucency + small sky-ambient floor), bit 7 = metal family (storage /
//     copper / quartz / prismarine; albedo-tinted F0 + env/sun sheen, diffuse * 0.35).
//   * Micro-PBR (realism pass 5): derived relief normal from neighbor albedo luminance (texel
//     step from the texture dimensions), micro Blinn-Phong specular (F0 0.04, gated by texture
//     contrast), and caustics below g_water2.y (water_level) driven by g_water.w.
//   * Local lights: cbuffer b3 holds up to 64 world-space coloured point lights (pos.xyz +
//     radius, color.rgb + intensity); g_light_info.x = active count. Diffuse attenuation
//     (1 - d^2/r^2)^2 with Lambert ndl, added to the lit colour before fog.
//   * Vertex `tint` RGB is an sRGB-encoded color multiplier (biome grass/foliage/water tints,
//     or white); the PS decodes sRGB -> linear before multiplying the linear albedo.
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

// Must match VxSceneGpu in gpu/native/vx_internal.h (544 bytes, float4-aligned fields).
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
    float4 g_water;       // x micro_pbr, y water_wave, z water_reflection, w caustics
    float4 g_water2;      // x foam, y water_level (<= -900 = none), z fxaa, w reserved
    float4 g_clouds;      // x cloud_altitude, y cloud_thickness, z particle_kind, w particle_amount (unused here)
    float4 g_particles;   // x particle_size, y particle_speed, z particle_bokeh, w reserved (unused here)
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
static const uint FLAG_METAL = 128u;
static const uint MAX_LIGHTS = 64u;
static const float LUMA_R = 0.2126;
static const float LUMA_G = 0.7152;
static const float LUMA_B = 0.0722;
static const float MICRO_BUMP = 2.2;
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

// Shared procedural caustics (same function in water.hlsl): two domain-warped wave layers
// whose near-zero contours form a bright web of light filaments on submerged surfaces.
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

// Exact IEC 61966-2-1 sRGB -> linear decode for vertex biome tints.
float3 srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((max(c, float3(0.0, 0.0, 0.0)) + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

float4 world_ps(WorldVSOut i) : SV_Target {
    // Precompute screen-space UV and position derivatives in uniform control flow (before
    // cutout clip or micro_on branching) so SampleGrad has valid 2x2 quad gradients.
    float2 duv_dx = ddx(i.uv);
    float2 duv_dy = ddy(i.uv);
    float3 dpos_dx = ddx(i.world_pos);
    float3 dpos_dy = ddy(i.world_pos);

    // _SRGB texture array sample -> linear albedo. Cutout geometry discards texels below 0.5
    // alpha (leaves, plants, flowers); opaque/cutout/translucent compare alpha exactly here.
    float4 tex = g_albedo.Sample(g_sampler, float3(i.uv, (float)i.layer));
    uint flags = i.flags;
    if ((flags & FLAG_CUTOUT) != 0u) {
        clip(tex.a - 0.5);
    }
    // Vertex tint RGB is sRGB-encoded (biome colormap bytes / white); decode to a linear
    // multiplier so the product with the linear albedo matches sRGB-space color multiplication.
    float3 vtint = srgb_to_linear(saturate(i.tint.rgb));
    float3 albedo = tex.rgb * vtint;
    float3 ng = normalize(i.normal);
    float3 n = ng;

    // --- Derived relief normal from neighbor albedo luminance (micro-PBR). Texel step comes
    // from the texture-array dimensions so 16x16 vanilla and HD packs both work. Foliage and
    // translucent fallback geometry keep their geometric normal.
    float micro = clamp(g_water.x, 0.0, 2.0);
    float metal = (flags & FLAG_METAL) != 0u ? 1.0 : 0.0;
    bool micro_on = micro > 0.001 && (flags & (FLAG_LEAF | FLAG_TRANSLUCENT)) == 0u;
    float hU = 0.0;
    float hV = 0.0;
    if (micro_on) {
        uint tw, th, tl;
        g_albedo.GetDimensions(tw, th, tl);
        float2 texel = 1.0 / float2((float)max(tw, 1u), (float)max(th, 1u));
        float2 uv = i.uv;
        float3 luma3 = float3(LUMA_R, LUMA_G, LUMA_B);
        float lU1 = dot(g_albedo.SampleGrad(g_sampler, float3(uv + float2(texel.x, 0.0), (float)i.layer), duv_dx, duv_dy).rgb, luma3);
        float lU0 = dot(g_albedo.SampleGrad(g_sampler, float3(uv - float2(texel.x, 0.0), (float)i.layer), duv_dx, duv_dy).rgb, luma3);
        float lV1 = dot(g_albedo.SampleGrad(g_sampler, float3(uv + float2(0.0, texel.y), (float)i.layer), duv_dx, duv_dy).rgb, luma3);
        float lV0 = dot(g_albedo.SampleGrad(g_sampler, float3(uv - float2(0.0, texel.y), (float)i.layer), duv_dx, duv_dy).rgb, luma3);
        if (tex.a >= 0.5) {
            hU = lU1 - lU0;
            hV = lV1 - lV0;
        }
        // Tangent frame from screen-space UV/position derivatives (fallback to face basis).
        float det = duv_dx.x * duv_dy.y - duv_dx.y * duv_dy.x;
        float3 T, B;
        if (abs(det) > 1e-8) {
            float inv_det = rcp(det);
            float3 t_raw = (dpos_dx * duv_dy.y - dpos_dy * duv_dx.y) * inv_det;
            t_raw -= ng * dot(t_raw, ng);
            float t_len2 = dot(t_raw, t_raw);
            if (t_len2 > 1e-8) {
                T = t_raw * rsqrt(t_len2);
                float3 b_raw = (dpos_dy * duv_dx.x - dpos_dx * duv_dy.x) * inv_det;
                float sign_b = (dot(cross(ng, T), b_raw) < 0.0) ? -1.0 : 1.0;
                B = cross(ng, T) * sign_b;
            } else {
                float3 upv = abs(ng.y) < 0.95 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
                T = normalize(cross(upv, ng));
                B = cross(ng, T);
            }
        } else {
            float3 upv = abs(ng.y) < 0.95 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
            T = normalize(cross(upv, ng));
            B = cross(ng, T);
        }
        n = normalize(ng - (micro * MICRO_BUMP) * (hU * T + hV * B));
    }

    float3 sun_dir = normalize(g_sun_dir.xyz);
    float ndl = saturate(dot(n, sun_dir));
    float ndl_geo = saturate(dot(ng, sun_dir));

    // Shadow factor darkens only the direct sun term; skip the 9-tap PCF lookup when shadows
    // are disabled or the face is geometrically turned away from the sun.
    float shadow_str = saturate(g_params.z);
    float shadow = 1.0;
    if (shadow_str > 0.001) {
        if (ndl_geo > 0.001) {
            shadow = lerp(1.0, shadow_visibility(i.world_pos, ng, ndl_geo), shadow_str);
        } else {
            shadow = 1.0 - shadow_str;
        }
    }
    float3 sun = g_sun_color.rgb * (ndl * shadow);

    // Hemisphere ambient: ground bounce at the bottom, sky dome above. The ambient sky color
    // leans on the zenith (the horizon is only a thin band), keeping shaded faces cool/blue.
    float hemi = n.y * 0.5 + 0.5;
    float3 sky_amb = lerp(g_sky_horizon.rgb, g_sky_zenith.rgb, 0.85);
    float3 ambient = lerp(g_ground_color.rgb, sky_amb, hemi) * g_params.y;

    // Per-vertex ambient occlusion from the mesher (0 darkest .. 3 unoccluded), applied to
    // both the sun and ambient terms so crevices stay readable.
    float ao = lerp(0.55, 1.0, saturate((float)(flags & FLAG_AO_MASK) / 3.0));
    // Metals keep only 35% of the diffuse term (the rest is specular/env reflection).
    float diffuse_scale = lerp(1.0, 0.35, metal);
    float3 color = albedo * (sun + ambient) * (ao * diffuse_scale);

    // --- Micro specular: soft Blinn-Phong sheen for dielectrics (F0 0.04, lobe width driven
    // by texture contrast), a strong albedo-tinted sun lobe + sky env reflection for metals.
    if (micro_on) {
        float detail = saturate((abs(hU) + abs(hV)) * 2.5);
        float3 V = normalize(g_camera_pos.xyz - i.world_pos);
        float3 H = normalize(V + sun_dir);
        float ndh = saturate(dot(n, H));
        float ndv = saturate(dot(n, V));
        float shin = lerp(lerp(44.0, 110.0, detail), 72.0, metal);
        float lobe = pow(ndh, shin) * ((shin + 8.0) * 0.125);
        float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metal);
        float gain = micro * lerp(0.55, 1.05, detail) * lerp(1.0, 2.4, metal);
        color += F0 * g_sun_color.rgb * (lobe * ndl * shadow * gain);
        if (metal > 0.5) {
            float3 Rv = reflect(-V, n);
            float3 env = lerp(g_sky_horizon.rgb, g_sky_zenith.rgb, saturate(Rv.y * 0.5 + 0.5));
            float3 F_metal = lerp(albedo, float3(1.0, 1.0, 1.0), pow(1.0 - ndv, 5.0));
            color += F_metal * env * (0.50 * micro);
        }
    }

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
        float3 ld = lp.xyz - i.world_pos;
        float d2 = dot(ld, ld);
        float r2 = max(lp.w * lp.w, 1e-4);
        if (d2 >= r2) continue;
        float4 lc = g_lights[li * 2u + 1u];
        float att = 1.0 - d2 / r2;
        att *= att;
        float3 ldir = ld * rsqrt(max(d2, 1e-4));
        float lndl = saturate(dot(n, ldir));
        color += albedo * lc.rgb * (lc.w * att * lndl * (ao * diffuse_scale));
    }

    // --- Underwater caustics (below the loaded region's highest water surface): animated
    // caustic web * sun colour * shadow, fading with depth below the water level. g_water.w is
    // the rig multiplier (0..1.5); g_water2.y is water_level (<= -900 disables the branch).
    float caustics = clamp(g_water.w, 0.0, 1.5);
    float water_level = g_water2.y;
    if (caustics > 0.001 && water_level > -900.0 && i.world_pos.y < water_level - 0.05) {
        float wdepth = water_level - i.world_pos.y;
        float dfade = exp(-wdepth * 0.28) * smoothstep(0.0, 0.20, wdepth);
        float ca = caustic_pattern(i.world_pos.xz, g_sky_extra.y);
        float facing = 0.35 + 0.65 * saturate(ng.y);
        color += albedo * g_sun_color.rgb * (ca * caustics * dfade * shadow * facing * 0.8);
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
    // Transparent backdrop (g_mist.z == 4): the alpha channel is scene coverage, so every
    // surviving fragment (cutout pixels below 0.5 were clipped above) is opaque coverage.
    if ((uint)(g_mist.z + 0.5) == 4u) {
        alpha = 1.0;
    }

    // Linear HDR output (pre-exposure, pre-tonemap): the post pass owns exposure + ACES + grade.
    return float4(color, alpha);
}
