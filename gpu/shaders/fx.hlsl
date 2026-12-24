// Voxel 3D FX emitter shader (gpu/shaders/fx.hlsl): procedural HDR particles drawn into the
// linear RGBA16F scene pass with additive blending (ONE / ONE), depth TESTED (LESS) against the
// scene depth buffer with depth WRITE OFF. Because the particles land in the HDR scene before
// run_post, bloom, DOF (bokeh on out-of-focus orbs), tilts, lens flare and the star filter all
// pick them up automatically; depth testing lets arch/wall geometry occlude them.
//
// One PSO serves both emitter kinds (g_kind.x): 0 = Sparks (rising, gravity-arced streaks with
// drag, turbulence, shrink and a white-hot -> colour -> ember ramp), 1 = Orbs (slow-drifting soft
// glowing points with wander + blink, sized to read as bokeh discs when DOF is on).
//
// Geometry: no vertex/index buffers. SV_VertexID 0..5 = one quad (2 triangles), SV_InstanceID =
// particle index within the emitter (DrawInstanced(6, count)). Particle motion is closed-form and
// deterministic from time + a hash of the particle index + emitter seed, so stills at a given
// clock and live frames agree with no CPU simulation state.
//
// Root signature (see create_fx_pipeline in vx_gpu.c):
//   b0 root constants: 52 dwords (VX_FX_CONST_DWORDS)
//       0..3   pos.xyz + radius (spread / orbit radius)
//       4..7   colour.rgb (linear) + intensity (HDR multiplier)
//       8..11  kind, seed, speed, gravity
//       12..15 lifetime, size, spread, wander
//       16..19 twinkle, streak, turbulence (unused; wander drives wobble), time_seconds
//       20..23 camera right.xyz + aspect (w/h)
//       24..27 camera up.xyz + viewport height in px
//       28..31 camera position.xyz + reserved
//       32..35 camera forward.xyz + reserved
//       36..51 view_proj (column-major 4x4, D3D clip z in [0, 1])
//   no SRVs, no samplers, no CBVs.
//
// Output: additive premultiplied colour (float4(colour * alpha, 0)) — alpha 0 leaves the scene
// coverage alpha (transparent-backdrop matte) untouched.
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/fx_dxil.inc.

cbuffer FxParams : register(b0) {
    float4 g_pos_radius;   // 0  xyz = emitter origin, w = radius (spread / orbit radius)
    float4 g_color;        // 4  rgb = linear colour, w = intensity (HDR multiplier)
    float4 g_kind;         // 8  x = kind (0 sparks, 1 orbs), y = seed, z = speed, w = gravity
    float4 g_life;         // 12 x = lifetime, y = size, z = spread, w = wander
    float4 g_twinkle;      // 16 x = twinkle, y = streak, z = turbulence, w = time_seconds
    float4 g_cam_right;    // 20 xyz = camera right (unit), w = aspect (width / height)
    float4 g_cam_up;       // 24 xyz = camera up (unit), w = viewport height px
    float4 g_camera_pos;   // 28 xyz = camera eye, w = reserved
    float4 g_cam_fwd;      // 32 xyz = camera forward (unit), w = reserved
    column_major float4x4 g_view_proj; // 36..51
};

struct FxVSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 col : COLOR0;
    float alpha : TEXCOORD1;
};

