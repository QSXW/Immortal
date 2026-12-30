#include "Device.h"

#include "Common.h"
#include "PhysicalDevice.h"
#include "DescriptorPool.h"
#include "Shared/Async.h"

#include "Buffer.h"
#include "QueryPool.h"
#include "BufferView.h"
#include "DescriptorSet.h"
#include "GPUEvent.h"
#include "Pipeline.h"
#include "Texture.h"
#include "TextureView.h"
#include "Surface.h"
#include "Swapchain.h"
#include "Sampler.h"

#include "Shared/Async.h"

namespace Immortal
{
namespace Vulkan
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
    handle{},
    physicalDevice{},
    allocationCallbacks{},
    memoryAllocator{}
{

}

Device::Device(PhysicalDevice *physicalDevice, std::unordered_map<const char*, bool> requestedExtensions) :
    physicalDevice{ physicalDevice }
{
    VmaVulkanFunctions     vmaVulkanFunc{};
    VmaAllocatorCreateInfo allocatorInfo{};

    uint32_t propsCount = uint32_t(physicalDevice->QueueFamilyProperties.size());
    std::vector<VkDeviceQueueCreateInfo> queueCreateInfos(propsCount, { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO });
    std::vector<std::vector<float>>      queueProps(propsCount);

    for (uint32_t index = 0; index < propsCount; index++)
    {
        const VkQueueFamilyProperties &prop = physicalDevice->QueueFamilyProperties[index];
        queueProps[index].resize(prop.queueCount, 0.5f);
        if (physicalDevice->HighPriorityGraphicsQueue && GetQueueFailyIndex(VK_QUEUE_GRAPHICS_BIT) == index)
        {
            queueProps[index][0] = 1.0f;
        }
        queueCreateInfos[index].pNext            = nullptr;
        queueCreateInfos[index].queueFamilyIndex = index;
        queueCreateInfos[index].queueCount       = prop.queueCount;
        queueCreateInfos[index].pQueuePriorities = queueProps[index].data();
    }
    std::vector<VkExtensionProperties> availableExtensions;
    Check(physicalDevice->EnumerateDeviceExtensionProperties(availableExtensions));

    for (auto &extension : availableExtensions)
    {
        deviceExtensions.insert(extension.extensionName);
    }

#if _DEBUG
    if (!deviceExtensions.empty())
    {
        LOG::DEBUG("Device supports the following extensions: ");
        for (auto &extension : availableExtensions)
        {
            LOG::DEBUG("  \t{}", extension.extensionName);
        }
    }
#endif

    if (IsExtensionSupported("VK_KHR_get_memory_requirements2") && IsExtensionSupported("VK_KHR_dedicated_allocation"))
    {
        enabledExtensions.emplace_back("VK_KHR_get_memory_requirements2");
        enabledExtensions.emplace_back("VK_KHR_dedicated_allocation");

        allocatorInfo.flags |= VMA_ALLOCATOR_CREATE_KHR_DEDICATED_ALLOCATION_BIT;
        vmaVulkanFunc.vkGetBufferMemoryRequirements2KHR = vkGetBufferMemoryRequirements2KHR;
        vmaVulkanFunc.vkGetImageMemoryRequirements2KHR = vkGetImageMemoryRequirements2KHR;

        LOG::DEBUG("Dedicated Allocation enabled");
    }

    for (auto &extension : requestedExtensions)
    {
        auto &extensionName = extension.first;
        bool isOptional = extension.second;
        if (IsExtensionSupported(extensionName))
        {
            enabledExtensions.emplace_back(extensionName);
            LOG::DEBUG("Enabled Device Extension: {}", extensionName);
        }
        else
        {
            if (isOptional)
            {
                LOG::WARN("Some features may be disabled for optional device extension not available. - `{}`", extensionName);
            }
            else
            {
                LOG::ERR("Stop running for required device extension not available - `{}`", extensionName);
                Check(VK_ERROR_EXTENSION_NOT_PRESENT);
            }
        }
    }

    if (IsEnabled("VK_KHR_performance_query") && IsEnabled("VK_EXT_host_query_reset"))
    {
        physicalDevice->RequestExtensionFeatures<VkPhysicalDevicePerformanceQueryFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PERFORMANCE_QUERY_FEATURES_KHR);
        physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceHostQueryResetFeatures>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES);
        LOG::DEBUG("Performance query enabled");
    }
    if (IsEnabled(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME))
    {
        physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceTimelineSemaphoreFeatures>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES_KHR);
    }
    if (IsEnabled(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME))
    {
        auto features = physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceBufferDeviceAddressFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES_KHR);
        bufferDeviceAddressEnabled = features->bufferDeviceAddress == VK_TRUE;
    }
    if (IsEnabled(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME))
    {
        physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceAccelerationStructureFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR);
    }
    if (IsEnabled(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME))
    {
        physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceRayQueryFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR);
	}
	if (IsEnabled(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME))
    {
		physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceDynamicRenderingFeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR);
	}
    if (IsEnabled(VK_EXT_SHADER_MODULE_IDENTIFIER_EXTENSION_NAME))
    {
		physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceShaderModuleIdentifierFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_MODULE_IDENTIFIER_FEATURES_EXT);
		physicalDevice->RequestExtensionFeatures<VkPhysicalDevicePipelineCreationCacheControlFeatures>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES);
    }
    if (IsEnabled(VK_EXT_MESH_SHADER_EXTENSION_NAME))
    {
		auto extension = physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceMeshShaderFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT);
		extension->meshShader = VK_TRUE;
		extension->taskShader = VK_TRUE;
		extension->multiviewMeshShader = VK_FALSE;
		extension->primitiveFragmentShadingRateMeshShader = VK_FALSE;
    }

    // Both offline and runtime DXC SPIR-V use scalar buffer layouts.
    physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceScalarBlockLayoutFeatures>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES);

    RequestDescriptorHeapFeatures();

    VkDeviceCreateInfo createInfo{};
    createInfo.sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.pNext                   = physicalDevice->LastRequestedExtensionFeature;
    createInfo.queueCreateInfoCount    = uint32_t(queueCreateInfos.size());
    createInfo.pQueueCreateInfos       = queueCreateInfos.data();
    createInfo.enabledExtensionCount   = uint32_t(enabledExtensions.size());
    createInfo.ppEnabledExtensionNames = enabledExtensions.data();
    createInfo.pEnabledFeatures        = &physicalDevice->RequestedFeatures;

    Check(physicalDevice->CreateDevice(&createInfo, &handle));

    if (descriptorHeapEnabled && !descriptorHeapFunctions.Load(handle))
    {
        descriptorHeapEnabled = false;
        LOG::WARN("Vulkan descriptor heap entry points unavailable; using descriptor sets");
    }

    queues.resize(propsCount);
    for (uint32_t queueFamilyIndex = 0U; queueFamilyIndex < propsCount; queueFamilyIndex++)
    {
        const auto &queueFamilyProps = physicalDevice->QueueFamilyProperties[queueFamilyIndex];
        VkBool32 presentSupported = VK_NULL_HANDLE ? physicalDevice->IsPresentSupported(VK_NULL_HANDLE, queueFamilyIndex) : false;

        uint32_t queueCount = queueFamilyProps.queueCount;
		queues[queueFamilyIndex].reserve(queueCount);
		for (uint32_t queueIndex = 0; queueIndex < queueCount; queueIndex++)
        {
            queues[queueFamilyIndex].emplace_back(this, queueFamilyIndex, queueFamilyProps, presentSupported, queueIndex);
        }
    }

    vmaVulkanFunc.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    vmaVulkanFunc.vkGetDeviceProcAddr   = vkGetDeviceProcAddr;

    allocatorInfo.device               = handle;
    allocatorInfo.instance             = *physicalDevice->Get<Instance>();
    allocatorInfo.physicalDevice       = *physicalDevice;
    allocatorInfo.pVulkanFunctions     = &vmaVulkanFunc;
    allocatorInfo.pAllocationCallbacks = VK_NULL_HANDLE;

    if (bufferDeviceAddressEnabled)
    {
        allocatorInfo.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    }

    Check(vmaCreateAllocator(&allocatorInfo, &memoryAllocator));

    if (descriptorHeapEnabled)
    {
        descriptorHeapPools[0] = std::make_unique<DescriptorHeapPool>(this, false);
        descriptorHeapPools[1] = std::make_unique<DescriptorHeapPool>(this, true);
        LOG::INFO("Vulkan resource binding: VK_EXT_descriptor_heap");
    }
    else
    {
        LOG::INFO("Vulkan resource binding: descriptor sets");
    }

    semaphorePool = new SemaphorePool(this);

    descriptorPool = new DescriptorPool{ this, Limit::PoolSize };

    EnableGlobal();
}

