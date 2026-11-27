// Bourne (2026-11-04, bourne_fsr): the scan-out upscaled with AMD FidelityFX FSR 1's EASU (edge adaptive spatial
// upsampling; ffx_a.h and ffx_fsr1.h, MIT licence in ffx_fsr1_license.txt) instead of a bilinear stretch, so the game
// can render below the screen's resolution and keep its edges. Same inputs as present_ps.hlsl: scale/translate pick the
// frame's part of the texture; the texture's and the viewport's sizes come in the push constants' 'sizes' (no texture
// size query or screen-space derivative: both went wrong on deko3d, a picture smeared sideways). The texture index is
// the same for every pixel (no NonUniformResourceIndex). EASU's constants are made here per pixel (a few multiplies).
#include "utility.hlsli"
#include "present_common.hlsli"

#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"

#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p)
{
    return g_Textures[g_Push.textureIndex].GatherRed(
        g_Samplers[g_Push.samplerIndex], p);
}
AF4 FsrEasuGF(AF2 p)
{
    return g_Textures[g_Push.textureIndex].GatherGreen(
        g_Samplers[g_Push.samplerIndex], p);
}
AF4 FsrEasuBF(AF2 p)
{
    return g_Textures[g_Push.textureIndex].GatherBlue(
        g_Samplers[g_Push.samplerIndex], p);
}
#include "ffx_fsr1.h"

struct PSInput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float4 main(PSInput input) : SV_Target0
{
    const float2 texture_size = g_Push.sizes.xy;
    const float2 out_size = g_Push.sizes.zw;
    // 0-1 across the viewport.
    const float2 base = (input.uv - g_Push.translate) / g_Push.scale;
    const float2 in_size = g_Push.scale * texture_size;
    const float2 in_offset = g_Push.translate * texture_size;

    AU4 con0, con1, con2, con3;
    FsrEasuConOffset(con0, con1, con2, con3, in_size.x, in_size.y, texture_size.x, texture_size.y, out_size.x,
                     out_size.y, in_offset.x, in_offset.y);
    AF3 color;
    FsrEasuF(color, AU2(clamp(floor(base * out_size), 0.0, out_size - 1.0)), con0, con1, con2, con3);
    return float4(PresentFinish(color), 1.0);
}
