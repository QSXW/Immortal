#include "Graphics.h"
#include "Render2D.h"
#include "Vision/Image.h"
#include "Framework/Timer.h"
#include "FileSystem/Stream.h"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>

#ifdef _WIN32
#include "Graphics/D3D12/Device.h"
#include "Graphics/D3D12/Texture.h"
#include "Vision/Video/FFHardwareContext.h"
#include <d3d12.h>
#endif

#include <filesystem>

namespace Immortal
{

URef<Graphics> Graphics::This;

static void DestroyObject(const DeferredObject &object)
{
    switch (object.Type)
    {
    case ObjectType::AccelerationStructure:
        delete static_cast<AccelerationStructure *>(object.Pointer);
        break;
    case ObjectType::RenderTarget:
        delete static_cast<RenderTarget *>(object.Pointer);
        break;
    case ObjectType::Texture:
        delete static_cast<Texture *>(object.Pointer);
        break;
    case ObjectType::TextureView:
        delete static_cast<TextureView *>(object.Pointer);
        break;
    case ObjectType::Buffer:
        delete static_cast<Buffer *>(object.Pointer);
        break;
    case ObjectType::BufferView:
        delete static_cast<BufferView *>(object.Pointer);
        break;
    case ObjectType::CommandBuffer:
        delete static_cast<CommandBuffer *>(object.Pointer);
        break;
    case ObjectType::DescriptorSet:
        delete static_cast<DescriptorSet *>(object.Pointer);
        break;
    case ObjectType::GPUEvent:
        delete static_cast<GPUEvent *>(object.Pointer);
        break;
    case ObjectType::Pipeline:
        delete static_cast<Pipeline *>(object.Pointer);
        break;
    case ObjectType::PipelineCache:
        delete static_cast<PipelineCache *>(object.Pointer);
        break;
    case ObjectType::Queue:
        delete static_cast<Queue *>(object.Pointer);
        break;
    case ObjectType::Sampler:
        delete static_cast<Sampler *>(object.Pointer);
        break;
    case ObjectType::Shader:
        delete static_cast<Shader *>(object.Pointer);
        break;
    case ObjectType::Swapchain:
        delete static_cast<Swapchain *>(object.Pointer);
        break;
    case ObjectType::Window:
        delete static_cast<Window *>(object.Pointer);
        break;
    case ObjectType::WindowCapture:
        delete static_cast<WindowCapture *>(object.Pointer);
        break;
    default:
        break;
    }
}

static void DestroyObjects(std::vector<DeferredObject> &objects)
{
    for (auto &object : objects)
    {
        DestroyObject(object);
    }
    objects.clear();
}

Graphics::Graphics(Instance *instance, Device *device) :
    instance{instance},
    device{device},
    thread{device},
    releaseThread{1}
{
    thread.SetDescription("Graphics::AsyncComputeThread");
    This = this;
    commandBuffer = device->CreateCommandBuffer(QueueType::Compute);
}

void Graphics::SetDevice(Instance *instance, Device *device)
{
    if (!This)
    {
        new Graphics{instance, device};
    }
}

Instance *Graphics::GetInstance()
{
    return This ? This->instance : nullptr;
}

Device *Graphics::GetDevice()
{
    // Hardware decoder probing may happen before the renderer has selected
    // its device.  Returning null lets FFHardwareContext defer its cached
    // adapter decision instead of dereferencing the uninitialized singleton.
    return This ? This->device : nullptr;
}

const FileSystem::Path &Graphics::GetShaderAssetPath(ShaderBinaryType type)
{
    static const FileSystem::Path kDxilAssetPath = "Assets/Shaders/dxil";
    static const FileSystem::Path kSpirvAssetPath = "Assets/Shaders/spirv";
    return type == ShaderBinaryType::SPIRV ? kSpirvAssetPath : kDxilAssetPath;
}

const FileSystem::Path &Graphics::GetShaderSourceAssetPath()
{
    static const FileSystem::Path &kShaderSourceAssetPath = "Assets/Shaders/hlsl";
    return kShaderSourceAssetPath;
}

void Graphics::ConstructGlobalVariables()
{
    constexpr uint32_t white = 0xffffffff;
    constexpr uint32_t black = 0xff000000;
    constexpr uint32_t transparency = 0x00000000;
    constexpr uint32_t normal = 0xffff7f7f;

    This->data.Textures.White = Graphics::CreateTexture(Format::RGBA8, 1, 1, 1, &white);
    This->data.Textures.Black = Graphics::CreateTexture(Format::RGBA8, 1, 1, 1, &black);
    This->data.Textures.Transparent = Graphics::CreateTexture(Format::RGBA8, 1, 1, 1, &transparency);
    This->data.Textures.Normal = Graphics::CreateTexture(Format::RGBA8, 1, 1, 1, &normal);
}

void Graphics::Release()
{
    This.Reset();
}

Graphics::~Graphics()
{
    shuttingDown.store(true, std::memory_order_release);

    data.Textures.White.Reset();
    data.Textures.Black.Reset();
    data.Textures.Transparent.Reset();
    data.Textures.Normal.Reset();

    thread.Execute<AsyncTask>(AsyncTaskType::Terminate);
    thread.Join();
    releaseThread.Join();

    for (auto &[index, objects] : expiredObjects)
    {
        DestroyObjects(objects);
    }
    expiredObjects.clear();

    expiredRenderTargets.clear();
	expiredTextures.clear();
	expiredBuffers.clear();
    stagingBuffers = {};
    device = nullptr;
}

Buffer *Graphics::CreateBuffer(BufferType type, size_t size, const void *data)
{
    auto device = This->device;
	Buffer *buffer = device->CreateBuffer(type, size);

    if (data)
    {
		buffer->Fill(data, size, 0);
    }

    return buffer;
}

Buffer *Graphics::CreateBuffer(BufferType type, size_t size, MemoryType memoryType, Format format)
{
	auto device = Graphics::GetDevice();
	Buffer *buffer = device->CreateBuffer(type, size, memoryType, format);

    return buffer;
}

Ref<Texture> Graphics::CreateTexture(const String &filepath, AsyncComputeThread *asyncComputeThread)
{
    Picture picture = Vision::Read(filepath);
    if (!picture)
    {
        return nullptr;
    }

    return CreateTexture(picture, asyncComputeThread);
}

Ref<Texture> Graphics::CreateTexture(const Picture &picture, AsyncComputeThread *asyncComputeThread)
{
	auto &format = picture.GetFormat();
	auto &width  = picture.GetWidth();
	auto &height = picture.GetHeight();
    if (!asyncComputeThread)
    {
		uint32_t mipLevels = Texture::CalculateMipmapLevels(width, height);
		return Graphics::GetDevice()->CreateTexture(format, width, height, mipLevels, 1, TextureType::TransferDestination | TextureType::Storage);
    }
	return CreateTexture(format, width, height, picture.GetStride(0), picture.GetData(), asyncComputeThread);
}

#ifdef _WIN32
Ref<Texture> Graphics::CreateTexture(const Picture &picture, size_t plane)
{
	if (!picture || picture.GetMemoryType() != Vision::PictureMemoryType::Device ||
		!picture[0] || plane > 3 ||
		!Graphics::GetDevice() || Graphics::GetDevice()->GetBackendAPI() != BackendAPI::D3D12)
	{
		return nullptr;
	}

	// FFHardwareContext has already created the plane Texture wrappers.  A
	// Picture copy only carries raw data[] entries, so taking a Ref here keeps
	// the same descriptor/resource alive and does not allocate another texture.
    if (reinterpret_cast<uintptr_t>(picture[Vision::FFHardwareContext::D3D12FrameInfo::kTextureFrameTagIndex]) ==
        Vision::FFHardwareContext::D3D12FrameInfo::kTextureFrameTag)
    {
        const uint32_t planeCount = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
            picture[Vision::FFHardwareContext::D3D12FrameInfo::kTextureFramePlaneCountIndex]));
        return plane < planeCount && plane < Vision::FFHardwareContext::D3D12FrameInfo::kMaxResources && picture[plane]
            ? Ref<Texture>{reinterpret_cast<Texture *>(picture[plane])}
            : nullptr;
    }

	const Format format = picture.GetFormat();
	const bool highBitDepth = format.IsType(Format::HightBitDepth);
	const bool supportedFormat = format == Format::NV12 || format == Format::P010 ||
		format == Format::P012 || format == Format::P016;
	if (!supportedFormat)
	{
		return nullptr;
	}

	ID3D12Resource *nativeResource = reinterpret_cast<ID3D12Resource *>(picture[0]);
	auto *graphicsDevice = dynamic_cast<D3D12::Device *>(Graphics::GetDevice());
	if (!nativeResource || !graphicsDevice)
	{
		return nullptr;
	}
	const D3D12_RESOURCE_DESC desc = nativeResource->GetDesc();
	const uint32_t arraySlice = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(picture[3]));
	if (arraySlice >= desc.DepthOrArraySize || desc.MipLevels != 1)
	{
		return nullptr;
	}

	const Format planeFormat = plane == 0
		? (highBitDepth ? Format::R16_UNORM : Format::R8_UNORM)
		: (highBitDepth ? Format::R16G16_UNORM : Format::R8G8_UNORM);
	const uint32_t planeWidth = plane == 0 ? picture.GetWidth() : (picture.GetWidth() + 1) / 2;
	const uint32_t planeHeight = plane == 0 ? picture.GetHeight() : (picture.GetHeight() + 1) / 2;
	Microsoft::WRL::ComPtr<ID3D12Resource> resource = nativeResource;
	return Ref<Texture>{new D3D12::Texture(
		graphicsDevice,
		resource,
		planeFormat,
		planeWidth,
		planeHeight,
		static_cast<uint32_t>(plane),
		arraySlice,
		picture.GetIObject())};
}
#endif

