#include "Buffer.h"
#include "Device.h"

namespace Immortal
{
namespace D3D11
{

UINT CAST(Buffer::Type type)
{
	UINT32 flags = 0;
    if (type & Buffer::Type::Vertex)
    {
		flags |= D3D11_BIND_VERTEX_BUFFER;
    }
	if (type & Buffer::Type::Index)
	{
		flags |= D3D11_BIND_INDEX_BUFFER;
	}
	if (type & Buffer::Type::ConstantBuffer)
	{
		flags |= D3D11_BIND_CONSTANT_BUFFER;
	}
	if (type & Buffer::Type::PushConstant)
	{
		flags |= D3D11_BIND_CONSTANT_BUFFER;
	}
	if (type & Buffer::Type::Storage)
	{
		flags |= D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	}
	if (type & Buffer::Type::VideoDecoder)
	{
		flags |= D3D11_BIND_DECODER;
	}
	if (type & Buffer::Type::VideoEncoder)
	{
		flags |= D3D11_BIND_VIDEO_ENCODER;
	}

	return flags;
}

static D3D11_MAP GetTransferMapType(BufferType type)
{
	const bool cpuWrite = type & BufferType::TransferSource;
	const bool cpuRead = type & BufferType::TransferDestination;
	if (cpuWrite && cpuRead)
	{
		return D3D11_MAP_READ_WRITE;
	}
	if (cpuRead)
	{
		return D3D11_MAP_READ;
	}
	return D3D11_MAP_WRITE;
}

Buffer::Buffer():
	Super{},
    NonDispatchableHandle{},
	mappingBuffer{},
	mapFlags{},
	copyOnMap{},
	copyOnUnmap{},
	mapped{}
{

}

Buffer::Buffer(Device *device, const size_t size, Type type, const void *data, MemoryType memoryType, Format format, uint32_t byteStride) :
    Super{ type, type == Type::ConstantBuffer ? SLALIGN(size, 256) : size, memoryType },
    NonDispatchableHandle{ device },
	mappingBuffer{},
	mapFlags{},
	copyOnMap{},
	copyOnUnmap{},
	mapped{}
{
	ConstructHandle(data, memoryType, format, byteStride);
}

Buffer::~Buffer()
{
	mappingBuffer.Reset();
	handle.Reset();
}

void Buffer::ConstructHandle(const void *data, MemoryType memoryType, Format format, uint32_t byteStride)
{
	const auto type = GetType();
	const bool structured = (type & Type::Storage) && format == Format::None && byteStride > 0;
    D3D11_BUFFER_DESC desc = {
		.ByteWidth           = uint32_t(GetSize()),
	    .Usage               = D3D11_USAGE_DEFAULT,
		.BindFlags           = CAST(type),
		.CPUAccessFlags      = 0,
		.MiscFlags           = structured ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0U,
		.StructureByteStride = structured ? byteStride : 0U,
    };

	if (memoryType == MemoryType::Host)
	{
		const bool directStaging = desc.BindFlags == 0;
		const bool dynamic =
			!directStaging &&
			!(type & (Type::Storage | Type::VideoDecoder | Type::VideoEncoder)) &&
			!(type & Type::TransferDestination);
		if (directStaging)
		{
			mapFlags = GetTransferMapType(type);
			desc.Usage = D3D11_USAGE_STAGING;
			desc.CPUAccessFlags =
				(mapFlags == D3D11_MAP_READ ? D3D11_CPU_ACCESS_READ :
				 mapFlags == D3D11_MAP_READ_WRITE ? D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE :
				 D3D11_CPU_ACCESS_WRITE);
			desc.MiscFlags = 0;
			desc.StructureByteStride = 0;
		}
		else if (dynamic)
		{
			mapFlags = D3D11_MAP_WRITE_DISCARD;
			desc.Usage = D3D11_USAGE_DYNAMIC;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		}
	}

    D3D11_SUBRESOURCE_DATA subresource = {
        .pSysMem          = data,
        .SysMemPitch      = 0,
        .SysMemSlicePitch = 0,
    };

    Check(device->CreateBuffer(&desc, data ? &subresource : nullptr, &handle));

	if (memoryType == MemoryType::Host && mapFlags == 0)
	{
		D3D11_BUFFER_DESC mappingDesc = desc;
		mappingDesc.Usage = D3D11_USAGE_STAGING;
		mappingDesc.BindFlags = 0;
		mappingDesc.MiscFlags = 0;
		mappingDesc.StructureByteStride = 0;
		mapFlags = GetTransferMapType(type);
		copyOnMap = mapFlags == D3D11_MAP_READ || mapFlags == D3D11_MAP_READ_WRITE;
		copyOnUnmap = mapFlags == D3D11_MAP_WRITE || mapFlags == D3D11_MAP_READ_WRITE;
		mappingDesc.CPUAccessFlags =
			(copyOnMap ? D3D11_CPU_ACCESS_READ : 0) |
			(copyOnUnmap ? D3D11_CPU_ACCESS_WRITE : 0);
		Check(device->CreateBuffer(&mappingDesc, nullptr, &mappingBuffer));
	}
}

Anonymous Buffer::GetBackendHandle() const
{
	return (void *)handle.Get();
}

void Buffer::Map(void **ppData, size_t size, uint64_t offset)
{
	*ppData = nullptr;
	if (GetMemoryType() == MemoryType::Device)
	{
		LOG::ERR("Cannot map a device-local D3D11 buffer");
		return;
	}
	if (offset > GetSize() || size > GetSize() - offset)
	{
		LOG::ERR("D3D11 buffer map range exceeds the allocation");
		return;
	}

	ID3D11Buffer *mappedBuffer = mappingBuffer ? mappingBuffer.Get() : handle.Get();
	if (copyOnMap)
	{
		device->CopyResource(mappedBuffer, handle.Get());
	}
	D3D11_MAPPED_SUBRESOURCE mappedSubresource{};
	Check(device->Map(mappedBuffer, 0, D3D11_MAP(mapFlags), 0, &mappedSubresource));
	*ppData = (uint8_t *)mappedSubresource.pData + offset;
	mapped = true;
}

void Buffer::Unmap()
{
	if (!mapped)
	{
		return;
	}
	ID3D11Buffer *mappedBuffer = mappingBuffer ? mappingBuffer.Get() : handle.Get();
	device->Unmap(mappedBuffer, 0);
	if (copyOnUnmap)
	{
		device->CopyResource(handle.Get(), mappedBuffer);
	}
	mapped = false;
}

}
}
