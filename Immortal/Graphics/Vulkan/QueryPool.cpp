#include "QueryPool.h"

#include "Device.h"

namespace Immortal
{
namespace Vulkan
{

QueryPool::QueryPool(Device *device, Type type, uint32_t count) :
    SuperQueryPool{ type, count },
    Handle<VkQueryPool>{},
    device{ device }
{
    if (!device || type != Type::Timestamp || count == 0)
    {
        return;
    }

    const VkQueryPoolCreateInfo createInfo = {
        .sType              = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .pNext              = nullptr,
        .flags              = 0,
        .queryType          = VK_QUERY_TYPE_TIMESTAMP,
        .queryCount         = count,
        .pipelineStatistics = 0,
    };
    Check(device->CreateQueryPool(&createInfo, &handle));
}

QueryPool::~QueryPool()
{
    if (device && handle != VK_NULL_HANDLE)
    {
        const VkQueryPool queryPool = handle;
        Device *owner = device;
        owner->DestroyAsync([owner, queryPool]() {
            owner->DestroyQueryPool(queryPool, nullptr);
        });
        handle = VK_NULL_HANDLE;
    }
    device = nullptr;
}

void QueryPool::Swap(QueryPool &other)
{
    SuperQueryPool::Swap(other);
    Handle<VkQueryPool>::Swap(other);
    std::swap(device, other.device);
}

}
}
