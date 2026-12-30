#pragma once

#include "Common.h"
#include "Graphics/BufferView.h"

namespace Immortal
{
namespace OpenGL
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
		return reinterpret_cast<Anonymous>(uintptr_t(IsTexelView() ? textureHandle : bufferHandle));
	}

    uint32_t GetBufferHandle() const
    {
		return IsValid() ? bufferHandle : 0;
    }

    uint32_t GetTextureHandle() const
    {
		return IsValid() ? textureHandle : 0;
    }

    GL_FORMAT GetNativeFormat() const
    {
        return nativeFormat;
    }

    bool IsTexelView() const
    {
        return textureHandle != 0;
    }

private:
    uint32_t bufferHandle;

    uint32_t textureHandle;

    GL_FORMAT nativeFormat;
};

}
}
