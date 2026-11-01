#include "Device.h"
#include "CommandBuffer.h"
#include "PhysicalDevice.h"
#include "Buffer.h"
#include "BufferView.h"
#include "TextureView.h"
#include "Sampler.h"
#include "Event.h"
#include "QueryPool.h"
#include "DescriptorPool.h"
#include "DescriptorSet.h"
#include "RenderTarget.h"
#include "Swapchain.h"
#include "Texture.h"
#include "Shader.h"
#include "Pipeline.h"
#include "Instance.h"
#include "Graphics/Window.h"
#include <filesystem>
#include <dxgidebug.h>
#include <fstream>

namespace Immortal
{
namespace D3D12
{

namespace
{

constexpr uint32_t kMaxTexture2DDimension = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
constexpr uint32_t kMaxTexture2DArrayLayers = D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION;
constexpr uint16_t kMaxTexture2DMipLevels = D3D12_REQ_MIP_LEVELS;

bool IsValidTexture2DDescription(uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers)
{
	return width > 0 && height > 0 && mipLevels > 0 && arrayLayers > 0 &&
	       width <= kMaxTexture2DDimension && height <= kMaxTexture2DDimension &&
	       mipLevels <= kMaxTexture2DMipLevels &&
	       arrayLayers <= kMaxTexture2DArrayLayers;
}

void LogRejectedTexture2D(
	const char *operation,
	uint32_t width,
	uint32_t height,
	uint16_t mipLevels,
	uint16_t arrayLayers)
{
	LOG::ERR(
		"D3D12 {} rejected texture {}x{}, {} mip levels, {} array layers; maximum is {}x{}, {} mip levels, {} array layers.",
		operation,
		width,
		height,
		mipLevels,
		arrayLayers,
		kMaxTexture2DDimension,
		kMaxTexture2DDimension,
		kMaxTexture2DMipLevels,
		kMaxTexture2DArrayLayers);
}

bool IsHDRDesktopColorSpace(DXGI_COLOR_SPACE_TYPE colorSpace)
{
	return colorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 ||
	       colorSpace == DXGI_COLOR_SPACE_RGB_STUDIO_G2084_NONE_P2020;
}

bool IsHDREnabledForWindow(IDXGIFactory4 *factory, Window *window)
{
	if (!factory || !window)
	{
		return false;
	}

	HWND hWnd = (HWND)window->GetBackendHandle();
	HMONITOR targetMonitor = ::MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
	if (!targetMonitor)
	{
		return false;
	}

	for (UINT adapterIndex = 0; ; ++adapterIndex)
	{
		ComPtr<IDXGIAdapter1> adapter;
		HRESULT result = factory->EnumAdapters1(adapterIndex, adapter.ReleaseAndGetAddressOf());
		if (result == DXGI_ERROR_NOT_FOUND)
		{
			break;
		}
		if (FAILED(result))
		{
			continue;
		}

		for (UINT outputIndex = 0; ; ++outputIndex)
		{
			ComPtr<IDXGIOutput> output;
			result = adapter->EnumOutputs(outputIndex, output.ReleaseAndGetAddressOf());
			if (result == DXGI_ERROR_NOT_FOUND)
			{
				break;
			}
			if (FAILED(result))
			{
				continue;
			}

			DXGI_OUTPUT_DESC outputDesc{};
			if (FAILED(output->GetDesc(&outputDesc)) || outputDesc.Monitor != targetMonitor)
			{
				continue;
			}

			ComPtr<IDXGIOutput6> output6;
			if (FAILED(output.As(&output6)))
			{
				return false;
			}

			DXGI_OUTPUT_DESC1 outputDesc1{};
			return SUCCEEDED(output6->GetDesc1(&outputDesc1)) && IsHDRDesktopColorSpace(outputDesc1.ColorSpace);
		}
	}

	return false;
}

}

D3D12_COMMAND_LIST_TYPE CAST(QueueType type)
{
	switch (type)
	{
		case QueueType::Graphics:
			return D3D12_COMMAND_LIST_TYPE_DIRECT;
		case QueueType::Compute:
			return D3D12_COMMAND_LIST_TYPE_COMPUTE;
		case QueueType::Transfer:
			return D3D12_COMMAND_LIST_TYPE_COPY;
		case QueueType::VideoDecoding:
			return D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE;
		case QueueType::VideoEncoding:
			return D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE;
		default:
			return D3D12_COMMAND_LIST_TYPE_DIRECT;
	}
}

void MessageCallbackFunc(D3D12_MESSAGE_CATEGORY category, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID ID, LPCSTR pDescription, void *pContext)
{
	switch (severity)
	{
		case D3D12_MESSAGE_SEVERITY_WARNING:
			LOG_WARNING("[{}] {}", pContext, pDescription);
			break;

		case D3D12_MESSAGE_SEVERITY_INFO:
		case D3D12_MESSAGE_SEVERITY_MESSAGE:
			LOG_INFO("[{}] {}", pContext, pDescription);
			break;

		case D3D12_MESSAGE_SEVERITY_CORRUPTION:
		case D3D12_MESSAGE_SEVERITY_ERROR:
		default:
			LOG_ERROR("[{}] {}", pContext, pDescription);
			break;
	}
}

Device::Device(PhysicalDevice *phsicalDevice) :
    physicalDevice{ phsicalDevice },
    descriptorPools{},
    shaderVisibleDescriptorPools{}
{
	Instance *instance = InterpretAs<Instance>(phsicalDevice->GetInstance());

    Check(instance->D3D12CreateDevice(
		*physicalDevice,
		D3D_FEATURE_LEVEL_12_1,
		IID_PPV_ARGS(&handle))
	);

#ifdef _DEBUG
	{
		ComPtr<ID3D12InfoQueue> infoQueue;
		HRESULT hr = handle.As(&infoQueue);
		if (SUCCEEDED(hr) && infoQueue)
		{
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR,      TRUE);
			infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
		}

		ComPtr<ID3D12InfoQueue1> infoQueue1;
		hr = handle.As(&infoQueue1);
		if (SUCCEEDED(hr) && infoQueue1)
		{
			DWORD callbackCookie = 0;
			hr = infoQueue1->RegisterMessageCallback(&MessageCallbackFunc, D3D12_MESSAGE_CALLBACK_FLAG_NONE, (void *) this, &callbackCookie);
			if (FAILED(hr) || !callbackCookie)
			{
				LOG::ERR("Failed to register message callback!");
			}
		}
	}
#endif

