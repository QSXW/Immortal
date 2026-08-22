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

	TextureView(Texture *texture, const TextureViewDescription &description);

    virtual ~TextureView() override;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		return Supports(usage) ? reinterpret_cast<Anonymous>(uintptr_t(handle)) : nullptr;
	}

	uint32_t GetTextureHandle() const
	{
		return IsValid() ? handle : 0;
	}

	GL_FORMAT GetNativeFormat() const
    {
        return format;
    }

private:
    GL_FORMAT format;
};

}
}
