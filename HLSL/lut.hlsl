/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

Texture2D<unorm float4> InputImage0 : register(t0);
#if defined(IMMORTAL_FLEXIBLE_STORAGE_IMAGE_FORMATS)
[[vk::image_format("unknown")]]
#endif
RWTexture2D<float4> OutputImage : register(u1);
StructuredBuffer<float3> Lut : register(t2);

SamplerState Sampler : register(s0);

struct PushConstant
{
    int lutSize;
	int lutSize2;
	int lutSize3;
};

[[vk::push_constant]] PushConstant pushConstant;

int LutIndex(int3 coordinate)
{
    return coordinate.r * pushConstant.lutSize2 +
           coordinate.g * pushConstant.lutSize +
           coordinate.b;
}

float3 LutSample(int3 coordinate)
{
    coordinate = clamp(coordinate, 0, pushConstant.lutSize - 1);
    return Lut[LutIndex(coordinate)];
}

float3 LutCoordinate(float3 color)
{
    return saturate(color) * (float)(pushConstant.lutSize - 1);
}

[numthreads(32, 32, 1)]
void InterpolateNearest(uint3 DTid : SV_DispatchThreadID)
{
    float4 pixel  = InputImage0[DTid.xy];
    int lutSize  = pushConstant.lutSize;
    int lutSize2 = pushConstant.lutSize2;
    int lutSize3 = pushConstant.lutSize3;

    int3 rgb = (int3)round(LutCoordinate(pixel.rgb));
    pixel.rgb = LutSample(rgb);
    OutputImage[DTid.xy] = pixel;
}


[numthreads(32, 32, 1)]
void InterpolateTrilinear(uint3 DTid : SV_DispatchThreadID)
{
    float4 pixel  = InputImage0[DTid.xy];
    int lutSize  = pushConstant.lutSize;
    int lutSize2 = pushConstant.lutSize2;
    int lutSize3 = pushConstant.lutSize3;

    float3 rgb = LutCoordinate(pixel.rgb);
    int3 prev = (int3)floor(rgb);
    int3 next = min(prev + 1, lutSize - 1);

    float3 d = { rgb.r - prev[0], rgb.g - prev[1], rgb.b - prev[2]};
    float3 c000 = Lut[prev[0] * lutSize2 + prev[1] * lutSize + prev[2]];
    float3 c001 = Lut[prev[0] * lutSize2 + prev[1] * lutSize + next[2]];
    float3 c010 = Lut[prev[0] * lutSize2 + next[1] * lutSize + prev[2]];
    float3 c011 = Lut[prev[0] * lutSize2 + next[1] * lutSize + next[2]];
    float3 c100 = Lut[next[0] * lutSize2 + prev[1] * lutSize + prev[2]];
    float3 c101 = Lut[next[0] * lutSize2 + prev[1] * lutSize + next[2]];
    float3 c110 = Lut[next[0] * lutSize2 + next[1] * lutSize + prev[2]];
    float3 c111 = Lut[next[0] * lutSize2 + next[1] * lutSize + next[2]];
    float3 c00  = lerp(c000, c100, d.r);
    float3 c10  = lerp(c010, c110, d.r);
    float3 c01  = lerp(c001, c101, d.r);
    float3 c11  = lerp(c011, c111, d.r);
    float3 c0   = lerp(c00,  c10,  d.g);
    float3 c1   = lerp(c01,  c11,  d.g);
    float3 c    = lerp(c0,   c1,   d.b);

    pixel.rgb = c;
    OutputImage[DTid.xy] = pixel;
}

[numthreads(32, 32, 1)]
void InterpolateTetrahedral(uint3 DTid : SV_DispatchThreadID)
{
    float4 pixel = InputImage0[DTid.xy];
    float3 coordinate = LutCoordinate(pixel.rgb);
    int3 prev = (int3)floor(coordinate);
    int3 next = min(prev + 1, pushConstant.lutSize - 1);
    float3 d = coordinate - prev;

    float3 c000 = LutSample(prev);
    float3 c001 = LutSample(int3(prev.r, prev.g, next.b));
    float3 c010 = LutSample(int3(prev.r, next.g, prev.b));
    float3 c011 = LutSample(int3(prev.r, next.g, next.b));
    float3 c100 = LutSample(int3(next.r, prev.g, prev.b));
    float3 c101 = LutSample(int3(next.r, prev.g, next.b));
    float3 c110 = LutSample(int3(next.r, next.g, prev.b));
    float3 c111 = LutSample(next);

    if (d.r >= d.g)
    {
        if (d.g >= d.b)
            pixel.rgb = c000 + d.r * (c100 - c000) + d.g * (c110 - c100) + d.b * (c111 - c110);
        else if (d.r >= d.b)
            pixel.rgb = c000 + d.r * (c100 - c000) + d.b * (c101 - c100) + d.g * (c111 - c101);
        else
            pixel.rgb = c000 + d.b * (c001 - c000) + d.r * (c101 - c001) + d.g * (c111 - c101);
    }
    else if (d.r >= d.b)
        pixel.rgb = c000 + d.g * (c010 - c000) + d.r * (c110 - c010) + d.b * (c111 - c110);
    else if (d.g >= d.b)
        pixel.rgb = c000 + d.g * (c010 - c000) + d.b * (c011 - c010) + d.r * (c111 - c011);
    else
        pixel.rgb = c000 + d.b * (c001 - c000) + d.g * (c011 - c001) + d.r * (c111 - c011);

    OutputImage[DTid.xy] = pixel;
}

float CubicWeight(float x)
{
    x = abs(x);
    if (x <= 1.0f)
        return 1.5f * x * x * x - 2.5f * x * x + 1.0f;
    if (x < 2.0f)
        return -0.5f * x * x * x + 2.5f * x * x - 4.0f * x + 2.0f;
    return 0.0f;
}

[numthreads(32, 32, 1)]
void InterpolateTricubic(uint3 DTid : SV_DispatchThreadID)
{
    float4 pixel = InputImage0[DTid.xy];
    float3 coordinate = LutCoordinate(pixel.rgb);
    int3 center = (int3)floor(coordinate);
    float3 fraction = coordinate - center;
    float3 result = 0.0f;

    [unroll]
    for (int r = -1; r <= 2; ++r)
    {
        float wr = CubicWeight((float)r - fraction.r);
        [unroll]
        for (int g = -1; g <= 2; ++g)
        {
            float wg = CubicWeight((float)g - fraction.g);
            [unroll]
            for (int b = -1; b <= 2; ++b)
            {
                float wb = CubicWeight((float)b - fraction.b);
                result += LutSample(center + int3(r, g, b)) * wr * wg * wb;
            }
        }
    }

    pixel.rgb = saturate(result);
    OutputImage[DTid.xy] = pixel;
}
