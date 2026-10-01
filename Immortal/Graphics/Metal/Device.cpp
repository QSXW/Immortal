#include "Device.h"
#include "Buffer.h"
#include "BufferView.h"
#include "DescriptorSet.h"
#include "PhysicalDevice.h"
#include "Queue.h"
#include "RenderTarget.h"
#include "Swapchain.h"
#include "CommandBuffer.h"
#include "Shader.h"
#include "Pipeline.h"
#include "GPUEvent.h"
#include "Texture.h"
#include "TextureView.h"
#include "Sampler.h"
#include "Types.h"

namespace Immortal
{
namespace Metal
{

namespace
{
static Filter MergeFilters(Filter mipFilter, Filter minFilter, Filter magFilter)
{
	if (mipFilter == Filter::Anisotropic || minFilter == Filter::Anisotropic || magFilter == Filter::Anisotropic)
	{
		return Filter::Anisotropic;
	}
	if (mipFilter == Filter::Nearest && minFilter == Filter::Nearest && magFilter == Filter::Nearest)
	{
		return Filter::Nearest;
	}
	return Filter::Linear;
}
}

Device::Device() :
	physicalDevice{},
	Handle<MTL::Device>{},
	queues{}
{

}

Device::Device(PhysicalDevice *phsicalDevice) :
    physicalDevice{ phsicalDevice },
	Handle<MTL::Device>{},
	queues{}
{
	handle = MTL::CreateSystemDefaultDevice();
	queues[QueueType::Graphics] = handle->newCommandQueue();
    queues[QueueType::None    ] = handle->newCommandQueue();
}

Device::~Device()
{
	if (handle)
	{
		for (auto &[type, queue]: queues)
		{
			queue->release();
		}
	}
}

Anonymous Device::GetBackendHandle() const
{
	return (void *)handle;
}

BackendAPI Device::GetBackendAPI()
{
	return BackendAPI::Metal;
}

SuperSwapchain *Device::CreateSwapchain(SuperQueue *queue, Window *window, Format format, uint32_t bufferCount, SwapchainMode mode, SwapchainHDRMode /*hdrMode*/)
{
	return new Swapchain{ this, InterpretAs<Queue>(queue), window, format, bufferCount, mode };
}

SuperQueue *Device::CreateQueue(QueueType type, QueuePriority priority)
{
	MTL::CommandQueue *queue = GetCommandQueue(type);
	return new Queue{ this, queue };
}

SuperCommandBuffer *Device::CreateCommandBuffer(QueueType type)
{
	MTL::CommandQueue *queue = GetCommandQueue(type);
	return new CommandBuffer{ this, queue };
}

SuperSampler *Device::CreateSampler(Filter filter, AddressMode addressMode, CompareOperation compareOperation, float minLod, float maxLod)
{
	return CreateSampler(filter, filter, filter, addressMode, compareOperation, minLod, maxLod);
}

SuperSampler *Device::CreateSampler(Filter mipFilter, Filter minFilter, Filter magFilter, AddressMode addressMode, CompareOperation compareOperation, float minLod, float maxLod)
{
	return new Sampler{ this, MergeFilters(mipFilter, minFilter, magFilter), addressMode, compareOperation, minLod, maxLod };
}

SuperShader *Device::CreateShader(const std::string &name, ShaderStage stage, const std::string &source, const std::string &entryPoint, const ShaderMacro *pMacro, uint32_t numMacro)
{
	(void)pMacro;
	(void)numMacro;
	return new Shader{ this, name, stage, source, entryPoint };
}

SuperGraphicsPipeline *Device::CreateGraphicsPipeline()
{
	return new GraphicsPipeline{ this };
}

SuperComputePipeline *Device::CreateComputePipeline(SuperShader *shader)
{
	return new ComputePipeline{ this, shader };
}

SuperTexture *Device::CreateTexture(Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type)
{
	return new Texture{ this, format, width, height, mipLevels, arrayLayers, type };
}

SuperTextureView *Device::CreateTextureView(
    SuperTexture *_texture,
    uint32_t baseMipLevel,
    uint32_t baseArrayLayer,
    uint32_t mipLevelCount,
    uint32_t arrayLayerCount)
{
	return CreateTextureView(_texture, TextureViewDescription{
		.baseMipLevel = baseMipLevel,
		.mipLevelCount = mipLevelCount,
		.baseArrayLayer = baseArrayLayer,
		.arrayLayerCount = arrayLayerCount,
	});
}

SuperTextureView *Device::CreateTextureView(SuperTexture *_texture, const TextureViewDescription &description)
{
	return new TextureView{ InterpretAs<Texture>(_texture), description };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size)
{
	return new Buffer{ this, type, size, nullptr, MemoryType::Host };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size, MemoryType memoryType, uint32_t byteStride)
{
    (void)byteStride;
	return new Buffer{ this, type, size, nullptr, memoryType };
}

SuperBufferView *Device::CreateBufferView(SuperBuffer *_buffer, Format format, uint32_t byteStride)
{
	return CreateBufferView(_buffer, BufferViewDescription{
		.format = format,
		.byteStride = byteStride,
	});
}

SuperBufferView *Device::CreateBufferView(SuperBuffer *_buffer, const BufferViewDescription &description)
{
	return new BufferView{ InterpretAs<Buffer>(_buffer), description };
}

SuperDescriptorSet *Device::CreateDescriptorSet(SuperPipeline *pipeline)
{
	return new DescriptorSet{ this, InterpretAs<Pipeline>(pipeline)};
}

SuperGPUEvent *Device::CreateGPUEvent(const std::string &name)
{
	return new GPUEvent{ this };
}

SuperRenderTarget *Device::CreateRenderTarget(uint32_t width, uint32_t height, const Format *pColorAttachmentFormats, uint32_t colorAttachmentCount, Format depthAttachmentFormat, const ClearValue *pClearValues, uint32_t sampleCount)
{
	(void)pClearValues;
	return new RenderTarget{
		this,
		width,
		height,
		pColorAttachmentFormats,
		colorAttachmentCount,
		depthAttachmentFormat,
		sampleCount
	};
}

MTL::CommandQueue *Device::GetCommandQueue(QueueType type)
{
	MTL::CommandQueue *queue = nullptr;
	auto it = queues.find(type);
	if (it != queues.end())
	{
		queue = it->second;
	}
	else
	{
		queue = handle->newCommandQueue();
		queues[type] = queue;
	}

	return queue;
}

}
}
