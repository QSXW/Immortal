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
    SuperTextureView{ texture, baseMipLevel, baseArrayLayer, mipLevelCount, arrayLayerCount },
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

    handle = texture->GetHandle()->newTextureView(
        texture->GetHandle()->pixelFormat(),
        GetViewType(texture, GetBaseArrayLayer(), GetArrayLayerCount()),
        NS::Range{ GetBaseMipLevel(), GetMipLevelCount() },
        NS::Range{ GetBaseArrayLayer(), GetArrayLayerCount() });
    SLASSERT(handle && "Failed to create a Metal texture view");
}

}
}