uint32_t Device::GetQueueFailyIndex(VkQueueFlagBits requestFlags)
{
    const auto &queueFamilyProperties = physicalDevice->QueueFamilyProperties;

    VkQueueFlags mask = 0;

    if (requestFlags & VK_QUEUE_COMPUTE_BIT)
    {
        mask |= VK_QUEUE_GRAPHICS_BIT;
    }

    if (requestFlags & VK_QUEUE_TRANSFER_BIT)
    {
        mask |= VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    }

    for (size_t i = 0; i < queueFamilyProperties.size(); i++)
    {
        VkQueueFlags queueFlags = queueFamilyProperties[i].queueFlags;
        if (queueFlags & requestFlags && !(queueFlags & mask))
        {
            return uint32_t(i);
            break;
        }
    }

    return 0;
}

Device::~Device()
{
    Wait();

    commandPools.clear();
    descriptorPool->Destroy();
    semaphorePool.Reset();

    for (auto &queue : destroyCoroutine.queues)
    {
        while (!queue.empty())
        {
            std::function<void()> func = queue.front();
            queue.pop();
            func();
        }
    }

    descriptorPool.Reset();

    for (auto &pool : descriptorHeapPools)
    {
        pool.reset();
    }

    if (memoryAllocator != VK_NULL_HANDLE)
    {
        VmaTotalStatistics stats;
        vmaCalculateStatistics(memoryAllocator, &stats);
        LOG::INFO("Total device memory leaked: {} Bytes({} MB).",
            stats.total.statistics.allocationBytes,
            stats.total.statistics.allocationBytes / (1024.0f * 1024.0f)
        );
        vmaDestroyAllocator(memoryAllocator);
    }

    if (handle)
    {
        DestroyDevice(nullptr);
    }
}