	CheckExtendFeatures();
}

Device::~Device()
{
	samplers.nearest.Reset();
	samplers.linear.Reset();
	pipelines.clear();

	for (uint32_t i = 0; i < SL_ARRAY_LENGTH(descriptorPools); i++)
	{
		for (size_t j = 0; j < SL_ARRAY_LENGTH(descriptorPools[i]); j++)
		{
			if (descriptorPools[i][j])
			{
				descriptorPools[i][j].Reset();
			}
		}
	}

	for (uint32_t i = 0; i < SL_ARRAY_LENGTH(shaderVisibleDescriptorPools); i++)
	{
		for (size_t j = 0; j < SL_ARRAY_LENGTH(shaderVisibleDescriptorPools[i]); j++)
		{
			if (shaderVisibleDescriptorPools[i][j])
			{
				descriptorPools[i][j].Reset();
			}
		}
	}

    handle.Reset();
}

Anonymous Device::GetBackendHandle() const
{
	return (void *)handle.Get();
}

BackendAPI Device::GetBackendAPI()
{
	return BackendAPI::D3D12;
}

SuperSwapchain *Device::CreateSwapchain(SuperQueue *_queue, Window *window, Format format, uint32_t bufferCount, SwapchainMode mode, SwapchainHDRMode hdrMode)
{
	Queue *queue = InterpretAs<Queue>(_queue);
	const bool systemHDREnabled = IsHDREnabledForWindow(GetDXGIFactory(), window);
	const bool hdrEnabled = hdrMode == SwapchainHDRMode::Enabled ||
	                        (hdrMode == SwapchainHDRMode::Automatic && systemHDREnabled);
	const Format swapchainFormat = hdrEnabled ? Format{ Format::R16G16B16A16_SFLOAT } : format;
	DXGI_SWAP_CHAIN_DESC1 swapchainDesc = {
	    .Width       = window->GetWidth(),
	    .Height      = window->GetHeight(),
	    .Format      = static_cast<DXGI_FORMAT>(swapchainFormat),
	    .Stereo      = FALSE,
	    .SampleDesc  = {.Count = 1, .Quality = 0},
	    .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
	    .BufferCount = bufferCount,
	    .Scaling     = DXGI_SCALING_STRETCH,
	    .SwapEffect  = DXGI_SWAP_EFFECT_FLIP_DISCARD,
	    .AlphaMode   = DXGI_ALPHA_MODE_UNSPECIFIED,
	    .Flags       = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH,
	};

	if (hdrEnabled)
	{
		LOG::INFO(
		    "Creating an FP16 scRGB swapchain (HDR mode: {}).",
		    hdrMode == SwapchainHDRMode::Enabled ? "forced" : "automatic");
	}
	else if (hdrMode == SwapchainHDRMode::Automatic)
	{
		LOG::INFO("Windows HDR is not active on the current display; creating an SDR {} swapchain.", format.GetString());
	}

	auto swapchain = new Swapchain{ this, queue, window, swapchainDesc, mode, hdrMode, hdrEnabled };
	if (hdrEnabled && !swapchain->IsHDR())
	{
		LOG::WARN("The display does not support presenting the scRGB color space; falling back to SDR.");
		delete swapchain;
		swapchainDesc.Format = static_cast<DXGI_FORMAT>(format);
		swapchain = new Swapchain{ this, queue, window, swapchainDesc, mode, hdrMode, false };
	}

	return swapchain;
}

SuperQueue *Device::CreateQueue(QueueType type, QueuePriority priority)
{
	return new Queue{ this, type, priority };
}

SuperCommandBuffer *Device::CreateCommandBuffer(QueueType type)
{
	return new CommandBuffer{ this, CAST(type) };
}

SuperQueryPool *Device::CreateQueryPool(QueryType type, uint32_t count)
{
    if (type != QueryType::Timestamp || count == 0)
    {
        return nullptr;
    }
    return new QueryPool{ this, type, count };
}

SuperSampler *Device::CreateSampler(Filter filter, AddressMode addressMode, CompareOperation compareOperation, float minLod, float maxLod)
{
	return CreateSampler(filter, filter, filter, addressMode, compareOperation, minLod, maxLod);
}

SuperSampler *Device::CreateSampler(Filter mipFilter, Filter minFilter, Filter magFilter, AddressMode addressMode, CompareOperation compareOperation, float minLod, float maxLod)
{
	return new Sampler{ this, mipFilter, minFilter, magFilter, addressMode, compareOperation, minLod, maxLod };
}

SuperShader *Device::CreateShader(const std::string &name, ShaderStage stage, const std::string &source, const std::string &entryPoint, const ShaderMacro *pMacro, uint32_t numMacro)
{
	return new Shader{ name, stage, source, entryPoint, pMacro, numMacro };
}

SuperShader *Device::CreateShader(ShaderStage stage, ShaderBinaryType type, const uint8_t *binary, uint32_t size)
{
	return new Shader{stage, type, binary, size};
}

SuperGraphicsPipeline *Device::CreateGraphicsPipeline()
{
	return new GraphicsPipeline{ this };
}

SuperComputePipeline *Device::CreateComputePipeline(SuperShader *shader)
{
	return new ComputePipeline{ this,  shader };
}

SuperTexture *Device::CreateTexture(Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type)
{
	if (!IsValidTexture2DDescription(width, height, mipLevels, arrayLayers))
	{
		LogRejectedTexture2D("CreateTexture", width, height, mipLevels, arrayLayers);
		return nullptr;
	}

	return new Texture{ this, format, width, height, mipLevels, arrayLayers, type };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size)
{
	return new Buffer{ this, type, size };
}

SuperBuffer *Device::CreateBuffer(BufferType type, size_t size, MemoryType memoryType, uint32_t byteStride)
{
	return new Buffer{ this, type, size, memoryType, byteStride };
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
	return new DescriptorSet{ this, InterpretAs<Pipeline>(pipeline) };
}

SuperGPUEvent *Device::CreateGPUEvent(const std::string &name)
{
	(void)name;
	return new GPUEvent{ this };
}

SuperRenderTarget *Device::CreateRenderTarget(uint32_t width, uint32_t height, const Format *pColorAttachmentFormats, uint32_t colorAttachmentCount, Format depthAttachmentFormat, const ClearValue *pClearValues, uint32_t sampleCount)
{
	return new RenderTarget{ this, width, height, pColorAttachmentFormats, colorAttachmentCount, depthAttachmentFormat, pClearValues, sampleCount };
}

IDXGIAdapter1 *Device::GetAdapter() const
{
	return *physicalDevice;
}

IDXGIFactory4 *Device::GetDXGIFactory() const
{
	Instance *instance =  InterpretAs<Instance>(physicalDevice->GetInstance());
	return *instance;
}

bool Device::CheckExtendFeatures()
{
	D3D12_FEATURE_DATA_SHADER_MODEL shaderModel = {D3D_SHADER_MODEL_6_5};
	if (FAILED(handle->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shaderModel, sizeof(shaderModel))) || (shaderModel.HighestShaderModel < D3D_SHADER_MODEL_6_5))
	{
		LOG::ERR("Shader Model 6.5 is not supported");
		return false;
	}