Ref<Texture> Graphics::CreateTexture(Format format, uint32_t width, uint32_t height, uint32_t stride, const void *data, AsyncComputeThread *asyncComputeThread, uint32_t mipLevels)
{
    if (format == Format::None)
	{
		LOG_ERROR("Invalid image format specified!");
		return nullptr;
    }

    if (!mipLevels)
    {
        mipLevels = Texture::CalculateMipmapLevels(width, height);
    }
    Ref<Texture> texture = This->device->CreateTexture(format, width, height, mipLevels, 1, TextureType::TransferDestination | TextureType::Storage);
	if (!texture)
	{
		LOG_ERROR("Failed to create {}x{} texture for image upload.", width, height);
		return nullptr;
	}

    if (!data)
    {
        return texture;
    }

    uint32_t uploadPitch = SLALIGN(stride, TextureAlignment);
    uint32_t uploadSize = height * uploadPitch;
    Ref<Buffer> buffer = GetCachedBuffer(BufferType::TransferSource, uploadSize, This->stagingBuffers);
    MemoryCopyImage(buffer, uploadPitch, (uint8_t *) data, stride, format, width, height);

    asyncComputeThread->Execute<RecordingTask>([=](CommandBuffer *commandBuffer) {
        commandBuffer->CopyBufferToImage(texture, 0, buffer, uploadPitch);
        if (mipLevels > 1)
        {
            commandBuffer->GenerateMipMaps(texture, Filter::Linear);
        }
    });

    asyncComputeThread->Execute<ExecutionCompletedTask>([buffer, texture]() {
		ReleaseCachedBuffer(BufferType::TransferSource, buffer);
    });

    return texture;
}

