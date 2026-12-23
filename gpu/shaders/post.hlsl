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
//   4. godray_ps     quarter-res screen-space god rays (volumetric sun shafts): radial march
//                   from each pixel toward the sun's screen position (p2.xy), sampling the
//                   bright quarter bloom source (t0) with 28 decay-weighted jittered taps;
//                   gated by p2.z (sun visible) and g_extra.z/w (godray_intensity/decay).
//   4b. particles   (helper called from composite_ps, not a separate pass): procedural
//                   camera-volume atmosphere particles (snow flakes + big soft bokeh discs,
//                   dust motes/sparkles, embers) over screen-space multi-layer hashed cells
//                   anchored to view yaw/pitch (g_inv_view_proj + g_camera_pos) with camera
//                   parallax, depth-tested against scene depth (t3). Driven by g_clouds.z/w
//                   (particle_kind/amount) and g_particles.xyz (size/speed/bokeh). Composited
//                   into the linear HDR scene AFTER the DOF/tilt scatter (so macro DOF does not
//                   wash tiny sparkles away) and BEFORE exposure/ACES; skipped (fast path) when
//                   particle_kind == 0 or amount <= 0.001 (diorama unchanged).
//   5. composite_ps hdr_scene (t0) + half bloom (t1) + quarter bloom (t2) + scene depth (t3)
//                   + god rays (t4) -> LDR intermediate (sRGB RTV 10) or the swapchain when FXAA
//                   is off: DOF + tilt-shift scatter blur (depth-reconstructed view distance
//                   from the scene CB b1: inv_view_proj + camera_pos + g_dof/g_tilt), particles,
//                   bloom add tinted by halation (warm red-orange), exposure, ACES (Narkowicz),
//                   contrast around 0.5, lift + gamma, saturation around luma + mono desaturate,
//                   warmth + RGB tint, optional underwater tint (camera below g_water2.y),
//                   vignette, animated film grain (stronger in shadows).
//   6. fxaa_ps      LDR intermediate (t0, raw sRGB bytes via a UNORM SRV) -> swapchain/still
//                   sRGB RTV: FXAA 3.11-lite luma edge detect + directional blur (~9 taps),
//                   computed in encoded (perceptual) space, then decoded to linear before the
//                   sRGB RTV re-encodes it. UI overlay draws afterwards on the swapchain.
//
// Root signature (see create_post_pipeline in vx_gpu.c):
//   b0 root constants: 12 dwords = float4 p0, float4 p1, float4 p2
//     p0 = (bloom_threshold, bloom_intensity, saturation, contrast)
//     p1 = (warmth, vignette, aspect, exposure)
//     p2 = (blur dir x, blur dir y, src texel x, src texel y) for bloom passes; for godray_ps:
//          p2 = (sun_uv.x, sun_uv.y, sun_visible, screen_aspect)
//   b1 root CBV: 544 B SceneConstants (inv_view_proj, camera_pos, g_filters, g_grade_tint, g_dof,
//                g_tilt, g_extra = emissive/leaf/godray params, g_sky_extra.zw = screen size,
//                g_water2.y = water_level for the underwater tint, g_clouds/g_particles for the
//                particles pass)
//   t0 / t1 / t2 / t3 / t4 descriptor tables: 1 SRV each (pixel visibility) — HDR scene (or the
//     quarter bloom source for godray_ps), half bloom, quarter bloom, scene depth (R32_FLOAT
//     view of D32_FLOAT, heap slot 67), god-ray target (quarter-res RGBA16F)
//   s0 static sampler: linear, clamp, pixel visibility
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/post_dxil.inc.

cbuffer PostConstants : register(b0) {
    float4 p0; // threshold, intensity, saturation, contrast
    float4 p1; // warmth, vignette, aspect, exposure
    float4 p2; // blur dir x/y, source texel x/y
};

// Must match VxSceneGpu in gpu/native/vx_internal.h (544 bytes, float4-aligned fields).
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
    float4 g_extra;   // x emissive_gain, y leaf_translucency, z godray_intensity, w godray_decay
    float4 g_light_info; // x active light count (unused here)
    float4 g_water;   // x micro_pbr, y water_wave, z water_reflection, w caustics (unused here)
    float4 g_water2;  // x foam, y water_level (camera below => underwater tint), z fxaa, w reserved
    float4 g_clouds;  // x cloud_altitude, y cloud_thickness, z particle_kind, w particle_amount
    float4 g_particles; // x particle_size, y particle_speed, z particle_bokeh, w reserved
};

