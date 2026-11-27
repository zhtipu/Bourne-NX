// Bourne (2026-11-02): the other direction of alias_7e3_ps.hlsl (draw.cpp, ConvertColorAliasLocked). A k_8_8_8_8
// view written more recently than the k_2_10_10_10_FLOAT view over the same EDRAM: the float view sees the same 32-bit
// words, read as 7e3 R, G and B (bits 0-9, 10-19, 20-29) and a 2-bit unorm A (bits 30-31). The source is the 8-bit
// view's host target (R8G8B8A8_UNORM: R = bits 0-7 ... A = bits 24-31), the destination the float view's
// (R16G16B16A16_FLOAT). present_vs draws the fullscreen triangle; the destination pixel plus g_Push.translate is the
// source texel.
#include "utility.hlsli"

// The SDK's Float7e3To32 (graphics/xenos.cpp, after DirectXTex).
float Float7e3To32(uint f10)
{
    f10 &= 0x3FFu;
    if (f10 == 0u)
        return 0.0;
    uint mantissa = f10 & 0x7Fu;
    uint exponent = f10 >> 7;
    if (exponent == 0u)
    {
        // Denormalized: normalize the value in the resulting float.
        const uint lz = 7u - uint(firstbithigh(mantissa));
        exponent = uint(1 - int(lz));
        mantissa = (mantissa << lz) & 0x7Fu;
    }
    return asfloat(((exponent + 124u) << 23) | (mantissa << 16));
}

float4 main(float4 position : SV_Position) : SV_Target0
{
    const int2 texel = int2(position.xy) + int2(g_Push.translate);
    const float4 c = g_Textures[NonUniformResourceIndex(g_Push.textureIndex)].Load(int3(texel, 0));
    const uint4 b = uint4(round(saturate(c) * 255.0));
    const uint word = b.r | (b.g << 8) | (b.b << 16) | (b.a << 24);
    return float4(Float7e3To32(word), Float7e3To32(word >> 10), Float7e3To32(word >> 20), float(word >> 30) / 3.0);
}
