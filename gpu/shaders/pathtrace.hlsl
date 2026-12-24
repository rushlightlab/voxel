// Voxel DXR 1.1 path-tracing library (gpu/shaders/pathtrace.hlsl -> native/pathtrace_dxil.inc).
// Compiled offline with `dxc -T lib_6_3` and consumed by a D3D12 raytracing state object
// (exports: RayGen, Miss, ClosestHit, AnyHit; hit group "TriangleHitGroup" = AnyHit+ClosestHit).
//
// Transport: unidirectional iterative path tracing with next-event estimation.
//   - RayGen owns the whole path loop (no recursive TraceRay in hit shaders): each bounce traces
//     one ray with a 72-byte HitData payload, ClosestHit only fetches/decodes the hit and
//     RayGen performs shading, shadow rays, throughput updates and the next-ray loop. MaxTrace
//     recursion depth is 2 (RayGen -> hit or RayGen -> shadow any-hit), not 8.
//   - sample batching: each DispatchRays runs `g_sky_extra.w` samples per pixel (base index in
//     g_pt.w), accumulating the batch locally and writing g_acc once per batch.
//   - primary ray from the still camera (perspective or orthographic via inv_view_proj)
//   - sun: cone-sampled direction (soft penumbra) + shadow ray (cutout-aware AnyHit)
//   - local point lights: up to 64 coloured lights; stochastic NEE picks 1-2 lights weighted by
//     attenuation * intensity * NdotL (weight sum W, contribution weighted by W / picks) and
//     traces shortened shadow rays so the emissive block housing a light does not shadow itself
//   - diffuse Lambert direct NEE with 1/PI normalization (multiplied by PT_DIFFUSE_COMP = PI,
//     the brightness calibration that keeps the old/raster look) and cosine-weighted indirect
//     bounces (throughput *= albedo, since BRDF*cos/pdf = albedo) up to g_pt.z bounces
//   - metal (flag 0x80) indirect bounce uses GGX importance sampling around N with Fresnel
//     throughput; non-metal keeps the cosine-weighted diffuse bounce
//   - textured albedo (sRGB Texture2DArray), sRGB vertex tint decode, AO bits, emissive flag,
//     backlit leaf translucency, translucent water/glass dielectric approximation
//   - miss: analytic sky (gradient / sun halo+disc / moon / stars / below-horizon haze) or the
//     still backdrop overrides (StudioWhite / Solid / Gradient / Transparent). Primary misses
//     march the 14-step cloud slab and below-horizon mist ray; indirect (depth > 0) misses use
//     the cheap analytic sky without the cloud slab.
//   - accumulation: RayGen writes g_acc on batch base 0, adds on later batches; a raster resolve
//     pass (pathtrace_resolve.hlsl) divides by the sample count into the still's linear HDR
//     target and the existing post chain does bloom/tonemap/grade/overlay.
//
// Global root signature (see create_pt_pipeline in vx_gpu.c):
//   b0 root CBV  : PtScene (352 B, per-batch slot)
//   b1 root CBV  : PtLights (2048 B, 64 x (pos.xyz, radius) / (color.rgb, intensity))
//   t0 root SRV  : StructuredBuffer<PtVertex>   unified vertex buffer (32 B / vertex)
//   t1 root SRV  : Buffer<uint>                 unified index buffer (local indices per mesh)
//   t2 root SRV  : StructuredBuffer<PtMeshRecord> one 64 B record per TLAS instance (draw)
//   t3/t4 table  : Texture2DArray<float4> albedo + RaytracingAccelerationStructure TLAS
//   u0 root UAV  : RWStructuredBuffer<float4> accumulation (W*H, rgb = summed radiance, a = coverage)
//   u1 root UAV  : RWStructuredBuffer<float4> guide0 (W*H: world geometric normal xyz, hit distance)
//   u2 root UAV  : RWStructuredBuffer<float4> guide1 (W*H: linear albedo rgb, coverage 0/1)
//   s0 static sampler: trilinear wrap/clamp (same as the world PSO)
// Guides are written on absolute sample 0 only (g_clouds.w > 0.5 gates the denoiser); the
// à-trous denoiser (pt_denoise.hlsl) consumes them before pathtrace_resolve.hlsl resolves.
// g_pt.w = batch base sample index; g_sky_extra.w = samples per batch (1..16);
// g_pt2.w = cloud cover; g_clouds = (altitude, thickness, speed, pt_denoise flag).
//
// Physical diffuse calibration: direct diffuse NEE uses albedo/PI * NdotL; PT_DIFFUSE_COMP = PI
// cancels the 1/PI (matching the old PT and raster direct-sun units so overall brightness stays
// within a few percent). Specular uses the GGX BRDF*NdotL factor once (ggx_spec already includes
// NdotL).

cbuffer PtScene : register(b0) {
    column_major float4x4 g_inv_view_proj; // 0    camera clip -> world (inverse view-proj)
    float4 g_camera_pos;   // 64  xyz = eye position, w = reserved
    float4 g_sun_dir;      // 80  xyz = unit vector toward the sun
    float4 g_sun_color;    // 96  rgb = linear sun radiance
    float4 g_sky_zenith;   // 112 rgb = linear zenith radiance
    float4 g_sky_horizon;  // 128 rgb = linear horizon radiance
    float4 g_ground_color; // 144 rgb = linear ground bounce
    float4 g_fog;          // 160 rgb = fog colour, w = fog start (blocks)
    float4 g_fog2;         // 176 x = fog end (blocks), yzw reserved
    float4 g_mist_color;   // 192 rgb = mist colour, w = mist density
    float4 g_mist;         // 208 x = mist base Y, y = mist falloff, z = backdrop kind (0..4), w = ortho (0/1)
    float4 g_moon;         // 224 xyz = unit vector toward the moon, w = moon intensity
    float4 g_sky_extra;    // 240 x = stars, y = time seconds, z = aspect, w = samples per batch
    float4 g_backdrop_a;   // 256 rgb = backdrop colour A
    float4 g_backdrop_b;   // 272 rgb = backdrop colour B
    float4 g_extra;        // 288 x = emissive_gain, y = leaf_translucency, z = ambient_strength, w = water_level
    float4 g_pt;           // 304 x = width, y = height, z = pt_bounces (1..4), w = batch base sample index
    float4 g_pt2;          // 320 x = active light count (0..64), y = sun cone cos (max), z = water_wave, w = cloud_cover
    float4 g_clouds;       // 336 x = cloud_altitude, y = cloud_thickness, z = cloud_speed, w = pt_denoise flag
};

