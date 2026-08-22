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
