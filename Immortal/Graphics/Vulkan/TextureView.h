#pragma once

#include "Common.h"
#include "Graphics/TextureView.h"
#include "Handle.h"

namespace Immortal
{
namespace Vulkan
{

class Device;
class Texture;
class IMMORTAL_API TextureView : public SuperTextureView, public Handle<VkImageView>
{
public:
    TextureView(
        Device *device,
        Texture *texture,
        uint32_t baseMipLevel,
        uint32_t baseArrayLayer,
        uint32_t mipLevelCount,
        uint32_t arrayLayerCount);

	TextureView(Device *device, Texture *texture, const TextureViewDescription &description);

    virtual ~TextureView() override;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		const VkImageView nativeHandle = usage == ViewUsage::ShaderRead ? GetSampledImageView() :
		                                 usage == ViewUsage::ShaderWrite ? GetStorageImageView() : VK_NULL_HANDLE;
		return ToAnonymousHandle(nativeHandle);
	}

	VkImageView GetSampledImageView() const
	{
		return Supports(ViewUsage::ShaderRead) ? handle : VK_NULL_HANDLE;
	}

	VkImageView GetStorageImageView() const
	{
		return Supports(ViewUsage::ShaderWrite) ? storageHandle : VK_NULL_HANDLE;
	}

    VkDescriptorImageInfo GetDescriptorInfo(VkDescriptorType descriptorType) const;

    const VkImageViewCreateInfo &GetCreateInfo(VkDescriptorType type) const
    {
        return type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ? storageCreateInfo : sampledCreateInfo;
    }

private:
    VkImageViewCreateInfo sampledCreateInfo{};
    VkImageViewCreateInfo storageCreateInfo{};

    Device *device;

    VkImageView storageHandle;
};

}
}
