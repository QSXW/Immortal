#pragma once

#include "Common.h"
#include "Graphics/BufferView.h"
#include "Format.h"
#include "Descriptor.h"
#include "Handle.h"

namespace Immortal
{
namespace D3D12
{

class Device;
class Buffer;
class DescriptorHeap;
class IMMORTAL_API BufferView : public SuperBufferView, public NonDispatchableHandle
{
public:
    BufferView(Device *device, Buffer *buffer, Format format);

    BufferView(Device *device, Buffer *buffer, uint32_t byteStride);

	BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description);

    virtual ~BufferView() override;

public:
	void Create(Buffer *buffer, Format format, uint32_t byteStride);

public:
    D3D12_CPU_DESCRIPTOR_HANDLE GetDescriptor(D3D12_DESCRIPTOR_RANGE_TYPE type) const
    {
        if (type == D3D12_DESCRIPTOR_RANGE_TYPE_SRV || type == D3D12_DESCRIPTOR_RANGE_TYPE_UAV)
        {
            return descriptor[type];
        }
        return {};
    }

public:
    Descriptor descriptor;

    DescriptorHeap *descriptorHeap;
};

}
}
