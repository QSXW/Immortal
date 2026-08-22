#include "TextureView.h"

namespace Immortal
{
namespace OpenGL
{

static GLenum GetViewTarget(Texture *texture, uint32_t baseArrayLayer, uint32_t arrayLayerCount)
{
    if (texture->GetTarget() == GL_TEXTURE_CUBE_MAP && arrayLayerCount == 6 && baseArrayLayer % 6 == 0)
    {
        return GL_TEXTURE_CUBE_MAP;
    }
    return arrayLayerCount > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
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
    Handle{},
	format{ texture ? GL_FORMAT(GetFormat()) : GL_FORMAT_INVALID }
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

    glGenTextures(1, &handle);
    glTextureView(
        handle,
        GetViewTarget(texture, GetBaseArrayLayer(), GetArrayLayerCount()),
        *texture,
        format,
        GetBaseMipLevel(),
        GetMipLevelCount(),
        GetBaseArrayLayer(),
        GetArrayLayerCount());
	if (handle)
	{
		AddSupportedUsage(GetUsage());
	}
}

TextureView::~TextureView()
{
    if (handle)
    {
        glDeleteTextures(1, &handle);
        handle = 0;
    }
}

}
}
