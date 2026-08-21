#include "BufferView.h"

#include "Buffer.h"
#include "Device.h"

namespace Immortal
{
namespace D3D11
{

BufferView::BufferView(Device *device, Buffer *buffer, Format format, uint32_t byteStride) :
    SuperBufferView{ buffer, format, format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride },
    NonDispatchableHandle{ device },
    descriptor{},
    uav{}
{
    const uint32_t stride = format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride;
    SLASSERT(buffer && stride && "A buffer view requires a valid buffer and byte stride");
    if (!buffer || !stride)
    {
        return;
    }

    D3D11_BUFFER_DESC bufferDesc{};
    buffer->Handle()->GetDesc(&bufferDesc);
    const uint32_t elementCount = uint32_t(buffer->GetSize() / stride);
    SLASSERT(elementCount && "A buffer view requires at least one complete element");
    if (!elementCount)
    {
        return;
    }

    if (bufferDesc.BindFlags & D3D11_BIND_SHADER_RESOURCE)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{
            .Format = format,
            .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement = 0,
                .NumElements = elementCount,
            },
        };
        Check(device->CreateShaderResourceView(buffer->Handle(), &viewDesc, descriptor.AddressOf()));
    }

    if (bufferDesc.BindFlags & D3D11_BIND_UNORDERED_ACCESS)
    {
        D3D11_UNORDERED_ACCESS_VIEW_DESC viewDesc{
            .Format = format,
            .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement = 0,
                .NumElements = elementCount,
                .Flags = 0,
            },
        };
        Check(device->CreateUnorderedAccessView(buffer->Handle(), &viewDesc, uav.AddressOf()));
    }
}

}
}
