#include "DescriptorHeap.h"

#include "Device.h"
#include "Memory/MemoryAllocator.h"
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
#include <cstdio>
#endif

namespace Immortal
{
namespace D3D12
{

DescriptorHeap::DescriptorHeap() :
    increment{}
{

}

DescriptorHeap::DescriptorHeap(Device * device, uint32_t descriptorCount, D3D12_DESCRIPTOR_HEAP_TYPE type, D3D12_DESCRIPTOR_HEAP_FLAGS flags) :
    increment{ device->GetDescriptorIncrement(D3D12_DESCRIPTOR_HEAP_TYPE(type)) }
{
    D3D12_DESCRIPTOR_HEAP_DESC desc{
        .Type           = type,
	    .NumDescriptors = descriptorCount,
        .Flags          = flags,
        .NodeMask       = 0,
    };
    DX_CHECK(device->Create(&desc, &handle));
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    char description[128]{};
    std::snprintf(description, sizeof(description), "type=%u count=%u increment=%u shader_visible=%u",
        static_cast<unsigned>(type), descriptorCount, increment,
        (flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ? 1u : 0u);
    memoryProfileToken = MemoryProfileRecordExternalAllocation("d3d12.descriptor_heap.estimated",
        static_cast<uint64_t>(descriptorCount) * increment, description);
#endif
}

DescriptorHeap::~DescriptorHeap()
{
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
	MemoryProfileRecordExternalRelease(memoryProfileToken);
#endif
	handle.Reset();
}

}
}
