// Bourne (2026-11-02): a resolve of a k_8_8_8_8 surface into a texture the game declares k_2_10_10_10 (or
// k_2_10_10_10_AS_16_16_16_16) (draw.cpp, DrawResolveAs1010102). The console copies the 32-bit words as they are and
// the texture unit then reads each one as 10:10:10:2 unorm fields. Unreal Engine 3 does this with its HDR scene: it
// resolves the raw 7e3 bits through the 8_8_8_8 view (alias_7e3_ps.hlsl) and decodes them in its own shaders from
// the 10-bit fields; given the 8-bit channels instead, its distortion pass produced noise. The source is the 8-bit
// view's host target (R8G8B8A8_UNORM: R = bits 0-7 ... A = bits 24-31), the destination R16G16B16A16_UNORM with
// R = bits 0-9, G = bits 10-19, B = bits 20-29, A = bits 30-31. The destination pixel plus g_Push.translate is the
// source texel.
#include "utility.hlsli"

float4 main(float4 position : SV_Position) : SV_Target0
{
    const int2 texel = int2(position.xy) + int2(g_Push.translate);
    const float4 c = g_Textures[NonUniformResourceIndex(g_Push.textureIndex)].Load(int3(texel, 0));
    const uint4 b = uint4(round(saturate(c) * 255.0));
    // The resolve writes the word to memory in the destination's endianness and the fetch reads it back with its
    // own: between the k_8_8_8_8 view and the 10:10:10:2 read the bytes come out reversed (with R in bits 0-7 the
    // fields were scrambled in every frame, 2026-11-02).
    const uint word = b.a | (b.b << 8) | (b.g << 16) | (b.r << 24);
    return float4(float(word & 0x3FFu) / 1023.0, float((word >> 10) & 0x3FFu) / 1023.0,
                  float((word >> 20) & 0x3FFu) / 1023.0, float(word >> 30) / 3.0);
}
