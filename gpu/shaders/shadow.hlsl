// Voxel shadow pass shader (gpu/shaders/shadow.hlsl): depth-only casters rendered from the
// sun's orthographic light view-projection into the 2048x2048 D32_FLOAT shadow map. Vertex
// shader only; the shadow PSO has no pixel shader and no render targets (DSV only).
//
// Root signature (see create_shadow_pipeline in vx_gpu.c):
//   b0 root constants: 16 dwords = light_view_proj (column-major 4x4)
//   b1 root constants: 16 dwords = model (column-major 4x4)
// Input layout: POSITION (R32G32B32_FLOAT at offset 0 of VxWorldVertex).
//
// Compiled offline to signed SM 6.0 DXIL by gpu/shaders/build.ps1 -> gpu/native/shadow_dxil.inc.

cbuffer ShadowLight : register(b0) {
    column_major float4x4 g_light_view_proj;
};

cbuffer ShadowModel : register(b1) {
    column_major float4x4 g_model;
};

struct ShadowVSIn {
    float3 pos : POSITION;
};

float4 shadow_vs(ShadowVSIn i) : SV_Position {
    float4 world = mul(g_model, float4(i.pos, 1.0));
    return mul(g_light_view_proj, world);
}
