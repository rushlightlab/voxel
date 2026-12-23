// Voxel first-light shader (gpu/shaders/first_light.hlsl).
// One fullscreen triangle generated from SV_VertexID (no vertex/index buffers) and an
// animated aurora-style gradient driven by root constants b0: time, width, height, aspect.
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/first_light_dxil.inc.

cbuffer FirstLight : register(b0) {
    float g_time;
    float g_width;
    float g_height;
    float g_aspect;
};

struct FirstLightOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

FirstLightOut first_light_vs(uint vid : SV_VertexID) {
    // Fullscreen triangle: (0,0) (2,0) (0,2) in UV space -> covers [-1,1]^2 after transform.
    float2 uv = float2((vid << 1) & 2, vid & 2);
    FirstLightOut o;
    o.uv = uv;
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    return o;
}

float4 first_light_ps(FirstLightOut i) : SV_Target {
    float t = g_time;
    float2 uv = i.uv;
    float2 p = (uv - 0.5) * float2(g_aspect, 1.0);

    // Deep indigo to teal vertical base.
    float3 col = lerp(float3(0.020, 0.028, 0.065), float3(0.055, 0.130, 0.270), saturate(uv.y));

    // Two drifting aurora bands.
    float band_a = sin(p.x * 3.0 + p.y * 2.0 + t * 0.80) * 0.5 + 0.5;
    float band_b = sin(p.x * -2.2 + p.y * 5.0 - t * 0.55) * 0.5 + 0.5;
    col += float3(0.05, 0.34, 0.40) * pow(band_a, 3.0) * (0.40 + 0.20 * sin(t * 0.30));
    col += float3(0.60, 0.24, 0.08) * pow(band_b, 4.0) * 0.42;

    // Warm glow drifting near the lower right.
    float2 gpos = float2(0.30 + 0.06 * sin(t * 0.25), -0.28 + 0.04 * cos(t * 0.21));
    float glow = saturate(1.0 - length(p - gpos) * 1.20);
    col += float3(0.95, 0.48, 0.20) * glow * glow * 0.38;

    // Soft vignette.
    col *= 1.0 - 0.22 * dot(p, p);
    return float4(col, 1.0);
}
