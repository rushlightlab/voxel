// Voxel live 2D UI image shader (gpu/shaders/ui_image.hlsl): one textured pixel-space quad.
//
// Root constants b0 (8 dwords, two float4):
//   rect.xy   = top-left corner in pixels (origin top-left, +y down)
//   rect.zw   = quad size in pixels
//   params.x  = opacity 0..1
//   params.yz = viewport size in pixels (screen_w, screen_h)
//   params.w  = unused
// t0: live UI image Texture2D (R8G8B8A8_UNORM, raw display-sRGB bytes, straight alpha, full 0..1 UV).
// s0: static linear clamp sampler.
// VS builds the quad from SV_VertexID (6 triangle-list vertices, no vertex buffer) and maps
// pixel coordinates to NDC: ndc.x = x/vp_w*2 - 1, ndc.y = 1 - y/vp_h*2.
// PS decodes the sampled display-sRGB RGB bytes to linear (the texture is UNORM, not an _SRGB
// format, while the RTV is sRGB), multiplies by the sampled alpha and opacity, and outputs
// premultiplied alpha (blend ONE / INV_SRC_ALPHA) so the bitmap's bytes land on screen unchanged
// at opacity 1 / alpha 1 and PNG-style transparency composites correctly.
cbuffer UiImageConstants : register(b0) {
    float4 rect;
    float4 params;
};

Texture2D<float4> ui_image : register(t0);
SamplerState ui_image_sampler : register(s0);

struct UiImageVSOut {
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
};

UiImageVSOut ui_image_vs(uint vid : SV_VertexID) {
    UiImageVSOut o;
    // Triangle list quad: TL, TR, BR, TL, BR, BL (full 0..1 UV).
    float2 uv;
    uv.x = (vid == 1u || vid == 2u || vid == 4u) ? 1.0 : 0.0;
    uv.y = (vid == 2u || vid == 4u || vid == 5u) ? 1.0 : 0.0;
    float2 px = rect.xy + uv * rect.zw;
    float2 ndc;
    ndc.x = (px.x / params.y) * 2.0 - 1.0;
    ndc.y = 1.0 - (px.y / params.z) * 2.0;
    o.pos = float4(ndc, 0.0, 1.0);
    o.uv = uv;
    return o;
}

// Exact sRGB electro-optical transfer inverse (same as ui2d.hlsl) so the sRGB RTV reproduces
// the bitmap's display bytes.
float3 ui_image_srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((c + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

float4 ui_image_ps(UiImageVSOut i) : SV_TARGET {
    float4 t = ui_image.Sample(ui_image_sampler, i.uv);
    float3 rgb = ui_image_srgb_to_linear(saturate(t.rgb));
    float a = saturate(t.a) * saturate(params.x);
    return float4(rgb * a, a);
}
