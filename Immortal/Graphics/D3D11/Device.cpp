#include "Device.h"
#include "Swapchain.h"
#include "Buffer.h"
#include "BufferView.h"
#include "CommandBuffer.h"
#include "DescriptorSet.h"
#include "GPUEvent.h"
#include "Pipeline.h"
#include "Queue.h"
#include "RenderTarget.h"
#include "Sampler.h"
#include "Shader.h"
#include "Swapchain.h"
#include "Texture.h"
#include "TextureView.h"
#include "PhysicalDevice.h"
#include "Instance.h"

namespace Immortal
{
namespace D3D11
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

Device::Device(PhysicalDevice *physicalDevice) :
    handle{},
    physicalDevice{ physicalDevice },
    context{},
    featureLevel{}
{
	Instance *instance = InterpretAs<Instance>(physicalDevice->GetInstance());

	// Allow Direct2D to share BGRA render targets on this device.
	uint32_t deviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
	deviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> deviceContext;
	instance->D3D11CreateDevice(
		*physicalDevice,
	    D3D_DRIVER_TYPE_UNKNOWN,
		0,
	    deviceFlags,
	    FeatureLevels,
	    SL_ARRAY_LENGTH(FeatureLevels),
	    D3D11_SDK_VERSION,
	    &device,
	    &featureLevel,
	    &deviceContext
	);

	device.As<ID3D11Device5>(&handle);
	deviceContext.As<ID3D11DeviceContext4>(&context);

	// Protect direct immediate-context users such as third-party UI backends
	// in addition to the command-buffer batch guard.
	ComPtr<ID3D11Multithread> multithread;
	if (SUCCEEDED(context.As(&multithread)))
	{
		multithread->SetMultithreadProtected(TRUE);
	}
}

Device::~Device()
{
	context.Reset();
	handle.Reset();
}

Anonymous Device::GetBackendHandle() const
{
	return (void *) handle.Get();
}

BackendAPI Device::GetBackendAPI()
{
	return BackendAPI::D3D11;
}

SuperQueue *Device::CreateQueue(QueueType type, QueuePriority priority)
{
	return new Queue{ this, type };
}

SuperCommandBuffer *Device::CreateCommandBuffer(QueueType type)
{
	return new CommandBuffer{ this, type };
}

SuperCommandBuffer *Device::CreateCommandBufferForAsync(QueueType type)
{
	return new CommandBuffer{ this, type, true };
}

SuperSwapchain *Device::CreateSwapchain(SuperQueue */*queue*/, Window *window, Format format, uint32_t bufferCount, SwapchainMode mode, SwapchainHDRMode /*hdrMode*/)
{
	return new Swapchain{ this, window, format, bufferCount, mode };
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
	return new Shader{ this, name, ShaderSourceType::HLSL, stage, source, entryPoint };
}

SuperGraphicsPipeline *Device::CreateGraphicsPipeline()
{
	return new GraphicsPipeline{ this };
}

SuperComputePipeline *Device::CreateComputePipeline(SuperShader *shader)
{
	return new ComputePipeline{ this, shader };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size)
{
	return new Buffer{ this, size, type };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size, MemoryType memoryType, Format format)
{
	return new Buffer{ this, size, type, nullptr, memoryType, format, format != Format::None ? uint32_t(format.GetTexelSize()) : 0 };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size, MemoryType memoryType, uint32_t byteStride)
{
	return new Buffer{ this, size, type, nullptr, memoryType, Format::None, byteStride };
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
	return new BufferView{ this, InterpretAs<Buffer>(_buffer), description };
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
	return new TextureView{ this, InterpretAs<Texture>(_texture), description };
}
    
SuperDescriptorSet *Device::CreateDescriptorSet(SuperPipeline *pipeline)
{
	return new DescriptorSet{ InterpretAs<Pipeline>(pipeline) };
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

IDXGIFactory4 *Device::GetDXGIFactory() const
{
	Instance *instance = InterpretAs<Instance>(physicalDevice->GetInstance());
	return *instance;
}

IDXGIAdapter1 *Device::GetAdapter() const
{
	return *physicalDevice;
}

}
}
