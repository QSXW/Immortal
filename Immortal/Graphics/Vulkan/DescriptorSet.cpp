#include "DescriptorSet.h"
#include "Device.h"
#include "Buffer.h"
#include "BufferView.h"
#include "Pipeline.h"
#include "Texture.h"
#include "TextureView.h"
#include "Sampler.h"

#include <stdexcept>
#include <cstring>

namespace Immortal
{
namespace Vulkan
{

DescriptorSet::DescriptorSet(Device *device, Pipeline *pipeline) :
    device{ device },
    descriptorUpdateTemplate{ VK_NULL_HANDLE}
{
    if (!device || !pipeline)
    {
        return;
    }

    descriptorTypes = pipeline->GetDescriptorTypes();
    descriptorBindings = pipeline->GetDescriptorBindings();
    if (pipeline->UsesDescriptorHeap())
    {
        heapDescriptorIndices = pipeline->GetHeapDescriptorIndices();
        heapDescriptors[0] = device->AllocateHeapDescriptors(false, pipeline->GetHeapDescriptorCount(false));
        heapDescriptors[1] = device->AllocateHeapDescriptors(true, pipeline->GetHeapDescriptorCount(true));
    }
    else
    {
        descriptorSetLayout = pipeline->GetDescriptorSetLayout();
        Check(device->AllocateDescriptorSet(&descriptorSetLayout, &handle));
    }
}

DescriptorSet::~DescriptorSet()
{
    if (device && handle)
    {
        device->FreeDescriptorSet(descriptorSetLayout, handle);
        handle = VK_NULL_HANDLE;
    }
}

bool DescriptorSet::ResolveDescriptorSlot(uint32_t slot, VkDescriptorType *type, uint32_t *binding, uint32_t *arrayElement) const
{
	for (const auto &candidate : descriptorBindings)
	{
		const uint64_t end = uint64_t(candidate.binding) + candidate.descriptorCount;
		if (slot >= candidate.binding && uint64_t(slot) < end)
		{
			*type = candidate.descriptorType;
			if (binding)
			{
				*binding = candidate.binding;
			}
			if (arrayElement)
			{
				*arrayElement = slot - candidate.binding;
			}
			return true;
		}
	}

	LOG::ERR("Vulkan descriptor slot {} is not declared by the pipeline", slot);
	return false;
}

static bool IsBufferDescriptor(VkDescriptorType type)
{
	return type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
	       type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
}

static bool IsTexelBufferDescriptor(VkDescriptorType type)
{
	return type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
}

static bool IsTextureDescriptor(VkDescriptorType type)
{
	return type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
	       type == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
}

static ViewUsage GetRequiredViewUsage(VkDescriptorType type)
{
	return type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER ||
	       type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ? ViewUsage::ShaderWrite : ViewUsage::ShaderRead;
}

void DescriptorSet::Set(uint32_t slot, SuperBuffer *_buffer)
{
	VkDescriptorType descriptorType;
	uint32_t descriptorBinding = 0;
	uint32_t arrayElement = 0;
	if (!ResolveDescriptorSlot(slot, &descriptorType, &descriptorBinding, &arrayElement) || !IsBufferDescriptor(descriptorType))
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a buffer", slot);
		return;
	}

	Buffer *buffer = InterpretAs<Buffer>(_buffer);
    if (UsesDescriptorHeap())
    {
        WriteHeapBuffer(slot, descriptorType, *buffer, buffer->GetOffset(), buffer->GetSize());
        return;
    }
    VkDescriptorBufferInfo descriptorBufferInfo = {
        .buffer = *buffer,
	    .offset = buffer->GetOffset(),
        .range  = buffer->GetSize()
    };

