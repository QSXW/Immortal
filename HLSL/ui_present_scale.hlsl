Texture2D<float4>   Src : register(t0);
#if defined(IMMORTAL_FLEXIBLE_STORAGE_IMAGE_FORMATS)
[[vk::image_format("unknown")]]
#endif
RWTexture2D<float4> Dst : register(u1);
SamplerState        S : register(s2);

struct PushConstant
{
	uint2 dstSize;
	uint hdrOutput;
	float sdrWhiteScale;
	float gamma;
	float3 padding;
	float4 calibrationBounds;
	float4 calibrationClip;
};

PushConstant push_constant;

float3 SRGBToLinear(float3 value)
{
	value = abs(value);
	float3 low = value / 12.92f;
	float3 high = pow((value + 0.055f) / 1.055f, 2.4f);
	return lerp(low, high, step(0.04045f, value));
}

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
	if (DTid.x >= push_constant.dstSize.x || DTid.y >= push_constant.dstSize.y)
	{
		return;
	}
	float2 uv = (float2(DTid.xy) + 0.5f) / float2(push_constant.dstSize);
	float4 color = Src.SampleLevel(S, uv, 0);
	if (push_constant.hdrOutput != 0)
	{
		color.rgb = sign(color.rgb) * pow(SRGBToLinear(color.rgb), push_constant.gamma) * push_constant.sdrWhiteScale;

		float4 bounds = push_constant.calibrationBounds;
		float4 clip = push_constant.calibrationClip;
		if (all(uv >= max(bounds.xy, clip.xy)) && all(uv < min(bounds.zw, clip.zw)))
		{
			// Generate the reference AFTER resampling: filtering an sRGB checkerboard
			// before linearization changes its average luminance at non-integer UI scales.
			// Black/white endpoints are invariant under gamma; the right half uses
			// the same correction as the rest of the display on a 50% linear gray.
			float reference = float((DTid.x ^ DTid.y) & 1u);
			float level = uv.x < (bounds.x + bounds.z) * 0.5f
				? reference : pow(0.5f, push_constant.gamma);
			color = float4(level.xxx * push_constant.sdrWhiteScale, 1.0f);
		}
	}
	Dst[DTid.xy] = color;
}