Ref<Buffer> Graphics::GetCachedBuffer(BufferType bufferType, size_t size, std::set<Ref<Buffer>, BufferCompare> &stagingBuffers)
{
    Ref<Buffer> buffer = {};
    if (size <= 1024 * 1024)
    {
        std::lock_guard lock{This->mutex};
        if (!stagingBuffers.empty())
        {
            auto it = stagingBuffers.begin();
            buffer = *it;
            stagingBuffers.erase(it);
        }
    }

    if (!buffer || buffer->GetSize() < size)
    {
		buffer = This->device->CreateBuffer(bufferType, size);
    }

    return buffer;
}

Ref<Buffer> Graphics::GetCachedBuffer(BufferType bufferType, size_t size)
{
	return This->GetCachedBuffer(bufferType, size, bufferType == BufferType::TransferSource ? This->stagingBuffers : This->readBackBuffers);
}

void Graphics::ReleaseCachedBuffer(BufferType bufferType, const Ref<Buffer> &buffer)
{
	if (buffer->GetSize() > 1024 * 1024)
    {
		return;
    }

	std::lock_guard lock{This->mutex};
	if (bufferType == BufferType::TransferSource)
	{
		if (This->stagingBuffers.size() >= 3)
		{
			This->stagingBuffers.erase(--This->stagingBuffers.end());
		}
		This->stagingBuffers.insert(buffer);
	}
	else
	{
		if (This->readBackBuffers.size() >= 3)
		{
			This->readBackBuffers.erase(--This->readBackBuffers.end());
		}
		This->readBackBuffers.insert(buffer);
	}
}

