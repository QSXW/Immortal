#pragma once

#include "Common.h"
#include "Descriptor.h"
#include "Graphics/BufferView.h"
#include "Handle.h"

namespace Immortal
{
namespace D3D11
{

class Buffer;
class Device;
class IMMORTAL_API BufferView : public SuperBufferView, public NonDispatchableHandle
{
public:
    BufferView(Device *device, Buffer *buffer, Format format, uint32_t byteStride);

	BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description);

    virtual ~BufferView() override = default;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		if (usage == ViewUsage::ShaderRead && Supports(usage))
		{
			return descriptor.Handle();
		}
		if (usage == ViewUsage::ShaderWrite && Supports(usage))
		{
			return uav.Handle();
		}
		return nullptr;
	}

	SRV *GetShaderResourceView() const
	{
		return descriptor.Handle();
	}

	UAV *GetUnorderedAccessView() const
	{
		return uav.Handle();
	}

    const Descriptor<SRV> &GetDescriptor() const
    {
        return descriptor;
    }

    const Descriptor<UAV> &GetUAV() const
    {
        return uav;
    }

private:
    Descriptor<SRV> descriptor;

    Descriptor<UAV> uav;
};

}
}
