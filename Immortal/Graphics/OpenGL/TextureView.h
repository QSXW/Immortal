#pragma once

#include "Common.h"
#include "Graphics/TextureView.h"
#include "Texture.h"

namespace Immortal
{
namespace OpenGL
{

class IMMORTAL_API TextureView : public SuperTextureView, public Handle
{
public:
    TextureView(
        Texture *texture,
        uint32_t baseMipLevel,
        uint32_t baseArrayLayer,
        uint32_t mipLevelCount,
        uint32_t arrayLayerCount);

    virtual ~TextureView() override;

    GL_FORMAT GetFormat() const
    {
        return format;
    }

private:
    GL_FORMAT format;
};

}
}
