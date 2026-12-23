// Voxel world shader (gpu/shaders/world.hlsl): textured block meshes sampled from a
// Texture2DArray with a simple hemisphere ambient + directional sun (no shadows yet).
//
// Conventions (kept in sync with gpu/native/vx_gpu.c and gpu/README.md):
//   * Matrices are column-major 4x4: element (row r, col c) lives at float index c*4 + r, so
//     the translation sits at indices 12..14. HLSL's default `column_major` float4x4 in a
//     cbuffer has the same layout, and `mul(M, v)` computes M * v (column vector).
//   * Clip space is Direct3D (z in [0, 1]); world space is right-handed, +Y up.
//   * Front faces are wound counter-clockwise when viewed from outside.
//
// Root signature (see create_world_pipeline in vx_gpu.c):
//   b0 root constants: 20 dwords = view_proj[16] + camera.xyz + time
//   b1 root constants: 20 dwords = model[16] + tint RGBA (multiplied with vertex tint)
//   t0 descriptor table: 1 SRV = Texture2DArray (R8G8B8A8_UNORM_SRGB, full mip chain)
//   s0 static sampler:  trilinear, wrap UV, clamp W (array slice)
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/world_dxil.inc.

cbuffer WorldCamera : register(b0) {
    float4x4 g_view_proj;
    float4 g_camera; // xyz = world-space camera position, w = time in seconds
};

cbuffer WorldModel : register(b1) {
    float4x4 g_model;
    float4 g_tint; // per-draw linear tint multiplied with the vertex tint
};

Texture2DArray g_albedo : register(t0);
SamplerState g_sampler : register(s0);

struct WorldVSIn {
    float3 pos   : POSITION;   // f32x3, offset 0
    float4 normal : NORMAL;    // R8G8B8A8_SNORM, offset 12 (xyz, pad)
    float2 uv    : TEXCOORD0;  // f32x2, offset 16
    uint layer   : TEXLAYER0;  // u32, offset 24
    float4 tint  : COLOR0;     // R8G8B8A8_UNORM, offset 28
};

struct WorldVSOut {
    float4 pos              : SV_Position;
    float3 normal           : NORMAL;
    float2 uv               : TEXCOORD0;
    nointerpolation uint layer : TEXLAYER0;
    float4 tint             : COLOR0;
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
    return o;
}

float4 world_ps(WorldVSOut i) : SV_Target {
    // sRGB texture sampled through an _SRGB SRV -> linear albedo. Output is linear and the
    // B8G8R8A8_UNORM_SRGB RTV encodes it back to sRGB.
    float4 albedo = g_albedo.Sample(g_sampler, float3(i.uv, (float)i.layer));
    float3 n = normalize(i.normal);

    // Sun from the upper front-right (direction TOWARD the sun), warm; sky/ground hemisphere
    // ambient, cool; a low cool fill from the opposite side so shaded faces keep their form.
    float3 sun_dir = normalize(float3(0.4, 0.8, 0.3));
    float ndl = saturate(dot(n, sun_dir));
    float3 sun_col = float3(1.00, 0.90, 0.74) * 1.15;

    float hemi = n.y * 0.5 + 0.5;
    float3 ambient = lerp(float3(0.15, 0.13, 0.12), float3(0.27, 0.34, 0.47), hemi);

    float3 fill_dir = normalize(float3(-0.5, 0.25, -0.6));
    float fill = saturate(dot(n, fill_dir));
    float3 fill_col = float3(0.30, 0.38, 0.55) * 0.30;

    float3 light = ambient + sun_col * ndl + fill_col * fill;
    float3 lit = albedo.rgb * i.tint.rgb * light;
    return float4(lit, 1.0);
}