	D3D12_FEATURE_DATA_D3D12_OPTIONS7 features = {};
	if (FAILED(handle->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &features, sizeof(features))) || (features.MeshShaderTier == D3D12_MESH_SHADER_TIER_NOT_SUPPORTED))
	{
		LOG::ERR("Mesh Shaders aren't supported!");
		return false;
	}

	D3D12_FEATURE_DATA_D3D12_OPTIONS21 options;
	if (FAILED(handle->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS21, &options, sizeof(options))) ||
		options.WorkGraphsTier == D3D12_WORK_GRAPHS_TIER_NOT_SUPPORTED)
	{
		LOG::ERR("Device does not report support for work graphs.");
		return false;
	}

	return true;
}

void Device::CreateSampler(const D3D12_SAMPLER_DESC *pDesc, D3D12_CPU_DESCRIPTOR_HANDLE *pDestDescriptor)
{
	handle->CreateSampler(pDesc, *pDestDescriptor);
}

Pipeline *Device::GetPipeline(const std::string &name)
{
	struct PipelineCreateInfo
	{
		const char *path;
		ShaderStage stage;
		const char *enryPoint;
	};

	static const std::unordered_map<std::string, PipelineCreateInfo> pipelineCreateInfos = {
		{ "GenerateMipMaps",     { "Assets/Shaders/dxil/generatemipmaps",      ShaderStage::Compute, "GenerateMipMaps"    } },
		{ "GenerateMipMapsCube", { "Assets/Shaders/dxil/generatemipmaps_cube", ShaderStage::Compute, "GenerateMipMapsCube"} }
	};

	{
		std::shared_lock lock{ pipelineMutex };
		auto it = pipelines.find(name);
		if (it != pipelines.end())
		{
			return it->second;
		}
	}

	auto pipelineCreateInfoIt = pipelineCreateInfos.find(name);
	if (pipelineCreateInfoIt == pipelineCreateInfos.end())
	{
		return nullptr;
	}

	const auto &[shaderName, pipelineCreateInfo] = *pipelineCreateInfoIt;

	bool dxil = true;
	Ref<Shader> shader;
	std::filesystem::path path = pipelineCreateInfo.path + std::string{".dxil"};
	std::ifstream stream;
	stream.open(path, std::ios::binary);
	if (!stream.is_open())
	{
		dxil = false;
		path = std::filesystem::path{"Assets/Shaders/hlsl"} / (name + ".hlsl");
		stream.open(path);
		if (!stream.is_open())
		{
			return {};
		}
	}

	uint32_t size = std::filesystem::file_size(path);
	std::string shaderSource;
	shaderSource.resize(size);
	stream.read((char *)shaderSource.data(), size);

	if (dxil)
	{
		shader = new Shader{ShaderStage::Compute, ShaderBinaryType::DXIL, shaderSource.data(), size};
	}
	else
	{
		shader = new Shader{shaderName, pipelineCreateInfo.stage, shaderSource, "main"};
	}

	URef<Pipeline> pipeline = new ComputePipeline{ this, shader };

	std::unique_lock lock{ pipelineMutex };


	auto [it, inserted] = pipelines.try_emplace(name, std::move(pipeline));
	return it->second;
}