static const Format kFormatsNV12[] = {Format::R8_UNORM, Format::R8G8_UNORM};
static const Format kFormatsP016[] = {Format::R16_UNORM, Format::R16G16_UNORM};

Picture Graphics::Transfer(const Ref<Texture> &texture, AsyncComputeThread *asyncComputeThread)
{
    auto width  = texture->GetWidth();
    auto heigth = texture->GetHeight();
	auto format = texture->GetFormat();

    Picture picture = Picture{ width, heigth, format, true };
    
    SamplingFactor factors[4];
    GetSamplingFactor(format, factors);

    for (size_t i = 0; picture.GetData(i); i++)
    {
        Format subformat = format;
        if (format == Format::NV12)
        {
            subformat = kFormatsNV12[i];
        }
        else if (format == Format::P010 || format == Format::P012 || format == Format::P016)
        {
            subformat = kFormatsP016[i];
        }

        uint32_t stride = picture.GetStride(0);
        size_t size = stride * heigth;
        Ref<Buffer> buffer = GetCachedBuffer(BufferType::TransferDestination, size, This->readBackBuffers);
        asyncComputeThread->Execute<RecordingTask>([=](CommandBuffer *commandBuffer) {
            commandBuffer->CopyImageToBuffer(buffer, texture, i, stride);
        });

        asyncComputeThread->Execute<ExecutionCompletedTask>([i, stride, factors, subformat, picture, texture, size, buffer]() {
            uint8_t *mapped = nullptr;
            buffer->Map((void **)&mapped, size, 0);
            MemoryCopyImage(picture.GetData(i), picture.GetStride(i), mapped, stride, subformat, picture.GetWidth() >> factors[i].x, picture.GetHeight() >> factors[i].y);
            buffer->Unmap();
            ReleaseCachedBuffer(BufferType::TransferDestination, buffer);
        });
    }

    return picture;
}

