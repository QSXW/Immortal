#pragma once

#include "Core.h"
#include "Buffer.h"
#include "Format.h"
#include "Shared/IObject.h"
#include "Types.h"

namespace Immortal
{

class IMMORTAL_API BufferView : public IObject
{
public:
    BufferView() :
        buffer{},
        format{ Format::None },
        byteStride{}
    {

    }

    virtual ~BufferView() = default;

    Buffer *GetBuffer() const
    {
        return buffer.Get();
    }

    const Format &GetFormat() const
    {
        return format;
    }

    uint32_t GetByteStride() const
    {
        return byteStride;
    }

protected:
    BufferView(Buffer *buffer, Format format, uint32_t byteStride) :
        buffer{ buffer },
        format{ format },
        byteStride{ byteStride }
    {

    }

protected:
    Ref<Buffer> buffer;

    Format format;

    uint32_t byteStride;
};

using SuperBufferView = BufferView;

namespace Interface
{
    using BufferView = SuperBufferView;
}

}
