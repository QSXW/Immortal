#pragma once

#include "Common.h"
#include "Core.h"
#include "Handle.h"
#include "Algorithm/LightArray.h"
#include "Graphics/DescriptorSet.h"
#include "Graphics/Buffer.h"
#include "Graphics/BufferView.h"
#include "Graphics/Texture.h"
#include "Graphics/TextureView.h"
#include "Graphics/Sampler.h"
#include "DescriptorHeap.h"

#include <vector>

namespace Immortal
{
namespace Vulkan
{

class Device;
class Buffer;
class Pipeline;
class Texture;
class Sampler;
class IMMORTAL_API DescriptorSet : public SuperDescriptorSet, public Handle<VkDescriptorSet>
{
public:
    using Super = SuperDescriptorSet;
	VKCPP_SWAPPABLE(DescriptorSet)

public:
	DescriptorSet(Device *device = nullptr, Pipeline *pipeline = nullptr);

    virtual ~DescriptorSet() override;

    virtual void Set(uint32_t slot, SuperBuffer *buffer) override;

    virtual void Set(uint32_t slot, SuperBufferView *view) override;

	virtual void Set(uint32_t slot, SuperTexture *texture) override;

	virtual void Set(uint32_t slot, SuperTextureView *view) override;

	void SetUavMip(uint32_t slot, SuperTexture *texture, uint32_t mipSlice) override;

	virtual void Set(uint32_t slot, SuperSampler *sampler) override;

    bool UsesDescriptorHeap() const { return bool(heapDescriptors[0]); }
    const std::array<DescriptorHeapAllocationRef, 2> &GetHeapAllocations() const { return heapDescriptors; }
    void BindDescriptorHeaps(VkCommandBuffer commandBuffer, uint32_t pushOffset) const;

    void Swap(DescriptorSet &other)
    {
        Handle::Swap(other);
        std::swap(device, other.device);
        std::swap(descriptorSetLayout, other.descriptorSetLayout);
        std::swap(descriptorTypes, other.descriptorTypes);
        std::swap(descriptorBindings, other.descriptorBindings);
        std::swap(writeDescriptorSets, other.writeDescriptorSets);
        std::swap(descriptorUpdateTemplate, other.descriptorUpdateTemplate);
        std::swap(heapDescriptors, other.heapDescriptors);
        std::swap(heapDescriptorIndices, other.heapDescriptorIndices);
    }

protected:
	bool ResolveDescriptorSlot(uint32_t slot, VkDescriptorType *type, uint32_t *binding, uint32_t *arrayElement) const;

    DescriptorHeapAllocation &GetWritableHeap(bool sampler);
    void WriteHeapResource(uint32_t slot, const VkResourceDescriptorInfoEXT &resource);
    void WriteHeapBuffer(uint32_t slot, VkDescriptorType type, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkFormat format = VK_FORMAT_UNDEFINED);
    void WriteHeapImage(uint32_t slot, VkDescriptorType type, const VkImageViewCreateInfo &view, VkImageLayout layout);

    std::array<DescriptorHeapAllocationRef, 2> heapDescriptors;
    std::vector<uint32_t> heapDescriptorIndices;

    Device *device{ nullptr };

	VkDescriptorSetLayout descriptorSetLayout{ VK_NULL_HANDLE };

	std::vector<VkDescriptorType> descriptorTypes;
	std::vector<VkDescriptorSetLayoutBinding> descriptorBindings;

    LightArray<VkWriteDescriptorSet> writeDescriptorSets;

    VkDescriptorUpdateTemplate descriptorUpdateTemplate;
};

}
}