void Graphics::Transfer(Picture &picture, const std::vector<Ref<Texture>> &textures, AsyncComputeThread *asyncComputeThread)
{
    struct TransferData
    {
		uint32_t width;
		uint32_t height;
		uint32_t stride;
		size_t   byteSize;
        Format   format;
		uint32_t subresource;
		uint32_t index;
    };

    TransferData data[4] = {};

	if (!picture || textures.empty() || !textures[0] || !asyncComputeThread)
	{
		return;
	}

    SamplingFactor factors[4];
	GetSamplingFactor(picture.GetFormat(), factors);

    bool isPlanar = false;

	size_t planeCount = textures.size();
	if (planeCount == 1)
    {
		auto &format = textures[0]->GetFormat();
		isPlanar = format == Format::NV12 || format == Format::P010 ||
                   format == Format::P012 || format == Format::P016;
		if (isPlanar)
		{
			planeCount = 2;
		}
    }
	if (planeCount > SL_ARRAY_LENGTH(data))
	{
		LOG::ERR("Unsupported texture plane count: {}", planeCount);
		return;
	}

	std::vector<Ref<Buffer>> bufs(planeCount);

	auto &texture = textures[0];
	for (size_t i = 0; i < planeCount; i++)
	{
		if ((!isPlanar && !textures[i]) || !picture.GetData(i))
		{
			LOG::ERR("Invalid texture readback plane {}", i);
			return;
		}

		auto &[width, height, stride, byteSize, format, subresource, index] = data[i];

		width  = texture->GetWidth();
		height = texture->GetHeight();
		if (!picture.GetFormat().IsType(Format::YUYV))
		{
			width  >>= factors[i].x;
			height >>= factors[i].y;
		}
            
        if (isPlanar)
		{
			format = texture->GetFormat();
			format = texture->GetFormat() == Format::NV12 ? kFormatsNV12[i] : kFormatsP016[i];
			subresource = i;
		}
		else
		{
			format = textures[i]->GetFormat();
			index = i;
		}
		stride = SLALIGN(width * format.GetTexelSize(), TextureAlignment);

		byteSize = size_t(stride) * height;
		bufs[i] = GetCachedBuffer(BufferType::TransferDestination, byteSize);
	}

	asyncComputeThread->Execute<RecordingTask>([=](CommandBuffer *commandBuffer) {
		for (size_t i = 0; i < planeCount; i++)
		{
			commandBuffer->CopyImageToBuffer(bufs[i], textures[data[i].index], data[i].subresource, data[i].stride);
        }
	});

   asyncComputeThread->Execute<ExecutionCompletedTask>([=]() {
		for (size_t i = 0; i < planeCount; i++)
		{
			auto &buf = bufs[i];
			uint8_t *mapped = nullptr;
			buf->Map((void **)&mapped, data[i].byteSize, 0);
			if (!mapped)
			{
				LOG::ERR("Failed to map texture readback plane {}", i);
				ReleaseCachedBuffer(BufferType::TransferDestination, buf);
				continue;
			}
			MemoryCopyImage(picture.GetData(i), picture.GetStride(i), mapped, data[i].stride, data[i].format, data[i].width, data[i].height);
			buf->Unmap();
			ReleaseCachedBuffer(BufferType::TransferDestination, buf);
		}
	});
}

Shader *Graphics::CreateShader(const std::string &name, ShaderStage stage, const String &path, const std::string &entryPoint)
{
    Stream stream = { path, Stream::Mode::Read };
    if (stream.Readable())
    {
        std::string source;
        stream.Read(source);
        return This->device->CreateShader(name, stage, source, entryPoint);
    }

    return {};
}

template <class T>
void ExpireResource(std::mutex &mutex, uint64_t index, std::unordered_map<uint64_t, std::vector<Ref<T>>> &expiredResources, const Ref<T> &resource, uint64_t offset)
{
	if (resource)
	{
		std::lock_guard lock{mutex};
		expiredResources[index + offset].emplace_back(resource);
	}
}

static bool CanDeferResourceRelease()
{
    return Graphics::This.Get() &&
           !Graphics::This->shuttingDown.load(std::memory_order_acquire);
}

void Graphics::ReleaseResource(const Ref<RenderTarget> &renderTarget, uint64_t offset)
{
    if (!CanDeferResourceRelease())
    {
        return;
    }
	ExpireResource(This->discardedMutex, This->index, This->expiredRenderTargets, renderTarget, offset);
}

void Graphics::ReleaseResource(const Ref<Texture> &texture, uint64_t offset)
{
    if (!CanDeferResourceRelease())
    {
        return;
    }
	ExpireResource(This->discardedMutex, This->index, This->expiredTextures, texture, offset);
}

void Graphics::ReleaseResource(const Ref<Buffer> &buffer, uint64_t offset)
{
    if (!CanDeferResourceRelease())
    {
        return;
    }
	ExpireResource(This->discardedMutex, This->index, This->expiredBuffers, buffer, offset);
}

