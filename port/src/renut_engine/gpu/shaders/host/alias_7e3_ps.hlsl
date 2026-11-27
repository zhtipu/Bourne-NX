// Bourne (2026-11-02): an EDRAM alias brought up to date before a resolve (draw.cpp, ConvertColorAliasLocked). On the
// console a k_2_10_10_10_FLOAT render target and a k_8_8_8_8 surface over the same EDRAM see the same 32-bit words;
// Unreal Engine 3 resolves its 7e3 HDR scene through the 8_8_8_8 view (raw bits, its post-process shader decodes
// them). The renderer keeps the two views as separate host targets (R16G16B16A16_FLOAT and R8G8B8A8_UNORM), so the
// float view's texels are packed here into the words the console's EDRAM held: R, G and B as 7e3 in bits 0-9, 10-19
// and 20-29, A as a 2-bit unorm in bits 30-31, written out as the four 8-bit channels of the k_8_8_8_8 view
// (R = bits 0-7 ... A = bits 24-31). present_vs draws the fullscreen triangle; the destination pixel plus
// g_Push.translate is the source texel.
#include "utility.hlsli"

// The SDK's PreClampedFloat32To7e3 (dxbc_translator_om.cpp, after DirectXTex): round to nearest even.
uint Float32To7e3(float f)
{
    f = clamp(f, 0.0, 31.875);
    uint u = asuint(f);
    uint biased;
    if (f < 0.25)
    {
        // Denormalized 7e3.
        biased = ((u & 0x7FFFFFu) | 0x800000u) >> min(125u - (u >> 23), 24u);
    }
    else
    {
        biased = u - (124u << 23);
    }
    return ((biased + 0x7FFFu + ((biased >> 16) & 1u)) >> 16) & 0x3FFu;
}

float4 main(float4 position : SV_Position) : SV_Target0
{
    const int2 texel = int2(position.xy) + int2(g_Push.translate);
    const float4 c = g_Textures[NonUniformResourceIndex(g_Push.textureIndex)].Load(int3(texel, 0));
    const uint alpha = uint(round(saturate(c.a) * 3.0));
    const uint word = Float32To7e3(c.r) | (Float32To7e3(c.g) << 10) | (Float32To7e3(c.b) << 20) | (alpha << 30);
    return float4(word & 0xFFu, (word >> 8) & 0xFFu, (word >> 16) & 0xFFu, word >> 24) * (1.0 / 255.0);
}