cbuffer PtLights : register(b1) {
    float4 g_lights[128]; // 64 x (pos.xyz, radius), (color.rgb, intensity)
};

struct PtVertex {
    float3 pos;    // 0  local-space position
    uint nflags;   // 12 normal i8x3 + flags u8 (byte 3)
    float2 uv;     // 16
    uint layer;    // 24 texture array slice
    uint tint;     // 28 RGBA8, RGB sRGB-encoded multiplier
}; // 32 bytes

struct PtMeshRecord {
    uint index_offset;  // 0  offset into g_indices (uint32 units)
    uint vertex_offset; // 4  offset into g_vertices (vertex units)
    uint tri_count;     // 8
    uint pad;           // 12
    float4 r0;          // 16 model matrix row 0 (world = r0*x + r1*y + r2*z + w)
    float4 r1;          // 32
    float4 r2;          // 48
}; // 64 bytes

// Hit data written by ClosestHit/Miss and consumed by RayGen's iterative loop (72 bytes; also
// used as the shadow-ray payload with RAY_FLAG_SKIP_CLOSEST_HIT_SHADER). RayGen owns radiance,
// throughput, rng and bounce depth as locals; only the hit/miss fields cross the TraceRay call.
struct Payload {
    float3 pos;          // 0  hit world position
    float3 normal;       // 12 hit world geometric normal, faceforwarded against the incoming ray
    float3 albedo;       // 24 linear albedo (texture * tint)
    float3 sky;          // 36 miss radiance (full sky on primary, cheap analytic sky on bounces)
    float primary_t;     // 48 RayTCurrent() of the primary hit (fog/mist)
    uint flags;          // 52 bit0 hit, bit1 shadow ray, bit2 shadow blocked, bit3 miss, bit4 write guides
    uint mat_flags;      // 56 vertex material flags (AO/cutout/translucent/water/emissive/leaf/metal)
    uint depth;          // 60 current bounce depth (0 = primary)
    uint sample_index;   // 64 absolute sample index (sky/cloud jitter, guide gate)
    uint pad;            // 68
}; // 72 bytes

StructuredBuffer<PtVertex> g_vertices : register(t0);
StructuredBuffer<uint> g_indices : register(t1);
StructuredBuffer<PtMeshRecord> g_recs : register(t2);
Texture2DArray<float4> g_albedo : register(t3);
RaytracingAccelerationStructure g_tlas : register(t4);
RWStructuredBuffer<float4> g_acc : register(u0);
RWStructuredBuffer<float4> g_guide0 : register(u1);
RWStructuredBuffer<float4> g_guide1 : register(u2);
SamplerState g_samp : register(s0);

static const float PT_PI = 3.14159265358979;
static const float PT_INV_PI = 0.31830988618379;
static const float PT_RAY_MAX = 10000.0;
// Direct diffuse calibration: multiply Lambert direct NEE (albedo/PI) by PI so its brightness
// matches the old PT and raster direct-sun units (mean-luminance calibrated, see README).
static const float PT_DIFFUSE_COMP = 3.14159265358979;

// ---------------------------------------------------------------------------
// RNG + sampling helpers
// ---------------------------------------------------------------------------