    VkWriteDescriptorSet writeDescriptorSet{
        .sType            = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext            = nullptr,
        .dstSet           = handle,
	    .dstBinding       = descriptorBinding,
	    .dstArrayElement  = arrayElement,
        .descriptorCount  = 1,
        .descriptorType   = descriptorType,
        .pImageInfo       = nullptr,
        .pBufferInfo      = &descriptorBufferInfo,
        .pTexelBufferView = nullptr,
    };

    device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

void DescriptorSet::Set(uint32_t slot, SuperBufferView *_view)
{
	VkDescriptorType descriptorType;
	uint32_t descriptorBinding = 0;
	uint32_t arrayElement = 0;
	if (!ResolveDescriptorSlot(slot, &descriptorType, &descriptorBinding, &arrayElement) ||
	    (!IsBufferDescriptor(descriptorType) && !IsTexelBufferDescriptor(descriptorType)))
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a buffer view", slot);
		return;
	}

	BufferView *view = InterpretAs<BufferView>(_view);
	const ViewUsage requiredUsage = GetRequiredViewUsage(descriptorType);
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("Vulkan buffer view does not support the access required by descriptor slot {}", slot);
		return;
	}
	const bool texel = IsTexelBufferDescriptor(descriptorType);
	if (texel != (view->GetFormat() != Format::None))
	{
		LOG::ERR("Vulkan buffer view kind does not match descriptor slot {}", slot);
		return;
	}
	VkBufferView texelBufferView = view->GetTexelBufferView();
	const VkDescriptorBufferInfo &bufferInfo = view->GetDescriptorInfo();
    if (UsesDescriptorHeap())
    {
        WriteHeapBuffer(slot, descriptorType, bufferInfo.buffer, bufferInfo.offset, bufferInfo.range, view->GetFormat());
        return;
    }

	VkWriteDescriptorSet writeDescriptorSet{
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.pNext = nullptr,
		.dstSet = handle,
		.dstBinding = descriptorBinding,
		.dstArrayElement = arrayElement,
		.descriptorCount = 1,
		.descriptorType = descriptorType,
		.pImageInfo = nullptr,
		.pBufferInfo = texel ? nullptr : &bufferInfo,
		.pTexelBufferView = texel ? &texelBufferView : nullptr,
	};

	device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

void DescriptorSet::Set(uint32_t slot, SuperTexture *_texture)
{
	VkDescriptorType descriptorType;
	uint32_t descriptorBinding = 0;
	uint32_t arrayElement = 0;
	if (!ResolveDescriptorSlot(slot, &descriptorType, &descriptorBinding, &arrayElement) || !IsTextureDescriptor(descriptorType))
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a texture", slot);
		return;
	}

