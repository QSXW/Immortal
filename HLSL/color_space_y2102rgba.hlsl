/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

Texture2D<float4>   YUYV : register(t0);
#if defined(OUTPUT_RGBA8)
[[vk::image_format("rgba8")]]
#elif defined(OUTPUT_RGBA16)
[[vk::image_format("rgba16")]]
#elif defined(IMMORTAL_FLEXIBLE_STORAGE_IMAGE_FORMATS)
[[vk::image_format("unknown")]]
#endif
RWTexture2D<float4> RGBA : register(u1);
SamplerState        S    : register(s4);

#define INPUT_TRANSFORM
struct PushConstant
{
#ifdef INPUT_TRANSFORM
    float4x4 transform;
#endif
    float2 samplingFactor;
    float  nomalizedFactor;
};

[[vk::push_constant]] PushConstant pushConstant;

[numthreads(32, 32, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint outputWidth;
    uint outputHeight;
    RGBA.GetDimensions(outputWidth, outputHeight);
    if (DTid.x >= outputWidth || DTid.y >= outputHeight)
    {
        return;
    }

    int odd = DTid.x & 0x1;

    uint2 pos = DTid.xy;
    pos.x >>= 1;

    uint packedWidth;
    uint packedHeight;
    YUYV.GetDimensions(packedWidth, packedHeight);

    // Decoder surfaces can be larger than the visible frame (e.g. 2176
    // rows for 2160p). Normalize against the actual SRV extent so chroma
    // stays aligned with the integer luma coordinates.
    float2 packedExtent = float2(packedWidth, packedHeight);
    float2 uv = (float2(DTid.xy) + 0.5f) / (packedExtent * float2(2.0f, 1.0f));
    // Linear filtering must stop at the last visible texel, even when the
    // allocation contains padding to the right of the frame.
    float2 visibleExtent = float2((outputWidth + 1u) >> 1, outputHeight);
    uv = min(uv, (visibleExtent - 0.5f) / packedExtent);
    float4 pixel = float4(odd ? YUYV[pos].z : YUYV[pos].x, YUYV.SampleLevel(S, uv, 0).yw, 1.0f);
    pixel.xyz *= pushConstant.nomalizedFactor;

#ifdef INPUT_TRANSFORM
#define T_MAT4_BT709 pushConstant.transform
    RGBA[DTid.xy] = mul(pixel, T_MAT4_BT709);
#else
    const double Y_RANGE_OFFSET = (16.0 / 255.0);
    float4x4 T_MAT4_BT709 = float4x4(
        1.0, -1.51500715e-04,  1.57476528e+00, -0.7873068896425 - Y_RANGE_OFFSET,
        1.0, -1.87280216e-01, -4.68124625e-01,     0.3277024205 - Y_RANGE_OFFSET,
        1.0,  1.85560969e+00,  1.05739981e-04, -0.9278577149905 - Y_RANGE_OFFSET,
        0.0,             0.0,             0.0,             1.0
    );

    RGBA[DTid.xy] = mul(T_MAT4_BT709, pixel);
#endif
}
