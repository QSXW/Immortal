#include "DescriptorHeap.h"
#include "Device.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace Immortal
{
namespace Vulkan
{

namespace
{
VkDeviceSize AlignHeapSize(VkDeviceSize size, VkDeviceSize alignment)
{
    return (size + alignment - 1) / alignment * alignment;
}

void CheckHeapResult(VkResult result)
{
    if (result != VK_SUCCESS)
    {
        LOG::ERR("Vulkan descriptor heap operation failed: {}", Stringify(result));
        throw std::runtime_error("Vulkan descriptor heap operation failed");
    }
}
}

bool DescriptorHeapFunctions::Load(VkDevice device)
{
    writeResources = reinterpret_cast<PFN_vkWriteResourceDescriptorsEXT>(vkGetDeviceProcAddr(device, "vkWriteResourceDescriptorsEXT"));
    writeSamplers = reinterpret_cast<PFN_vkWriteSamplerDescriptorsEXT>(vkGetDeviceProcAddr(device, "vkWriteSamplerDescriptorsEXT"));
    bindResources = reinterpret_cast<PFN_vkCmdBindResourceHeapEXT>(vkGetDeviceProcAddr(device, "vkCmdBindResourceHeapEXT"));
    bindSamplers = reinterpret_cast<PFN_vkCmdBindSamplerHeapEXT>(vkGetDeviceProcAddr(device, "vkCmdBindSamplerHeapEXT"));
    pushData = reinterpret_cast<PFN_vkCmdPushDataEXT>(vkGetDeviceProcAddr(device, "vkCmdPushDataEXT"));
    return writeResources && writeSamplers && bindResources && bindSamplers && pushData;
}

class DescriptorHeapPage
{
public:
    DescriptorHeapPage(Device *device, bool sampler, uint32_t count, uint32_t stride) : device{ device }
    {
        const auto &properties = device->GetDescriptorHeapProperties();
        const VkDeviceSize heapAlignment = sampler ? properties.samplerHeapAlignment : properties.resourceHeapAlignment;
        const VkDeviceSize descriptorAlignment = sampler ? properties.samplerDescriptorAlignment :
            (std::max)(properties.imageDescriptorAlignment, properties.bufferDescriptorAlignment);
        // Keep separate allocations and the implementation reservation out of
        // each other's non-coherent cache atoms when flushing host writes.
        const VkDeviceSize blockAlignment = (std::max)(descriptorAlignment,
            device->Get<PhysicalDevice>().Properties.limits.nonCoherentAtomSize);
        const VkDeviceSize reservedSize = sampler ? properties.minSamplerHeapReservedRange : properties.minResourceHeapReservedRange;
        const VkDeviceSize firstDescriptor = AlignHeapSize(reservedSize, blockAlignment);
        blockSize = AlignHeapSize(VkDeviceSize(count) * stride, blockAlignment);
        const VkDeviceSize maxSize = (std::min)(sampler ? properties.maxSamplerHeapSize : properties.maxResourceHeapSize,
            VkDeviceSize((std::numeric_limits<uint32_t>::max)()));
        if (firstDescriptor >= maxSize || blockSize > maxSize - firstDescriptor)
        {
            throw std::runtime_error("Vulkan descriptor allocation exceeds the heap size limit");
        }
        const uint32_t blocks = uint32_t((std::min)({ VkDeviceSize(64),
            VkDeviceSize((std::max)(1u, 4096u / count)), (maxSize - firstDescriptor) / blockSize }));
        firstOffset = uint32_t(firstDescriptor);
        freeMask = blocks == 64 ? ~uint64_t(0) : (uint64_t(1) << blocks) - 1;

        VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bufferInfo.size = firstDescriptor + blockSize * blocks;
        bufferInfo.usage = VK_BUFFER_USAGE_DESCRIPTOR_HEAP_BIT_EXT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo allocationInfo{};
        allocationInfo.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
        allocationInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        allocationInfo.preferredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo mappedInfo{};
        CheckHeapResult(vmaCreateBufferWithAlignment(device->MemoryAllocator(), &bufferInfo, &allocationInfo,
            heapAlignment, &buffer, &memory, &mappedInfo));
        mapped = static_cast<uint8_t *>(mappedInfo.pMappedData);
        bindInfo.sType = VK_STRUCTURE_TYPE_BIND_HEAP_INFO_EXT;
        bindInfo.heapRange = { device->GetBufferAddress(buffer), bufferInfo.size };
        bindInfo.reservedRangeSize = reservedSize;
        if (!mapped || !bindInfo.heapRange.address || bindInfo.heapRange.address % heapAlignment)
        {
            device->Destroy(buffer, memory);
            throw std::runtime_error("Vulkan descriptor heap memory is not addressable or correctly aligned");
        }
    }

    ~DescriptorHeapPage()
    {
        device->Destroy(buffer, memory);
    }

    bool Allocate(DescriptorHeapAllocation &allocation)
    {
        std::lock_guard lock{ mutex };
        if (!freeMask)
        {
            return false;
        }
        allocation.block = uint32_t(std::countr_zero(freeMask));
        allocation.offset = uint32_t(firstOffset + allocation.block * blockSize);
        freeMask &= ~(uint64_t(1) << allocation.block);
        return true;
    }

    void Free(uint32_t block)
    {
        std::lock_guard lock{ mutex };
        freeMask |= uint64_t(1) << block;
    }

    Device *device;
    VkBuffer buffer{};
    VmaAllocation memory{};
    uint8_t *mapped{};
    VkBindHeapInfoEXT bindInfo{};
    VkDeviceSize blockSize{};
    uint32_t firstOffset{};
    uint64_t freeMask{};
    std::mutex mutex;
};

DescriptorHeapAllocation::~DescriptorHeapAllocation()
{
    if (page)
    {
        page->Free(block);
    }
}

const VkBindHeapInfoEXT &DescriptorHeapAllocation::GetBindInfo() const
{
    return page->bindInfo;
}

VkHostAddressRangeEXT DescriptorHeapAllocation::GetDescriptor(uint32_t index) const
{
    if (index >= count)
    {
        throw std::out_of_range("Vulkan descriptor heap slot is out of range");
    }
    return { page->mapped + offset + size_t(index) * stride, stride };
}

void DescriptorHeapAllocation::CopyFrom(const DescriptorHeapAllocation &other)
{
    if (count != other.count || stride != other.stride)
    {
        throw std::runtime_error("Cannot copy incompatible Vulkan descriptor allocations");
    }
    std::memcpy(GetDescriptor(0).address, other.GetDescriptor(0).address, size_t(count) * stride);
}

void DescriptorHeapAllocation::Flush() const
{
    CheckHeapResult(vmaFlushAllocation(page->device->MemoryAllocator(), page->memory, offset, VkDeviceSize(count) * stride));
}

DescriptorHeapPool::DescriptorHeapPool(Device *device, bool sampler) : device{ device }, sampler{ sampler }
{
    const auto &properties = device->GetDescriptorHeapProperties();
    const VkDeviceSize size = sampler ? properties.samplerDescriptorSize :
        (std::max)(properties.imageDescriptorSize, properties.bufferDescriptorSize);
    const VkDeviceSize alignment = sampler ? properties.samplerDescriptorAlignment :
        (std::max)(properties.imageDescriptorAlignment, properties.bufferDescriptorAlignment);
    const VkDeviceSize alignedSize = AlignHeapSize(size, alignment);
    if (!alignedSize || alignedSize > (std::numeric_limits<uint32_t>::max)())
    {
        throw std::runtime_error("Unsupported Vulkan descriptor size");
    }
    stride = uint32_t(alignedSize);
}

DescriptorHeapAllocationRef DescriptorHeapPool::Allocate(uint32_t count)
{
    // Even an empty table gets a heap binding, including the driver reservation.
    count = (std::max)(count, 1u);
    std::lock_guard lock{ mutex };
    auto allocation = std::make_shared<DescriptorHeapAllocation>();
    allocation->count = count;
    allocation->stride = stride;
    auto &sizeClass = pages[count];
    for (auto &page : sizeClass)
    {
        if (page->Allocate(*allocation))
        {
            allocation->page = page;
            std::memset(allocation->GetDescriptor(0).address, 0, size_t(count) * stride);
            return allocation;
        }
    }
    auto page = std::make_shared<DescriptorHeapPage>(device, sampler, count, stride);
    sizeClass.push_back(page);
    page->Allocate(*allocation);
    allocation->page = std::move(page);
    std::memset(allocation->GetDescriptor(0).address, 0, size_t(count) * stride);
    return allocation;
}

}
}