void Graphics::ReleaseResource(const Ref<DescriptorSet> &descriptorSet, uint64_t offset)
{
    if (!CanDeferResourceRelease())
    {
        return;
    }
	ExpireResource(This->discardedMutex, This->index, This->expiredDescriptorSets, descriptorSet, offset);
}

void Graphics::ReleaseResource(const Ref<Pipeline> &pipeline, uint64_t offset)
{
    if (!CanDeferResourceRelease())
    {
        return;
    }
	ExpireResource(This->discardedMutex, This->index, This->expiredPipelines, pipeline, offset);
}

void Graphics::Release(void *pointer, ObjectType type, uint64_t offset)
{
    if (!pointer)
    {
        return;
    }

    if (!This || This->shuttingDown.load(std::memory_order_acquire))
    {
        DestroyObject({ pointer, type });
        return;
    }

    std::lock_guard lock{ This->discardedMutex };
    This->expiredObjects[This->index + offset].push_back({ pointer, type });
}

template <class T>
void ReleaseResources(ThreadPool &thread, std::unordered_map<uint64_t, std::vector<Ref<T>>> &expiredResources, uint64_t index)
{
	std::vector<Ref<T>> releasedResources;
	for (auto it = expiredResources.begin(); it != expiredResources.end();)
    {
		auto &[renderIndex, resources] = *it;
		if (index - renderIndex >= 3)
		{
			releasedResources.insert(
				releasedResources.end(),
				std::make_move_iterator(resources.begin()),
				std::make_move_iterator(resources.end()));
			it = expiredResources.erase(it);
		}
		else
		{
			++it;
		}
    }

	if (!releasedResources.empty())
	{
		// Keep the references alive until the serial release thread consumes this
		// batch.  Draining every eligible render-index bucket prevents a brief
		// GPU stall or graph reconfiguration from turning deferred destruction
		// into a permanently growing resource backlog.
		thread.Enqueue([resources = std::move(releasedResources)]() mutable {});
	}
}

template <class T>
void ReleaseResourcesOnCurrentThread(std::unordered_map<uint64_t, std::vector<Ref<T>>> &expiredResources, uint64_t index)
{
	std::vector<Ref<T>> releasedResources;
	for (auto it = expiredResources.begin(); it != expiredResources.end();)
    {
		auto &[renderIndex, resources] = *it;
		if (index - renderIndex >= 3)
		{
			releasedResources.insert(
			releasedResources.end(),
				std::make_move_iterator(resources.begin()),
				std::make_move_iterator(resources.end()));
			it = expiredResources.erase(it);
		}
		else
		{
			++it;
		}
    }

	// ImGui stores Texture* in ImTextureID, so texture destruction remains on
	// the render thread.  All eligible buckets are safe after three completed
	// render indices and can be released together.
	releasedResources.clear();
}

void ReleaseObjects(ThreadPool &thread, std::unordered_map<uint64_t, std::vector<DeferredObject>> &expiredObjects, uint64_t index)
{
	std::vector<DeferredObject> currentThreadObjects;
	std::vector<DeferredObject> threadedObjects;
	for (auto it = expiredObjects.begin(); it != expiredObjects.end();)
    {
		auto &[renderIndex, objects] = *it;
		if (index - renderIndex >= 3)
		{
			for (auto &object : objects)
			{
				if (object.Type == ObjectType::Texture ||
					object.Type == ObjectType::TextureView ||
					object.Type == ObjectType::BufferView)
				{
					currentThreadObjects.emplace_back(object);
				}
				else
				{
					threadedObjects.emplace_back(object);
				}
			}
			it = expiredObjects.erase(it);
		}
		else
		{
			++it;
		}
    }

	DestroyObjects(currentThreadObjects);
	if (!threadedObjects.empty())
	{
		thread.Enqueue([objects = std::move(threadedObjects)]() mutable {
			DestroyObjects(objects);
		});
	}
}

