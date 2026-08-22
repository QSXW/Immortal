#pragma once

#include "Common.h"
#include "Graphics/BufferView.h"

namespace Immortal
{
namespace Metal
{

class Buffer;
class IMMORTAL_API BufferView : public SuperBufferView
{
public:
    BufferView(Buffer *buffer, Format format, uint32_t byteStride);

	BufferView(Buffer *buffer, const BufferViewDescription &description);

    virtual ~BufferView() override;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		if (!Supports(usage))
		{
			return nullptr;
		}
		return IsTexelView() ? static_cast<Anonymous>(textureHandle) : static_cast<Anonymous>(bufferHandle);
	}

    MTL::Buffer *GetBufferHandle() const
    {
		return IsValid() ? bufferHandle : nullptr;
    }

    MTL::Texture *GetTextureHandle() const
    {
		return IsValid() ? textureHandle : nullptr;
    }

    bool IsTexelView() const
    {
        return textureHandle != nullptr;
    }

private:
    MTL::Buffer *bufferHandle;

    MTL::Texture *textureHandle;
};

}
}
