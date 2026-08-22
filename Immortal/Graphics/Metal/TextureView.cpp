#include "TextureView.h"

#include "Texture.h"
#include <Foundation/NSRange.hpp>

namespace Immortal
{
namespace Metal
{

static MTL::TextureType GetViewType(Texture *texture, uint32_t baseArrayLayer, uint32_t arrayLayerCount)
{
    if (texture->GetArrayLayers() == 6 && arrayLayerCount == 6 && baseArrayLayer % 6 == 0)
    {
        return MTL::TextureTypeCube;
    }
    return arrayLayerCount > 1 ? MTL::TextureType2DArray : MTL::TextureType2D;
}

TextureView::TextureView(
    Texture *texture,
    uint32_t baseMipLevel,
    uint32_t baseArrayLayer,
    uint32_t mipLevelCount,
    uint32_t arrayLayerCount) :
	TextureView{ texture, TextureViewDescription{
		.baseMipLevel = baseMipLevel,
		.mipLevelCount = mipLevelCount,
		.baseArrayLayer = baseArrayLayer,
		.arrayLayerCount = arrayLayerCount,
	} }
{

}

TextureView::TextureView(Texture *texture, const TextureViewDescription &description) :
	SuperTextureView{ texture, description },
    Handle<MTL::Texture>{}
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

	const MTL::TextureUsage sourceUsage = texture->GetHandle()->usage();
	ViewUsage supportedUsage = ViewUsage::None;
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead) && (sourceUsage & MTL::TextureUsageShaderRead))
	{
		supportedUsage |= ViewUsage::ShaderRead;
	}
	else if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead))
	{
		LOG::ERR("Metal texture was not created for shader-readable views");
	}
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite) && (sourceUsage & MTL::TextureUsageShaderWrite))
	{
		supportedUsage |= ViewUsage::ShaderWrite;
	}
	else if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite))
	{
		LOG::ERR("Metal texture was not created for shader-writable views");
	}
	if (supportedUsage == ViewUsage::None)
	{
		return;
	}

	const MTL::PixelFormat sourceFormat = texture->GetHandle()->pixelFormat();
	const MTL::PixelFormat viewFormat = GetFormat() == Format::None ? sourceFormat : MTL::PixelFormat(GetFormat());
	if (viewFormat != sourceFormat && !(sourceUsage & MTL::TextureUsagePixelFormatView))
	{
		LOG::ERR("Metal texture view format override requires pixel-format-view usage");
		return;
	}

    handle = texture->GetHandle()->newTextureView(
		viewFormat,
        GetViewType(texture, GetBaseArrayLayer(), GetArrayLayerCount()),
        NS::Range{ GetBaseMipLevel(), GetMipLevelCount() },
        NS::Range{ GetBaseArrayLayer(), GetArrayLayerCount() });
    SLASSERT(handle && "Failed to create a Metal texture view");
	if (handle)
	{
		AddSupportedUsage(supportedUsage);
	}
}

}
}
