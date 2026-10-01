#pragma once

#include "Common.h"
#include "Semaphore.h"
#include "Handle.h"
#include "Algorithm/LightArray.h"
#include "Graphics/CommandBuffer.h"
#include "Graphics/Queue.h"
#include "Graphics/GPUEvent.h"
#include "Graphics/Swapchain.h"

#include <mutex>

namespace Immortal
{
namespace Vulkan
{

class Device;
class DeviceQueue : public Handle<VkQueue>
{
public:
	VKCPP_SWAPPABLE(DeviceQueue)

public:
    VkResult Submit(uint32_t submitCount, VkSubmitInfo const *pSubmits, VkFence fence)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        return vkQueueSubmit(handle, submitCount, pSubmits, fence);
    }

    VkResult WaitIdle()
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        return vkQueueWaitIdle(handle);
    }

    VkResult BindSparse(uint32_t bindInfoCount, VkBindSparseInfo const *pBindInfo, VkFence fence)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        return vkQueueBindSparse(handle, bindInfoCount, pBindInfo, fence);
    }

    VkResult PresentKHR(VkPresentInfoKHR const *pPresentInfo)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        return vkQueuePresentKHR(handle, pPresentInfo);
    }

    void BeginDebugUtilsLabelEXT(VkDebugUtilsLabelEXT const *pLabelInfo)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        vkQueueBeginDebugUtilsLabelEXT(handle, pLabelInfo);
    }

    void EndDebugUtilsLabelEXT()
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        vkQueueEndDebugUtilsLabelEXT(handle);
    }

    void InsertDebugUtilsLabelEXT(VkDebugUtilsLabelEXT const *pLabelInfo)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        vkQueueInsertDebugUtilsLabelEXT(handle, pLabelInfo);
    }

    void GetCheckpointDataNV(uint32_t *pCheckpointDataCount, VkCheckpointDataNV *pCheckpointData)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        vkGetQueueCheckpointDataNV(handle, pCheckpointDataCount, pCheckpointData);
    }

    VkResult SetPerformanceConfigurationINTEL(VkPerformanceConfigurationINTEL configuration)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        return vkQueueSetPerformanceConfigurationINTEL(handle, configuration);
    }

    VkResult Submit2(uint32_t submitCount, VkSubmitInfo2 const *pSubmits, VkFence fence)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        return vkQueueSubmit2(handle, submitCount, pSubmits, fence);
    }

    void GetCheckpointData2NV(uint32_t *pCheckpointDataCount, VkCheckpointData2NV *pCheckpointData)
    {
        std::lock_guard<std::recursive_mutex> lock{ mutex };
        vkGetQueueCheckpointData2NV(handle, pCheckpointDataCount, pCheckpointData);
    }

public:
	DeviceQueue(Device *device = nullptr);

    DeviceQueue(Device *device, uint32_t familyIndex, VkQueueFamilyProperties properties, VkBool32 canPresent, uint32_t index);

    virtual ~DeviceQueue();

public:
    VkResult Submit(const VkSubmitInfo &submitInfo, VkFence fence)
    {
        return Submit(1, &submitInfo, fence);
    }

    VkQueueFamilyProperties &Properties()
    {
        return properties;
    }

    VkBool32 &IsPresentSupported()
    {
        return presented;
    }

    VkResult Present(const VkPresentInfoKHR *pPresentInfo)
    {
        if (!presented)
        {
            return VK_ERROR_INCOMPATIBLE_DISPLAY_KHR;
        }

        return PresentKHR(pPresentInfo);
    }

    uint32_t GetFamilyIndex() const
    {
		return familyIndex;
    }

    Device *GetDevice() const
    {
		return device;
    }

    void Occupy()
    {
		used = true;
    }

    void DeOccupy()
    {
		used = false;
    }

    const std::atomic<bool> &IsOccupied() const
    {
		return used;
    }

    void Swap(DeviceQueue &other)
    {
		Handle::Swap(other);
		std::swap(device,      other.device     );
		std::swap(familyIndex, other.familyIndex);
		std::swap(index,       other.index      );
		std::swap(presented,   other.presented  );
        std::swap(properties,  other.properties );
    }

protected:
    Device *device;

    uint32_t familyIndex;

    uint32_t index;

    VkBool32 presented;

    VkQueueFamilyProperties properties{};

    std::atomic<bool> used;

    // Queue wrappers may share the same VkQueue when no free queue exists.
    // Keep synchronization with the native queue, not with an individual
    // wrapper, so submissions from different threads are serialized too.
    mutable std::recursive_mutex mutex;
};

class IMMORTAL_API Queue : public SuperQueue
{
public:
    using Super = SuperQueue;
	VKCPP_SWAPPABLE(Queue)

public:
	Queue(DeviceQueue *queue = nullptr);

    virtual ~Queue() override;

	virtual void WaitIdle(uint32_t timeout) override;

	virtual void Wait(SuperGPUEvent *pEvent) override;

	virtual void Signal(SuperGPUEvent *pEvent) override;

	virtual void Submit(SuperCommandBuffer **ppCommandBuffer, size_t count, SuperGPUEvent **ppSignalEvents, uint32_t eventCount, SuperSwapchain *swapchain) override;

	virtual void Present(SuperSwapchain *swapchain, SuperGPUEvent **ppSignalEvent, uint32_t eventCount) override;

public:
	uint32_t GetFamilyIndex() const
	{
		return queue->GetFamilyIndex();
	}

	void Swap(Queue &other)
    {
		std::swap(queue,                  other.queue                 );
		std::swap(waitSemaphores,         other.waitSemaphores        );
		std::swap(waitPipelineStageFlags, other.waitPipelineStageFlags);
    }

protected:
	DeviceQueue *queue;

    LightArray<VkSemaphore> waitSemaphores;

    LightArray<VkPipelineStageFlags> waitPipelineStageFlags;

    std::recursive_mutex mutex;
};

}
}
