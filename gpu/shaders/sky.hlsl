// Voxel sky shader (gpu/shaders/sky.hlsl): fullscreen triangle drawn first in the main pass
// (depth test/write off, so it sits behind the world). Vertical horizon -> zenith gradient with
// a warm sun-side tint, soft sun halo + disc, and a below-horizon blend into the fog color so
// distant terrain edges melt into the haze. Faint stars only when the sun is near/below the
// horizon. Shares exposure + ACES tone mapping with world.hlsl; outputs linear 0..1 to the
// _SRGB RTV.
//
// Root signature (see create_sky_pipeline in vx_gpu.c):
//   b0 root CBV: 256 B SceneConstants (same layout as world.hlsl's WorldScene b2, read via the
//                per-frame constant buffer; g_inv_view_proj + g_camera_pos reconstruct rays).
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
    float4 g_fog;   // rgb = fog color, w = fog start
    float4 g_params; // x exposure, y ambient_strength, z shadow_strength, w fog end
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

float3 tonemap_aces(float3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float hash31(float3 p) {
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float4 sky_ps(SkyVSOut i) : SV_Target {
    // Reconstruct the world-space view ray: far-plane clip corner -> world -> minus eye.
    float4 far_pt = mul(g_inv_view_proj, float4(i.ndc, 1.0, 1.0));
    float3 dir = normalize(far_pt.xyz / far_pt.w - g_camera_pos.xyz);

    float3 sun_dir = normalize(g_sun_dir.xyz);
    float3 sun_col = g_sun_color.rgb;
    float3 zenith = g_sky_zenith.rgb;
    float3 horizon = g_sky_horizon.rgb;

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

    // Faint procedural stars, gated to low/below-horizon sun so daylight costs nothing visible.
    float night = smoothstep(0.02, -0.14, sun_dir.y);
    if (night > 0.001) {
        float3 q = floor(dir * 220.0);
        float h = hash31(q);
        float star = step(0.9975, h) * (0.4 + 0.6 * hash31(q + 17.0));
        col += float3(0.75, 0.82, 1.0) * star * night * saturate(up * 4.0);
    }

    col = tonemap_aces(col * g_params.x);
    return float4(col, 1.0);
}