Sampler *Device::GetSampler(Filter filter)
{
	std::unique_lock lock{ pipelineMutex };
	if (filter == Filter::Nearest)
	{
		if (!samplers.nearest)
		{
			samplers.nearest = new Sampler{ this, Filter::Nearest, AddressMode::Clamp };
		}
		return samplers.nearest;
	}
	if (filter == Filter::Linear || filter == Filter::Bilinear)
	{
		if (!samplers.linear)
		{
			samplers.linear = new Sampler{this, Filter::Linear, AddressMode::Clamp };
		}
		return samplers.linear;
	}
	return nullptr;
}

Descriptor Device::AllocateDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE type, DescriptorHeap **ppHeap, uint32_t descriptorCount)
{
	if (descriptorCount < SL_ARRAY_LENGTH(descriptorPools[type]))
	{
		std::lock_guard lock{ descritorHeapMutex };
		auto &allocator = descriptorPools[type][descriptorCount];
		if (!allocator)
		{
			allocator = new DescriptorPool{
				this,
				type,
				descriptorCount
			};
		}

		return allocator->AllocateWithMask(ppHeap, descriptorCount);
	}

	DescriptorHeap *descriptorHeap = new DescriptorHeap{ this, descriptorCount, type, D3D12_DESCRIPTOR_HEAP_FLAG_NONE };
	Descriptor descriptor = { descriptorHeap->GetCPUDescriptorHandle(), descriptorHeap->GetIncrementSize() };
	*ppHeap = descriptorHeap;

	return descriptor;
}

