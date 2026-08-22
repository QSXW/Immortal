#include "DescriptorSet.h"
#include "Device.h"
#include "Buffer.h"
#include "BufferView.h"
#include "Pipeline.h"
#include "Texture.h"
#include "TextureView.h"
#include "Sampler.h"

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

    descriptorSetLayout = pipeline->GetDescriptorSetLayout();
    Check(device->AllocateDescriptorSet(&descriptorSetLayout, &handle));

    descriptorTypes = pipeline->GetDescriptorTypes();
}

DescriptorSet::~DescriptorSet()
{
    if (device && handle)
    {
        device->FreeDescriptorSet(descriptorSetLayout, handle);
        handle = VK_NULL_HANDLE;
    }
}

bool DescriptorSet::GetDescriptorType(uint32_t slot, VkDescriptorType *type) const
{
	if (slot >= descriptorTypes.size() || descriptorTypes[slot] == VK_DESCRIPTOR_TYPE_MAX_ENUM)
	{
		LOG::ERR("Vulkan descriptor slot {} is not declared by the pipeline", slot);
		return false;
	}

	*type = descriptorTypes[slot];
	return true;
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
	if (!GetDescriptorType(slot, &descriptorType) || !IsBufferDescriptor(descriptorType))
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a buffer", slot);
		return;
	}

	Buffer *buffer = InterpretAs<Buffer>(_buffer);
    VkDescriptorBufferInfo descriptorBufferInfo = {
        .buffer = *buffer,
	    .offset = buffer->GetOffset(),
        .range  = buffer->GetSize()
    };

    VkWriteDescriptorSet writeDescriptorSet{
        .sType            = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext            = nullptr,
        .dstSet           = handle,
        .dstBinding       = slot,
        .dstArrayElement  = 0,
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
	if (!GetDescriptorType(slot, &descriptorType) ||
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

	VkWriteDescriptorSet writeDescriptorSet{
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.pNext = nullptr,
		.dstSet = handle,
		.dstBinding = slot,
		.dstArrayElement = 0,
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
	if (!GetDescriptorType(slot, &descriptorType) || !IsTextureDescriptor(descriptorType))
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a texture", slot);
		return;
	}

	Texture *texture = InterpretAs<Texture>(_texture);
    VkDescriptorImageInfo descriptorImageInfo = {
        .sampler     = VK_NULL_HANDLE,
		.imageView   = texture->GetImageView(),
		.imageLayout = texture->GetLayout()
    };

    VkWriteDescriptorSet writeDescriptorSet{
        .sType            = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext            = nullptr,
        .dstSet           = handle,
        .dstBinding       = slot,
        .dstArrayElement  = 0,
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
	if (!GetDescriptorType(slot, &descriptorType) || !IsTextureDescriptor(descriptorType))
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

	VkWriteDescriptorSet writeDescriptorSet{
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.pNext = nullptr,
		.dstSet = handle,
		.dstBinding = slot,
		.dstArrayElement = 0,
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
	if (!GetDescriptorType(slot, &descriptorType))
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
	VkDescriptorImageInfo imageInfo = texture->GetStorageDescriptorInfo(mip);

	VkWriteDescriptorSet writeDescriptorSet{
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.pNext = nullptr,
		.dstSet = handle,
		.dstBinding = slot,
		.dstArrayElement = 0,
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
	VkDescriptorType descriptorType;
	if (!GetDescriptorType(slot, &descriptorType) || descriptorType != VK_DESCRIPTOR_TYPE_SAMPLER)
	{
		LOG::ERR("Vulkan descriptor slot {} does not accept a sampler", slot);
		return;
	}

	Sampler *sampler = InterpretAs<Sampler>(_sampler);
    VkDescriptorImageInfo descriptorImageInfo = {
        .sampler     = *sampler,
		.imageView   = VK_NULL_HANDLE,
	    .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };

    VkWriteDescriptorSet writeDescriptorSet{
        .sType            = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext            = nullptr,
        .dstSet           = handle,
        .dstBinding       = slot,
        .dstArrayElement  = 0,
        .descriptorCount  = 1,
        .descriptorType   = descriptorType,
        .pImageInfo       = &descriptorImageInfo,
        .pBufferInfo      = nullptr,
        .pTexelBufferView = nullptr,
    };

    device->UpdateDescriptorSets(1, &writeDescriptorSet, 0, nullptr);
}

}
}
