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
//                   finishing HDR FX (lens flare: core glow + halo ring + 6-ray burst +
//                   anamorphic streak + ghost discs, depth-occluded at the sun pixel; star
//                   filter: soft half-bloom base + 6-point streaks from selective HDR
//                   highlight taps along 0/60/120 deg),
//                   bloom add tinted by halation (warm red-orange), exposure, ACES (Narkowicz),
//                   contrast around 0.5, lift + gamma, saturation around luma + mono desaturate,
//                   sharpen (9-tap unsharp) / clarity (8-tap ring) on the HDR scene before
//                   particles, split toning after mono before warmth, warmth + RGB tint, optional
//                   underwater tint (camera below g_water2.y), display-referred 3D LUT (t5 strip,
//                   manual trilinear in sRGB-encoded space, lerp by g_style2.w), vignette,
//                   display-space light leaks (3 edge-anchored procedural colour blobs,
//                   screen-weighted add), animated film grain (stronger in shadows), lens dirt
//                   (procedural dust/smudge/scratch mask lit by bright display luma), overlay
//                   image (t6 RGBA8 raw sRGB, fit/fill/stretch + Normal/Screen/Add/Multiply/
//                   Overlay/Soft Light, source alpha * opacity).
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
//   b1 root CBV: 688 B SceneConstants (inv_view_proj, camera_pos, g_filters, g_grade_tint, g_dof,
//                g_tilt, g_extra = emissive/leaf/godray params, g_sky_extra.zw = screen size,
//                g_water2.y = water_level for the underwater tint, g_clouds/g_particles for the
//                particles pass, g_lens_sun = sun_uv.x/sun_uv.y/sun_visible/aspect,
//                g_fx = lens_flare/leak/leak_phase/star_filter, g_style/g_style_rgb effect card,
//                g_style2 = style_param3/4, custom slot+1, lut_strength, g_grade2 = split
//                strength/balance, sharpen, clarity, g_split_sh/g_split_hi = tint colours)
//   t0 / t1 / t2 / t3 / t4 / t5 descriptor tables: 1 SRV each (pixel visibility) — HDR scene (or
//     the quarter bloom source for godray_ps), half bloom, quarter bloom, scene depth (R32_FLOAT
//     view of D32_FLOAT, heap slot 67), god-ray target (quarter-res RGBA16F), LUT strip
//     (N x N*N RGB8 UNORM, SRV heap slot 77; 1x1 dummy until vx_set_lut)
//   s0 static sampler: linear, clamp, pixel visibility
// User-authored custom effect cards (.vxshader, app/style.blood) use their own root signature
// and PSO (root constants b0 = 24 dwords, t0 SRV = the graded LDR intermediate, s0 linear
// clamp sampler, RTV format B8G8R8A8_UNORM), not this file.
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/post_dxil.inc.

cbuffer PostConstants : register(b0) {
    float4 p0; // threshold, intensity, saturation, contrast
    float4 p1; // warmth, vignette, aspect, exposure
    float4 p2; // blur dir x/y, source texel x/y
};

// Must match VxSceneGpu in gpu/native/vx_internal.h (576 bytes, float4-aligned fields).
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
    float4 g_lens_sun; // x sun_uv.x, y sun_uv.y, z sun_visible (above horizon/in front/in frame), w aspect
    float4 g_fx;       // x lens_flare, y leak, z leak_phase, w star_filter
    float4 g_pt;       // x pt_samples, y pt_bounces, z path_traced flag, w reserved (layout spacer; post ignores it)
    float4 g_style;    // x style_kind (0 none, 1 cel .. 8 sketch), y amount 0..1, z param 0..1, w param2 0..1
    float4 g_style_rgb; // rgb outline/tint colour (display sRGB 0..1), w custom flag
    float4 g_style2;   // x style_param3, y style_param4, z custom card slot+1 (0 = none), w lut_strength 0..1
    float4 g_grade2;   // x split_strength 0..1, y split_balance 0.05..0.95, z sharpen 0..1, w clarity 0..1
    float4 g_split_sh; // rgb shadow tint colour (0.5 = neutral), w reserved
    float4 g_split_hi; // rgb highlight tint colour (0.5 = neutral), w reserved
    float4 g_overlay;  // x opacity 0..1, y blend (0 normal, 1 screen, 2 add, 3 multiply, 4 overlay, 5 soft light), z fit (0 contain, 1 cover, 2 stretch), w enabled
    float4 g_lens_dirt; // x lens dirt strength 0..1.2, y overlay source aspect (w/h), z/w reserved
};

Texture2D<float4> t_src : register(t0);
Texture2D<float4> t_bloom_half : register(t1);
Texture2D<float4> t_bloom_quarter : register(t2);
Texture2D<float> t_depth : register(t3);
Texture2D<float4> t_godray : register(t4);
Texture2D<float4> t_lut : register(t5); // 3D LUT strip: width N, height N*N (row = b*N + g, col = r), RGB8 UNORM
Texture2D<float4> t_overlay : register(t6); // user overlay image RGBA8 UNORM (raw sRGB bytes, straight alpha); 1x1 transparent dummy until set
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

// Fullscreen VS for custom .vxshader effect cards (their own root signature/PSO, see
// vx_style_register_custom in vx_gpu.c). It declares uv (TEXCOORD0) BEFORE SV_Position so the
// output registers are TEXCOORD0 @0, SV_Position @1 — matching the input signature of a minimal
// user pixel shader `float4 main(float2 uv : TEXCOORD0) : SV_Target` (whose single input the
// compiler assigns to register 0). post_vs above puts SV_Position @0 and TEXCOORD0 @1, which
// such a one-input pixel shader would reject at PSO creation (stage linkage error).
struct CustomVSOut {
    float2 uv : TEXCOORD0;
    float4 pos : SV_Position;
};

