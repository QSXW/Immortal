#include "TextureView.h"

#include "Device.h"
#include "Texture.h"
#include "Shared/Log.h"

namespace Immortal
{
namespace Vulkan
{

static VkImageViewType GetViewType(Texture *texture, uint32_t baseArrayLayer, uint32_t arrayLayerCount)
{
    if (texture->GetType() == VK_IMAGE_TYPE_1D)
    {
        return arrayLayerCount > 1 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_1D;
    }
    if (texture->GetType() == VK_IMAGE_TYPE_3D)
    {
        return VK_IMAGE_VIEW_TYPE_3D;
    }
    if ((texture->GetFlags() & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) && arrayLayerCount == 6 && baseArrayLayer % 6 == 0)
    {
        return VK_IMAGE_VIEW_TYPE_CUBE;
    }
    return arrayLayerCount > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
}

static VkImageViewType GetStorageViewType(Texture *texture, uint32_t arrayLayerCount)
{
    if (texture->GetType() == VK_IMAGE_TYPE_1D)
    {
        return arrayLayerCount > 1 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_1D;
    }
    if (texture->GetType() == VK_IMAGE_TYPE_3D)
    {
        return VK_IMAGE_VIEW_TYPE_3D;
    }
    return arrayLayerCount > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
}

TextureView::TextureView(
    Device *device,
    Texture *texture,
    uint32_t baseMipLevel,
    uint32_t baseArrayLayer,
    uint32_t mipLevelCount,
    uint32_t arrayLayerCount) :
	TextureView{ device, texture, TextureViewDescription{
		.baseMipLevel = baseMipLevel,
		.mipLevelCount = mipLevelCount,
		.baseArrayLayer = baseArrayLayer,
		.arrayLayerCount = arrayLayerCount,
	} }
{

}

TextureView::TextureView(Device *device, Texture *texture, const TextureViewDescription &description) :
    SuperTextureView{ texture, description },
    Handle{},
    device{ device },
    storageHandle{}
{
    SLASSERT(texture && "A texture view requires a valid texture");
    if (!texture)
    {
        return;
    }
	SLASSERT(GetMipLevelCount() && GetArrayLayerCount() && "A texture view requires a non-empty subresource range");
	if (!GetMipLevelCount() || !GetArrayLayerCount())
	{
		return;
	}
	if (GetUsage() == ViewUsage::None)
	{
		return;
	}

	const VkFormat viewFormat = GetFormat();
	if (viewFormat != texture->GetFormat() && !(texture->GetFlags() & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT))
	{
		LOG::ERR("Vulkan texture view format override requires a mutable-format image");
		return;
	}
	ViewUsage supportedUsage = ViewUsage::None;
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead) &&
		(texture->GetUsage() & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)))
	{
		supportedUsage |= ViewUsage::ShaderRead;
	}
	else if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead))
	{
		LOG::ERR("Vulkan texture was not created for shader-readable views");
	}
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite) && (texture->GetUsage() & VK_IMAGE_USAGE_STORAGE_BIT))
	{
		supportedUsage |= ViewUsage::ShaderWrite;
	}
	else if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite))
	{
		LOG::ERR("Vulkan texture was not created for shader-writable views");
	}
	if (supportedUsage == ViewUsage::None)
	{
		return;
	}

    VkImageViewCreateInfo createInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = {},
        .image = *texture,
        .viewType = GetViewType(texture, GetBaseArrayLayer(), GetArrayLayerCount()),
		.format = viewFormat,
        .components = {
            VK_COMPONENT_SWIZZLE_R,
            VK_COMPONENT_SWIZZLE_G,
            VK_COMPONENT_SWIZZLE_B,
            VK_COMPONENT_SWIZZLE_A,
        },
        .subresourceRange = {
            .aspectMask = texture->GetAspectMask(),
            .baseMipLevel = GetBaseMipLevel(),
            .levelCount = GetMipLevelCount(),
            .baseArrayLayer = GetBaseArrayLayer(),
            .layerCount = GetArrayLayerCount(),
        },
    };
	if (HasViewUsage(supportedUsage, ViewUsage::ShaderRead))
	{
        sampledCreateInfo = createInfo;
		Check(device->Create(&createInfo, &handle));
		AddSupportedUsage(ViewUsage::ShaderRead);
	}

	if (HasViewUsage(supportedUsage, ViewUsage::ShaderWrite))
    {
        storageCreateInfo = createInfo;
        storageCreateInfo.viewType = GetStorageViewType(texture, GetArrayLayerCount());
        storageCreateInfo.subresourceRange.levelCount = 1;
        Check(device->Create(&storageCreateInfo, &storageHandle));
		AddSupportedUsage(ViewUsage::ShaderWrite);
    }
}

TextureView::~TextureView()
{
    if (device && storageHandle)
    {
        device->DestroyAsync(storageHandle);
        storageHandle = VK_NULL_HANDLE;
    }
    if (device && handle)
    {
        device->DestroyAsync(handle);
        handle = VK_NULL_HANDLE;
    }
}

VkDescriptorImageInfo TextureView::GetDescriptorInfo(VkDescriptorType descriptorType) const
{
    Texture *texture = InterpretAs<Texture>(GetTexture());
    const bool storage = descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
	const VkImageView descriptorHandle = storage ? GetStorageImageView() : GetSampledImageView();
    SLASSERT(descriptorHandle && "The texture view is incompatible with the requested descriptor type");
    const VkImageLayout sampledLayout = IsDepthFormat(texture->GetFormat())
        ? (IsDepthOnlyFormat(texture->GetFormat())
            ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL
            : VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL)
        : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return {
        .sampler = VK_NULL_HANDLE,
        .imageView = descriptorHandle,
        .imageLayout = storage
            ? VK_IMAGE_LAYOUT_GENERAL
            : sampledLayout,
    };
}

}
}
