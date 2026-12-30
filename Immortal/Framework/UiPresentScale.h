#pragma once

#include "Core.h"
#include "Graphics/LightGraphics.h"
#include "Shared/IObject.h"

#include <algorithm>
#include <cmath>

namespace Immortal
{

struct HDRDisplayCalibration
{
	static constexpr float DefaultPaperWhiteNits = 80.0f;
	static constexpr float MinPaperWhiteNits = 40.0f;
	static constexpr float MaxPaperWhiteNits = 400.0f;
	static constexpr float DefaultGamma = 1.0f;
	static constexpr float MinGamma = 0.5f;
	static constexpr float MaxGamma = 2.5f;

	float paperWhiteNits = DefaultPaperWhiteNits;
	float gamma = DefaultGamma;

	void Normalize()
	{
		paperWhiteNits = std::isfinite(paperWhiteNits)
			? std::clamp(paperWhiteNits, MinPaperWhiteNits, MaxPaperWhiteNits) : DefaultPaperWhiteNits;
		gamma = std::isfinite(gamma) ? std::clamp(gamma, MinGamma, MaxGamma) : DefaultGamma;
	}
};

/** One-frame calibration chart in normalized main-viewport coordinates. Empty bounds disable it. */
struct HDRCalibrationPreview
{
	float bounds[4] = {};
	float clip[4] = {};
};

/** Compute down/up-scale of BGRA8 UI and convert it to linear scRGB for an HDR swapchain. */
class UiPresentScale
{
public:
	bool Build(Device *device);


	void Reset();

	/** Pipeline/sampler ready; scratch is created in EnsureScratch (RebuildUiCompositeTargets), not in Build. */
	bool IsReady() const
	{
		return built && computePipeline && computeSet && linearSampler;
	}

	void EnsureScratch(Device *device, Format dstFormat, uint32_t dstWidth, uint32_t dstHeight);

	void Composite(CommandBuffer *commandBuffer, Texture *internalColor, Texture *swapchainColor,
		uint32_t dstWidth, uint32_t dstHeight, bool hdrOutput,
		const HDRDisplayCalibration &calibration, const HDRCalibrationPreview &preview);

private:
	bool built = false;
	Ref<Pipeline> computePipeline;
	Ref<DescriptorSet> computeSet;
	Ref<Sampler> linearSampler;
	Ref<Texture> scratch;
	Format scratchFormat = Format::None;
	uint32_t scratchW = 0;
	uint32_t scratchH = 0;
};

}
