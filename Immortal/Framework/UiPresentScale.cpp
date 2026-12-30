#include "UiPresentScale.h"

#include "Log.h"
#include "Render/Graphics.h"

namespace Immortal
{

void UiPresentScale::Reset()
{
	computeSet.Reset();
	scratch.Reset();
	linearSampler.Reset();
	computePipeline.Reset();
	built = false;
	scratchFormat = Format::None;
	scratchW = 0;
	scratchH = 0;
}

bool UiPresentScale::Build(Device *device)
{
	if (!device)
	{
		return false;
	}

	Ref<Shader> cs{ Graphics::GetShaderByName("ui_present_scale", ShaderStage::Compute, "main") };
	if (!cs)
	{
		LOG::WARN("UiPresentScale: missing ui_present_scale.dxil / ui_present_scale.hlsl (build ImmortalHLSL).");
		return false;
	}

	computePipeline = device->CreateComputePipeline(cs);
	if (!computePipeline)
	{
		return false;
	}

	linearSampler = device->CreateSampler(Filter::Linear, AddressMode::Clamp);
	if (!linearSampler)
	{
		return false;
	}

	computeSet = device->CreateDescriptorSet(computePipeline);
	built = computeSet != nullptr;
	return built;
}

void UiPresentScale::EnsureScratch(Device *device, Format dstFormat, uint32_t dstWidth, uint32_t dstHeight)
{
	if (!device || dstWidth == 0 || dstHeight == 0)
	{
		return;
	}

	if (scratch &&
	    static_cast<Format::ValueType>(scratchFormat) == static_cast<Format::ValueType>(dstFormat) &&
	    scratchW == dstWidth && scratchH == dstHeight)
	{
		return;
	}

	scratch.Reset();
	scratchFormat = dstFormat;
	scratchW = dstWidth;
	scratchH = dstHeight;
	scratch = device->CreateTexture(dstFormat, dstWidth, dstHeight, 1, 1, TextureType::Storage);
}

void UiPresentScale::Composite(CommandBuffer *commandBuffer, Texture *internalColor, Texture *swapchainColor,
	uint32_t dstWidth, uint32_t dstHeight, bool hdrOutput,
	const HDRDisplayCalibration &calibration, const HDRCalibrationPreview &preview)
{
	if (!commandBuffer || !internalColor || !swapchainColor || !scratch || !IsReady() || dstWidth == 0 || dstHeight == 0)
	{
		return;
	}

	struct Push
	{
		uint32_t dstW;
		uint32_t dstH;
		uint32_t hdrOutput;
		float sdrWhiteScale;
		float gamma;
		float padding[3];
		HDRCalibrationPreview preview;
	} push{ dstWidth, dstHeight, hdrOutput ? 1u : 0u,
		calibration.paperWhiteNits / 80.0f, calibration.gamma, {}, preview };
	static_assert(sizeof(Push) == 64, "UI presentation constants must match ui_present_scale.hlsl");

	commandBuffer->BeginEvent("UiPresentScale::Composite");

	commandBuffer->SetImageLayout(internalColor, ImageLayout::ShaderResource, PipelineStage::RenderTarget, PipelineStage::ComputeShading);
	commandBuffer->SetImageLayout(scratch.Get(), ImageLayout::UnorderedAccess, PipelineStage::All, PipelineStage::ComputeShading);

	computeSet->Set(0, internalColor);
	computeSet->Set(1, scratch);
	computeSet->Set(2, linearSampler.Get());

	commandBuffer->SetPipeline(computePipeline.Get());
	commandBuffer->SetDescriptorSet(computeSet.Get());
	commandBuffer->PushConstants(ShaderStage::Compute, &push, sizeof(push), 0);
	commandBuffer->Dispatch((dstWidth + 7u) / 8u, (dstHeight + 7u) / 8u, 1u);

	commandBuffer->CopyTexture(swapchainColor, scratch.Get());

	commandBuffer->SetImageLayout(internalColor, ImageLayout::General, PipelineStage::ComputeShading, PipelineStage::All);

	commandBuffer->EndEvent();
}

}
