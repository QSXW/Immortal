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

    uint32_t GetBufferHandle() const
    {
        return bufferHandle;
    }

    uint32_t GetTextureHandle() const
    {
        return textureHandle;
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
