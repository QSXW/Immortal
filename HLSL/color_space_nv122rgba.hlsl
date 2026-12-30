/**
 * Copyright (C) 2022-2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

Texture2D<float>     Y    : register(t0);
Texture2D<float2>    UV   : register(t1);
#if defined(OUTPUT_RGBA8)
[[vk::image_format("rgba8")]]
#elif defined(OUTPUT_RGBA16)
[[vk::image_format("rgba16")]]
#elif defined(IMMORTAL_FLEXIBLE_STORAGE_IMAGE_FORMATS)
[[vk::image_format("unknown")]]
#endif
RWTexture2D<float4> RGBA : register(u2);
SamplerState         S    : register(s4);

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

    float4 pixel = float4(0, 0, 0, 1.0f);

    // QSV surfaces are aligned to the decoder's allocation height.  The
    // visible frame can therefore end before the backing NV12 resource (for
    // example, 720 visible rows in a 736-row surface).  The luma plane is
    // addressed directly, but the chroma plane is sampled with normalized
    // coordinates; clamp it to the visible chroma extent so padded rows do
    // not become a colored border after YUV conversion.
    uint chromaWidth;
    uint chromaHeight;
    UV.GetDimensions(chromaWidth, chromaHeight);
    const uint visibleChromaWidth = chromaWidth < outputWidth
        ? (outputWidth + 1u) >> 1
        : outputWidth;
    const uint visibleChromaHeight = chromaHeight < outputHeight
        ? (outputHeight + 1u) >> 1
        : outputHeight;
    const float2 visibleChromaExtent = float2(
        visibleChromaWidth,
        visibleChromaHeight);
    const float2 chromaExtent = float2(chromaWidth, chromaHeight);


    float2 uv = (float2(DTid.xy) + 0.5f) / float2(outputWidth, outputHeight)
        * visibleChromaExtent / chromaExtent;
    uv = min(uv, (visibleChromaExtent - 0.5f) / chromaExtent);

    pixel.x  = Y[DTid.xy];
    pixel.yz = UV.SampleLevel(S, uv, 0);
    pixel.xyz *= pushConstant.nomalizedFactor;

#ifdef INPUT_TRANSFORM
    pixel = mul(pixel, pushConstant.transform);
#else
    const double Y_RANGE_OFFSET = (16.0 / 255.0);
    float4x4 T_MAT4_BT709 = float4x4(
        1.0, -1.51500715e-04,  1.57476528e+00, -0.7873068896425 - Y_RANGE_OFFSET,
        1.0, -1.87280216e-01, -4.68124625e-01,     0.3277024205 - Y_RANGE_OFFSET,
        1.0,  1.85560969e+00,  1.05739981e-04, -0.9278577149905 - Y_RANGE_OFFSET,
        0.0,             0.0,             0.0,             1.0
    );
    pixel = mul(T_MAT4_BT709, pixel);
#endif

    RGBA[DTid.xy] = pixel;
}
