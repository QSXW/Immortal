#ifdef __cplusplus
#define DISPLAY_HLSL(source) #source
#else
#define DISPLAY_HLSL(source) source
#endif
DISPLAY_HLSL(
float2 DisplayPair(float first, float center, float radius)
{
    float2 weights = saturate(1.0 - abs(first + float2(0.0, 1.0) - center) / radius);
    weights = lerp(weights, weights * weights * (3.0 - 2.0 * weights), saturate(radius - 1.0));
    float sum = weights.x + weights.y;
    return float2(first + weights.y / max(sum, 0.000001), sum);
}

float4 SampleDisplay(uint slot, float2 uv)
{
    float2 dx = ddx(uv);
    float2 dy = ddy(uv);
    uint3 info = DisplayInfo(slot);
    float2 size = float2(info.xy);
    float2 span = size * sqrt(dx * dx + dy * dy);
    float scale = max(span.x, span.y);
    if (scale <= 1.001)
        return DisplayTap(slot, uv, 0.0);

    float lod = log2(scale);
    if (max(info.x, info.y) < 1024)
        return DisplayTap(slot, uv, lod);

    uint level = min(info.z - 1, uint(max(0.0, lod - 1.0)));
    size = float2(max(info.xy >> level, 1u));
    float2 radius = max(1.0, size * sqrt(dx * dx + dy * dy));
    float2 stepSize = max(1.0, radius / 12.0);
    radius /= stepSize;
    float2 center = uv * size / stepSize;
    float2 start = floor(center - radius + 0.5) + 0.5;
    int2 count = int2(ceil((center + radius - start) * 0.5));
    float4 color = 0;
    float total = 0;
    [loop] for (int y = 0; y < count.y; ++y)
    {
        float2 v = DisplayPair(start.y + 2*y, center.y, radius.y);
        [loop] for (int x = 0; x < count.x; ++x)
        {
            float2 u = DisplayPair(start.x + 2*x, center.x, radius.x);
            float2 p = clamp(float2(u.x, v.x) * stepSize, 0.5, size - 0.5);
            float w = u.y * v.y;
            color += DisplayTap(slot, p / size, level) * w;
            total += w;
        }
    }
    return color / max(total, 0.000001);
}
)
#undef DISPLAY_HLSL
