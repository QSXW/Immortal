#pragma once

#include "Common.h"
#include "DescriptorHeapExtension.h"

#include <array>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Immortal
{
namespace Vulkan
{

class Device;
class DescriptorHeapPage;

struct DescriptorHeapFunctions
{
    PFN_vkWriteResourceDescriptorsEXT writeResources{};
    PFN_vkWriteSamplerDescriptorsEXT writeSamplers{};
    PFN_vkCmdBindResourceHeapEXT bindResources{};
    PFN_vkCmdBindSamplerHeapEXT bindSamplers{};
    PFN_vkCmdPushDataEXT pushData{};

    bool Load(VkDevice device);
};

// Shared with recorded command buffers; the block is reusable only after the
// descriptor set and every command buffer referring to it have released it.
struct DescriptorHeapAllocation
{
    DescriptorHeapAllocation() = default;
    DescriptorHeapAllocation(const DescriptorHeapAllocation &) = delete;
    DescriptorHeapAllocation &operator=(const DescriptorHeapAllocation &) = delete;

    std::shared_ptr<DescriptorHeapPage> page;
    uint32_t block{};
    uint32_t offset{};
    uint32_t count{};
    uint32_t stride{};

    ~DescriptorHeapAllocation();

    const VkBindHeapInfoEXT &GetBindInfo() const;
    VkHostAddressRangeEXT GetDescriptor(uint32_t index) const;
    void CopyFrom(const DescriptorHeapAllocation &other);
    void Flush() const;
};

using DescriptorHeapAllocationRef = std::shared_ptr<DescriptorHeapAllocation>;

// Like D3D12's shader-visible pools, each size class owns pages of equally
// sized descriptor blocks, with up to 64 blocks tracked by a free-bit mask.
class DescriptorHeapPool
{
public:
    DescriptorHeapPool(Device *device, bool sampler);

    DescriptorHeapAllocationRef Allocate(uint32_t count);

    uint32_t GetStride() const { return stride; }

private:
    Device *device;
    bool sampler;
    uint32_t stride;
    std::mutex mutex;
    std::unordered_map<uint32_t, std::vector<std::shared_ptr<DescriptorHeapPage>>> pages;
};

}
}
