Texture2D<float4> Src : register(t0);

#if defined(IMMORTAL_FLEXIBLE_STORAGE_IMAGE_FORMATS)
[[vk::image_format("unknown")]]
#endif
RWTexture2D<float4> Dst : register(u1);

SamplerState Sampler : register(s0);

struct PushConstant
{
    float2 ratio;
};

PushConstant push_constant;

[numthreads( 8, 8, 1 )]
void main(uint3 DTid : SV_DispatchThreadID)
{
	uint width, height;
	Dst.GetDimensions(width, height);
	if (DTid.x >= width || DTid.y >= height)
		return;
	float2 uv = push_constant.ratio * (float2(DTid.xy) + 0.5f);
	float4 color = Src.SampleLevel(Sampler, uv, 0);

	Dst[DTid.xy] = color;
}
