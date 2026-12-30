/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "ScaleFilter.h"
#include "Vision/Common/SamplingFactor.h"

#include <algorithm>

namespace Immortal
{

constexpr double Y_RANGE_OFFSET  = (16.0 / 255.0);
constexpr double UV_RANGE_OFFSET = (128.0 / 255.0);
constexpr double Y_RANGE_SCALE   = (255.0 / 219.0);
constexpr double UV_RANGE_SCALE  = (255.0 / 224.0);
#define UV_TRANSLATE(u, v) \
    (u), (v), (((u) + (v)) * -UV_RANGE_OFFSET)
#define MPEG_RANGE_TRANSLATE(u, v) \
    Y_RANGE_SCALE, \
    ((u) * UV_RANGE_SCALE), \
    ((v) * UV_RANGE_SCALE), \
    (-Y_RANGE_OFFSET * Y_RANGE_SCALE - \
        (((u) + (v)) * UV_RANGE_SCALE * UV_RANGE_OFFSET))

static const Matrix4 kBT709MPEGRange = {
    MPEG_RANGE_TRANSLATE(-1.51500715e-04,  1.57476528e+00),
    MPEG_RANGE_TRANSLATE(-1.87280216e-01, -4.68124625e-01),
    MPEG_RANGE_TRANSLATE( 1.85560969e+00,  1.05739981e-04),
    0.0,       0.0,      0.0,    1.0,
};

static const Matrix4 kBT709FullRange = {
    1.0, UV_TRANSLATE(-1.51500715e-04,  1.57476528e+00),
    1.0, UV_TRANSLATE(-1.87280216e-01, -4.68124625e-01),
    1.0, UV_TRANSLATE( 1.85560969e+00,  1.05739981e-04),
    0.0,       0.0,      0.0,    1.0,
};

static const Matrix4 kBT601MpegRange = {
    MPEG_RANGE_TRANSLATE(     0.0,    1.402),
    MPEG_RANGE_TRANSLATE(-0.34414, -0.71414),
    MPEG_RANGE_TRANSLATE(   1.772,      0.0),
    0.0,       0.0,      0.0,    1.0,
};

static const Matrix4 kBT601FullRange = {
    1.0,  UV_TRANSLATE(     0.0,    1.402),
    1.0,  UV_TRANSLATE(-0.34414, -0.71414),
    1.0,  UV_TRANSLATE(   1.772,      0.0),
    0.0,       0.0,      0.0,    1.0,
};

static const Matrix4 kBT2020MPEGRange = {
    MPEG_RANGE_TRANSLATE(              0.0,            1.4746),
    MPEG_RANGE_TRANSLATE(-0.16455312684366, -0.57135312684366),
    MPEG_RANGE_TRANSLATE(           1.8814,               0.0),
    0.0,       0.0,      0.0,    1.0,
};

static const Matrix4 kBT2020FullRange = {
    1.0,  UV_TRANSLATE(              0.0,            1.4746),
    1.0,  UV_TRANSLATE(-0.16455312684366, -0.57135312684366),
    1.0,  UV_TRANSLATE(           1.8814,               0.0),
    0.0,       0.0,      0.0,    1.0,
};

static const Matrix4 *kTransforms[] = {
    &kBT709MPEGRange,
    &kBT601MpegRange,
    &kBT2020MPEGRange,
    &kBT709FullRange,
    &kBT601FullRange,
    &kBT2020FullRange
};

static void FillComponentFormat(Format format, Format *formats)
{
    if (format == Format::Y210 || format == Format::Y216)
    {
		formats[0] = Format::R16G16B16A16_UNORM;
    }
	else if (format.IsType(Format::NV))
	{
		if (format.IsType(Format::HightBitDepth))
		{
			formats[0] = Format::R16;
			formats[1] = Format::RG16;
		}
		else
		{
			formats[0] = Format::R8;
			formats[1] = Format::RG8;
		}
	}
	else if (format.IsType(Format::YUV))
	{
		if (format.IsType(Format::HightBitDepth))
		{
			format = Format::R16;
		}
		else
		{
			format = Format::R8;
		}
		formats[0] = format;
		formats[1] = format;
		formats[2] = format;
	}
    else
    {
		formats[0] = format;
    }
}

static bool IsRGBA(Format format)
{
	return format == Format::RGBA16 || format == Format::RGBA8 ||
		format == Format::R8G8B8A8_SRGB || format == Format::B8G8R8A8_UNORM ||
		format == Format::B8G8R8A8_SRGB ||
		format == Format::R16G16B16A16_SFLOAT ||
		format == Format::R32G32B32A32_SFLOAT;
}

// FFmpeg stores the 10/12-bit P* and Y210 formats MSB-aligned in a 16-bit
// word.  Their D3D12 plane views are R16/RG16_UNORM, so account for both the
// alignment shift and the 16-bit normalization before applying the
// matrix/range transform.
static float GetNvNormalization(Format format)
{
    if (format == Format::YUV444P10MSB)
    {
        return 65535.0f / (1023.0f * 64.0f);
    }
    if (format == Format::YUV444P12MSB)
    {
        return 65535.0f / (4095.0f * 16.0f);
    }
    if (format == Format::P010 || format == Format::P210 ||
        format == Format::P410 || format == Format::Y210)
    {
        return 65535.0f / (1023.0f * 64.0f);
    }
    if (format == Format::P012 || format == Format::P212 ||
        format == Format::P412)
    {
        return 65535.0f / (4095.0f * 16.0f);
    }
    return 1.0f;
}

static bool IsPlanarYUV420(Format format)
{
    return format == Format::YUV420P ||
        format == Format::YUV420P10 ||
        format == Format::YUV420P12 ||
        format == Format::YUV420P16 ||
        format == Format::YUVA420P;
}

static uint32_t CalculateDispatchGroups(uint32_t extent)
{
    return std::max<uint32_t>(extent / 32 + (extent % 32 != 0), 1);
}

ScaleFilter::ScaleFilter(Device *device, Format srcFormat, Format dstFormat, uint32_t width, uint32_t height, ColorSpace colorSpace, bool fullRange, uint32_t outputMipLevels, bool preserveYuv) :
    FilterNode{},
    device{ device },
    srcFormat{ srcFormat },
    dstFormat{ dstFormat },
    colorSpace{colorSpace == ColorSpace::Unspecified ? (colorSpace = ColorSpace::BT709) : colorSpace},
    transformIndex{ 0 },
    outputMipLevels{ outputMipLevels },
    requestedWidth{ width },
    requestedHeight{ height },
    preserveYuv{ preserveYuv }
{
    // Allocate in Run, once the graph has selected this node's mip policy.
    // Constructor allocations were discarded by the first submission anyway.

    auto &f = dstFormat;
    std::string name = "color_space_yuvp2rgba";
    if (srcFormat.IsType(Format::NV))
    {
		name = "color_space_nv122rgba";
    }
	else if (srcFormat == Format::Y210 || srcFormat == Format::Y216)
    {
		name = "color_space_y2102rgba";
    }
	else if (IsRGBA(srcFormat) && IsRGBA(f))
	{
		name = "color_space_rgba2rgba";
    }
	else if (f.IsType(Format::YUYV))
    {
		name = "color_space_rgba2yuy2";
    }
    else if (f == Format::P210 || f == Format::P212 || f == Format::P216)
    {
		name = "color_space_rgba2p210";
    }
	else if (f.IsType(Format::NV))
	{
		name = "color_space_rgba2nv12";
	}
    else if (f.IsType(Format::YUV))
    {
        if (f == Format::YUV422P ||
            f == Format::YUV422P10 ||
            f == Format::YUV422P12 ||
            f == Format::YUV422P16)
        {
			name = "color_space_rgba2yuv422";
        }
        else if (f == Format::YUV444P ||
                 f == Format::YUV444P10 ||
                 f == Format::YUV444P12 ||
                 f == Format::YUV444P16)
        {
			name = "color_space_rgba2yuv444";
        }
		else
        {
			name = "color_space_rgba2yuv";
        }
    }

	if (preserveYuv && srcFormat.IsType(Format::YUV) && IsRGBA(dstFormat))
	{
		transform = Matrix4(1.0f);
	}
	else
	{
		transformIndex = (int) colorSpace - (int) ColorSpace::BT709 + 3 * !!fullRange;
		memcpy(&transform, kTransforms[transformIndex], sizeof(transform));
		if (dstFormat.IsType(Format::YUV))
		{
			transform = Vector::Inverse(transform);
		}
	}

	// Storage-image formats are part of the SPIR-V image type. YUV conversion
	// therefore uses a matching precompiled variant for packed 8/16-bit RGBA;
	// the unqualified shader remains the float32 path.
	if (srcFormat.IsType(Format::YUV) && IsRGBA(f))
	{
		if (f == Format::RGBA8)
		{
			name += "_rgba8";
		}
		else if (f == Format::RGBA16)
		{
			name += "_rgba16";
		}
	}

    // Each ScaleFilter owns a private pipeline + descriptor set. We deliberately
    // skip Graphics::GetPipeline / StorePipeline here: many concurrently active
    // clips share the same shader name (e.g. "color_space_yuvp2rgba") but with
    // different src/dst formats, color spaces, transforms and output sizes, and
    // descriptor sets are bound to a specific pipeline instance. Caching by
    // shader name would alias unrelated filters together, leak every superseded
    // pipeline (the global map keeps a Ref alive forever) and risk descriptor /
    // resource state collisions on the async compute thread.
	ShaderMacro outputFormatMacro{};
	const ShaderMacro *pOutputFormatMacro = nullptr;
	if (srcFormat.IsType(Format::YUV) && IsRGBA(f))
	{
		if (f == Format::RGBA8)
		{
			outputFormatMacro = { "OUTPUT_RGBA8", nullptr };
			pOutputFormatMacro = &outputFormatMacro;
		}
		else if (f == Format::RGBA16)
		{
			outputFormatMacro = { "OUTPUT_RGBA16", nullptr };
			pOutputFormatMacro = &outputFormatMacro;
		}
	}
	Ref<Shader> shader = Graphics::CreateShaderByName(name, "main", pOutputFormatMacro, pOutputFormatMacro ? 1u : 0u);
    if (!shader)
    {
		LOG_ERROR("[ScaleFilter] Failed to create shader `{}`", name);
		return;
    }
    pipeline = device->CreateComputePipeline(shader);
    if (!pipeline)
    {
		LOG_ERROR("[ScaleFilter] Failed to create compute pipeline for `{}`", name);
		return;
    }

	sampler = device->CreateSampler(Filter::Linear, AddressMode::Clamp);
}

ScaleFilter::~ScaleFilter()
{

}

void ScaleFilter::CreateOutputs(uint32_t width, uint32_t height)
{
	Format formats[SamplingFactor::kMaxSublayer] = {};

	SamplingFactor factors[SamplingFactor::kMaxSublayer] = {};
	FillComponentFormat(dstFormat, formats);
	GetSamplingFactor(dstFormat, factors);

	for (size_t i = 0; i < SL_ARRAY_LENGTH(formats); i++)
	{
		auto &format = formats[i];
		if (format != Format::None)
		{
			uint32_t w = std::max<uint32_t>(1, width >> factors[i].x);
			uint32_t h = std::max<uint32_t>(1, height >> factors[i].y);
			const uint32_t availableMipLevels = Texture::CalculateMipmapLevels(w, h);
			const uint32_t mipLevels = outputMipLevels == 0 ? availableMipLevels : std::clamp(outputMipLevels, 1u, availableMipLevels);
			output.emplace_back(CreateOutputTexture(device, format, w, h, mipLevels, 1, TextureType::Storage));
		}
	}
}

void ScaleFilter::Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread)
{
    if (!asyncComputeThread || !pipeline || input.empty())
    {
		return;
    }
    for (const auto &texture : input)
	{
		if (!texture)
		{
			return;
        }
    }
	const uint32_t targetWidth = requestedWidth ? requestedWidth : input[0]->GetWidth();
	const uint32_t targetHeight = requestedHeight ? requestedHeight : input[0]->GetHeight();
	InvalidateOutput();
	const bool outputShapeChanged = output.empty() || !output[0] ||
		output[0]->GetWidth() != targetWidth || output[0]->GetHeight() != targetHeight;
	if (outputShapeChanged)
	{
		for (auto &texture : output)
		{
			Graphics::ReleaseResource(texture);
		}
		output.clear();
		CreateOutputs(targetWidth, targetHeight);
	}
	if (output.empty())
	{
		return;
	}
	for (const auto &texture : output)
	{
		if (!texture)
		{
			return;
		}
	}

    const Ref<Pipeline> taskPipeline = pipeline;

    // D3D12 descriptor sets contain GPU-visible descriptors and track texture
    // bindings as raw pointers.  A member set is therefore unsafe to rewrite
    // while an earlier command list is still executing.  Make this set
    // submission-local and retain all bound resources through its fence.
    const Ref<DescriptorSet> taskDescriptorSet = device->CreateDescriptorSet(taskPipeline);
    if (!taskDescriptorSet || !sampler)
    {
        output.clear();
        return;
    }
    const Ref<Sampler> taskSampler = sampler;
    taskDescriptorSet->Set(4, taskSampler);

    const std::vector<Ref<Texture>> taskInput = input;
    const std::vector<Ref<Texture>> taskOutput = output;

    uint32_t slot = 0;
    for (; slot < input.size(); slot++)
    {
        taskDescriptorSet->Set(slot, input[slot]);
    }
	for (size_t i = 0; i < output.size(); i++)
	{
		taskDescriptorSet->Set(slot++, output[i]);
	}

    const uint32_t taskOutputWidth = output[0]->GetWidth();
    const uint32_t taskOutputHeight = output[0]->GetHeight();
    const bool taskUsesPlanarYUV420 = IsPlanarYUV420(dstFormat);
    const uint32_t taskDispatchWidth = taskUsesPlanarYUV420
        ? taskOutputWidth / 2 + taskOutputWidth % 2
        : taskOutputWidth;
    const uint32_t taskDispatchHeight = taskUsesPlanarYUV420
        ? taskOutputHeight / 2 + taskOutputHeight % 2
        : taskOutputHeight;
    const Format taskSrcFormat = srcFormat;
    const Format taskDstFormat = dstFormat;
    const Matrix4 taskTransform = transform;
    asyncComputeThread->Execute<RecordingTask>([
        taskPipeline,
        taskDescriptorSet,
        taskOutputWidth,
        taskOutputHeight,
        taskDispatchWidth,
        taskDispatchHeight,
        taskSrcFormat,
        taskDstFormat,
        taskTransform,
        taskInput,
        taskOutput](CommandBuffer *commandBuffer) {
        if (!commandBuffer)
        {
            LOG::ERR("ScaleFilter received a null command buffer");
            return;
        }

		for (const auto &texture : taskOutput)
		{
			if (texture)
			{
				commandBuffer->SetImageLayout(
					texture,
					ImageLayout::General,
					PipelineStage::All,
					PipelineStage::ComputeShading);
			}
		}

        commandBuffer->SetPipeline(taskPipeline);
        const uint32_t nThreadX = CalculateDispatchGroups(taskDispatchWidth);
        const uint32_t nThreadY = CalculateDispatchGroups(taskDispatchHeight);

        SamplingFactor factors[SamplingFactor::kMaxSublayer] = {};
		GetSamplingFactor(taskDstFormat, factors);

        struct PushConstant
        {
			Matrix4 transform;
			float samplingFactor[2];
			float nomalizedFactor;
        };
        float normalizedFactor = 1.0f;
		if (taskDstFormat.IsType(Format::YUV) &&
            !taskDstFormat.IsType(Format::YUYV) &&
            !taskDstFormat.IsType(Format::NV))
		{
			if (taskDstFormat.IsType(Format::_12Bits))
			{
				normalizedFactor = 4095.0f / 65535.0f;
			}
			else if (taskDstFormat.IsType(Format::_10Bits))
			{
				normalizedFactor = 1023.0f / 65535.0f;
			}
		}
        else if (taskSrcFormat.IsType(Format::NV))
        {
            normalizedFactor = GetNvNormalization(taskSrcFormat);
        }
		else if (taskSrcFormat.IsType(Format::YUV))
		{
			if (taskSrcFormat == Format::Y210)
			{
				normalizedFactor = GetNvNormalization(taskSrcFormat);
			}
			else if (taskSrcFormat == Format::YUV444P10MSB ||
				taskSrcFormat == Format::YUV444P12MSB)
			{
				normalizedFactor = GetNvNormalization(taskSrcFormat);
			}
            else if (taskSrcFormat.IsType(Format::_12Bits))
            {
				normalizedFactor = 16.0f; // 65535.0f / 4095.0f;
            }
            else if (taskSrcFormat.IsType(Format::_10Bits))
            {
				normalizedFactor = 64.0f; //65535.0f / 1023.0f;
            }
        }

			PushConstant pushConstant = {
				.samplingFactor = {
					1.0f / (taskOutputWidth  << factors[0].x),
					1.0f / (taskOutputHeight << factors[0].y),
				},
				.nomalizedFactor = normalizedFactor
			};

			void *ps = &pushConstant.samplingFactor;
			uint32_t size = sizeof(pushConstant.samplingFactor) + sizeof(pushConstant.nomalizedFactor);
			if (!(IsRGBA(taskSrcFormat) && IsRGBA(taskDstFormat)))
			{
				memcpy(&pushConstant.transform, &taskTransform, sizeof(Matrix4));
				size = sizeof(pushConstant);
				ps = &pushConstant;
			}
			commandBuffer->PushConstants(ShaderStage::Compute, ps, size, 0);

        commandBuffer->SetDescriptorSet(taskDescriptorSet);
        commandBuffer->Dispatch(nThreadX, nThreadY, 1);
    });
    asyncComputeThread->Execute<ExecutionCompletedTask>([
        taskPipeline,
        taskDescriptorSet,
        taskInput,
        taskOutput,
        taskSampler] {});
}

}
