#include "BufferView.h"

#include "Buffer.h"
#include "Device.h"

namespace Immortal
{
namespace D3D12
{

BufferView::BufferView(Device *device, Buffer *buffer, Format format) :
	BufferView{ device, buffer, BufferViewDescription{
		.format = format,
	} }
{

}

BufferView::BufferView(Device *device, Buffer *buffer, uint32_t byteStride) :
	BufferView{ device, buffer, BufferViewDescription{
		.byteStride = byteStride,
	} }
{

}

BufferView::BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description) :
    SuperBufferView{ buffer, description },
    NonDispatchableHandle{ device },
    descriptor{},
    descriptorHeap{}
{
	Create(buffer, GetFormat(), GetByteStride());
}

void BufferView::Create(Buffer *buffer, Format format, uint32_t byteStride)
{
    SLASSERT(buffer && byteStride && GetSize() && "A buffer view requires a valid, non-empty buffer range");
    SLASSERT(!buffer || !byteStride || GetOffset() % byteStride == 0 && "A buffer view offset must be aligned to its element stride");
    if (!buffer || !byteStride || !GetSize() || GetOffset() % byteStride != 0)
    {
        return;
    }

    const uint64_t elementOffset = GetOffset() / byteStride;
    const uint64_t elementCount64 = GetSize() / byteStride;
    SLASSERT(elementOffset <= UINT32_MAX && elementCount64 <= UINT32_MAX && "A D3D12 buffer view range exceeds native limits");
    if (elementOffset > UINT32_MAX || elementCount64 > UINT32_MAX)
    {
		return;
	}
	const UINT firstElement = UINT(elementOffset);
    const UINT elementCount = UINT(elementCount64);
    SLASSERT(elementCount && "A buffer view requires at least one complete element");
    if (!elementCount)
    {
        return;
    }

    if (GetUsage() == ViewUsage::None)
    {
		return;
	}

    descriptor = device->AllocateDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, &descriptorHeap, 2);

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {
        .Format                  = format,
        .ViewDimension           = D3D12_SRV_DIMENSION_BUFFER,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Buffer                  = {
            .FirstElement        = firstElement,
            .NumElements         = elementCount,
            .StructureByteStride = format != Format::None ? 0 : UINT(byteStride),
            .Flags               = D3D12_BUFFER_SRV_FLAG_NONE,
        }
    };

    if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead))
    {
		device->CreateShaderResourceView(*buffer, &srvDesc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_SRV]);
		AddSupportedUsage(ViewUsage::ShaderRead);
	}

    if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite) &&
		(buffer->Handle()->GetDesc().Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc {
            .Format        = format,
            .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
            .Buffer = {
                .FirstElement         = firstElement,
                .NumElements          = elementCount,
                .StructureByteStride  = format != Format::None ? 0 : UINT(byteStride),
                .CounterOffsetInBytes = 0,
                .Flags                = D3D12_BUFFER_UAV_FLAG_NONE,
            }
        };
        device->CreateUnorderedAccessView(*buffer, nullptr, &desc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_UAV]);
		AddSupportedUsage(ViewUsage::ShaderWrite);
    }
}

BufferView::~BufferView()
{
	if (device && descriptorHeap)
	{
		device->FreeDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, descriptorHeap, descriptor, 2);
	}
}

}
}
