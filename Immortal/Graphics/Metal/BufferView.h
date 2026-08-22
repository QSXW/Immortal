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

    MTL::Buffer *GetBufferHandle() const
    {
        return bufferHandle;
    }

    MTL::Texture *GetTextureHandle() const
    {
        return textureHandle;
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