Anonymous Device::GetBackendHandle() const
{
	return (void *)handle;
}

BackendAPI Device::GetBackendAPI()
{
	return BackendAPI::Vulkan;
}

SuperQueue *Device::CreateQueue(QueueType type, QueuePriority priority)
{
	VkQueueFlags flags = VkQueueFlags(type);

	for (uint32_t familyIndex = 0; familyIndex < queues.size(); familyIndex++)
	{
        for (auto &queue : queues[familyIndex])
        {
			VkQueueFlags queueFlags = queue.Properties().queueFlags;
			uint32_t queueCount     = queue.Properties().queueCount;
			if (((queueFlags & flags) == flags) && !queue.IsOccupied())
			{
				queue.Occupy();
				return new Queue{ &queue };
			}
        }
	}

    queues[0][0].Occupy();
    return new Queue{ &queues[0][0] };
}

SuperCommandBuffer *Device::CreateCommandBuffer(QueueType type)
{
	CommandPool *commandPool = nullptr;

    {
		auto threadId = Thread::Id();
		std::unique_lock lock{mutex};
		auto it = commandPools.find(threadId);
		if (it == commandPools.end())
		{
			commandPool = new CommandPool{ this, threadId };
			commandPools[threadId] = commandPool;
		}
        else
        {
			commandPool = it->second;
        }
    }

    return new CommandBuffer{ commandPool };
}

SuperQueryPool *Device::CreateQueryPool(QueryType type, uint32_t count)
{
    if (type != QueryType::Timestamp || count == 0)
    {
        return nullptr;
    }
    return new QueryPool{ this, type, count };
}

SuperSwapchain *Device::CreateSwapchain(SuperQueue *_queue, Window *window, Format format, uint32_t bufferCount, SwapchainMode mode, SwapchainHDRMode /*hdrMode*/)
{
    VkExtent2D extent = {
        .width  = window->GetWidth(),
        .height = window->GetHeight()
    };

    Surface surface{};
    Instance *instance = physicalDevice->Get<Instance>();
    Check(instance->CreateSurface(window, &surface, nullptr));

    Queue *queue = InterpretAs<Queue>(_queue);
    if (!physicalDevice->IsPresentSupported(surface, queue->GetFamilyIndex()))
    {
		LOG::ERR("Physical Device doesn't support WSI!");
    }

    return new Swapchain{ this, std::move(surface), format, extent, bufferCount, mode };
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
    return new Shader{ this, name, stage, source, entryPoint };
}

SuperShader *Device::CreateShader(ShaderStage stage, ShaderBinaryType type, const uint8_t *binary, uint32_t size)
{
    if (type != ShaderBinaryType::SPIRV)
    {
        LOG::ERR("Vulkan only supports SPIR-V shader binaries");
        return nullptr;
    }

    return new Shader{ this, stage, binary, size };
}

SuperGraphicsPipeline *Device::CreateGraphicsPipeline()
{
    return new GraphicsPipeline{ this };
}

SuperComputePipeline *Device::CreateComputePipeline(SuperShader *shader)
{
	return new ComputePipeline{ this, InterpretAs<Shader>(shader) };
}

SuperTexture *Device::CreateTexture(Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type)
{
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
    return new GPUEvent{ this };
}

SuperRenderTarget *Device::CreateRenderTarget(uint32_t width, uint32_t height, const Format *pColorAttachmentFormats, uint32_t colorAttachmentCount, Format depthAttachmentFormat, const ClearValue *pClearValues, uint32_t sampleCount)
{
	return new RenderTarget{ this, width, height, pColorAttachmentFormats, colorAttachmentCount, depthAttachmentFormat };
}