void Graphics::SetRenderIndex(GPUEvent *gpuEvent, uint64_t index)
{
	This->gpuEvent  = gpuEvent;
	This->syncValue = index;
    std::lock_guard lock{This->discardedMutex};

    // ImGui uses Texture* as ImTextureID, so the final texture unref must stay on the render thread.
    ReleaseResourcesOnCurrentThread(This->expiredTextures,             index);
	ReleaseResources(This->releaseThread, This->expiredBuffers,        index);
	ReleaseResources(This->releaseThread, This->expiredRenderTargets,  index);
	ReleaseResources(This->releaseThread, This->expiredDescriptorSets, index);
	ReleaseResources(This->releaseThread, This->expiredPipelines,      index);
	ReleaseObjects(This->releaseThread, This->expiredObjects,          index);

    This->index = index;
}

void Graphics::SetSyncEvent(Ref<Texture> &texture)
{
	texture->SetEvent(This->gpuEvent, This->syncValue);
}

Ref<Pipeline> Graphics::GetPipeline(const std::string &name)
{
    std::lock_guard lock{This->pipelineMutex};

    struct ShaderCreateInfo
    {
        ShaderStage stage;
        const char *entryPoint;
    };

    static const std::unordered_map<std::string, ShaderCreateInfo> pipelineShaders = {
        { "color_space_nv122rgba", { ShaderStage::Compute, "main" } },
        { "color_space_yuvp2rgba", { ShaderStage::Compute, "main" } },
        { "color_space_y2102rgba", { ShaderStage::Compute, "main" } },
	    { "equirect2cube",         { ShaderStage::Compute, "main" } },
	    { "ibl_irradiance",        { ShaderStage::Compute, "main" } },
	    { "ibl_prefilter",         { ShaderStage::Compute, "main" } },
	    { "brdf_lut",              { ShaderStage::Compute, "main" } },
    };

    auto it = This->pipelines.find(name);
    if (it != This->pipelines.end())
    {
        return it->second;
    }

    auto shaderIt = pipelineShaders.find(name);
    if (shaderIt != pipelineShaders.end())
    {
        auto &createInfo = shaderIt->second;
        URef<Shader> shader = Graphics::GetShaderByName(name, createInfo.stage, createInfo.entryPoint);
        if (shader)
        {
            Ref<Pipeline> pipeline = This->device->CreateComputePipeline(shader);
            This->pipelines[name]  = pipeline;
            return pipeline;
        }
    }

    return nullptr;
}

void Graphics::StorePipeline(const std::string &name, const Ref<Pipeline> &pipeline)
{
	std::lock_guard lock{This->pipelineMutex};
	This->pipelines[name] = pipeline;
}

void Graphics::MemoryCopyImage(uint8_t *dst, uint32_t dstStride, const uint8_t *src, uint32_t srcStride, Format format, uint32_t width, uint32_t height)
{
    auto texelSize = format.GetTexelSize();
    if (srcStride == dstStride)
    {
        memcpy(dst, src, srcStride * height);
    }
    else
    {
        for (uint32_t i = 0; i < height; i++)
        {
            memcpy(dst + i * dstStride, src + i * srcStride, width * texelSize);
        }
    }
}

void Graphics::MemoryCopyImage(Ref<Buffer> &buffer, uint32_t dstStride, const uint8_t *src, uint32_t srcStride, Format format, uint32_t width, uint32_t height)
{
	void *mapped = {};
	buffer->Map(&mapped, buffer->GetSize(), 0);
    if (mapped)
    {
		MemoryCopyImage((uint8_t *) mapped, dstStride, src, srcStride, format, width, height);
		buffer->Unmap();
		return;
    }

    LOG::ERR("Failed to copy image data to buffer");
}

std::string Graphics::ReadShaderSource(const String &filepath)
{
    Stream stream{ filepath, StreamMode::Read };
    if (!stream.Readable())
    {
        LOG::ERR("Failed to open shader source - `{}`", stream.GetFilePath());
        return {};
    }

    std::string source;
    stream.Read(source);
    
    return source;
}