Texture2D<float4> t_src : register(t0);
Texture2D<float4> t_bloom_half : register(t1);
Texture2D<float4> t_bloom_quarter : register(t2);
Texture2D<float> t_depth : register(t3);
Texture2D<float4> t_godray : register(t4);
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

// 4b. Screen-space god rays (volumetric sun shafts) at quarter resolution. Marches radially
// from each pixel toward the sun's screen position through the bright quarter-res source,
// accumulating with per-step decay; per-pixel jitter breaks banding. Returns 0 when the sun is
// below the horizon / behind the camera (p2.z = 0) or godray_intensity is 0.
static const int GODRAY_TAPS = 28;

float4 godray_ps(PostVSOut i) : SV_Target {
    float intensity = saturate(g_extra.z);
    float2 sun_uv = p2.xy;
    float sun_ok = p2.z;
    if (intensity <= 0.0005 || sun_ok <= 0.0005) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float decay = clamp(g_extra.w, 0.5, 0.995);
    float2 delta = (sun_uv - i.uv) / (float)GODRAY_TAPS;
    // Per-pixel jitter along the ray (quarter-res pixel coordinates).
    float2 qpx = floor(i.uv * max(float2(g_sky_extra.z, g_sky_extra.w), float2(1.0, 1.0)) * 0.25);
    float jitter = frac(sin(dot(qpx, float2(12.9898, 78.233))) * 43758.5453);
    float2 uv = i.uv + delta * jitter;
    float3 acc = float3(0.0, 0.0, 0.0);
    float w = 1.0;
    float wsum = 0.0;
    [loop] for (int k = 0; k < GODRAY_TAPS; k++) {
        float2 suv = clamp(uv, float2(0.001, 0.001), float2(0.999, 0.999));
        float3 s = t_src.SampleLevel(s_linear, suv, 0).rgb;
        // Selective source: only true highlights (the sun disc / sunlit hot spots, far above the
        // bloom threshold) feed the shafts, so a uniformly bright bright-pass sky does not turn
        // the whole frame into a flat additive wash.
        float lum = max(max(s.r, s.g), s.b);
        float sel = saturate((lum - 1.8) / 3.0);
        acc += s * (sel * w);
        wsum += w;
        w *= decay;
        uv += delta;
    }
    acc /= max(wsum, 1e-4);
    // Clamp the normalized integral so the sun disc's firefly-clamped 16 does not blow out the
    // pixels right beside the sun, then scale for a soft additive shaft (~0.1..1.2 linear HDR
    // near the sun at intensity 0.45) that bloom/ACES roll off without washing out the frame.
    acc = min(acc, float3(3.0, 3.0, 3.0));
    // Radial falloff around the sun (aspect-corrected in p2.w) so shafts hug the sun side.
    float2 dsun = (i.uv - sun_uv) * float2(p2.w, 1.0);
    float radial = exp(-dot(dsun, dsun) * 0.65);
    return float4(acc * (intensity * radial * 1.0), 1.0);
}

// ---------------------------------------------------------------------------
// 4b. Atmosphere / weather particles (procedural, fullscreen additive HDR pass)
// ---------------------------------------------------------------------------
// Screen-space multi-layer hashed sprites anchored to view yaw/pitch (so camera rotation pans
// through the field) with camera-translation parallax and per-layer depth culling against the
// scene depth buffer. Each layer splits the angular view into cells; a cell holds at most one
// particle whose centre is kept inside the cell (no neighbor search / clipping). Snow layers
// fall (life wraps with a fade at the cell edges) and sway; dust motes drift and twinkle,
// brightening toward the sun; embers rise and flicker. Bokeh layers use a coarse cell grid
// with low-alpha soft discs (bright-rimmed, defocused snow / glow halos).

