#include "DescriptorPool.h"
#include "Device.h"

namespace Immortal
{
namespace Vulkan
{

DescriptorPool::DescriptorPool(Device *device, const DescriptorSetLayout &layout, uint32_t poolSize) :
    device{ device }
{

}

DescriptorPool::DescriptorPool(Device *device, const std::vector<VkDescriptorPoolSize> &poolSize) :
    device{ device },
    poolSize{ poolSize }
{
    handles.push_back(Create());
}

DescriptorPool::~DescriptorPool()
{
    Destroy();
}

void DescriptorPool::Destroy()
{
    for (auto &handle : handles)
    {
        device->DestroyAsync(handle);
    }
    handles.clear();

    cache.clear();
}

VkResult DescriptorPool::Allocate(const VkDescriptorSetLayout *pDescriptorSetLayout, VkDescriptorSet *pDescriptorSet, uint32_t count)
{
    std::lock_guard lock{ mutex };

    for (uint32_t i = 0; i < count; i++)
    {
        auto cacheIt = cache.find(pDescriptorSetLayout[i]);
        if (cacheIt != cache.end() && !cacheIt->second.empty())
        {
            pDescriptorSet[i] = cacheIt->second.front();
            cacheIt->second.pop();
            continue;
        }

        if (allocatedCount == MaxSetsPerPool)
        {
            handles.push_back(Create());
            allocatedCount = 0;
        }

        VkResult result = AllocateInternal(&pDescriptorSetLayout[i], &pDescriptorSet[i], 1);
        if (result != VK_SUCCESS)
        {
            return result;
        }
        allocatedCount++;
    }

    return VK_SUCCESS;
}

void DescriptorPool::Free(VkDescriptorSetLayout layout, const VkDescriptorSet *pDescriptorSet, uint32_t size)
{
    std::lock_guard lock{ mutex };
    auto &layoutCache = cache[layout];
    for (uint32_t i = 0; i < size; i++)
    {
        if (pDescriptorSet[i] != VK_NULL_HANDLE)
        {
            layoutCache.push(pDescriptorSet[i]);
        }
    }
}

void DescriptorPool::Reset()
{

}

VkDescriptorPool DescriptorPool::Create()
{
    VkDescriptorPool handle;

    VkDescriptorPoolCreateInfo createInfo = {
        .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .pNext         = nullptr,
        .flags         = 0,
	    .maxSets       = uint32_t(poolSize.size() * MaxSetsPerPool),
	    .poolSizeCount = uint32_t(poolSize.size()),
        .pPoolSizes    = poolSize.data(),
    };

    Check(vkCreateDescriptorPool(*device, &createInfo, nullptr, &handle));

    return handle;
}

VkResult DescriptorPool::AllocateInternal(const VkDescriptorSetLayout *pDescriptorSetLayout, VkDescriptorSet *pDescriptorSet, uint32_t count)
{
    VkDescriptorSetAllocateInfo createInfo = {
        .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .pNext              = nullptr,
        .descriptorPool     = handles.back(),
        .descriptorSetCount = count,
        .pSetLayouts        = pDescriptorSetLayout,
    };

    return vkAllocateDescriptorSets(*device, &createInfo, pDescriptorSet);
}

}
}