uint pcg_hash(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float rnd(inout uint s) {
    s = s * 747796405u + 2891336453u;
    uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    w = (w >> 22u) ^ w;
    return (float)(w >> 8u) * (1.0 / 16777216.0);
}

float halton(uint index, uint base) {
    float f = 1.0;
    float r = 0.0;
    uint i = index;
    float b = (float)base;
    while (i > 0u) {
        f = f / b;
        r = r + f * (float)(i % base);
        i = i / base;
    }
    return r;
}

void onb(float3 n, out float3 t, out float3 b) {
    float s = n.z >= 0.0 ? 1.0 : -1.0;
    float a = -1.0 / (s + n.z);
    float c = n.x * n.y * a;
    t = float3(1.0 + s * n.x * n.x * a, s * c, -s * n.x);
    b = float3(c, s + n.y * n.y * a, -s * n.y);
}

float3 sample_cone(float3 dir, float cos_max, inout uint rng) {
    float u1 = rnd(rng);
    float u2 = rnd(rng);
    float cos_t = lerp(1.0, cos_max, u1);
    float sin_t = sqrt(max(0.0, 1.0 - cos_t * cos_t));
    float phi = 2.0 * PT_PI * u2;
    float3 t, b;
    onb(dir, t, b);
    return normalize(dir * cos_t + (t * cos(phi) + b * sin(phi)) * sin_t);
}

float3 cosine_hemisphere(float3 n, inout uint rng) {
    float u1 = rnd(rng);
    float u2 = rnd(rng);
    float phi = 2.0 * PT_PI * u1;
    float r = sqrt(u2);
    float x = r * cos(phi);
    float y = r * sin(phi);
    float z = sqrt(max(0.0, 1.0 - u2));
    float3 t, b;
    onb(n, t, b);
    return normalize(t * x + b * y + n * z);
}

// ---------------------------------------------------------------------------
// Vertex decode
// ---------------------------------------------------------------------------

float3 decode_normal(uint nf) {
    int ix = (int)(nf & 0xFFu);
    int iy = (int)((nf >> 8u) & 0xFFu);
    int iz = (int)((nf >> 16u) & 0xFFu);
    if (ix > 127) ix -= 256;
    if (iy > 127) iy -= 256;
    if (iz > 127) iz -= 256;
    return float3((float)ix, (float)iy, (float)iz) * (1.0 / 127.0);
}

uint decode_flags(uint nf) { return (nf >> 24u) & 0xFFu; }

float3 decode_tint(uint tint) {
    float r = (float)(tint & 0xFFu) * (1.0 / 255.0);
    float g = (float)((tint >> 8u) & 0xFFu) * (1.0 / 255.0);
    float b = (float)((tint >> 16u) & 0xFFu) * (1.0 / 255.0);
    return pow(saturate(float3(r, g, b)), 2.2);
}

struct TriData {
    float3 lpos;
    float3 lnrm;
    float2 uv;
    uint layer;
    uint tint;
    uint flags;
    float3 pos;
    float3 ng;
};

TriData fetch_tri(uint inst, uint prim, float2 bary) {
    PtMeshRecord rec = g_recs[inst];
    uint base = rec.index_offset + prim * 3u;
    uint i0 = g_indices[base];
    uint i1 = g_indices[base + 1u];
    uint i2 = g_indices[base + 2u];
    PtVertex v0 = g_vertices[rec.vertex_offset + i0];
    PtVertex v1 = g_vertices[rec.vertex_offset + i1];
    PtVertex v2 = g_vertices[rec.vertex_offset + i2];
    float w1 = bary.x;
    float w2 = bary.y;
    float w0 = 1.0 - w1 - w2;
    TriData d;
    d.lpos = v0.pos * w0 + v1.pos * w1 + v2.pos * w2;
    d.lnrm = normalize(decode_normal(v0.nflags) * w0 + decode_normal(v1.nflags) * w1 + decode_normal(v2.nflags) * w2);
    d.uv = v0.uv * w0 + v1.uv * w1 + v2.uv * w2;
    d.layer = v0.layer;
    d.tint = v0.tint;
    d.flags = decode_flags(v0.nflags);
    float4 lp = float4(d.lpos, 1.0);
    d.pos = float3(dot(rec.r0, lp), dot(rec.r1, lp), dot(rec.r2, lp));
    d.ng = normalize(float3(dot(rec.r0.xyz, d.lnrm), dot(rec.r1.xyz, d.lnrm), dot(rec.r2.xyz, d.lnrm)));
    return d;
}

// ---------------------------------------------------------------------------
// Sky / backdrop: same analytic formulas as sky.hlsl + the same ray-marched volumetric cloud
// slab (14 jittered steps, 3 sun-transmittance taps, powder/ambient/silver lining) + mist band.
// ---------------------------------------------------------------------------

float hash31s(float3 p) {
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float value_noise3s(float3 p) {
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31s(i);
    float n100 = hash31s(i + float3(1.0, 0.0, 0.0));
    float n010 = hash31s(i + float3(0.0, 1.0, 0.0));
    float n110 = hash31s(i + float3(1.0, 1.0, 0.0));
    float n001 = hash31s(i + float3(0.0, 0.0, 1.0));
    float n101 = hash31s(i + float3(1.0, 0.0, 1.0));
    float n011 = hash31s(i + float3(0.0, 1.0, 1.0));
    float n111 = hash31s(i + float3(1.0, 1.0, 1.0));
    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    return lerp(lerp(nx00, nx10, f.y), lerp(nx01, nx11, f.y), f.z);
}

float cloud_fbm_p(float3 p) {
    float sum = 0.0;
    float amp = 0.5;
    [unroll] for (int i = 0; i < 3; i++) {
        sum += amp * value_noise3s(p);
        p = p * 2.03 + float3(17.3, 9.1, 5.7);
        amp *= 0.5;
    }
    return sum / 0.875;
}

float cloud_fbm2_p(float3 p) {
    float sum = 0.0;
    float amp = 0.6;
    [unroll] for (int i = 0; i < 2; i++) {
        sum += amp * value_noise3s(p);
        p = p * 2.07 + float3(11.9, 23.3, 7.1);
        amp *= 0.4;
    }
    return sum / 0.84;
}

float cloud_height_profile_p(float h) {
    return smoothstep(0.0, 0.18, h) * (1.0 - smoothstep(0.50, 0.96, h));
}

float cloud_density_p(float3 p, float base, float thick, float cover, float2 wind, bool cheap) {
    float h = (p.y - base) / max(thick, 1.0);
    if (h <= 0.0 || h >= 1.0) return 0.0;
    float hp = cloud_height_profile_p(h);
    if (hp <= 0.001) return 0.0;
    float3 q = float3(p.x + wind.x, p.y * 0.78, p.z + wind.y) * 0.024;
    float n = cheap ? cloud_fbm2_p(q) : cloud_fbm_p(q);
    float thr = lerp(0.74, 0.24, cover);
    float spread = lerp(0.26, 0.10, saturate(cover));
    float d = smoothstep(thr, thr + spread, n);
    return d * hp;
}

// Mist band helpers (same formula as world.hlsl apply_mist: exponential height falloff * drift wisp).
float mist_hash2(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float mist_noise2(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mist_hash2(i);
    float b = mist_hash2(i + float2(1.0, 0.0));
    float c = mist_hash2(i + float2(0.0, 1.0));
    float d = mist_hash2(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float mist_wisp(float3 p, float time_s) {
    return 0.78 + 0.44 * mist_noise2(p.xz * 0.11 + float2(time_s * 0.05, -time_s * 0.035));
}

// Primary hit mist: exact raster formula evaluated at the hit world position.
float3 mist_at_hit(float3 color, float3 world_pos) {
    float dens = g_mist_color.w;
    if (dens <= 0.0005) return color;
    float falloff = max(g_mist[1], 0.01);
    float h = max(world_pos.y - g_mist[0], 0.0);
    float f = dens * exp(-h / falloff);
    f = clamp(f * mist_wisp(world_pos, g_sky_extra.y), 0.0, 0.97);
    return lerp(color, g_mist_color.rgb, f);
}

// Primary miss mist / cloud sea: integrate the height fog along the ray (12 jittered steps,
// extinction = density * exp(-h/falloff) * wisp * 0.10/block) so downward rays below the slab
// become a solid mist sea and near-horizon rays get a soft band.
float3 mist_ray_color(float3 sky_col, float3 origin, float3 dir, uint2 px, float sample_idx) {
    float dens = g_mist_color.w;
    if (dens <= 0.0005) return sky_col;
    float base = g_mist[0];
    float falloff = max(g_mist[1], 0.01);
    float ttime = g_sky_extra.y;
    const float TMAX = 220.0;
    const int STEPS = 12;
    float dt = TMAX / (float)STEPS;
    float jit = frac(sin(dot(px + float2(sample_idx * 7.31, sample_idx * 3.17), float2(12.9898, 78.233))) * 43758.5453);
    float tcur = dt * jit;
    float tau = 0.0;
    [loop] for (int s = 0; s < STEPS; s++) {
        float3 p = origin + dir * tcur;
        float h = max(p.y - base, 0.0);
        float d = dens * exp(-h / falloff);
        tau += d * mist_wisp(p, ttime) * dt;
        tcur += dt;
    }
    float T = exp(-tau * 0.10);
    return lerp(g_mist_color.rgb, sky_col, T);
}

// Deterministic sky guide feature for the denoiser (sample 0 primary misses only): cloud opacity
// along the ray from a fixed 8-step march, so the a-trous filter preserves cloud edges instead of
// smearing the whole sky (miss guides otherwise share normal 0 / albedo 0 / far distance).
float sky_cloud_alpha_guide(float3 dir, float3 origin) {
    float cover = saturate(g_pt2.w);
    float base = g_clouds.x;
    float thick = g_clouds.y;
    if (cover <= 0.01 || thick <= 1.0 || abs(dir.y) <= 0.0005) return 0.0;
    float cloud_top = base + thick;
    float inv_y = 1.0 / dir.y;
    float t0 = (base - origin.y) * inv_y;
    float t1 = (cloud_top - origin.y) * inv_y;
    if (t0 > t1) {
        float tmp = t0;
        t0 = t1;
        t1 = tmp;
    }
    t0 = max(t0, 0.0);
    float tmax = 720.0;
    if (t1 <= t0 + 0.01 || t0 >= tmax) return 0.0;
    t1 = min(t1, tmax);
    float fade = smoothstep(0.0, 0.075, abs(dir.y)) * (1.0 - smoothstep(tmax * 0.74, tmax, t0));
    if (fade <= 0.001) return 0.0;
    float dt = (t1 - t0) / 8.0;
    float time_s = g_sky_extra.y;
    float wind_s = time_s * g_clouds.z * 12.0;
    float2 wind = float2(0.90, 0.40) * wind_s;
    float tcur = t0 + dt * 0.5;
    float trans = 1.0;
    [loop] for (int s = 0; s < 8; s++) {
        float3 p = origin + dir * tcur;
        float dens = cloud_density_p(p, base, thick, cover, wind, false);
        if (dens > 0.002) {
            float a = 1.0 - exp(-dens * dt * 0.048);
            trans *= (1.0 - a);
            if (trans < 0.015) break;
        }
        tcur += dt;
    }
    return (1.0 - trans) * fade;
}

float3 sky_color(float3 dir, float3 origin, float jitter, bool cheap) {
    uint kind = (uint)(g_mist.z + 0.5);
    if (kind != 0u) {
        if (kind == 4u) return float3(0.0, 0.0, 0.0);
        float3 back = g_backdrop_a.rgb;
        if (kind == 1u) {
            back = float3(2.05, 2.05, 2.10);
        } else if (kind == 3u) {
            float gy = saturate(dir.y * 0.5 + 0.5);
            gy = gy * gy * (3.0 - 2.0 * gy);
            back = lerp(g_backdrop_b.rgb, g_backdrop_a.rgb, gy);
        }
        return back;
    }
    float3 sun_dir = normalize(g_sun_dir.xyz);
    float3 sun_col = g_sun_color.rgb;
    float3 zenith = g_sky_zenith.rgb;
    float3 horizon = g_sky_horizon.rgb;
    float time_s = g_sky_extra.y;
    float up = dir.y;
    float t = pow(saturate(up), 0.32);
    float3 col = lerp(horizon, zenith, t);
    float below = saturate(-up * 1.8);
    below = below * below * (3.0 - 2.0 * below);
    col = lerp(col, g_fog.rgb, below);
    float sun_cos = saturate(dot(dir, sun_dir));
    float2 dh = normalize(dir.xz + float2(1e-5, 0.0));
    float2 sh = normalize(sun_dir.xz + float2(1e-5, 0.0));
    float az = saturate(dot(dh, sh));
    float horizon_band = pow(1.0 - saturate(abs(up)), 3.0);
    float3 sun_tint = sun_col / max(max(sun_col.r, sun_col.g), max(sun_col.b, 1e-4));
    col += sun_tint * (pow(az, 3.0) * horizon_band * 0.42);
    float halo = pow(sun_cos, 12.0) * 0.10 + pow(sun_cos, 90.0) * 0.45;
    col += sun_col * halo;
    float disc = smoothstep(0.99975, 0.99993, sun_cos);
    col += sun_col * disc * 6.0;
    float moon_intensity = saturate(g_moon.w);
    if (moon_intensity > 0.001) {
        float3 moon_dir = normalize(g_moon.xyz);
        float mcos = saturate(dot(dir, moon_dir));
        float moon_vis = smoothstep(-0.015, 0.05, up);
        float mdisc = smoothstep(0.99958, 0.99986, mcos);
        float3 mq = floor(dir * 420.0);
        float maria = 0.80 + 0.20 * hash31s(mq + 3.0);
        float mglow = pow(mcos, 120.0) * 0.20 + pow(mcos, 22.0) * 0.025;
        col += float3(0.80, 0.87, 1.0) * (mdisc * 2.5 * maria + mglow) * moon_intensity * moon_vis;
    }
    float night = smoothstep(0.06, -0.12, sun_dir.y);
    float stars_k = saturate(g_sky_extra.x);
    if (night * stars_k > 0.001) {
        float above = saturate(up * 5.0);
        float3 q1 = dir * 300.0;
        float3 i1 = floor(q1);
        float3 f1 = frac(q1) - 0.5;
        float h1 = hash31s(i1);
        float spot1 = smoothstep(0.50, 0.06, length(f1));
        float star1 = step(0.9875, h1) * (0.35 + 0.65 * hash31s(i1 + 17.0)) * spot1;
        float3 q2 = dir * 125.0;
        float3 i2 = floor(q2);
        float3 f2 = frac(q2) - 0.5;
        float h2 = hash31s(i2 + 5.0);
        float spot2 = smoothstep(0.46, 0.05, length(f2));
        float star2 = step(0.9915, h2) * (1.1 + 0.9 * hash31s(i2 + 29.0)) * spot2;
        float tw1 = 0.78 + 0.22 * sin(time_s * 1.7 + h1 * 61.0);
        float tw2 = 0.82 + 0.18 * sin(time_s * 1.1 + h2 * 43.0);
        float3 star_col = lerp(float3(0.72, 0.82, 1.0), float3(1.0, 0.92, 0.82), hash31s(i1 + 41.0));
        col += star_col * (star1 * tw1 * 0.80 + star2 * tw2 * 1.55) * night * stars_k * above;
    }
    // --- Volumetric cloud slab (same march as sky.hlsl; 14 jittered steps) ---
    float cover = saturate(g_pt2.w);
    float cloud_base = g_clouds.x;
    float cloud_thick = g_clouds.y;
    if (!cheap && cover > 0.01 && cloud_thick > 1.0 && abs(up) > 0.0005) {
        float cloud_top = cloud_base + cloud_thick;
        float inv_y = 1.0 / up;
        float t0 = (cloud_base - origin.y) * inv_y;
        float t1 = (cloud_top - origin.y) * inv_y;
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
                const int STEPS = 14;
                float slab = t1 - t0;
                float dt = slab / (float)STEPS;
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
                float wind_s = time_s * g_clouds.z * 12.0;
                float2 wind = float2(0.90, 0.40) * wind_s;
                float sun_step = max(cloud_thick * 0.16, 5.0);
                float sun_cos_c = saturate(dot(dir, sun_dir));
                float tcur = t0 + dt * jitter;
                float trans = 1.0;
                float3 acc = float3(0.0, 0.0, 0.0);
                [loop] for (int s = 0; s < STEPS; s++) {
                    float3 p = origin + dir * tcur;
                    float dens = cloud_density_p(p, cloud_base, cloud_thick, cover, wind, false);
                    if (dens > 0.002) {
                        float h = saturate((p.y - cloud_base) / cloud_thick);
                        float tau = 0.0;
                        [unroll] for (int k = 1; k <= 3; k++) {
                            float3 lp = p + L * (sun_step * (float)k);
                            tau += cloud_density_p(lp, cloud_base, cloud_thick, cover, wind, true);
                        }
                        tau *= sun_step;
                        float sun_t = exp(-tau * 0.075);
                        float powder = 1.0 - exp(-dens * 4.0);
                        float3 lit = ambient * (0.58 + 0.42 * h)
                                   + Lcol * (sun_t * (0.45 + 0.55 * powder) * 1.05);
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
    if (cheap && cover > 0.01 && cloud_thick > 1.0 && up > 0.0005) {
        // Cheap analytic cloud-lit sky for indirect bounces (no 14-step march): restores the warm
        // diffuse cloud radiance of the slab so indirect sky lighting matches the primary sky's
        // energy/colour without the volumetric march.
        float hfade = smoothstep(0.0, 0.075, up);
        float moon_k_c = saturate(g_moon.w);
        float day_gate_c = smoothstep(-0.04, 0.05, sun_dir.y);
        float3 Lc = sun_col;
        if (sun_dir.y < 0.03 && moon_k_c > 0.001) {
            Lc = sun_col * 0.8 + float3(0.42, 0.52, 0.85) * (0.35 * moon_k_c);
        }
        float3 amb_sky_c = lerp(horizon, zenith, 0.70);
        float3 ambient_c = amb_sky_c * 0.62 + g_ground_color.rgb * 0.09;
        float3 cloud_lit = ambient_c * 0.80 + Lc * 0.42
                         + sun_tint * (pow(sun_cos, 3.0) * 0.10 * day_gate_c);
        float cloud_a_c = saturate(cover) * hfade * 0.75;
        col = lerp(col, cloud_lit, cloud_a_c);
    }
    return col;
}

// ---------------------------------------------------------------------------
// Shadow rays (accept-first-hit + AnyHit for alpha cutouts/translucency)
// ---------------------------------------------------------------------------

bool trace_shadow(inout Payload p, float3 origin, float3 dir, float tmin, float tmax) {
    p.flags = 2u; // bit1 shadow ray; AnyHit sets bit2 (4) when blocked
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = tmin;
    ray.TMax = tmax;
    TraceRay(g_tlas, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER,
             0xFF, 0, 0, 0, ray, p);
    return (p.flags & 4u) != 0u;
}

float3 ggx_spec(float3 N, float3 V, float3 L, float3 F0, float rough) {
    float ndl = saturate(dot(N, L));
    float ndv = saturate(dot(N, V));
    if (ndl <= 0.0 || ndv <= 0.0) return float3(0.0, 0.0, 0.0);
    float3 H = normalize(V + L);
    float ndh = saturate(dot(N, H));
    float vdh = saturate(dot(V, H));
    float a = rough * rough;
    float a2 = a * a;
    float den = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / max(PT_PI * den * den, 1e-6);
    float k = (rough + 1.0) * (rough + 1.0) * 0.125;
    float G = (ndl / (ndl * (1.0 - k) + k)) * (ndv / (ndv * (1.0 - k) + k));
    float3 F = F0 + (1.0 - F0) * pow(1.0 - vdh, 5.0);
    return D * G * F / max(4.0 * ndv, 1e-3) * ndl;
}

// GGX (Trowbridge-Reitz) half-vector importance sample around N.
float3 sample_ggx_half(float3 N, float rough, inout uint rng) {
    float a = max(rough * rough, 1e-3);
    float a2 = a * a;
    float u1 = rnd(rng);
    float u2 = rnd(rng);
    float cos_t = sqrt((1.0 - u1) / max(1.0 + (a2 - 1.0) * u1, 1e-6));
    float sin_t = sqrt(max(0.0, 1.0 - cos_t * cos_t));
    float phi = 2.0 * PT_PI * u2;
    float3 t, b;
    onb(N, t, b);
    return normalize(t * (cos(phi) * sin_t) + b * (sin(phi) * sin_t) + N * cos_t);
}

// Stochastic local point-light NEE (up to 64 coloured lights):
//   weight w_i = att_i * intensity_i over lights with NdotL > 0; W = sum w_i.
//   Pick 1 light with probability w_i / W, trace one shortened shadow ray, and weight the chosen
//   contribution by W:
//   E[(D*NdotL + S) * color * W] = sum_i (D*NdotL_i + S_i) * color_i * intensity_i * att_i.
//   D = diffuse_term (albedo/PI * calibration), S = ggx_spec * spec_gain (already BRDF*NdotL).
float3 sample_local_lights(inout Payload sp, float3 P, float3 geom_origin, float3 N, float3 V,
                           float3 diffuse_term, float3 F0, float rough, float spec_gain,
                           uint light_count, inout uint rng) {
    if (light_count == 0u) return float3(0.0, 0.0, 0.0);
    float W = 0.0;
    [loop] for (uint li = 0u; li < light_count; li++) {
        float4 lp = g_lights[li * 2u];
        float4 lc = g_lights[li * 2u + 1u];
        float3 to_l = lp.xyz - P;
        float d2 = dot(to_l, to_l);
        float r2 = max(lp.w * lp.w, 1e-4);
        float att = saturate(1.0 - d2 / r2);
        att *= att;
        float wi = att * lc.w;
        if (wi <= 1e-5) continue;
        float dist = sqrt(max(d2, 1e-6));
        float3 L = to_l / dist;
        if (dot(N, L) <= 0.0) continue;
        W += wi;
    }
    if (W <= 1e-9) return float3(0.0, 0.0, 0.0);
    uint nsamp = 1u;
    float inv_n = 1.0 / (float)nsamp;
    float3 sum = float3(0.0, 0.0, 0.0);
    [loop] for (uint k = 0u; k < nsamp; k++) {
        float u = rnd(rng) * W;
        float accum = 0.0;
        bool found = false;
        float3 Lc = float3(0.0, 0.0, 0.0);
        float distc = 0.0;
        float3 colorc = float3(0.0, 0.0, 0.0);
        [loop] for (uint li2 = 0u; li2 < light_count; li2++) {
            float4 lp2 = g_lights[li2 * 2u];
            float4 lc2 = g_lights[li2 * 2u + 1u];
            float3 to_l2 = lp2.xyz - P;
            float d2 = dot(to_l2, to_l2);
            float r2 = max(lp2.w * lp2.w, 1e-4);
            float att = saturate(1.0 - d2 / r2);
            att *= att;
            float wi = att * lc2.w;
            if (wi <= 1e-5) continue;
            float dist = sqrt(max(d2, 1e-6));
            float3 L = to_l2 / dist;
            if (dot(N, L) <= 0.0) continue;
            accum += wi;
            if (accum >= u) {
                Lc = L;
                distc = dist;
                colorc = lc2.rgb;
                found = true;
                break;
            }
        }
        if (!found) continue;
        bool blocked = trace_shadow(sp, geom_origin, Lc, 0.004, max(distc - 0.95, 0.02));
        if (blocked) continue;
        float ndl = saturate(dot(N, Lc));
        float3 spec = ggx_spec(N, V, Lc, F0, rough) * spec_gain;
        sum += (diffuse_term * ndl + spec) * colorc * (W * inv_n);
    }
    return sum;
}

// ---------------------------------------------------------------------------
// Ray generation: iterative bounce loop + per-dispatch sample batching
// ---------------------------------------------------------------------------

[shader("raygeneration")]
void RayGen() {
    uint2 px = DispatchRaysIndex().xy;
    uint w = (uint)g_pt.x;
    uint h = (uint)g_pt.y;
    uint base_sample = (uint)max(g_pt.w + 0.5, 0.0);
    uint batch = (uint)clamp(g_sky_extra.w + 0.5, 1.0, 64.0);
    uint max_bounces = (uint)clamp(g_pt.z, 1.0, 4.0);
    bool ortho = g_mist.w > 0.5;
    uint light_count = (uint)clamp(g_pt2.x + 0.5, 0.0, 64.0);
    uint acc_index = px.y * w + px.x;
    float3 acc_rgb = float3(0.0, 0.0, 0.0);
    float acc_a = 0.0;

    [loop] for (uint bs = 0u; bs < batch; bs++) {
        uint sample_index = base_sample + bs;
        float jx = halton(sample_index + 1u, 2u) - 0.5;
        float jy = halton(sample_index + 1u, 3u) - 0.5;
        float2 ndc = float2(((float)px.x + 0.5 + jx) / (float)w * 2.0 - 1.0,
                            1.0 - ((float)px.y + 0.5 + jy) / (float)h * 2.0);
        float4 pn = mul(g_inv_view_proj, float4(ndc, 0.0, 1.0));
        float4 pf = mul(g_inv_view_proj, float4(ndc, 1.0, 1.0));
        pn.xyz = pn.xyz / max(abs(pn.w), 1e-6) * (pn.w < 0.0 ? -1.0 : 1.0);
        pf.xyz = pf.xyz / max(abs(pf.w), 1e-6) * (pf.w < 0.0 ? -1.0 : 1.0);
        float3 cam_origin = ortho ? pn.xyz : g_camera_pos.xyz;
        float3 cam_dir = normalize(ortho ? (pf.xyz - pn.xyz) : (pf.xyz - g_camera_pos.xyz));

        uint rng = pcg_hash(px.x * 1973u + px.y * 9277u + sample_index * 26699u + 1u);
        float3 throughput = float3(1.0, 1.0, 1.0);
        float3 radiance = float3(0.0, 0.0, 0.0);
        bool primary_hit = false;
        float primary_t = 0.0;
        bool write_guide = (sample_index == 0u) && (g_clouds.w > 0.5);
        float3 cur_origin = cam_origin;
        float3 cur_dir = cam_dir;
        uint depth = 0u;

        [loop] for (uint bounce = 0u; bounce < 16u; bounce++) {
            Payload p;
            p.pos = float3(0.0, 0.0, 0.0);
            p.normal = float3(0.0, 0.0, 0.0);
            p.albedo = float3(0.0, 0.0, 0.0);
            p.sky = float3(0.0, 0.0, 0.0);
            p.primary_t = 0.0;
            p.flags = (depth == 0u && write_guide) ? 0x10u : 0u;
            p.mat_flags = 0u;
            p.depth = depth;
            p.sample_index = sample_index;
            p.pad = 0u;
            RayDesc ray;
            ray.Origin = cur_origin;
            ray.Direction = cur_dir;
            ray.TMin = 0.0;
            ray.TMax = PT_RAY_MAX;
            TraceRay(g_tlas, RAY_FLAG_NONE, 0xFF, 0, 0, 0, ray, p);
            if ((p.flags & 1u) == 0u) {
                // Miss: Miss shader already evaluated the sky/backdrop (full on primary, cheap
                // analytic without the cloud slab on indirect bounces).
                radiance += throughput * p.sky;
                break;
            }

            float3 P = p.pos;
            float3 Ng = p.normal;
            float3 ray_dir = cur_dir;
            float3 V = -ray_dir;
            float3 albedo = p.albedo;
            uint flags = p.mat_flags;
            if (depth == 0u) {
                primary_hit = true;
                primary_t = p.primary_t;
            }
            float ao = lerp(0.55, 1.0, (float)(flags & 3u) / 3.0);
            bool metal = (flags & 0x80u) != 0u;
            bool emissive = (flags & 0x20u) != 0u;
            float3 diffuse_albedo = albedo * ao * (metal ? 0.35 : 1.0);
            float3 F0 = metal ? albedo : float3(0.04, 0.04, 0.04);
            float rough = metal ? 0.30 : 0.55;
            float3 geom_origin = P + Ng * 0.02;
            float3 sun_dir = normalize(g_sun_dir.xyz);
            float3 sun_col = g_sun_color.rgb;
            float sun_max = max(max(sun_col.r, sun_col.g), sun_col.b);

            // --- Translucent water / glass / ice (flag 0x08; 0x10 = water) ---
            if ((flags & 0x08u) != 0u) {
                bool is_water = (flags & 0x10u) != 0u;
                float3 Nt = Ng;
                if (is_water && Ng.y > 0.55) {
                    float2 wp = P.xz;
                    float tt = g_sky_extra.y;
                    float ww = clamp(g_pt2.z, 0.0, 3.0);
                    float gx = cos(wp.x * 1.3 + wp.y * 0.7 + tt * 1.4) * 0.5 + cos(wp.x * 2.1 - wp.y * 0.4 - tt * 1.7) * 0.25;
                    float gz = cos(wp.y * 1.1 + wp.x * 0.6 - tt * 1.2) * 0.5 + cos(wp.y * 2.3 + wp.x * 0.5 + tt * 1.5) * 0.25;
                    Nt = normalize(Ng + float3(gx, 0.0, gz) * (0.05 * ww));
                }
                float ndv = saturate(dot(Nt, V));
                float f0 = is_water ? 0.02 : 0.04;
                float F = f0 + (1.0 - f0) * pow(1.0 - ndv, 5.0);
                float rough_s = is_water ? 0.10 : 0.22;
                if (sun_max > 1e-4) {
                    float3 L = sample_cone(sun_dir, clamp(g_pt2.y, 0.99, 1.0), rng);
                    float ndl = saturate(dot(Nt, L));
                    if (ndl > 0.0) {
                        bool blocked = trace_shadow(p, geom_origin, L, 0.004, PT_RAY_MAX);
                        if (!blocked) {
                            float3 spec = ggx_spec(Nt, V, L, float3(f0, f0, f0), rough_s) * 1.6;
                            radiance += throughput * spec * sun_col;
                        }
                    }
                }
                if (depth == 0u) {
                    float3 ll_t = sample_local_lights(p, P, geom_origin, Nt, V, float3(0.0, 0.0, 0.0),
                                                       float3(f0, f0, f0), rough_s, 2.2, light_count, rng);
                    radiance += throughput * ll_t;
                }
                bool do_reflect = rnd(rng) < F;
                if (depth < max_bounces) {
                    float3 ndir;
                    float3 norigin;
                    float3 ntp;
                    if (do_reflect) {
                        ndir = normalize(reflect(ray_dir, Nt));
                        norigin = P + Ng * 0.02;
                        ntp = throughput;
                    } else {
                        ndir = ray_dir;
                        norigin = P - Ng * 0.03;
                        if (is_water) {
                            ntp = throughput * (lerp(float3(0.66, 0.84, 0.94), albedo, 0.30) * 0.90);
                        } else {
                            ntp = throughput * (albedo * 0.80);
                        }
                    }
                    throughput = ntp;
                    cur_origin = norigin;
                    cur_dir = ndir;
                    depth += 1u;
                    continue;
                }
                float3 envd = do_reflect ? normalize(reflect(ray_dir, Nt)) : ray_dir;
                radiance += throughput * sky_color(envd, P, 0.5, true) * 0.5;
                break;
            }

            if (emissive) {
                float gain = max(g_extra.x, 0.0) * 3.0;
                radiance += throughput * albedo * gain;
            }

            // Physical Lambert direct term: albedo/PI * calibration (calibration cancels 1/PI;
            // cosine NdotL is applied below).
            float3 diffuse_term = diffuse_albedo * (PT_INV_PI * PT_DIFFUSE_COMP);

            // --- Sun NEE (cone-sampled soft shadow) ---
            if (sun_max > 1e-4 && dot(Ng, sun_dir) > -0.1) {
                float3 L = sample_cone(sun_dir, clamp(g_pt2.y, 0.99, 1.0), rng);
                float ndl = saturate(dot(Ng, L));
                if (ndl > 0.0) {
                    bool blocked = trace_shadow(p, geom_origin, L, 0.004, PT_RAY_MAX);
                    if (!blocked) {
                        float3 spec = ggx_spec(Ng, V, L, F0, rough) * (metal ? 2.0 : 1.0);
                        radiance += throughput * (diffuse_term * ndl + spec) * sun_col;
                    }
                }
            }

            // --- Backlit foliage translucency (same formula as world.hlsl, flag 0x40) ---
            if ((flags & 0x40u) != 0u) {
                float leaf_t = clamp(g_extra.y, 0.0, 2.0) * 2.4;
                float back = saturate(dot(-Ng, sun_dir) * 0.8 + 0.2);
                if (sun_max > 1e-4 && leaf_t * back > 1e-4) {
                    bool leaf_blocked = trace_shadow(p, geom_origin, sun_dir, 0.004, PT_RAY_MAX);
                    float trans_shadow = leaf_blocked ? 0.5 : 1.0;
                    radiance += throughput * albedo * sun_col * (leaf_t * back * trans_shadow);
                }
                radiance += throughput * albedo * g_sky_horizon.rgb * (0.08 * (0.5 + 0.5 * back));
            }

            // --- Local point lights: stochastic NEE (one shadow ray at the primary hit) ---
            if (depth == 0u) {
                float3 ll = sample_local_lights(p, P, geom_origin, Ng, V, diffuse_term, F0,
                                                max(rough, 0.35), metal ? 2.2 : 2.4, light_count, rng);
                radiance += throughput * ll;
            }

            // --- Indirect bounce ---
            if (depth < max_bounces) {
                if (metal) {
                    // Glossy metal: GGX half-vector importance sampling around N; PDF-aware
                    // throughput = F * G * (V.H) / (N.V * N.H).
                    float3 H = sample_ggx_half(Ng, rough, rng);
                    float3 Ldir = normalize(reflect(-V, H));
                    float ndl = dot(Ng, Ldir);
                    float ndv = saturate(dot(Ng, V));
                    float ndh = saturate(dot(Ng, H));
                    float vdh = saturate(dot(V, H));
                    if (ndl > 0.0 && ndv > 0.0 && ndh > 0.0) {
                        float k = (rough + 1.0) * (rough + 1.0) * 0.125;
                        float G = (ndl / (ndl * (1.0 - k) + k)) * (ndv / (ndv * (1.0 - k) + k));
                        float3 F = F0 + (1.0 - F0) * pow(1.0 - vdh, 5.0);
                        throughput *= F * (G * vdh / max(ndv * ndh, 1e-4));
                        cur_origin = geom_origin;
                        cur_dir = Ldir;
                        depth += 1u;
                        continue;
                    }
                }
                float3 new_dir = cosine_hemisphere(Ng, rng);
                throughput *= diffuse_albedo;
                cur_origin = geom_origin;
                cur_dir = new_dir;
                depth += 1u;
                continue;
            }
            break;
        }

        if (primary_hit) {
            float fog_start = g_fog.w;
            float fog_end = max(g_fog2.x, fog_start + 0.001);
            float ft = saturate((primary_t - fog_start) / (fog_end - fog_start));
            ft = ft * ft * (3.0 - 2.0 * ft);
            radiance = lerp(radiance, g_fog.rgb, ft);
            radiance = mist_at_hit(radiance, cam_origin + cam_dir * primary_t);
        }
        // Sanitize fireflies / NaN.
        radiance = max(radiance, float3(0.0, 0.0, 0.0));
        float maxc = max(max(radiance.r, radiance.g), radiance.b);
        if (maxc > 256.0) radiance = radiance * (256.0 / maxc);
        if (any(isnan(radiance)) || any(isinf(radiance))) radiance = float3(0.0, 0.0, 0.0);

        float alpha = 1.0;
        if (!primary_hit) {
            uint kind = (uint)(g_mist.z + 0.5);
            alpha = (kind == 4u) ? 0.0 : 1.0;
        }
        acc_rgb += radiance;
        acc_a += alpha;
    }

    float4 val = float4(acc_rgb, acc_a);
    if (base_sample == 0u) {
        g_acc[acc_index] = val;
    } else {
        g_acc[acc_index] = g_acc[acc_index] + val;
    }
}

// ---------------------------------------------------------------------------
// Miss: sky/backdrop for the current ray (full on primary, cheap analytic on bounces)
// ---------------------------------------------------------------------------

[shader("miss")]
void Miss(inout Payload payload) {
    if ((payload.flags & 2u) != 0u) return; // shadow ray: unblocked
    uint keep = payload.flags & 0x10u;
    payload.flags = keep | 8u; // miss
    float3 dir = normalize(WorldRayDirection());
    float3 origin = WorldRayOrigin();
    uint2 px = DispatchRaysIndex().xy;
    float si = (float)payload.sample_index;
    // Per-sample jitter breaks cloud-slab step banding and mist march stepping.
    float jitter = frac(sin(dot(px + float2(si * 7.31, si * 3.17), float2(12.9898, 78.233))) * 43758.5453);
    bool primary = (payload.depth == 0u);
    float3 col = sky_color(dir, origin, jitter, !primary);
    if (primary && (keep & 0x10u) != 0u && g_clouds.w > 0.5) {
        // Miss denoiser guide: normal 0, far distance, cloud opacity as the albedo feature.
        uint gi = px.y * (uint)g_pt.x + px.x;
        float ca = sky_cloud_alpha_guide(dir, origin);
        g_guide0[gi] = float4(0.0, 0.0, 0.0, 1.0e5);
        g_guide1[gi] = float4(ca, ca, ca, 0.0);
    }
    if (primary && dir.y < 0.03) {
        col = mist_ray_color(col, origin, dir, px, si);
    }
    payload.sky = col;
}

// ---------------------------------------------------------------------------
// AnyHit: alpha cutout (flag 0x04) + shadow ray occlusion flag
// ---------------------------------------------------------------------------

[shader("anyhit")]
void AnyHit(inout Payload payload, in BuiltInTriangleIntersectionAttributes attr) {
    // Fast path: only vertex 0 carries the face material flags (same as fetch_tri). Opaque hits
    // need neither barycentric normal decode nor matrix transforms; only cutout faces load the
    // other two vertices and sample the alpha texture.
    PtMeshRecord rec = g_recs[InstanceID()];
    uint base = rec.index_offset + PrimitiveIndex() * 3u;
    uint i0 = g_indices[base];
    PtVertex v0 = g_vertices[rec.vertex_offset + i0];
    uint dflags = decode_flags(v0.nflags);
    if ((dflags & 4u) != 0u) {
        uint i1 = g_indices[base + 1u];
        uint i2 = g_indices[base + 2u];
        PtVertex v1 = g_vertices[rec.vertex_offset + i1];
        PtVertex v2 = g_vertices[rec.vertex_offset + i2];
        float w1 = attr.barycentrics.x;
        float w2 = attr.barycentrics.y;
        float w0 = 1.0 - w1 - w2;
        float2 uv = v0.uv * w0 + v1.uv * w1 + v2.uv * w2;
        float4 tex = g_albedo.SampleLevel(g_samp, float3(uv, (float)v0.layer), 0);
        if (tex.a < 0.5) {
            IgnoreHit();
            return;
        }
    }
    if ((payload.flags & 2u) != 0u) {
        // Water / glass / ice (translucent flag 0x08) let shadow rays pass.
        if ((dflags & 0x08u) != 0u) {
            IgnoreHit();
            return;
        }
        payload.flags |= 4u;
    }
}

// ---------------------------------------------------------------------------
// ClosestHit: fetch/record hit data only; RayGen shades the path iteratively.
// ---------------------------------------------------------------------------

[shader("closesthit")]
void ClosestHit(inout Payload payload, in BuiltInTriangleIntersectionAttributes attr) {
    TriData d = fetch_tri(InstanceID(), PrimitiveIndex(), attr.barycentrics);
    float3 ray_dir = normalize(WorldRayDirection());
    float3 Ng = d.ng;
    if (dot(Ng, ray_dir) > 0.0) Ng = -Ng;
    float4 tex = g_albedo.SampleLevel(g_samp, float3(d.uv, (float)d.layer), 0);
    float3 albedo = tex.rgb * decode_tint(d.tint);
    uint keep = payload.flags & 0x10u;
    payload.pos = d.pos;
    payload.normal = Ng;
    payload.albedo = albedo;
    payload.mat_flags = d.flags;
    payload.flags = keep | 1u; // hit
    if (payload.depth == 0u) payload.primary_t = RayTCurrent();
    if (payload.depth == 0u && (keep & 0x10u) != 0u && g_clouds.w > 0.5) {
        // Primary hit denoiser guides (absolute sample 0 only): geometric normal + hit distance,
        // linear albedo + coverage.
        uint2 gp = DispatchRaysIndex().xy;
        uint gw = (uint)g_pt.x;
        uint gi = gp.y * gw + gp.x;
        g_guide0[gi] = float4(Ng, RayTCurrent());
        g_guide1[gi] = float4(albedo, 1.0);
    }
}