float phash21(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float4 particle_cell_rand(float2 cell, float seed) {
    float2 c = fmod(cell, 64.0) + float2(seed * 1.37, seed * 2.11);
    return float4(
        phash21(c),
        phash21(c + float2(13.7, 5.3)),
        phash21(c + float2(27.1, 41.9)),
        phash21(c + float2(53.3, 17.7))
    );
}

// Returns premultiplied HDR colour + coverage alpha for one particle layer at angular coordinate
// q (yaw/pitch radians). kind: 0 small flake, 1 bokeh disc, 2 dust mote/sparkle, 3 ember.
float4 particle_layer(
    float2 q, float2 cam_par, float t, float speed, float size, float scene_dist,
    float cell, float radius, float density, float flow, float sway, float depth,
    float seed, float kind, float3 tint, float alpha, float brightness,
    float sun_align, float sun_up
) {
    if (density <= 0.0005) return float4(0.0, 0.0, 0.0, 0.0);
    float2 p = (q + cam_par / max(depth, 0.5)) / cell + float2(seed * 17.3, seed * 5.9);
    float2 cid = floor(p);
    float2 f = p - cid;
    float4 r = particle_cell_rand(cid, seed);
    if (r.x >= density) return float4(0.0, 0.0, 0.0, 0.0);

    // Depth-aware: hide particles that sit behind the opaque scene depth at this pixel.
    float vis = smoothstep(depth * 0.82, depth * 1.05, scene_dist);
    if (vis <= 0.001) return float4(0.0, 0.0, 0.0, 0.0);

    float rc = min(radius * size * (0.55 + 0.90 * r.y) / cell, 0.44);
    float margin = rc + 0.01;
    if (margin > 0.48) return float4(0.0, 0.0, 0.0, 0.0);
    float range = max(1.0 - 2.0 * margin, 0.0);
    float amp = min(sway, max(0.47 - rc - 0.01, 0.0));
    float seed_ph = seed * 6.2832;

    float cx = margin + range * r.z
             + amp * sin(t * (0.55 + 0.5 * r.y) * speed + r.z * 6.2832 + seed_ph * 0.33);
    cx = clamp(cx, margin, 1.0 - margin);

    float cy = 0.5;
    float fade = 1.0;
    if (kind < 1.5) {
        // Snow / bokeh: continuous fall, fade at the top/bottom of the cell wrap.
        float rate = flow * speed * (8.0 / max(depth, 1.0)) / cell * (0.70 + 0.60 * r.y);
        float life = frac(r.w - t * rate + seed * 0.37);
        cy = margin + range * life;
        fade = smoothstep(0.0, 0.10, life) * (1.0 - smoothstep(0.90, 1.0, life));
    } else if (kind < 2.5) {
        // Dust motes: slow sinusoidal drift, always present.
        cy = margin + range * r.w
           + amp * 0.8 * cos(t * (0.35 + 0.45 * r.y) * speed + r.w * 6.2832 + seed_ph * 0.21);
        cy = clamp(cy, margin, 1.0 - margin);
    } else {
        // Embers: rise with a little flutter, fade at the cell wrap.
        float rate = flow * speed * (8.0 / max(depth, 1.0)) / cell * (0.70 + 0.60 * r.y);
        float life = frac(r.w + t * rate + seed * 0.37);
        cy = margin + range * life;
        fade = smoothstep(0.0, 0.10, life) * (1.0 - smoothstep(0.90, 1.0, life));
        cx += 0.025 * amp * sin(t * (1.3 + r.y) * speed + r.w * 9.0);
        cx = clamp(cx, margin, 1.0 - margin);
    }

    float2 dv = (f - float2(cx, cy)) / max(rc, 1e-4);
    float rr2 = dot(dv, dv);
    if (rr2 >= 1.0) return float4(0.0, 0.0, 0.0, 0.0);
    float rr = sqrt(rr2);
    float one_minus = saturate(1.0 - rr);

    if (kind < 0.5) {
        // Small / medium snow flake: soft round dot.
        float shape = pow(one_minus, 1.6);
        float a = shape * alpha * fade * vis;
        return float4(tint * (brightness * a), a);
    }
    if (kind < 1.5) {
        // Big soft bokeh disc: blurred flat disc with a slightly brighter rim.
        float edge = 1.0 - smoothstep(0.70, 1.0, rr);
        float body = 0.70 + 0.30 * smoothstep(0.10, 0.85, rr);
        float a = edge * body * alpha * fade * vis;
        return float4(tint * (brightness * a), a);
    }
    if (kind < 2.5) {
        // Dust mote / sparkle: twinkling bright core + soft halo, glowing when backlit.
        float tw = 0.5 + 0.5 * sin(t * (1.6 + 3.2 * r.y) * speed + r.z * 37.0 + r.w * 11.0);
        tw = 0.22 + 0.78 * tw * tw;
        float halo = pow(one_minus, 1.8);
        float core = pow(one_minus, 6.0);
        float glow = (0.55 + 0.85 * tw) * (1.0 + 1.9 * sun_align * sun_up);
        float a = saturate(halo * alpha * vis);
        float lum = (halo * 0.55 + core * 0.65) * glow * alpha * vis;
        return float4(tint * (brightness * lum), a);
    }
    // Ember: orange flickering speck / glow.
    float fl = 0.5 + 0.5 * sin(t * (5.0 + 8.0 * r.y) * speed + r.z * 29.0);
    fl = 0.30 + 0.70 * fl * fl;
    float halo = pow(one_minus, 2.0);
    float core = pow(one_minus, 7.0);
    float a = saturate(halo * alpha * fade * vis);
    float lum = (halo * 0.45 + core * 0.85) * fl * alpha * fade * vis;
    return float4(tint * (brightness * lum), a);
}

void particle_over(inout float4 acc, float4 layer) {
    acc.rgb += (1.0 - acc.a) * layer.rgb;
    acc.a += (1.0 - acc.a) * layer.a;
}

// Premultiplied particle colour + coverage alpha at this pixel; composite_ps blends it over the
// linear HDR scene (after DOF). Returns (0,0,0,0) when particles are off.
float4 particles_at(PostVSOut i) {
    float kind = floor(g_clouds.z + 0.5);
    float amount = saturate(g_clouds.w);
    if (kind < 0.5 || kind > 3.5 || amount <= 0.001) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float size = clamp(g_particles.x, 0.25, 4.0);
    float speed = clamp(g_particles.y, 0.05, 4.0);
    float bokeh = saturate(g_particles.z);
    float t = g_sky_extra.y;

    // View ray + yaw/pitch angular coordinate (camera rotation pans through the field).
    float2 ndc = float2(i.uv.x * 2.0 - 1.0, 1.0 - i.uv.y * 2.0);
    float4 far_pt = mul(g_inv_view_proj, float4(ndc, 1.0, 1.0));
    float3 dir = normalize(far_pt.xyz / far_pt.w - g_camera_pos.xyz);
    float4 fwd_pt = mul(g_inv_view_proj, float4(0.0, 0.0, 1.0, 1.0));
    float3 fwd = normalize(fwd_pt.xyz / fwd_pt.w - g_camera_pos.xyz);
    float yaw = atan2(dir.x, -dir.z);
    float pitch = asin(clamp(dir.y, -1.0, 1.0));
    float2 q = float2(yaw, pitch);
    float camyaw = atan2(fwd.x, -fwd.z);
    float2 right2 = float2(cos(camyaw), sin(camyaw));
    float2 cam_par = float2(dot(g_camera_pos.xz, right2), g_camera_pos.y);

    // Scene distance at this pixel (for per-layer depth culling); sky depth = far.
    float2 screen_sz = max(float2(g_sky_extra.z, g_sky_extra.w), float2(1.0, 1.0));
    int2 px = int2(clamp(i.uv * screen_sz, float2(0.0, 0.0), screen_sz - float2(1.0, 1.0)));
    float dz = t_depth.Load(int3(px, 0));
    float scene_dist = 1e6;
    if (dz < 0.99999) {
        float4 wph = mul(g_inv_view_proj, float4(ndc, dz, 1.0));
        float3 wp = wph.xyz / max(abs(wph.w), 1e-5) * (wph.w < 0.0 ? -1.0 : 1.0);
        scene_dist = length(wp - g_camera_pos.xyz);
    }

    float4 acc = float4(0.0, 0.0, 0.0, 0.0);
    float3 sun_up_vec = normalize(g_sun_dir.xyz);
    float sun_up = saturate(sun_up_vec.y * 4.0 + 0.1);
    float sun_align = pow(saturate(dot(dir, sun_up_vec)), 3.0);
    float3 sun_tint = g_sun_color.rgb / max(max(g_sun_color.r, g_sun_color.g), max(g_sun_color.b, 1e-4));

    if (kind < 1.5) {
        // ---- Snow: white-blue flakes, 4 size layers + 2 coarse bokeh disc layers ----
        float3 flake_col = float3(0.88, 0.94, 1.0) * (1.2 + 1.6 * saturate(g_sun_color.g * 0.6));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.045, 0.0019, amount * 0.16, 0.13, 0.14, 5.0, 1.30, 0.0, flake_col, 0.88, 1.45, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.068, 0.0030, amount * 0.14, 0.13, 0.12, 9.0, 2.70, 0.0, flake_col, 0.85, 1.45, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.095, 0.0050, amount * 0.13, 0.12, 0.10, 15.0, 4.10, 0.0, flake_col, 0.78, 1.35, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.130, 0.0085, amount * 0.11, 0.12, 0.08, 22.0, 5.60, 0.0, flake_col, 0.55, 1.25, sun_align, sun_up));
        // Bokeh discs: coarse cells, soft bright-rimmed discs near the lens, slow fall.
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.170, 0.032, amount * bokeh * 0.64, 0.035, 0.05, 2.6, 7.10, 1.0, flake_col, 0.20, 1.50, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.230, 0.048, amount * bokeh * 0.48, 0.028, 0.04, 1.9, 8.40, 1.0, flake_col, 0.14, 1.40, sun_align, sun_up));
    } else if (kind < 2.5) {
        // ---- Dust motes / sparkles: warm-bright specks, twinkle + backlit glow, soft halos ----
        float3 dust_col = lerp(float3(1.0, 0.74, 0.42), sun_tint, 0.42) * 1.20;
        float dust_boost = 1.0;
        float dust_bokeh_alpha = 1.25;
        if (g_mist.z > 0.5) {
            // Studio/gradient backdrops (Pastel Dream): saturated pink sparkles + soft pink
            // bokeh glows that read on pastel white (HDR near white would ACES-clip away).
            dust_col = float3(0.78, 0.26, 0.56);
            dust_boost = 0.92;
            dust_bokeh_alpha = 2.4;
        }
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.040, 0.0020, amount * 0.42, 0.0, 0.12, 6.0, 11.3, 2.0, dust_col, 0.88, 3.6 * dust_boost, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.062, 0.0032, amount * 0.36, 0.0, 0.10, 10.0, 12.7, 2.0, dust_col, 0.84, 3.4 * dust_boost, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.095, 0.0060, amount * 0.24, 0.0, 0.08, 15.0, 14.1, 2.0, dust_col, 0.65, 3.0 * dust_boost, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.150, 0.018, amount * bokeh * 0.80, 0.0, 0.06, 3.5, 15.9, 2.0, dust_col, 0.26 * dust_bokeh_alpha, 2.3 * dust_boost, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.210, 0.030, amount * bokeh * 0.66, 0.0, 0.05, 2.5, 17.3, 2.0, dust_col, 0.15 * dust_bokeh_alpha, 2.1 * dust_boost, sun_align, sun_up));
    } else {
        // ---- Embers: orange flickering specks rising slowly + warm glow halos ----
        float3 ember_col = float3(1.0, 0.34, 0.07) * 1.3;
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.050, 0.0015, amount * 0.22, 0.10, 0.10, 6.0, 21.1, 3.0, ember_col, 0.85, 3.4, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.080, 0.0025, amount * 0.20, 0.075, 0.09, 10.0, 22.9, 3.0, ember_col, 0.80, 2.9, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.120, 0.0048, amount * 0.14, 0.05, 0.07, 15.0, 24.3, 3.0, ember_col, 0.60, 2.4, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.160, 0.014, amount * bokeh * 0.50, 0.04, 0.05, 3.0, 26.7, 3.0, ember_col, 0.18, 2.2, sun_align, sun_up));
        particle_over(acc, particle_layer(q, cam_par, t, speed, size, scene_dist,
            0.230, 0.026, amount * bokeh * 0.42, 0.03, 0.04, 2.2, 28.1, 3.0, ember_col, 0.10, 2.0, sun_align, sun_up));
    }

    acc.rgb = min(max(acc.rgb, float3(0.0, 0.0, 0.0)), float3(32.0, 32.0, 32.0));
    acc.a = saturate(acc.a);
    return acc;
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

    // --- Atmosphere / weather particles (linear HDR over the DOF result, pre-exposure/bloom) ---
    if (g_clouds.z > 0.5 && g_clouds.w > 0.001) {
        float4 parts = particles_at(i);
        hdr = hdr * (1.0 - parts.a) + parts.rgb;
    }

    // --- Bloom (halation tints the bloom warm red-orange before adding) ---
    float3 bh = t_bloom_half.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 bq = t_bloom_quarter.SampleLevel(s_linear, i.uv, 0).rgb;
    float halation = saturate(g_filters.w);
    float3 bloom_col = lerp(float3(1.0, 1.0, 1.0), float3(1.0, 0.35, 0.12), halation);
    float3 bloom = (bh * 0.50 + bq * 0.70) * bloom_col;
    // Screen-space god rays (already scaled by godray_intensity + radial mask in godray_ps).
    float3 rays = t_godray.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 c = hdr + bloom * max(p0.y, 0.0) + rays;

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

    // --- Underwater tint: when the eye is below the loaded water level (g_water2.y > -900),
    // cool the frame and lift a faint teal haze (cheap approximation, no fog volume).
    if (g_water2.y > -900.0 && g_camera_pos.y < g_water2.y) {
        float uw = saturate((g_water2.y - g_camera_pos.y) * 0.8) * 0.55;
        c = lerp(c, c * float3(0.64, 0.86, 1.0) + float3(0.0, 0.020, 0.045), uw);
    }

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

