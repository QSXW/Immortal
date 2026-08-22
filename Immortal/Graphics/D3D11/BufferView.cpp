#include "BufferView.h"

#include "Buffer.h"
#include "Device.h"
#include "Shared/Log.h"

namespace Immortal
{
namespace D3D11
{

BufferView::BufferView(Device *device, Buffer *buffer, Format format, uint32_t byteStride) :
	BufferView{ device, buffer, BufferViewDescription{
		.format = format,
		.byteStride = byteStride,
	} }
{

}

BufferView::BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description) :
    SuperBufferView{ buffer, description },
    NonDispatchableHandle{ device },
    descriptor{},
    uav{}
{
    const uint32_t stride = GetByteStride();
    SLASSERT(buffer && stride && GetSize() && "A buffer view requires a valid, non-empty buffer range");
    SLASSERT(!buffer || !stride || GetOffset() % stride == 0 && "A buffer view offset must be aligned to its element stride");
    if (!buffer || !stride || !GetSize() || GetOffset() % stride != 0)
    {
        return;
    }

    D3D11_BUFFER_DESC bufferDesc{};
    buffer->Handle()->GetDesc(&bufferDesc);
    if (GetFormat() == Format::None && bufferDesc.StructureByteStride != stride)
    {
		LOG::ERR("D3D11 structured buffer view stride {} does not match the buffer stride {}", stride, bufferDesc.StructureByteStride);
		return;
	}

    const uint32_t firstElement = uint32_t(GetOffset() / stride);
    const uint32_t elementCount = uint32_t(GetSize() / stride);
    SLASSERT(elementCount && "A buffer view requires at least one complete element");
    if (!elementCount)
    {
        return;
    }

    if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead) && (bufferDesc.BindFlags & D3D11_BIND_SHADER_RESOURCE))
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{
            .Format = GetFormat(),
            .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement = firstElement,
                .NumElements = elementCount,
            },
        };
        Check(device->CreateShaderResourceView(buffer->Handle(), &viewDesc, descriptor.AddressOf()));
		AddSupportedUsage(ViewUsage::ShaderRead);
    }

    if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite) && (bufferDesc.BindFlags & D3D11_BIND_UNORDERED_ACCESS))
    {
        D3D11_UNORDERED_ACCESS_VIEW_DESC viewDesc{
            .Format = GetFormat(),
            .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement = firstElement,
                .NumElements = elementCount,
                .Flags = 0,
            },
        };
        Check(device->CreateUnorderedAccessView(buffer->Handle(), &viewDesc, uav.AddressOf()));
		AddSupportedUsage(ViewUsage::ShaderWrite);
    }
}

}
}