void Device::FreeDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE type, DescriptorHeap *descriptorHeap, Descriptor descriptor, uint32_t descriptorCount)
{
	std::lock_guard lock{ descritorHeapMutex };
	auto &allocator = descriptorPools[type][descriptorCount];
	allocator->Free(descriptorHeap, descriptor, descriptorCount);
}

void Device::AllocateShaderVisibleDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE type, DescriptorHeap **ppHeap, ShaderVisibleDescriptor *pBaseDescriptor, uint32_t descriptorCount)
{
	if (descriptorCount < SL_ARRAY_LENGTH(shaderVisibleDescriptorPools[type]))
	{
		std::lock_guard lock{shaderVisibleDescriptorMutex};
		auto &allocator = shaderVisibleDescriptorPools[type][descriptorCount];
		if (!allocator)
		{
			allocator = new DescriptorPool{
				this,
				type,
				descriptorCount,
				D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
			};
		}

		pBaseDescriptor->descriptor = allocator->AllocateWithMask(ppHeap, descriptorCount);
		pBaseDescriptor->shaderVisibleDescriptor = (*ppHeap)->GetGPUDescriptorHandle();

		uint32_t increment = pBaseDescriptor->descriptor.GetIncrementSize();
		auto index = (pBaseDescriptor->descriptor.ptr - (*ppHeap)->GetCPUDescriptorHandle().ptr) / increment;
		pBaseDescriptor->shaderVisibleDescriptor.Offset(index, increment);

		return;
	}

	DescriptorHeap *descriptorHeap = new DescriptorHeap{this, descriptorCount, type, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
	ShaderVisibleDescriptor descriptor = {
	    .descriptor = {descriptorHeap->GetCPUDescriptorHandle(), descriptorHeap->GetIncrementSize()},
	    .shaderVisibleDescriptor = descriptorHeap->GetGPUDescriptorHandle()};
	*pBaseDescriptor = descriptor;
	*ppHeap = descriptorHeap;
}

void Device::FreeShaderVisibleDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE type, DescriptorHeap *descriptorHeap, Descriptor descriptor, uint32_t descriptorCount)
{
	if (descriptorCount < SL_ARRAY_LENGTH(shaderVisibleDescriptorPools[type]))
	{
		std::lock_guard lock{shaderVisibleDescriptorMutex};
		auto &allocator = shaderVisibleDescriptorPools[type][descriptorCount];
		allocator->Free(descriptorHeap, descriptor, descriptorCount);
	}
	else
	{
		delete descriptorHeap;
	}
}

void Device::PollInfoQueue()
{
#ifdef _DEBUG
	ComPtr<ID3D12InfoQueue> infoQueue;
	HRESULT hr = handle.As(&infoQueue);
	if (SUCCEEDED(hr) && infoQueue)
	{
		uint64_t num = infoQueue->GetNumStoredMessages();
		for (uint64_t i = 0; i < num; i++)
		{
			SIZE_T length = 0;
			hr = infoQueue->GetMessageW(i, nullptr, &length);
			if (SUCCEEDED(hr))
			{
				D3D12_MESSAGE *message = (D3D12_MESSAGE *)malloc(length);
				hr = infoQueue->GetMessageW(i, message, &length);
				if (SUCCEEDED(hr))
				{
					MessageCallbackFunc(message->Category, message->Severity, message->ID, message->pDescription, this);
				}
				free(message);
			}
		}
		infoQueue->ClearStoredMessages();
	}
#endif
}

}
}