float fx_hash11(float p) {
    p = frac(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return frac(p);
}

FxVSOut fx_vs(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    static const float2 CORNERS[6] = {
        float2(-1.0, -1.0), float2(1.0, -1.0), float2(1.0, 1.0),
        float2(-1.0, -1.0), float2(1.0, 1.0), float2(-1.0, 1.0)
    };
    float2 corner = CORNERS[vid];

    float idx = (float)iid + 1.0;
    float seed = g_kind.y;
    float kind = g_kind.x;
    float speed = g_kind.z;
    float gravity = g_kind.w;
    float lifetime = max(g_life.x, 0.05);
    float base_size = max(g_life.y, 0.001);
    float spread = max(g_pos_radius.w, 0.0);
    float wander = saturate(g_life.w);
    float twinkle = saturate(g_twinkle.x);
    float streak = saturate(g_twinkle.y);
    float time = g_twinkle.w;

    // Deterministic per-particle random taps.
    float h0 = fx_hash11(idx * 1.13 + seed * 17.0);
    float h1 = fx_hash11(idx * 2.71 + seed * 31.0 + 5.0);
    float h2 = fx_hash11(idx * 3.37 + seed * 47.0 + 9.0);
    float h3 = fx_hash11(idx * 4.19 + seed * 61.0 + 13.0);
    float h4 = fx_hash11(idx * 5.53 + seed * 73.0 + 19.0);

    // Random unit-sphere direction.
    float zu = h1 * 2.0 - 1.0;
    float phi = h2 * 6.2831853;
    float sr = sqrt(saturate(1.0 - zu * zu));
    float3 rdir = float3(sr * cos(phi), zu, sr * sin(phi));

    float3 centre;
    float size;
    float3 tint = g_color.rgb;
    float alpha = 1.0;
    float3 axis_u;
    float3 axis_v;
    float half_u;
    float half_v;

    if (kind < 0.5) {
        // --- Sparks -----------------------------------------------------------
        // Continuous emitter: every particle cycles through its lifetime with a random phase
        // offset, so at any time the full count is spread over all ages.
        float a = frac(time / lifetime + h0);
        float age = a * lifetime;
        float3 spawn = g_pos_radius.xyz + rdir * (spread * pow(h3, 0.3333333));
        float3 vdir = normalize(rdir + float3(0.0, 0.85, 0.0));
        float3 v0 = vdir * (speed * (0.45 + 0.55 * h4));
        // Closed-form ballistic motion with a gentle fixed air drag k = 0.5.
        float k = 0.5;
        float e = exp(-k * age);
        float d = (1.0 - e) / k;
        float gd = (age - d) / k;
        float3 wob = float3(
            sin(age * 3.1 + h1 * 6.2831853),
            0.6 * sin(age * 2.3 + h2 * 6.2831853),
            sin(age * 2.7 + h3 * 6.2831853)
        );
        float3 pos = spawn + v0 * d + float3(0.0, gravity * gd, 0.0) + wob * (wander * 0.45 * age);
        float3 vel = v0 * e + float3(0.0, gravity * (1.0 - e) / k, 0.0);

        size = base_size * (1.0 - 0.55 * a);
        // Colour ramp over life: white-hot -> emitter colour -> dim ember.
        float3 hot = float3(1.0, 0.95, 0.85);
        float3 ember = g_color.rgb * 0.35;
        if (a < 0.18) {
            tint = lerp(hot, g_color.rgb, a / 0.18);
        } else {
            tint = lerp(g_color.rgb, ember, (a - 0.18) / 0.82);
        }
        alpha = smoothstep(0.0, 0.05, a) * (1.0 - smoothstep(0.70, 1.0, a));
        float flick = 1.0 - twinkle * 0.55 * (0.5 + 0.5 * sin(time * (17.0 + 13.0 * h1) + idx * 3.7 + seed));
        alpha *= flick;

        // Motion-stretched streak: the quad's long axis follows the velocity projected into the
        // camera plane; round sprites when the velocity is tiny or streak is off.
        float vr = dot(vel, g_cam_right.xyz);
        float vu = dot(vel, g_cam_up.xyz);
        float v2 = sqrt(vr * vr + vu * vu);
        if (streak > 0.02 && v2 > 0.05) {
            float2 d2 = float2(vr, vu) / v2;
            float half_len = clamp(v2 * streak * 0.16, size, size * 6.0);
            float half_wid = size * lerp(0.85, 0.5, streak);
            axis_u = g_cam_right.xyz * d2.x + g_cam_up.xyz * d2.y;
            axis_v = g_cam_right.xyz * (-d2.y) + g_cam_up.xyz * d2.x;
            half_u = half_len;
            half_v = half_wid;
        } else {
            axis_u = g_cam_right.xyz;
            axis_v = g_cam_up.xyz;
            half_u = size;
            half_v = size;
        }
        centre = pos;
    } else {
        // --- Orbs / floating lights / fireflies --------------------------------
        float3 off0 = rdir * (spread * (0.25 + 0.75 * pow(h3, 0.3333333)));
        float sp = max(speed, 0.02);
        float3 ph = float3(h1, h2, h3) * 6.2831853;
        float3 drift = float3(
            sin(time * sp * (0.55 + 0.35 * h1) + ph.x) + 0.5 * sin(time * sp * (0.95 + 0.5 * h2) + ph.z),
            0.65 * sin(time * sp * (0.70 + 0.40 * h2) + ph.y) + 0.35 * sin(time * sp * (1.25 + 0.5 * h4) + ph.x),
            cos(time * sp * (0.50 + 0.40 * h3) + ph.z) + 0.5 * cos(time * sp * (0.90 + 0.45 * h4) + ph.y)
        ) * (spread * wander * 0.30);
        centre = g_pos_radius.xyz + off0 + drift;
        size = base_size * (1.0 + 0.15 * sin(time * (0.8 + 0.9 * h1) + h2 * 6.2831853));
        // Soft blink: 0.30..1.00 brightness multiplied by a squared sine pulse scaled by twinkle.
        float blink = 0.5 + 0.5 * sin(time * (1.4 + 2.2 * h1) + h3 * 6.2831853);
        blink *= blink;
        alpha = lerp(1.0, 0.30 + 0.70 * blink, twinkle);
        tint = g_color.rgb;
        axis_u = g_cam_right.xyz;
        axis_v = g_cam_up.xyz;
        half_u = size;
        half_v = size;
    }

    FxVSOut o;
    float4 cc = mul(g_view_proj, float4(centre, 1.0));
    if (cc.w <= 0.02) {
        // Behind the camera: degenerate vertex outside clip space.
        o.pos = float4(2.0, 2.0, 2.0, 1.0);
        o.uv = corner;
        o.col = float3(0.0, 0.0, 0.0);
        o.alpha = 0.0;
        return o;
    }
    float4 cu = mul(g_view_proj, float4(centre + axis_u * half_u, 1.0));
    float4 cv = mul(g_view_proj, float4(centre + axis_v * half_v, 1.0));
    float inv_w = 1.0 / cc.w;
    float2 ndc_c = cc.xy * inv_w;
    float wu = cu.w > 0.05 ? cu.w : 0.05;
    float wv = cv.w > 0.05 ? cv.w : 0.05;
    float2 ndc_u = clamp(cu.xy / wu - ndc_c, float2(-8.0, -8.0), float2(8.0, 8.0));
    float2 ndc_v = clamp(cv.xy / wv - ndc_c, float2(-8.0, -8.0), float2(8.0, 8.0));
    // Keep tiny / distant particles at least ~1.4 px in half-extent so they never vanish
    // between pixels (sparks stay visible as fine points; orbs stay round dots).
    float vp_h = max(g_cam_up.w, 1.0);
    float aspect = max(g_cam_right.w, 0.01);
    float2 min_ndc = float2(2.0 * 1.4 / (vp_h * aspect), 2.0 * 1.4 / vp_h);
    float2 ex = abs(ndc_u) + abs(ndc_v);
    float2 grow = float2(
        (ex.x < min_ndc.x && ex.x > 1e-7) ? min_ndc.x / ex.x : 1.0,
        (ex.y < min_ndc.y && ex.y > 1e-7) ? min_ndc.y / ex.y : 1.0
    );
    ndc_u *= grow;
    ndc_v *= grow;
    float2 ndc = ndc_c + ndc_u * corner.x + ndc_v * corner.y;
    o.pos = float4(ndc * cc.w, cc.z, cc.w);
    o.uv = corner;
    o.col = tint * g_color.w;
    o.alpha = alpha;
    return o;
}

float4 fx_ps(FxVSOut i) : SV_Target {
    float d2 = dot(i.uv, i.uv);
    if (d2 >= 1.0) discard;
    float d = sqrt(d2);
    float edge = 1.0 - d; // 0 at the rim, 1 at the centre
    float fall;
    if (g_kind.x < 0.5) {
        // Spark: tight soft core + hot centre.
        fall = pow(edge, 2.4) + 0.55 * pow(edge, 6.0);
    } else {
        // Orb: broad soft disc with a flat-ish centre so out-of-focus orbs bloom into bokeh discs.
        fall = pow(edge * (0.55 + 0.45 * edge), 1.35) * 1.15 + 0.35 * pow(edge, 5.0);
    }
    float3 c = i.col * (fall * i.alpha);
    return float4(c, 0.0);
}
