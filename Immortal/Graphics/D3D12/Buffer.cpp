#include "Buffer.h"
#include "Device.h"
#include "Memory/MemoryAllocator.h"
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
#include <cstdio>
#endif

namespace Immortal
{
namespace D3D12
{

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
static const char *MemoryProfileBufferCategory(D3D12_HEAP_TYPE heapType)
{
    switch (heapType)
    {
    case D3D12_HEAP_TYPE_DEFAULT:
        return "d3d12.buffer.default";
    case D3D12_HEAP_TYPE_UPLOAD:
        return "d3d12.buffer.upload";
    case D3D12_HEAP_TYPE_READBACK:
        return "d3d12.buffer.readback";
    default:
        return "d3d12.buffer.other";
    }
}
#endif

Buffer::Buffer() :
    Super{},
    NonDispatchableHandle{},
    descriptorHeap{}
{

}

Buffer::Buffer(Device *device, Type type, size_t size, MemoryType memoryType, uint32_t byteStride) :
    Super{ type, size, memoryType },
    NonDispatchableHandle{ device },
    descriptorHeap{}
{
	Construct(memoryType, byteStride);
}

Buffer::~Buffer()
{
    if (descriptorHeap)
    {
		device->FreeDescriptor(
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			descriptorHeap,
			descriptor,
			ResourceDescriptorCount);
    }
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
	MemoryProfileRecordExternalRelease(memoryProfileToken);
#endif
}

void Buffer::Construct(MemoryType memoryType, uint32_t byteStride)
{
	D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;

    D3D12_HEAP_PROPERTIES heapProperties = {
        .Type                 = D3D12_HEAP_TYPE_DEFAULT,
        .CPUPageProperty      = D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN,
        .CreationNodeMask     = 1,
        .VisibleNodeMask      = 1,
    };

	const auto &type = GetType();
    bool isConstantBuffer = type & Type::ConstantBuffer;

    D3D12_RESOURCE_DESC desc = {
        .Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Alignment        = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT, // Zero is effectively 64KB also
        .Width            = isConstantBuffer ? SLALIGN(GetSize(), 256): GetSize(),
        .Height           = 1,
        .DepthOrArraySize = 1,
        .MipLevels        = 1,
        .Format           = DXGI_FORMAT_UNKNOWN,
        .SampleDesc       = { .Count = 1, .Quality = 0 },
        .Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        .Flags            = D3D12_RESOURCE_FLAG_NONE,
    };

    const bool uploadHeap =
        memoryType == MemoryType::Host && !(type & Type::TransferDestination);

    if (type & Type::Storage)
    {
        if (!uploadHeap)
        {
            desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        }
    }

    if (isConstantBuffer)
    {
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
		state = D3D12_RESOURCE_STATE_COMMON;
    }
	
    if (memoryType == MemoryType::Host)
	{
		if (type & Type::TransferDestination)
		{
			heapProperties.Type = D3D12_HEAP_TYPE_READBACK;
			state = D3D12_RESOURCE_STATE_COPY_DEST;
		}
		else
		{
			heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
			state = D3D12_RESOURCE_STATE_GENERIC_READ;
		}
	}

	if (type & Type::Scratch)
	{
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
		state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	}
	else if (type & Type::AccelerationStructure)
	{
		heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
		state = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	}

    DX_CHECK(device->CreateCommittedResource(
        &heapProperties,
        D3D12_HEAP_FLAG_NONE,
        &desc,
        state,
        nullptr,
        &resource
    ));
    SetState(state);

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    const uint64_t allocationSize = device->Handle()->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    char description[128]{};
    std::snprintf(description, sizeof(description), "requested_bytes=%llu flags=%u",
        static_cast<unsigned long long>(desc.Width), static_cast<unsigned>(desc.Flags));
    memoryProfileToken = MemoryProfileRecordExternalAllocation(MemoryProfileBufferCategory(heapProperties.Type), allocationSize, description);
#endif

    virtualAddress = resource->GetGPUVirtualAddress();

    if (type & (Type::ConstantBuffer | Type::Storage))
    {
		descriptor = device->AllocateDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, &descriptorHeap, ResourceDescriptorCount);

        if (isConstantBuffer)
        {
			D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc = {
			    .BufferLocation = GetGPUVirtualAddress(),
			    .SizeInBytes    = UINT(desc.Width)
            };
			device->CreateConstantBufferView(&cbvDesc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_CBV]);
        }

        if (type & Type::Storage)
		{
             D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {
                .Format                  = DXGI_FORMAT_UNKNOWN,
		        .ViewDimension           = D3D12_SRV_DIMENSION_BUFFER,
		        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                .Buffer                  = {
                    .FirstElement        = 0,
                    .NumElements         = UINT(GetSize() / byteStride),
		            .StructureByteStride = UINT(byteStride),
                    .Flags               = D3D12_BUFFER_SRV_FLAG_NONE,
                }
            };

            device->CreateShaderResourceView(*this, &srvDesc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_SRV]);

            if (!uploadHeap)
            {
                D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{
                    .Format        = DXGI_FORMAT_UNKNOWN,
                    .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                    .Buffer =
                        {
                            .FirstElement         = 0,
                            .NumElements          = UINT(GetSize() / byteStride),
                            .StructureByteStride  = UINT(byteStride),
                            .CounterOffsetInBytes = 0,
                            .Flags                = D3D12_BUFFER_UAV_FLAG_NONE,
                        },
                };
                device->CreateUnorderedAccessView(*this, nullptr, &uavDesc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_UAV]);
            }
		}
    }

#ifdef _DEBUG
	std::wstring name = L"Buffer_" + std::to_wstring(GetSize());
	resource->SetName(name.c_str());
#endif
}

Anonymous Buffer::GetBackendHandle() const
{
	return (void *) resource.Get();
}

GpuVirtualAddress Buffer::GetGpuVirtualAddress()
{
	return GetGPUVirtualAddress();
}

void Buffer::Map(void **ppData, size_t size, uint64_t offset)
{
	*ppData = nullptr;
	if (GetMemoryType() == MemoryType::Device)
	{
		LOG::ERR("Cannot map a device-local D3D12 buffer");
		return;
	}
	if (offset > GetSize() || size > GetSize() - offset)
	{
		LOG::ERR("D3D12 buffer map range exceeds the allocation");
		return;
	}
    D3D12_RANGE range = {
        .Begin = offset,
        .End   = offset + size
    };

    DX_CHECK(resource->Map(0, &range, ppData));
}

void Buffer::Unmap()
{
	if (GetMemoryType() == MemoryType::Host)
	{
		resource->Unmap(0, nullptr);
	}
}

void Buffer::SetName(const char *name)
{
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
	MemoryProfileSetExternalName(memoryProfileToken, name);
#endif
	resource->SetName(std::filesystem::path(name).wstring().c_str());
}

}
}
