#pragma once

#include "Common.h"
#include "Graphics/TextureView.h"
#include "Handle.h"

namespace Immortal
{
namespace Metal
{

class Texture;
class IMMORTAL_API TextureView : public SuperTextureView, public Handle<MTL::Texture>
{
public:
    TextureView(
        Texture *texture,
        uint32_t baseMipLevel,
        uint32_t baseArrayLayer,
        uint32_t mipLevelCount,
        uint32_t arrayLayerCount);

	TextureView(Texture *texture, const TextureViewDescription &description);

    virtual ~TextureView() override = default;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		return Supports(usage) ? static_cast<Anonymous>(handle) : nullptr;
	}

	MTL::Texture *GetTextureHandle() const
	{
		return IsValid() ? handle : nullptr;
	}
};

}
}
