#pragma once

#include "Core.h"
#include "Buffer.h"
#include "Format.h"
#include "Shared/IObject.h"
#include "Types.h"
#include "ViewDescription.h"

namespace Immortal
{

class IMMORTAL_API BufferView : public IObject
{
public:
    BufferView() :
        buffer{},
		description{},
		supportedUsage{}
    {

    }

    virtual ~BufferView() = default;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const = 0;

    Buffer *GetBuffer() const
    {
        return buffer.Get();
    }

    const Format &GetFormat() const
    {
        return description.format;
    }

    uint32_t GetByteStride() const
    {
        return description.byteStride;
    }

	uint64_t GetOffset() const
	{
		return description.offset;
	}

	uint64_t GetSize() const
	{
		return description.size;
	}

	ViewUsage GetUsage() const
	{
		return description.usage;
	}

	ViewUsage GetSupportedUsage() const
	{
		return supportedUsage;
	}

	bool Supports(ViewUsage usage) const
	{
		return SupportsViewUsage(supportedUsage, usage);
	}

	bool IsValid() const
	{
		return supportedUsage != ViewUsage::None;
	}

	const BufferViewDescription &GetDescription() const
	{
		return description;
    }

protected:
    BufferView(Buffer *buffer, Format format, uint32_t byteStride) :
		BufferView{ buffer, BufferViewDescription{
			.format = format,
			.byteStride = byteStride,
		} }
	{

	}

	BufferView(Buffer *buffer, const BufferViewDescription &description) :
        buffer{ buffer },
		description{ description },
		supportedUsage{}
    {
		if (this->description.format != Format::None)
		{
			this->description.byteStride = uint32_t(this->description.format.GetTexelSize());
		}

		if (!buffer || this->description.offset >= buffer->GetSize())
		{
			this->description.size = 0;
			return;
		}

		const uint64_t remaining = uint64_t(buffer->GetSize()) - this->description.offset;
		if (this->description.size == 0 || this->description.size > remaining)
		{
			this->description.size = remaining;
		}

		if (this->description.byteStride > 0)
		{
			this->description.size -= this->description.size % this->description.byteStride;
		}
    }

	void AddSupportedUsage(ViewUsage usage)
	{
		supportedUsage |= usage;
	}

    Ref<Buffer> buffer;

	BufferViewDescription description;

	ViewUsage supportedUsage;
};

using SuperBufferView = BufferView;

namespace Interface
{
    using BufferView = SuperBufferView;
}

}