uint32_t Device::GetMemoryType(uint32_t bits, VkMemoryPropertyFlags properties, VkBool32 *memoryTypeFound)
{
    for (uint32_t i = 0; i < physicalDevice->MemoryProperties.memoryTypeCount; i++)
    {
        if (bits & 1)
        {
            if ((physicalDevice->MemoryProperties.memoryTypes[i].propertyFlags & properties) == properties)
            {
                if (memoryTypeFound)
                {
                    *memoryTypeFound = true;
                }
                return i;
            }
        }
        bits >>= 1;
    }

    if (memoryTypeFound)
    {
        *memoryTypeFound = false;
        return 0;
    }
    else
    {
        SLASSERT(false && "Could not find a matching memory type");
        return -1;
    }
}

void Device::DestroyObjects()
{
    auto &queue = destroyCoroutine.queues[destroyCoroutine.freeing];
    auto &mutex = destroyCoroutine.mutex;

    SLROTATE(destroyCoroutine.working, destroyCoroutine.queues.size());
    SLROTATE(destroyCoroutine.freeing, destroyCoroutine.queues.size());

    while (!queue.empty())
    {
        std::function<void()> func;
        func = queue.front();
        queue.pop();
        func();
    }
}

void Device::SetName(VkObjectType objectType, uint64_t handle, const char *name)
{
	VkDebugUtilsObjectNameInfoEXT nameInfo{
	    .sType        = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
	    .pNext        = nullptr,
	    .objectType   = objectType,
	    .objectHandle = handle,
        .pObjectName  = name
    };

    Check(SetDebugUtilsObjectNameEXT(&nameInfo));
}

VkResult Device::AllocateDescriptorSet(const VkDescriptorSetLayout *pDescriptorSetLayout, VkDescriptorSet *pDescriptorSets)
{
    return descriptorPool->Allocate(pDescriptorSetLayout, pDescriptorSets);
}

void Device::FreeDescriptorSet(VkDescriptorSetLayout layout, const VkDescriptorSet *pDescriptorSets, uint32_t size)
{
    descriptorPool->Free(layout, pDescriptorSets, size);
}

void Device::RequestDescriptorHeapFeatures()
{
    const bool extendedFlags = IsExtensionSupported("VK_KHR_extended_flags");
    const bool maintenance5 = IsExtensionSupported(VK_KHR_MAINTENANCE_5_EXTENSION_NAME);
    if (!IsExtensionSupported(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME) || (!extendedFlags && !maintenance5))
    {
        return;
    }

    VkPhysicalDeviceMaintenance5FeaturesKHR maintenanceFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR };
    VkPhysicalDeviceBufferDeviceAddressFeatures addressFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
    VkPhysicalDeviceDescriptorHeapFeaturesEXT heapFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT };
    heapFeatures.pNext = &addressFeatures;
    addressFeatures.pNext = !extendedFlags ? &maintenanceFeatures : nullptr;
    VkPhysicalDeviceFeatures2 features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    features.pNext = &heapFeatures;
    physicalDevice->GetFeatures2(&features);
    if (!heapFeatures.descriptorHeap || !addressFeatures.bufferDeviceAddress || (!extendedFlags && !maintenanceFeatures.maintenance5))
    {
        return;
    }

    VkPhysicalDeviceProperties2 properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    properties.pNext = &descriptorHeapProperties;
    physicalDevice->GetProperties2(&properties);
    if (descriptorHeapProperties.maxPushDataSize < 2 * sizeof(uint32_t))
    {
        return;
    }

    auto enableExtension = [this](const char *name) {
        if (!IsEnabled(name))
        {
            enabledExtensions.push_back(name);
        }
    };
    enableExtension(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
    if (extendedFlags)
    {
        enableExtension("VK_KHR_extended_flags");
    }
    else
    {
        enableExtension(VK_KHR_MAINTENANCE_5_EXTENSION_NAME);
        physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceMaintenance5FeaturesKHR>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR)->maintenance5 = VK_TRUE;
    }
    if (IsExtensionSupported(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME))
    {
        enableExtension(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME);
    }
    physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceBufferDeviceAddressFeatures>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES)->bufferDeviceAddress = VK_TRUE;
    auto requested = physicalDevice->RequestExtensionFeatures<VkPhysicalDeviceDescriptorHeapFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT);
    requested->descriptorHeap = VK_TRUE;
    requested->descriptorHeapCaptureReplay = VK_FALSE;
    bufferDeviceAddressEnabled = true;
    descriptorHeapEnabled = true;
    // Legacy set/binding mappings do not require enabling shaderUntypedPointers.
}

}
}
