// Voxel 2D UI shader (gpu/shaders/ui2d.hlsl): pixel-space quads + one glyph/fill atlas.
//
// Root constants b0: float4(screen_w, screen_h, unused, unused) in pixels.
// t0: atlas Texture2D (R8G8B8A8_UNORM): white RGB + coverage in A; texel (0,0) is opaque white
//     (used by solid-fill quads, uv = center of texel (0,0)). The same PSO also draws a still's
//     logo image: the caller binds a R8G8B8A8_UNORM_SRGB texture (full 0..1 UV) in t0 instead,
//     so t.rgb is the linear-decoded image color (white everywhere in the glyph/fill atlas, so
//     ordinary UI draws are unchanged).
// s0: static linear clamp sampler.
// Vertex: POSITION f32x2 (pixels, origin top-left, +y down), TEXCOORD0 f32x2 (atlas uv),
//         COLOR0 RGBA8 UNORM (sRGB-encoded RGB bytes, linear alpha).
// The PS decodes the vertex RGB to linear, multiplies by the sampled RGB and alpha, and outputs
// premultiplied alpha so the blend state is ONE / INV_SRC_ALPHA (no double gamma: RTV is sRGB).
cbuffer UiConstants : register(b0) {
    float4 screen;
};

Texture2D<float4> ui_atlas : register(t0);
SamplerState ui_sampler : register(s0);

struct UiVSIn {
    float2 pos : POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

struct UiVSOut {
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

UiVSOut ui2d_vs(UiVSIn i) {
    UiVSOut o;
    float2 ndc;
    ndc.x = (i.pos.x / screen.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (i.pos.y / screen.y) * 2.0;
    o.pos = float4(ndc, 0.0, 1.0);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}

// Exact sRGB electro-optical transfer inverse so the sRGB RTV reproduces the token bytes.
float3 srgb_to_linear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow((c + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, float3(0.04045, 0.04045, 0.04045)));
}

float4 ui2d_ps(UiVSOut i) : SV_TARGET {
    float4 t = ui_atlas.Sample(ui_sampler, i.uv);
    float3 rgb = srgb_to_linear(saturate(i.color.rgb)) * t.rgb;
    float a = saturate(i.color.a) * t.a;
    return float4(rgb * a, a);
}