// 5. FXAA (console/quality-lite variant, ~9 taps): operates on the raw sRGB-encoded values of
// the LDR intermediate (t0 is a UNORM SRV view of the B8G8R8A8_UNORM resource), detects luma
// edges in the 2x2 neighborhood + center, computes the edge direction and blends along it.
// The filtered encoded colour is decoded back to linear so the sRGB RTV encodes it exactly once.
float fxaa_luma(float3 c) {
    return dot(c, float3(0.299, 0.587, 0.114));
}

float3 srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((c + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

float3 fxaa_sample(float2 uv, float2 inv) {
    float2 lo = inv * 0.5;
    return t_src.SampleLevel(s_linear, clamp(uv, lo, 1.0 - lo), 0).rgb;
}

float4 fxaa_ps(PostVSOut i) : SV_Target {
    float2 inv = max(p2.xy, float2(1e-6, 1e-6));
    float3 rgbM = t_src.SampleLevel(s_linear, i.uv, 0).rgb;
    float3 rgbNW = fxaa_sample(i.uv + float2(-1.0, -1.0) * inv, inv);
    float3 rgbNE = fxaa_sample(i.uv + float2(1.0, -1.0) * inv, inv);
    float3 rgbSW = fxaa_sample(i.uv + float2(-1.0, 1.0) * inv, inv);
    float3 rgbSE = fxaa_sample(i.uv + float2(1.0, 1.0) * inv, inv);
    float lM = fxaa_luma(rgbM);
    float lNW = fxaa_luma(rgbNW);
    float lNE = fxaa_luma(rgbNE);
    float lSW = fxaa_luma(rgbSW);
    float lSE = fxaa_luma(rgbSE);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    float range = lMax - lMin;
    if (range < max(0.0312, lMax * 0.125)) {
        return float4(srgb_to_linear(rgbM), 1.0);
    }
    float2 dir = float2(
        -((lNW + lNE) - (lSW + lSE)),
        ((lNW + lSW) - (lNE + lSE))
    );
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.25 * (1.0 / 8.0), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, float2(-8.0, -8.0), float2(8.0, 8.0)) * inv;
    float3 rgbA = 0.5 * (fxaa_sample(i.uv + dir * (1.0 / 3.0 - 0.5), inv)
                       + fxaa_sample(i.uv + dir * (2.0 / 3.0 - 0.5), inv));
    float3 rgbB = rgbA * 0.5 + 0.25 * (fxaa_sample(i.uv + dir * -0.5, inv)
                                     + fxaa_sample(i.uv + dir * 0.5, inv));
    float lB = fxaa_luma(rgbB);
    float3 rgb = (lB < lMin || lB > lMax) ? rgbA : rgbB;
    return float4(srgb_to_linear(saturate(rgb)), 1.0);
}
