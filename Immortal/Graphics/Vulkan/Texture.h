#pragma once

#include "Common.h"
#include "Graphics/Texture.h"
#include "Image.h"
#include "ImageView.h"

#include <vector>

namespace Immortal
{
namespace Vulkan
{

class Texture : public SuperTexture, public Image
{
public:
    using Super = SuperTexture;
	VKCPP_SWAPPABLE(Texture)

public:
	Texture();

	Texture(Device *device, Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type);

    Texture(Device *device, Image &&image, ImageView &&view);

    virtual ~Texture() override;

    virtual void SetName(const char *name) override;

    void Construct(Device *devcie, VkFormat format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, VkImageUsageFlags usage, VkSampleCountFlags sampleFlags = VK_SAMPLE_COUNT_1_BIT);

public:
    operator bool() const
    {
		return handle != VK_NULL_HANDLE;
    }

    VkDescriptorImageInfo GetDescriptorInfo() const
    {
        const VkImageLayout sampledLayout = IsDepthFormat(GetFormat())
            ? (IsDepthOnlyFormat(GetFormat())
                ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL
                : VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL)
            : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		return VkDescriptorImageInfo{
            .sampler     = VK_NULL_HANDLE,
            .imageView   = view,
			.imageLayout = (GetUsage() & VK_IMAGE_USAGE_STORAGE_BIT)
				? VK_IMAGE_LAYOUT_GENERAL
				: sampledLayout,
        };
    }

	/** Single-mip cube/array view for storage (IBL prefilter UAV). Lazily cached. */
	VkDescriptorImageInfo GetStorageDescriptorInfo(uint32_t mipLevel) const;

    VkImageViewCreateInfo GetStorageViewCreateInfo(uint32_t mipLevel) const;

    uint32_t GetArrayLayers() const
	{
		return Image::GetArrayLayers();
	}

	uint32_t GetMipLevels() const
	{
		return Image::GetMipLevels();
	}

    const ImageView &GetImageView() const
    {
		return view;
    }

    VkFormat GetFormat() const
    {
		return Image::GetFormat();
    }

    void Swap(Texture &other)
	{
		Image::Swap(other);
		std::swap(_width,       other._width      );
		std::swap(_height,      other._height     );
		std::swap(_mipLevels,   other._mipLevels  );
		std::swap(_arrayLayers, other._arrayLayers);
		std::swap( view,        other.view        );
		std::swap(storageMipViews, other.storageMipViews);
	}

protected:
    ImageView view;

	mutable std::vector<VkImageView> storageMipViews;
};

}
}