	Texture *texture = InterpretAs<Texture>(_texture);
	// Descriptor updates describe the layout required at the shader access
	// point. The command buffer owns the actual image transition; never copy
	// an uninitialized resource layout into a descriptor.
	VkImageLayout imageLayout = descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
		? VK_IMAGE_LAYOUT_GENERAL
		: ((texture->GetUsage() & VK_IMAGE_USAGE_STORAGE_BIT)
			? VK_IMAGE_LAYOUT_GENERAL
			: VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (UsesDescriptorHeap())
    {
        if (descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
        {
            WriteHeapImage(slot, descriptorType, texture->GetStorageViewCreateInfo(0), VK_IMAGE_LAYOUT_GENERAL);
        }
        else
        {
            WriteHeapImage(slot, descriptorType, texture->GetImageView().GetCreateInfo(), imageLayout);
        }
        return;
    }
    VkDescriptorImageInfo descriptorImageInfo = {
        .sampler     = VK_NULL_HANDLE,
		.imageView   = texture->GetImageView(),
		.imageLayout = imageLayout
    };

    VkWriteDescriptorSet writeDescriptorSet{
        .sType            = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext            = nullptr,
        .dstSet           = handle,
        .dstBinding       = descriptorBinding,
        .dstArrayElement  = arrayElement,
        .descriptorCount  = 1,
        .descriptorType   = descriptorType,
        .pImageInfo       = &descriptorImageInfo,
        .pBufferInfo      = nullptr,
        .pTexelBufferView = nullptr,
    };

    device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

void DescriptorSet::Set(uint32_t slot, SuperTextureView *_view)
{
	VkDescriptorType descriptorType;
	uint32_t descriptorBinding = 0;
	uint32_t arrayElement = 0;
	if (!ResolveDescriptorSlot(slot, &descriptorType, &descriptorBinding, &arrayElement) || !IsTextureDescriptor(descriptorType))
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a texture view", slot);
		return;
	}

	TextureView *view = InterpretAs<TextureView>(_view);
	const ViewUsage requiredUsage = GetRequiredViewUsage(descriptorType);
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("Vulkan texture view does not support the access required by descriptor slot {}", slot);
		return;
	}
	VkDescriptorImageInfo descriptorImageInfo = view->GetDescriptorInfo(descriptorType);
    if (UsesDescriptorHeap())
    {
        WriteHeapImage(slot, descriptorType, view->GetCreateInfo(descriptorType), descriptorImageInfo.imageLayout);
        return;
    }

	VkWriteDescriptorSet writeDescriptorSet{
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.pNext = nullptr,
		.dstSet = handle,
		.dstBinding = descriptorBinding,
		.dstArrayElement = arrayElement,
		.descriptorCount = 1,
		.descriptorType = descriptorType,
		.pImageInfo = &descriptorImageInfo,
		.pBufferInfo = nullptr,
		.pTexelBufferView = nullptr,
	};

	device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

void DescriptorSet::SetUavMip(uint32_t slot, SuperTexture *_texture, uint32_t mipSlice)
{
	VkDescriptorType descriptorType;
	uint32_t descriptorBinding = 0;
	uint32_t arrayElement = 0;
	if (!ResolveDescriptorSlot(slot, &descriptorType, &descriptorBinding, &arrayElement))
	{
		return;
	}

	Texture *texture = InterpretAs<Texture>(_texture);
	if (descriptorType != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
	{
		LOG::ERR("Vulkan descriptor slot {} is not a storage image", slot);
		return;
	}
	const uint32_t maxMip = texture->GetMipLevels() > 0u ? (uint32_t)texture->GetMipLevels() - 1u : 0u;
	const uint32_t mip = mipSlice > maxMip ? maxMip : mipSlice;
    if (UsesDescriptorHeap())
    {
        WriteHeapImage(slot, descriptorType, texture->GetStorageViewCreateInfo(mip), VK_IMAGE_LAYOUT_GENERAL);
        return;
    }
	VkDescriptorImageInfo imageInfo = texture->GetStorageDescriptorInfo(mip);

	VkWriteDescriptorSet writeDescriptorSet{
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.pNext = nullptr,
		.dstSet = handle,
		.dstBinding = descriptorBinding,
		.dstArrayElement = arrayElement,
		.descriptorCount = 1,
		.descriptorType = descriptorType,
		.pImageInfo = &imageInfo,
		.pBufferInfo = nullptr,
		.pTexelBufferView = nullptr,
	};

	device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

void DescriptorSet::Set(uint32_t slot, SuperSampler *_sampler)
{
	const uint32_t binding = slot + ShaderSamplerBindingOffset;
	VkDescriptorType descriptorType;
	uint32_t descriptorBinding = 0;
	uint32_t arrayElement = 0;
	if (!ResolveDescriptorSlot(binding, &descriptorType, &descriptorBinding, &arrayElement) || descriptorType != VK_DESCRIPTOR_TYPE_SAMPLER)
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a sampler", slot);
		return;
	}

	Sampler *sampler = InterpretAs<Sampler>(_sampler);
    if (UsesDescriptorHeap())
    {
        auto &allocation = GetWritableHeap(true);
        const auto destination = allocation.GetDescriptor(heapDescriptorIndices[binding]);
        const auto &descriptor = sampler->GetHeapDescriptor();
        if (descriptor.empty() || descriptor.size() > destination.size)
        {
            throw std::runtime_error("Invalid Vulkan heap sampler descriptor");
        }
        std::memcpy(destination.address, descriptor.data(), descriptor.size());
        allocation.Flush();
        return;
    }
    VkDescriptorImageInfo descriptorImageInfo = {
        .sampler     = *sampler,
		.imageView   = VK_NULL_HANDLE,
	    .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };

    VkWriteDescriptorSet writeDescriptorSet{
        .sType            = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext            = nullptr,
        .dstSet           = handle,
        .dstBinding       = descriptorBinding,
        .dstArrayElement  = arrayElement,
        .descriptorCount  = 1,
        .descriptorType   = descriptorType,
        .pImageInfo       = &descriptorImageInfo,
        .pBufferInfo      = nullptr,
        .pTexelBufferView = nullptr,
    };

    device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

DescriptorHeapAllocation &DescriptorSet::GetWritableHeap(bool sampler)
{
    auto &allocation = heapDescriptors[sampler];
    if (allocation.use_count() != 1)
    {
        auto replacement = device->AllocateHeapDescriptors(sampler, allocation->count);
        replacement->CopyFrom(*allocation);
        allocation = std::move(replacement);
    }
    return *allocation;
}

void DescriptorSet::WriteHeapResource(uint32_t slot, const VkResourceDescriptorInfoEXT &resource)
{
    auto &allocation = GetWritableHeap(false);
    const auto destination = allocation.GetDescriptor(heapDescriptorIndices[slot]);
    const VkResult result = device->GetDescriptorHeapFunctions().writeResources(*device, 1, &resource, &destination);
    if (result != VK_SUCCESS)
    {
        throw std::runtime_error("Failed to write a Vulkan heap resource descriptor");
    }
    allocation.Flush();
}

void DescriptorSet::WriteHeapBuffer(uint32_t slot, VkDescriptorType type, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkFormat format)
{
    VkDeviceAddressRangeEXT address{ device->GetBufferAddress(buffer) + offset, size };
    VkResourceDescriptorInfoEXT resource{ VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT };
    resource.type = type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER :
                    type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : type;
    VkTexelBufferDescriptorInfoEXT texel{ VK_STRUCTURE_TYPE_TEXEL_BUFFER_DESCRIPTOR_INFO_EXT };
    if (IsTexelBufferDescriptor(type))
    {
        texel.format = format;
        texel.addressRange = address;
        resource.data.pTexelBuffer = &texel;
    }
    else
    {
        resource.data.pAddressRange = &address;
    }
    WriteHeapResource(slot, resource);
}

void DescriptorSet::WriteHeapImage(uint32_t slot, VkDescriptorType type, const VkImageViewCreateInfo &view, VkImageLayout layout)
{
    VkImageDescriptorInfoEXT image{ VK_STRUCTURE_TYPE_IMAGE_DESCRIPTOR_INFO_EXT };
    image.pView = &view;
    image.layout = layout;
    VkResourceDescriptorInfoEXT resource{ VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT };
    resource.type = type;
    resource.data.pImage = &image;
    WriteHeapResource(slot, resource);
}

void DescriptorSet::BindDescriptorHeaps(VkCommandBuffer commandBuffer, uint32_t pushOffset) const
{
    const auto &functions = device->GetDescriptorHeapFunctions();
    functions.bindResources(commandBuffer, &heapDescriptors[0]->GetBindInfo());
    functions.bindSamplers(commandBuffer, &heapDescriptors[1]->GetBindInfo());
    const uint32_t offsets[]{ heapDescriptors[0]->offset, heapDescriptors[1]->offset };
    VkPushDataInfoEXT push{ VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT };
    push.offset = pushOffset;
    push.data = { offsets, sizeof(offsets) };
    functions.pushData(commandBuffer, &push);
}

}
}
