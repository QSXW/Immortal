#include "Buffer.h"
#include "Device.h"
#include "Foundation/NSRange.hpp"

namespace Immortal
{
namespace Metal
{

Buffer::Buffer() :
    Super{},
    Handle<MTL::Buffer>{},
	mappedSize{},
	mappedOffset{}
{

}

Buffer::Buffer(Device *device, Type type, size_t size, const void *data, MemoryType memoryType) :
    Super{ type, size, memoryType },
    Handle<MTL::Buffer>{},
	mappedSize{},
	mappedOffset{}
{
	const MTL::ResourceOptions resourceOptions = memoryType == MemoryType::Host ?
		MTL::ResourceStorageModeManaged : MTL::ResourceStorageModePrivate;
    const size_t allocationSize = (type & Type::Storage) ? SLALIGN(size, TextureAlignment) : size;
    handle = device->GetHandle()->newBuffer(allocationSize, resourceOptions);

    if (data)
    {
		if (memoryType == MemoryType::Device)
		{
			LOG::ERR("Cannot initialize a device-local Metal buffer from CPU data without a transfer");
			return;
		}
		void *mapped = nullptr;
		Map(&mapped, size, 0);
		if (mapped)
		{
			memcpy(mapped, data, size);
			Unmap();
		}
    }
}

Buffer::~Buffer()
{
    if (handle)
    {
        handle->release();
        handle = {};
    }
}

Anonymous Buffer::GetBackendHandle() const
{
	return (void *)handle;
}

void Buffer::Map(void **ppData, size_t size, uint64_t offset)
{
	*ppData = nullptr;
	if (GetMemoryType() == MemoryType::Device)
	{
		LOG::ERR("Cannot map a device-local Metal buffer");
		return;
	}
	if (offset > GetSize() || size > GetSize() - offset)
	{
		LOG::ERR("Metal buffer map range exceeds the allocation");
		return;
	}
    mappedSize = size;
	mappedOffset = offset;
    uint8_t *data = (uint8_t *)handle->contents();
	if (data)
	{
		*ppData = data + offset;
	}
}

void Buffer::Unmap()
{
	if (GetMemoryType() == MemoryType::Host && mappedSize)
	{
		handle->didModifyRange(NS::Range{ mappedOffset, mappedSize });
		mappedSize = 0;
		mappedOffset = 0;
	}
}

}
}
