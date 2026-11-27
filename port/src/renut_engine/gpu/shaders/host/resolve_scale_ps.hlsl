// Bourne (2026-11-02): a resolve's exponent bias (D3DRESOLVE_EXPONENTBIAS, the resolve flags' bits 26-31: the copy
// is multiplied by 2^bias), applied to the resolved region afterwards (textures.cpp, ApplyResolveExponentBiasLocked).
// Unreal Engine 3 renders its HDR scene scaled up and resolves it with a bias of -3; without it the scene came out
// eight times too bright (white). The destination pixel is the source texel; g_Push.scale.x is 2^bias (present_vs
// only turns it into a texture coordinate this shader does not use).
#include "utility.hlsli"

float4 main(float4 position : SV_Position) : SV_Target0
{
    const float4 c = g_Textures[NonUniformResourceIndex(g_Push.textureIndex)].Load(int3(int2(position.xy), 0));
    return float4(c.rgb * g_Push.scale.x, c.a);
}