CustomVSOut custom_vs(uint vid : SV_VertexID) {
    float2 uv = float2((float)((vid << 1u) & 2u), (float)(vid & 2u)); // (0,0) (2,0) (0,2)
    CustomVSOut o;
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

// sRGB OETF / EOTF (used by the display-referred LUT pass and by fxaa_ps).
float3 srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((max(c, float3(0.0, 0.0, 0.0)) + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

float3 linear_to_srgb(float3 c) {
    float3 x = saturate(c);
    float3 lo = x * 12.92;
    float3 hi = 1.055 * pow(max(x, float3(1e-7, 1e-7, 1e-7)), 1.0 / 2.4) - 0.055;
    return lerp(lo, hi, step(float3(0.0031308, 0.0031308, 0.0031308), x));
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
        if (g_mist.z > 0.5 && g_mist.z < 3.5) {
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

// ---------------------------------------------------------------------------
// 4c. Finishing FX helpers: lens flare, star filter (HDR, pre-exposure) + light leaks (display)
// ---------------------------------------------------------------------------
// Driven by g_fx = (lens_flare, leak, leak_phase, star_filter), all clamped in C to 0..1.5 (phase
// 0..1). Every helper returns 0 immediately when its own strength is <= 0.0005 so a frame with
// FX off (e.g. Diorama White) executes no extra taps and stays pixel-identical.

float fx_hash21(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float fx_value_noise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = fx_hash21(i);
    float b = fx_hash21(i + float2(1.0, 0.0));
    float c = fx_hash21(i + float2(0.0, 1.0));
    float d = fx_hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

// 3-octave value-noise fbm normalized to ~0..1 (organic leak edges).
float fx_fbm(float2 p) {
    float s = 0.0;
    float amp = 0.5;
    [unroll] for (int k = 0; k < 3; k++) {
        s += amp * fx_value_noise(p);
        p = p * 2.03 + float2(17.1, 9.2);
        amp *= 0.5;
    }
    return s / 0.875;
}

// View-ray distance to the scene at uv (sky depth = 1e6), reconstructed with
// inv_view_proj + camera_pos (same convention as the DOF/particles paths).
float fx_scene_dist(float2 uv, float2 screen_sz) {
    float2 px = clamp(uv * screen_sz, float2(0.0, 0.0), screen_sz - float2(1.0, 1.0));
    float dz = t_depth.Load(int3(int2(px), 0));
    if (dz >= 0.99999) return 1e6;
    float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float4 wph = mul(g_inv_view_proj, float4(ndc, dz, 1.0));
    float3 wp = wph.xyz / max(abs(wph.w), 1e-5) * (wph.w < 0.0 ? -1.0 : 1.0);
    return length(wp - g_camera_pos.xyz);
}

// One soft ghost disc: t < 0 places the disc between the sun and the screen centre, t > 0
// mirrors it beyond the centre (the classic sun -> centre lens-element chain). Coordinates are
// aspect-corrected so discs stay round on any output aspect.
float3 lens_ghost(float2 uv, float2 sun, float aspect, float t, float radius, float soft, float3 tint) {
    float2 c = float2(0.5, 0.5) + (float2(0.5, 0.5) - sun) * t;
    float2 gd = (uv - c) * float2(aspect, 1.0);
    float rr = length(gd) / radius;
    if (rr >= 1.0) return float3(0.0, 0.0, 0.0);
    float edge = 1.0 - smoothstep(soft, 1.0, rr);
    float body = 0.70 + 0.30 * smoothstep(0.0, 0.78, rr);
    float rim = smoothstep(soft - 0.14, soft, rr) * edge * 0.40;
    return tint * (edge * body + rim) * 0.5;
}

// Lens flare (linear HDR, pre-exposure): warm core glow, faint halo ring, restrained 6-ray
// star burst, cool-white anamorphic horizontal streak and a chain of 5 low-alpha tinted ghost
// discs along the sun -> centre axis. Gated by g_lens_sun.z (sun above horizon, in front of the
// camera, uv in frame) and faded by a 5-tap depth occlusion at the sun pixel so the flare goes
// away behind a tree / mountain silhouette.
float3 lens_flare_at(float2 uv, float2 screen_sz) {
    float strength = g_fx.x;
    if (strength <= 0.0005 || g_lens_sun.z <= 0.0005) return float3(0.0, 0.0, 0.0);
    float2 sun = g_lens_sun.xy;
    float aspect = max(g_lens_sun.w, 0.2);

    // Depth occlusion: 5 taps (centre + 4 neighbours, 3 px @720p) -> average scene distance.
    float px = max(screen_sz.y, 1.0) / 720.0;
    float2 tx = float2(px, px) / screen_sz * 3.0;
    float dist_sum = fx_scene_dist(sun, screen_sz);
    dist_sum += fx_scene_dist(sun + float2(tx.x, 0.0), screen_sz);
    dist_sum += fx_scene_dist(sun - float2(tx.x, 0.0), screen_sz);
    dist_sum += fx_scene_dist(sun + float2(0.0, tx.y), screen_sz);
    dist_sum += fx_scene_dist(sun - float2(0.0, tx.y), screen_sz);
    float occ = dist_sum * 0.2;
    // Sky (1e6) or terrain farther than ~420 blocks = fully visible; occluder nearer than
    // ~110 blocks = hidden; smooth fade in between (soft silhouette edge).
    float vis = smoothstep(110.0, 420.0, occ);
    if (vis <= 0.001) return float3(0.0, 0.0, 0.0);

    float2 d = (uv - sun) * float2(aspect, 1.0);
    float r2 = dot(d, d);
    float r = sqrt(r2);
    float3 col = float3(0.0, 0.0, 0.0);

    // 1) Warm core glow (three radial scales: tight core, mid bloom, wide veil).
    float core = exp(-r2 * 140.0) * 1.00 + exp(-r2 * 14.0) * 0.34 + exp(-r2 * 2.6) * 0.08;
    col += float3(1.0, 0.80, 0.52) * core;

    // 2) Faint halo ring (slight per-channel radius offset for a subtle chromatic edge).
    float ring_r = exp(-pow((r - 0.295) / 0.034, 2.0));
    float ring_g = exp(-pow((r - 0.300) / 0.034, 2.0));
    float ring_b = exp(-pow((r - 0.306) / 0.034, 2.0));
    col += float3(ring_r, ring_g * 0.86, ring_b * 0.72) * 0.045;

    // 3) Subtle 6-ray star burst (cos(3a) has 6 lobes; thin sharp + wider soft terms).
    float ang = atan2(d.y, d.x);
    float c3 = abs(cos(3.0 * ang));
    float rays = pow(c3, 44.0) * exp(-r * 22.0) * 0.75 + pow(c3, 8.0) * exp(-r * 9.0) * 0.11;
    col += float3(1.0, 0.88, 0.66) * rays;

    // 4) Anamorphic horizontal streak: tight gaussian in y + exponential falloff in x, plus a
    //    wider soft veil (cool blue-white).
    float sy1 = d.y / 0.0070;
    float streak_core = exp(-sy1 * sy1) * exp(-abs(d.x) * 5.5) * 0.75;
    float sy2 = d.y / 0.021;
    float streak_wide = exp(-sy2 * sy2) * exp(-abs(d.x) * 3.0) * 0.20;
    col += float3(0.72, 0.84, 1.0) * (streak_core + streak_wide);

    // 5) Ghost discs along the sun -> centre axis (amber, teal, warm white, rose, amber, blue).
    col += lens_ghost(uv, sun, aspect, -0.22, 0.052, 0.70, float3(1.00, 0.72, 0.34)) * 0.34;
    col += lens_ghost(uv, sun, aspect, -0.48, 0.100, 0.78, float3(0.35, 0.80, 0.72)) * 0.22;
    col += lens_ghost(uv, sun, aspect, -0.86, 0.038, 0.68, float3(1.00, 0.90, 0.74)) * 0.36;
    col += lens_ghost(uv, sun, aspect, 0.36, 0.080, 0.80, float3(0.95, 0.42, 0.52)) * 0.22;
    col += lens_ghost(uv, sun, aspect, 0.62, 0.128, 0.84, float3(1.00, 0.66, 0.30)) * 0.15;
    col += lens_ghost(uv, sun, aspect, 0.94, 0.056, 0.74, float3(0.50, 0.78, 0.95)) * 0.24;

    col *= strength * vis;
    return clamp(col, float3(0.0, 0.0, 0.0), float3(6.0, 6.0, 6.0));
}

// One star-filter tap: a sharp HDR highlight sample gated above the bloom threshold (so bright
// sky does not smear into haze), clamped so the sun disc does not explode. The blurred half
// bloom is too wide (sigma ~3.3 px) to trace thin rays past a few pixels, so the ray taps read
// the crisp HDR scene highlights directly with the same highlight threshold semantics.
#define STAR_TAPS 16
#define STAR_SPACING_PX 3.2

float3 star_tap(float2 uv) {
    float3 s = t_src.SampleLevel(s_linear, clamp(uv, float2(0.001, 0.001), float2(0.999, 0.999)), 0).rgb;
    float l = max(max(s.r, s.g), s.b);
    // Selective threshold in exposure-normalized units: pre-ACES luminance above ~1.3 (which
    // tone-maps to near white). Lit snow/flat sky stay below it (so a sunlit snowfield does not
    // turn into one giant star), while lanterns, the moon, the sun disc and specular glints pass.
    float thr = clamp(1.3 / max(p1.w, 0.05), 0.9, 6.0);
    float g = smoothstep(thr, thr * 1.7, l);
    float cap = thr * 4.0;
    return min(s, float3(cap, cap, cap)) * g;
}

// Star filter (linear HDR, pre-exposure): 6-point sparkle on bright points. A soft centre base
// comes from the bright-pass half bloom (t1); the rays sample HDR highlights along 3 axes at
// 0/60/120 deg (-> 0/60/120/180/240/300 deg) with STAR_TAPS taps per side at STAR_SPACING_PX
// (scaled by height/720) and weights exp(-k * 0.24), plus the centre tap. Axis 0 is warm-white,
// the diagonal axes slightly cool. Only lanterns, the moon, sun glints and snow speculars exceed
// the selective threshold, so the streaks stay thin and readable.
float3 star_filter_at(float2 uv, float2 screen_sz) {
    float strength = g_fx.w;
    if (strength <= 0.0005) return float3(0.0, 0.0, 0.0);
    float px = max(screen_sz.y, 1.0) / 720.0;
    float step_px = STAR_SPACING_PX * px;
    float2 step_uv = float2(step_px / max(screen_sz.x, 1.0), step_px / max(screen_sz.y, 1.0));
    float2 axes[3];
    axes[0] = float2(1.0, 0.0);
    axes[1] = float2(0.5, 0.8660254);
    axes[2] = float2(-0.5, 0.8660254);
    float3 warm = float3(1.0, 0.93, 0.80);
    float3 cool = float3(0.80, 0.90, 1.0);
    float3 acc = float3(0.0, 0.0, 0.0);

    // Soft bloom base at the pixel (t1, bright-pass half bloom) keeps the highlight cores
    // reading as glow; the crisp rays below carry the 6-point star.
    float3 bh = t_bloom_half.SampleLevel(s_linear, clamp(uv, float2(0.001, 0.001), float2(0.999, 0.999)), 0).rgb;
    acc += bh * 0.55 * warm;
    acc += star_tap(uv) * 0.5 * warm;

    [unroll] for (int a = 0; a < 3; a++) {
        float3 tint = (a == 0) ? warm : cool;
        [unroll] for (int k = 1; k <= STAR_TAPS; k++) {
            float w = exp(-(float)k * 0.24);
            float2 off = axes[a] * step_uv * (float)k;
            float3 s1 = star_tap(uv + off);
            float3 s2 = star_tap(uv - off);
            acc += (s1 + s2) * (w * tint);
        }
    }
    // No average across taps: at a highlight many taps hit the bright source (bright core),
    // while along a ray only the taps that land back on the highlight contribute.
    acc *= strength * 0.105;
    return clamp(acc, float3(0.0, 0.0, 0.0), float3(8.0, 8.0, 8.0));
}

// One procedural light-leak blob: a soft radial patch in aspect-corrected space whose radius and
// edges are warped by drifting fbm noise (organic creeping-light edge) and shaped by a
// noise-modulated falloff. Returns 0..1 coverage.
float leak_mask(float2 uv, float2 c, float radius, float aspect, float t, float seed) {
    float2 p = (uv - c) * float2(aspect, 1.0) / radius;
    float2 q = p * 1.6 + float2(seed * 5.3, seed * 2.7) + float2(t * 0.022, -t * 0.016);
    float n1 = fx_fbm(q);
    float n2 = fx_fbm(q * 1.9 + float2(4.7, 9.1));
    float2 warp = float2(n1 - 0.5, n2 - 0.5) * 0.95;
    float rr = length(p + warp);
    float body = 1.0 - smoothstep(0.18, 0.92, rr);
    float edge = smoothstep(0.34, 0.68, n1 * 0.55 + body * 0.60);
    float m = body * (0.30 + 0.70 * edge);
    return m * m * (3.0 - 2.0 * m);
}

// Light leaks (display space, after tonemap/grade/vignette, before grain): three overlapping
// edge-anchored colour blobs (amber/orange left & top, rose/magenta bottom-right) that slide
// and breathe subtly with time_seconds and leak_phase (0..1, periodic). Returns additive leak
// colour peaking around (1.0, 0.52, 0.16) * 0.88 * leak * ~0.9 in the corners.
float3 light_leak_at(float2 uv, float aspect) {
    float strength = g_fx.y;
    if (strength <= 0.0005) return float3(0.0, 0.0, 0.0);
    float phase = frac(g_fx.z);
    float t = g_sky_extra.y;
    float ph = phase * 6.28318;
    float breath = 0.92 + 0.08 * sin(t * 0.45 + ph);

    // Anchors sit just outside the frame edges/corners and slide a little with leak_phase.
    float2 cA = float2(-0.07 + 0.09 * sin(ph), 0.10 + 0.26 * (0.5 + 0.5 * sin(ph + 0.9)));
    float2 cB = float2(1.07 - 0.10 * sin(ph + 2.1), 0.94 - 0.26 * (0.5 + 0.5 * sin(ph + 3.0)));
    float2 cC = float2(0.88 + 0.12 * cos(ph + 0.4), 0.02 + 0.14 * (0.5 + 0.5 * cos(ph + 1.7)));

    float mA = leak_mask(uv, cA, 0.72, aspect, t, 1.3);
    float mB = leak_mask(uv, cB, 0.80, aspect, t, 2.7);
    float mC = leak_mask(uv, cC, 0.55, aspect, t, 4.1);
    float3 leak = float3(0.0, 0.0, 0.0);
    leak += float3(1.00, 0.52, 0.16) * (mA * 0.95);
    leak += float3(0.94, 0.22, 0.40) * (mB * 0.85);
    float3 cTint = lerp(float3(1.00, 0.62, 0.22), float3(0.95, 0.34, 0.52), 0.5 + 0.5 * sin(ph + 0.4));
    leak += cTint * (mC * 0.70);
    leak *= strength * 0.88 * breath;
    return saturate(leak);
}

// --- Overlay image helpers (display space): fit-mode UV remap + blend modes ---
// Fit (contain): whole image visible, centred, `inside` false outside the image rect.
// Fill (cover): centre crop, image covers the frame. Stretch: 0..1 UV straight through.
float2 overlay_sample_uv(float2 uv, float screen_aspect, float src_aspect, float fit, out bool inside) {
    float sa = max(src_aspect, 0.01);
    float fa = max(screen_aspect, 0.01);
    float2 s = float2(1.0, 1.0);
    if (fit < 0.5) {
        if (fa > sa) s.x = sa / fa; else s.y = fa / sa;
        float2 o = (uv - 0.5) / s + 0.5;
        inside = (o.x >= 0.0 && o.x <= 1.0 && o.y >= 0.0 && o.y <= 1.0);
        return o;
    } else if (fit < 1.5) {
        if (fa > sa) s.y = sa / fa; else s.x = fa / sa;
        inside = true;
        return (uv - 0.5) / s + 0.5;
    }
    inside = true;
    return uv;
}

float overlay_softlight_ch(float b, float s) {
    if (s <= 0.5) return b - (1.0 - 2.0 * s) * b * (1.0 - b);
    float d = b <= 0.25 ? ((16.0 * b - 12.0) * b + 4.0) * b : sqrt(max(b, 0.0));
    return b + (2.0 * s - 1.0) * (d - b);
}

// Blends `src` over `dst` (both display-linear 0..1) using overlay blend mode `mode`.
float3 overlay_blend_mode(float3 dst, float3 src, float mode) {
    if (mode < 0.5) return src;                             // Normal
    if (mode < 1.5) return 1.0 - (1.0 - dst) * (1.0 - src); // Screen
    if (mode < 2.5) return min(dst + src, 1.0);             // Add
    if (mode < 3.5) return dst * src;                       // Multiply
    if (mode < 4.5) {                                       // Overlay (base = dst)
        float3 lo = 2.0 * dst * src;
        float3 hi = 1.0 - 2.0 * (1.0 - dst) * (1.0 - src);
        return float3(dst.r < 0.5 ? lo.r : hi.r, dst.g < 0.5 ? lo.g : hi.g, dst.b < 0.5 ? lo.b : hi.b);
    }
    return float3(overlay_softlight_ch(dst.r, src.r), overlay_softlight_ch(dst.g, src.g),
                  overlay_softlight_ch(dst.b, src.b));      // Soft Light (W3C)
}

// --- Lens dirt (display space): procedural dust specks + soft smudges + fine scratches ---
float dirt_hash(float2 p) {
    float2 q = frac(p * float2(127.1, 311.7));
    q += dot(q, q + 34.23);
    return frac(q.x * q.y);
}

float dirt_noise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = dirt_hash(i);
    float b = dirt_hash(i + float2(1.0, 0.0));
    float c = dirt_hash(i + float2(0.0, 1.0));
    float d = dirt_hash(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float dirt_fbm(float2 p) {
    float v = 0.0;
    float a = 0.5;
    [unroll] for (int k = 0; k < 3; k++) {
        v += a * dirt_noise(p);
        p = p * 2.03 + float2(11.7, 5.3);
        a *= 0.5;
    }
    return v / 0.875;
}

// Returns a 0..1 dirt mask in aspect-corrected space (x in 0..aspect, y in 0..1): broad
// low-frequency smudges, one soft speck per jittered grid cell (with 3x3 neighbour search),
// a sparser fine-dust grid and two thin slightly-wavy scratches (one near-vertical, one
// diagonal). Only brightness-weighted in composite_ps so it glints in highlights.
float lens_dirt_at(float2 uv, float aspect) {
    float2 p = float2(uv.x * aspect, uv.y);
    float mask = 0.0;
    // 1. Broad smudges.
    float sm = dirt_fbm(p * 2.3 + float2(3.1, 7.4));
    mask += smoothstep(0.52, 0.86, sm) * 0.36;
    // 2. Dust specks.
    float2 gp = p * 10.0;
    float2 gi = floor(gp);
    float2 gf = frac(gp);
    [unroll] for (int j = -1; j <= 1; j++) {
        [unroll] for (int i = -1; i <= 1; i++) {
            float2 cell = gi + float2((float)i, (float)j);
            float h = dirt_hash(cell + float2(0.37, 0.91));
            if (h > 0.30) {
                float2 c = float2((float)i, (float)j) + 0.5 + 0.34 * (float2(dirt_hash(cell + 1.7), dirt_hash(cell + 4.3)) * 2.0 - 1.0);
                float rad = lerp(0.05, 0.18, dirt_hash(cell + 8.1));
                float spec = smoothstep(rad, rad * 0.25, length(gf - c));
                mask += spec * (0.20 + 0.42 * dirt_hash(cell + 9.7));
            }
        }
    }
    // 3. Fine sparse dust.
    float2 g2 = p * 27.0;
    float2 c2i = floor(g2);
    float2 c2f = frac(g2);
    float h2 = dirt_hash(c2i + float2(5.5, 2.5));
    if (h2 > 0.70) {
        float2 c = 0.5 + 0.30 * (float2(dirt_hash(c2i + 3.3), dirt_hash(c2i + 7.7)) * 2.0 - 1.0);
        float rad2 = lerp(0.08, 0.26, dirt_hash(c2i + 6.1));
        mask += smoothstep(rad2, rad2 * 0.30, length(c2f - c)) * 0.32;
    }
    // 4. Two fine scratches: one near-vertical line in the left-centre, one diagonal on the right.
    float s1 = abs(p.x - (0.28 * aspect + 0.16) - 0.012 * sin(p.y * 5.0 + 0.7) - 0.05 * p.y);
    mask += smoothstep(0.0055, 0.0, s1) * smoothstep(0.06, 0.24, p.y) * smoothstep(0.95, 0.60, p.y) * 0.55;
    float2 c2 = float2(0.64 * aspect, 0.50);
    float2 d2 = float2(0.852, 0.523);
    float2 n2 = float2(-0.523, 0.852);
    float t2 = dot(p - c2, d2);
    float w2 = dot(p - c2, n2) - 0.009 * sin(t2 * 6.0 + 2.1);
    mask += smoothstep(0.0045, 0.0, abs(w2)) * smoothstep(0.34, 0.10, abs(t2)) * 0.50;
    return clamp(mask, 0.0, 1.0);
}

static const float GOLDEN_ANGLE = 2.39996323;
static const int DOF_TAPS = 12;

// 4. Composite: DOF/tilt-shift -> particles -> finishing HDR FX (lens flare + star filter) ->
// bloom + halation -> exposure -> ACES -> contrast -> lift/gamma -> saturation/mono ->
// warmth/tint -> underwater tint -> vignette -> light leaks -> grain. Output is display-linear
// 0..1; the _SRGB RTV encodes it. Alpha: scene coverage (HDR scene alpha, averaged by the DOF
// scatter) when the backdrop is Transparent (g_mist.z == 4), else opaque 1.0.
float4 composite_ps(PostVSOut i) : SV_Target {
    float4 hdr4 = t_src.SampleLevel(s_linear, i.uv, 0);
    float3 hdr = hdr4.rgb;
    float alpha = hdr4.a;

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
        float acc_a = alpha;
        float wsum = 1.0;
        [unroll] for (int k = 1; k <= DOF_TAPS; k++) {
            float fk = (float)k;
            float r = sqrt(fk / (float)DOF_TAPS);
            float ang = fk * GOLDEN_ANGLE;
            float2 off = float2(cos(ang), sin(ang)) * (r * radius) * inv_screen;
            float2 suv = clamp(i.uv + off, float2(0.001, 0.001), float2(0.999, 0.999));
            float4 tap = t_src.SampleLevel(s_linear, suv, 0);
            acc += tap.rgb;
            acc_a += tap.a;
            wsum += 1.0;
        }
        hdr = acc / wsum;
        alpha = acc_a / wsum;
    }

    // --- Sharpen + clarity (linear HDR scene, before tonemap). Sharpen = 9-tap unsharp mask
    //     (centre - 3x3 box average) at +-1 px; clarity = 8-tap wide ring (radius 10 px scaled by
    //     height / 720) local-contrast unsharp. Both skipped entirely when 0. ---
    if (g_grade2.z > 0.0005 || g_grade2.w > 0.0005) {
        float2 texel = 1.0 / screen_sz;
        if (g_grade2.z > 0.0005) {
            float3 sum = hdr;
            [unroll] for (int sy = -1; sy <= 1; sy++) {
                [unroll] for (int sx = -1; sx <= 1; sx++) {
                    if (sx != 0 || sy != 0) {
                        float2 suv = clamp(i.uv + float2((float)sx, (float)sy) * texel,
                                           float2(0.0005, 0.0005), float2(0.9995, 0.9995));
                        sum += t_src.SampleLevel(s_linear, suv, 0).rgb;
                    }
                }
            }
            float3 avg = sum * (1.0 / 9.0);
            hdr = max(hdr + (hdr - avg) * (g_grade2.z * 0.55), 0.0);
        }
        if (g_grade2.w > 0.0005) {
            float rad = 10.0 * (screen_sz.y / 720.0);
            float3 ring = float3(0.0, 0.0, 0.0);
            [unroll] for (int k = 0; k < 8; k++) {
                float ang = (float)k * 0.7853981634;
                float2 suv = clamp(i.uv + float2(cos(ang), sin(ang)) * rad * texel,
                                   float2(0.0005, 0.0005), float2(0.9995, 0.9995));
                ring += t_src.SampleLevel(s_linear, suv, 0).rgb;
            }
            ring *= 0.125;
            hdr = max(hdr + (hdr - ring) * (g_grade2.w * 0.30), 0.0);
        }
    }

    // --- Atmosphere / weather particles (linear HDR over the DOF result, pre-exposure/bloom) ---
    if (g_clouds.z > 0.5 && g_clouds.w > 0.001) {
        float4 parts = particles_at(i);
        hdr = hdr * (1.0 - parts.a) + parts.rgb;
    }

    // --- Finishing HDR FX (linear HDR, pre-exposure): lens flare (sun glow/ghosts/streak/rays,
    //     depth-occluded behind terrain) + star filter (6-point streaks from bright highlights
    //     in the half-res bloom). Skipped entirely when both are off. ---
    if (g_fx.x > 0.0005 || g_fx.w > 0.0005) {
        hdr += lens_flare_at(i.uv, screen_sz) + star_filter_at(i.uv, screen_sz);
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

    // --- Split toning: luma-weighted multiplicative shadow / highlight tints (0.5 = neutral).
    //     Shadow weight falls from 1 at black to 0 at the balance luma; highlight weight rises
    //     from 0 at the balance luma to 1 at white. Each tint gain is 2 * tint colour. ---
    float split_strength = saturate(g_grade2.x);
    if (split_strength > 0.0005) {
        float l3 = saturate(dot(c, float3(0.2126, 0.7152, 0.0722)));
        float sb = clamp(g_grade2.y, 0.05, 0.95);
        float w_sh = 1.0 - smoothstep(0.0, sb, l3);
        float w_hi = smoothstep(sb, 1.0, l3);
        float3 sh_gain = lerp(float3(1.0, 1.0, 1.0), g_split_sh.rgb * 2.0, w_sh * split_strength);
        float3 hi_gain = lerp(float3(1.0, 1.0, 1.0), g_split_hi.rgb * 2.0, w_hi * split_strength);
        c = max(c * sh_gain * hi_gain, 0.0);
    }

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

    // --- 3D LUT (.cube imported as an N x N*N UNORM strip): display-referred lookup in encoded
    //     sRGB space (encode -> manual trilinear across two slices -> lerp by strength -> decode
    //     so the sRGB RTV encodes once). Requires a 2+ texel LUT texture; skipped when 0. ---
    float lut_strength = saturate(g_style2.w);
    if (lut_strength > 0.0005) {
        uint lw;
        uint lh;
        t_lut.GetDimensions(lw, lh);
        float n = (float)lw;
        if (n >= 2.0 && (uint)lh >= (uint)lw * (uint)lw) {
            float3 enc = linear_to_srgb(c);
            float3 f = enc * (n - 1.0);
            float b0 = floor(f.z);
            float b1 = min(b0 + 1.0, n - 1.0);
            float fb = f.z - b0;
            float inv_n = 1.0 / n;
            float inv_nn = 1.0 / (n * n);
            float2 uv0 = float2((f.x + 0.5) * inv_n, (b0 * n + f.y + 0.5) * inv_nn);
            float2 uv1 = float2((f.x + 0.5) * inv_n, (b1 * n + f.y + 0.5) * inv_nn);
            float3 l0 = t_lut.SampleLevel(s_linear, uv0, 0).rgb;
            float3 l1 = t_lut.SampleLevel(s_linear, uv1, 0).rgb;
            float3 graded = lerp(enc, lerp(l0, l1, fb), lut_strength);
            c = srgb_to_linear(saturate(graded));
        }
    }

    // --- Vignette: soft falloff from the center, aspect-corrected so it stays circular-ish ---
    float2 q = (i.uv - 0.5) * float2(p1.z, 1.0);
    float r = length(q);
    c *= 1.0 - p1.y * smoothstep(0.22, 1.0, r);

    // --- Light leaks (display space, after grade + vignette, before grain): screen-weighted
    //     additive blend of the procedural edge blobs; attenuated a little in deep blacks so
    //     shadows keep their weight. Skipped entirely when leak is off. ---
    float leak_amt = g_fx.y;
    if (leak_amt > 0.0005) {
        float3 leak = light_leak_at(i.uv, max(p1.z, 0.2));
        float lmax = max(max(c.r, c.g), c.b);
        leak *= 0.72 + 0.28 * smoothstep(0.0, 0.22, lmax);
        c = saturate(c + leak * (1.0 - c * 0.30));
    }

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

    // --- Lens dirt (display space, after grain): procedural dust specks, soft smudges and
    //     scratches, multiplied by bright display areas so it glints in highlights (warm-neutral
    //     tint). Skipped entirely when lens_dirt <= 0.0005. ---
    float dirt = clamp(g_lens_dirt.x, 0.0, 1.2);
    if (dirt > 0.0005) {
        float lum_d = dot(c, float3(0.2126, 0.7152, 0.0722));
        float bright = smoothstep(0.55, 1.0, lum_d);
        float dmask = lens_dirt_at(i.uv, max(p1.z, 0.2));
        c += dmask * bright * float3(1.0, 0.94, 0.84) * (dirt * 0.62);
    }

    // --- Overlay image (display space, after lens dirt, before output): user PNG/JPG uploaded
    //     to t6 as raw sRGB bytes; decoded to display-linear and blended in display-linear by
    //     source alpha * opacity (Normal / Screen / Add / Multiply / Overlay / Soft Light). Fit
    //     modes: contain (centred, nothing outside the image), cover (centre crop), stretch. The
    //     1x1 transparent dummy makes the disabled / not-loaded case a no-op. ---
    float ov_op = clamp(g_overlay.x, 0.0, 1.0);
    if (g_overlay.w > 0.5 && ov_op > 0.0005) {
        bool ov_inside = false;
        float2 ouv = overlay_sample_uv(i.uv, max(p1.z, 0.2), max(g_lens_dirt.y, 0.01), g_overlay.z, ov_inside);
        if (ov_inside) {
            float4 os = t_overlay.SampleLevel(s_linear, saturate(ouv), 0);
            float3 osrc = srgb_to_linear(saturate(os.rgb));
            float3 oblended = overlay_blend_mode(saturate(c), osrc, g_overlay.y);
            c = lerp(c, oblended, saturate(os.a) * ov_op);
        }
    }

    // Transparent backdrop: alpha carries scene coverage (RGB stays as graded with the black
    // matte sky, so the straight-alpha PNG composites without a fringe); else opaque.
    float out_a = ((uint)(g_mist.z + 0.5) == 4u) ? saturate(alpha) : 1.0;
    return float4(saturate(c), out_a);
}

// 5. FXAA (console/quality-lite variant, ~9 taps): operates on the raw sRGB-encoded values of
// the LDR intermediate (t0 is a UNORM SRV view of the B8G8R8A8_UNORM resource), detects luma
// edges in the 2x2 neighborhood + center, computes the edge direction and blends along it.
// The filtered encoded colour is decoded back to linear so the sRGB RTV encodes it exactly once.
float fxaa_luma(float3 c) {
    return dot(c, float3(0.299, 0.587, 0.114));
}

float4 fxaa_sample(float2 uv, float2 inv) {
    float2 lo = inv * 0.5;
    return t_src.SampleLevel(s_linear, clamp(uv, lo, 1.0 - lo), 0);
}

// Alpha (scene coverage in Transparent backdrop mode) rides along with the same tap weights as
// the filtered RGB so an anti-aliased silhouette keeps its partial coverage.
float4 fxaa_ps(PostVSOut i) : SV_Target {
    float2 inv = max(p2.xy, float2(1e-6, 1e-6));
    float4 sM = t_src.SampleLevel(s_linear, i.uv, 0);
    float3 rgbM = sM.rgb;
    float aM = sM.a;
    float3 rgbNW = fxaa_sample(i.uv + float2(-1.0, -1.0) * inv, inv).rgb;
    float3 rgbNE = fxaa_sample(i.uv + float2(1.0, -1.0) * inv, inv).rgb;
    float3 rgbSW = fxaa_sample(i.uv + float2(-1.0, 1.0) * inv, inv).rgb;
    float3 rgbSE = fxaa_sample(i.uv + float2(1.0, 1.0) * inv, inv).rgb;
    float lM = fxaa_luma(rgbM);
    float lNW = fxaa_luma(rgbNW);
    float lNE = fxaa_luma(rgbNE);
    float lSW = fxaa_luma(rgbSW);
    float lSE = fxaa_luma(rgbSE);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    float range = lMax - lMin;
    if (range < max(0.0312, lMax * 0.125)) {
        return float4(srgb_to_linear(rgbM), aM);
    }
    float2 dir = float2(
        -((lNW + lNE) - (lSW + lSE)),
        ((lNW + lSW) - (lNE + lSE))
    );
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.25 * (1.0 / 8.0), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, float2(-8.0, -8.0), float2(8.0, 8.0)) * inv;
    float4 sA0 = fxaa_sample(i.uv + dir * (1.0 / 3.0 - 0.5), inv);
    float4 sA1 = fxaa_sample(i.uv + dir * (2.0 / 3.0 - 0.5), inv);
    float3 rgbA = 0.5 * (sA0.rgb + sA1.rgb);
    float aA = 0.5 * (sA0.a + sA1.a);
    float4 sB0 = fxaa_sample(i.uv + dir * -0.5, inv);
    float4 sB1 = fxaa_sample(i.uv + dir * 0.5, inv);
    float3 rgbB = rgbA * 0.5 + 0.25 * (sB0.rgb + sB1.rgb);
    float aB = aA * 0.5 + 0.25 * (sB0.a + sB1.a);
    float lB = fxaa_luma(rgbB);
    float pickB = (lB >= lMin && lB <= lMax) ? 1.0 : 0.0;
    float3 rgb = lerp(rgbA, rgbB, pickB);
    float fa = lerp(aA, aB, pickB);
    return float4(srgb_to_linear(saturate(rgb)), saturate(fa));
}

// 6. Stylised effect cards (style_ps): reads the graded LDR intermediate (t_src is the UNORM
// SRV view of the B8G8R8A8_UNORM resource -> raw sRGB-encoded bytes 0..1) and applies one card
// in encoded/perceptual space with neighbour Load() taps, then decodes back to linear so the
// sRGB RTV encodes once (same convention as fxaa_ps). Driven by g_style = (kind, amount,
// param, param2) and g_style_rgb.rgb (outline/tint ink colour, display sRGB 0..1). kind:
//   0 none (pass-through; the pass is skipped entirely in C), 1 cel/toon, 2 pixelate,
//   3 posterize, 4 halftone, 5 dither, 6 CRT, 7 RGB split, 8 sketch/crosshatch.
// Param is a normalised 0..1 value mapped per card to a real domain value below.
static const int STYLE_BAYER4[16] = {
    0, 8, 2, 10,
    12, 4, 14, 6,
    3, 11, 1, 9,
    15, 7, 13, 5
};

float style_luma(float3 c) {
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

float4 style_load(float2 p, float2 res) {
    int2 ip = int2(clamp(p, float2(0.0, 0.0), res - float2(1.0, 1.0)));
    return t_src.Load(int3(ip, 0));
}

float style_luma_at(float2 p, float2 res) {
    return style_luma(style_load(p, res).rgb);
}

// 3x3 Sobel gradient magnitude on encoded luma, taps `step_px` apart; normalised so a full
// black/white step is ~1.0 (max 4 * 0.25).
float style_sobel(float2 p, float2 res, float step_px) {
    float2 s = float2(step_px, step_px);
    float tl = style_luma_at(p + float2(-s.x, -s.y), res);
    float tc = style_luma_at(p + float2(0.0, -s.y), res);
    float tr = style_luma_at(p + float2(s.x, -s.y), res);
    float ml = style_luma_at(p + float2(-s.x, 0.0), res);
    float mr = style_luma_at(p + float2(s.x, 0.0), res);
    float bl = style_luma_at(p + float2(-s.x, s.y), res);
    float bc = style_luma_at(p + float2(0.0, s.y), res);
    float br = style_luma_at(p + float2(s.x, s.y), res);
    float gx = (tr + 2.0 * mr + br) - (tl + 2.0 * ml + bl);
    float gy = (bl + 2.0 * bc + br) - (tl + 2.0 * tc + tr);
    return sqrt(gx * gx + gy * gy) * 0.25;
}

float4 style_ps(PostVSOut i) : SV_Target {
    float2 res = max(float2(g_sky_extra.z, g_sky_extra.w), float2(1.0, 1.0));
    float2 pix = i.uv * res;
    int2 ip = int2(clamp(floor(pix), float2(0.0, 0.0), res - float2(1.0, 1.0)));
    float4 orig = t_src.Load(int3(ip, 0));
    orig = saturate(orig);
    float kind = floor(g_style.x + 0.5);
    float amount = saturate(g_style.y);
    float param = saturate(g_style.z);
    float3 ink = saturate(g_style_rgb.rgb);
    // Pixel scale relative to 720p so line/block sizes read the same at every output size.
    float pxs = max(1.0, floor(res.y / 720.0 + 0.5));
    float3 outc = orig.rgb;
    float outa = orig.a;

    if (kind < 0.5) {
        // 0. None: pass-through (C skips the pass entirely when kind < 1; kept for safety).
        outc = orig.rgb;
    } else if (kind < 1.5) {
        // 1. Cel / Toon: luminance bands (param -> 3..6 bands) preserving hue, plus a 3x3
        //    Sobel luma edge inked in g_style_rgb (param also tightens the edge threshold).
        float bands = 3.0 + floor(param * 3.0);
        float l = style_luma(orig.rgb);
        float ql = min(floor(l * bands), bands - 1.0) / max(bands - 1.0, 1.0);
        float3 cel = saturate((orig.rgb / max(l, 1e-3)) * ql);
        cel = lerp(cel, float3(ql, ql, ql), 0.08);
        float mag = style_sobel(floor(pix), res, pxs);
        float thr = lerp(0.20, 0.07, param);
        float e = smoothstep(thr, thr * 2.2, mag);
        outc = lerp(lerp(orig.rgb, cel, amount), ink, e * amount);
    } else if (kind < 2.5) {
        // 2. Pixelate / Mosaic: snap to square blocks of 4..48 px (param) at 720p scale and
        //    take the block-centre colour; amount crossfades with the original.
        float bs = max(2.0, floor(lerp(4.0, 48.0, param) * pxs + 0.5));
        float2 cellp = floor(pix / bs);
        float4 s = style_load(cellp * bs + floor(bs * 0.5), res);
        outc = lerp(orig.rgb, s.rgb, amount);
        outa = lerp(orig.a, s.a, amount);
    } else if (kind < 3.5) {
        // 3. Posterize: per-channel quantisation to 2..16 levels (param).
        float levels = max(2.0, floor(2.0 + param * 14.0 + 0.5));
        float3 q = floor(orig.rgb * (levels - 1.0) + 0.5) / (levels - 1.0);
        outc = lerp(orig.rgb, saturate(q), amount);
    } else if (kind < 4.5) {
        // 4. Halftone: 45-degree rotated round dots, cell 4..24 px (param), ink dot radius
        //    following local darkness (1 - luma); paper white + ink (g_style_rgb).
        float cell = max(4.0, floor(lerp(4.0, 24.0, param) * pxs + 0.5));
        float2 rp = float2(pix.x + pix.y, pix.x - pix.y) * 0.70710678;
        float2 f = frac(rp / cell) - 0.5;
        float d = length(f);
        float l = style_luma(orig.rgb);
        float r = sqrt(saturate(1.0 - l)) * 0.72;
        float aa = 1.5 / cell;
        float m = 1.0 - smoothstep(r - aa, r + aa, d);
        float3 two = lerp(float3(1.0, 1.0, 1.0), ink, m);
        outc = lerp(orig.rgb, two, amount);
    } else if (kind < 5.5) {
        // 5. Dither: 4x4 ordered Bayer thresholding to 2..8 levels per channel (param).
        float levels = max(2.0, floor(2.0 + param * 6.0 + 0.5));
        int bx = ip.x & 3;
        int by = ip.y & 3;
        float bayer = ((float)STYLE_BAYER4[by * 4 + bx] + 0.5) / 16.0;
        float3 q = floor(orig.rgb * (levels - 1.0) + bayer) / (levels - 1.0);
        outc = lerp(orig.rgb, saturate(q), amount);
    } else if (kind < 6.5) {
        // 6. CRT: barrel curvature (param 0..1 -> 0..0.22 k), black outside the tube, 3 px
        //    (720p-scaled) scanlines, tri-phosphor mask, 0.6 px phosphor shift and tube vignette.
        float2 cc = i.uv * 2.0 - 1.0;
        float k = param * 0.22;
        float2 suv = (cc * (1.0 + k * dot(cc, cc))) * 0.5 + 0.5;
        float inside = step(0.0, suv.x) * step(suv.x, 1.0) * step(0.0, suv.y) * step(suv.y, 1.0);
        float3 crt = float3(0.0, 0.0, 0.0);
        float crta = 0.0;
        if (inside > 0.5) {
            float4 s = t_src.SampleLevel(s_linear, suv, 0);
            float2 poff = float2(0.6 / res.x, 0.0);
            float sr = t_src.SampleLevel(s_linear, suv + poff, 0).r;
            float sb = t_src.SampleLevel(s_linear, suv - poff, 0).b;
            crt = float3(sr, s.g, sb);
            float scan = 0.5 + 0.5 * cos(pix.y * (6.2831853 / (3.0 * pxs)));
            crt *= 1.0 - 0.34 * scan;
            float ph = pix.x * (6.2831853 / (3.0 * pxs));
            float3 trio = float3(
                0.5 + 0.5 * cos(ph),
                0.5 + 0.5 * cos(ph - 2.0943951),
                0.5 + 0.5 * cos(ph - 4.1887902)
            );
            crt *= lerp(float3(1.0, 1.0, 1.0), 0.80 + 0.40 * trio, 0.55);
            crt *= 1.0 - 0.30 * saturate(dot(cc, cc) * 0.5);
            crta = s.a;
        }
        outc = lerp(orig.rgb, crt, amount);
        outa = lerp(orig.a, crta, amount);
    } else if (kind < 7.5) {
        // 7. RGB split: radial chromatic aberration, channel offset 2..16 px (param, 720p
        //    scale) scaled by amount; G stays put, R/B shift along the centre-out vector.
        float2 cc = (i.uv - 0.5) * float2(res.x / max(res.y, 1.0), 1.0);
        float2 dir = length(cc) > 1e-4 ? normalize(cc) : float2(1.0, 0.0);
        float split_px = lerp(2.0, 16.0, param) * pxs * amount;
        float2 off = dir * split_px / res;
        float sr = t_src.SampleLevel(s_linear, clamp(i.uv + off, 0.0, 1.0), 0).r;
        float sb = t_src.SampleLevel(s_linear, clamp(i.uv - off, 0.0, 1.0), 0).b;
        outc = float3(sr, orig.g, sb);
    } else {
        // 8. Sketch / crosshatch: pencil Sobel edges + paper tone + 45-degree hatching that
        //    widens in shadows with a second crosshatch pass in the darkest areas; hatch cell
        //    6..14 px (param 720p scale).
        float cell = max(4.0, lerp(6.0, 14.0, param) * pxs);
        float mag = style_sobel(floor(pix), res, pxs);
        float e = smoothstep(0.08, 0.22, mag);
        float l = style_luma(orig.rgb);
        float dark = saturate(1.0 - l);
        float h1 = abs(frac((pix.x + pix.y) / cell) - 0.5) * 2.0;
        float w = 0.16 + 0.30 * dark;
        float m1 = 1.0 - smoothstep(w - 0.12, w + 0.12, h1);
        float h2 = abs(frac((pix.x - pix.y) / cell) - 0.5) * 2.0;
        float m2 = (1.0 - smoothstep(w - 0.12, w + 0.12, h2)) * smoothstep(0.35, 0.65, dark);
        float pencil = saturate(max(max(e, m1 * 0.85), m2 * 0.70) + dark * 0.10);
        float3 paper = lerp(float3(0.94, 0.92, 0.87), float3(0.99, 0.98, 0.95), 1.0 - dark);
        float3 sk = lerp(paper, ink, pencil);
        outc = lerp(orig.rgb, sk, amount);
    }

    return float4(srgb_to_linear(saturate(outc)), saturate(outa));
}