static Shader *CreateShaderFromBinary(Device *device, const FileSystem::Path &path, ShaderStage stage, ShaderBinaryType type)
{
	std::ifstream stream{path, std::ios::binary | std::ios::ate};
	if (!stream)
	{
		return nullptr;
	}

	const std::streamoff size = stream.tellg();
	if (size <= 0 || size > (std::numeric_limits<uint32_t>::max)())
	{
		return nullptr;
	}
	std::vector<uint8_t> binary(static_cast<size_t>(size));
	stream.seekg(0);
	if (!stream.read(reinterpret_cast<char *>(binary.data()), static_cast<std::streamsize>(size)))
	{
		return nullptr;
	}
	return device->CreateShader(stage, type, binary.data(), static_cast<uint32_t>(binary.size()));
}

Shader *Graphics::CreateShaderFromDXIL(Device *device, const Path &path, ShaderStage stage)
{
	return CreateShaderFromBinary(device, path, stage, ShaderBinaryType::DXIL);
}

Shader *Graphics::CreateShaderFromSPIRV(Device *device, const Path &path, ShaderStage stage)
{
	return CreateShaderFromBinary(device, path, stage, ShaderBinaryType::SPIRV);
}

static FileSystem::Path ResolveShaderHlslPath(const std::string &name)
{
	const FileSystem::Path &assetRoot = Graphics::GetShaderSourceAssetPath();
	FileSystem::Path direct = assetRoot / (name + ".hlsl");
	if (std::filesystem::exists(direct))
	{
		return direct;
	}

	const auto pos = name.rfind('_');
	if (pos != std::string::npos && pos + 1 < name.size())
	{
		const std::string suffix = name.substr(pos + 1);
		if (suffix == "VS" || suffix == "PS" || suffix == "HS" || suffix == "DS" || suffix == "GS" || suffix == "MS")
		{
			FileSystem::Path stemPath = assetRoot / (name.substr(0, pos) + ".hlsl");
			if (std::filesystem::exists(stemPath))
			{
				return stemPath;
			}
		}
		/* e.g. meshlet_PSMainPhong -> meshlet.hlsl */
		FileSystem::Path stemPath2 = assetRoot / (name.substr(0, pos) + ".hlsl");
		if (std::filesystem::exists(stemPath2))
		{
			return stemPath2;
		}
	}

	return {};
}

Shader *Graphics::GetShaderByName(
    const std::string &name,
    ShaderStage stage,
    const std::string &entryPoint,
    const ShaderMacro *pMacro,
    uint32_t numMacro)
{
	auto *device = Graphics::GetDevice();
	const auto api = device->GetBackendAPI();
    // Offline SPIR-V has fixed storage-image formats. Flexible compute images
    // use the capability-selected source variant and Vulkan's versioned cache.
    const bool flexibleCompute = api == BackendAPI::Vulkan && stage == ShaderStage::Compute &&
        device->SupportsFlexibleStorageImageFormats();
	if (api == BackendAPI::D3D12 || (api == BackendAPI::Vulkan && !flexibleCompute))
	{
		const bool isVulkan = api == BackendAPI::Vulkan;
		const auto binaryType = isVulkan ? ShaderBinaryType::SPIRV : ShaderBinaryType::DXIL;
		const FileSystem::Path binaryPath = Graphics::GetShaderAssetPath(binaryType) / (name + (isVulkan ? ".spv" : ".dxil"));
		if (Shader *shader = CreateShaderFromBinary(device, binaryPath, stage, binaryType))
		{
			return shader;
		}
	}

	FileSystem::Path hlslPath = ResolveShaderHlslPath(name);
	if (hlslPath.empty())
	{
		LOG::ERR("GetShaderByName: no compatible shader binary or hlsl for `{}`", name.c_str());
		return nullptr;
	}

	std::string source = Graphics::ReadShaderSource(String{hlslPath});
	if (source.empty())
	{
		return nullptr;
	}

    return device->CreateShader(name, stage, source, entryPoint, pMacro, numMacro);
}

Shader *Graphics::CreateShaderByName(
    const std::string &name,
    const std::string &entryPoint,
    const ShaderMacro *pMacro,
    uint32_t numMacro)
{
	return Graphics::GetShaderByName(name, ShaderStage::Compute, entryPoint, pMacro, numMacro);
}

}
