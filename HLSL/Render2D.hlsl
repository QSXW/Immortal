struct VSInput
{
    float4  position     : POSITION;
    float4  color        : COLOR;
    float2  uv           : TEXCOORD;
    float   index        : INDEX;
    float   tilingFactor : TILING_FACTOR;
    uint    id           : OBJECT_ID;
    float   previousIndex : PREVIOUS_INDEX;
    float   textureBlend  : TEXTURE_BLEND;
};

struct PSInput
{
    float4 position     : SV_POSITION;
    float4 color        : COLOR;
    float2 uv           : TEXCOORD;
    uint   index        : INDEX;
    float  tilingFactor : TILING_FACTOR;
    uint   id           : OBJECT_ID;
    uint   previousIndex : PREVIOUS_INDEX;
    float  textureBlend  : TEXTURE_BLEND;
};

struct PSOutput
{
    float4 color : SV_TARGET0;
};

struct PushConstant
{
	float4x4 viewProjection;
};
[[vk::push_constant]] PushConstant pushConstant;

SamplerState g_sampler : register(s0);
Texture2D g_textures[32] : register(t1);

PSInput VSMain(VSInput input)
{
    PSInput result;

    input.position.y    = -input.position.y;
    result.position     = mul(pushConstant.viewProjection, input.position);
    result.color        = input.color;
    result.uv           = input.uv;
    result.index        = input.index;
    result.tilingFactor = input.tilingFactor;
    result.id           = input.id;
    result.previousIndex = input.previousIndex;
    result.textureBlend  = input.textureBlend;

    return result;
}

#define DISPLAY_SLOTS(OP) \
    OP(0) OP(1) OP(2) OP(3) OP(4) OP(5) OP(6) OP(7) \
    OP(8) OP(9) OP(10) OP(11) OP(12) OP(13) OP(14) OP(15) \
    OP(16) OP(17) OP(18) OP(19) OP(20) OP(21) OP(22) OP(23) \
    OP(24) OP(25) OP(26) OP(27) OP(28) OP(29) OP(30) OP(31)

uint3 DisplayInfo(uint slot)
{
    uint3 info = 1;
#define INFO(i) case i: g_textures[i].GetDimensions(0, info.x, info.y, info.z); break;
    switch (slot) { DISPLAY_SLOTS(INFO) }
#undef INFO
    return info;
}

float4 DisplayTap(uint slot, float2 uv, float lod)
{
#define TAP(i) case i: return g_textures[i].SampleLevel(g_sampler, uv, lod);
    switch (slot) { DISPLAY_SLOTS(TAP) }
#undef TAP
    return 0.0;
}
#undef DISPLAY_SLOTS
#include "DisplaySampling.hlsli"

PSOutput PSMain(PSInput input)
{
    PSOutput output;
    float2 uv = input.uv * input.tilingFactor;
    float4 result = SampleDisplay(input.index, uv);
    [branch]
    if (input.textureBlend < 1.0 && input.previousIndex != input.index)
    {
        float4 previous = SampleDisplay(input.previousIndex, uv);
        float alpha = lerp(previous.a, result.a, input.textureBlend);
        float3 premultiplied = lerp(previous.rgb * previous.a, result.rgb * result.a, input.textureBlend);
        result = float4(alpha > 0.000001 ? premultiplied / alpha : 0.0, alpha);
    }
    output.color = result * input.color;
    return output;
}
