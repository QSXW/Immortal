#pragma once

#include "Core.h"
#include "Format.h"
#include "Shared/IObject.h"
#include "Types.h"

namespace Immortal
{

class IMMORTAL_API Buffer : public IObject
{
public:
    using Type = BufferType;

public:
	Buffer();

	Buffer(BufferType type, size_t size, MemoryType memoryType = MemoryType::Host);

    virtual ~Buffer() = default;

    /**
	 * @brief Get the backend handle
	 *
	 * Vulkan: VkBuffer
	 * OpenGL: GLuint identifier
	 * D3D11:  A pointer to ID3D11Buffer
	 * D3D12:  A pointer to ID3D12Resource
	 */
	virtual Anonymous GetBackendHandle() const = 0;

	virtual GpuVirtualAddress GetGpuVirtualAddress()
	{
		return 0;
	}

    virtual void Map(void **ppData, size_t size, uint64_t offset) = 0;

    virtual void Unmap() = 0;

	virtual void SetName(const char *name)
	{

	}

    const size_t &GetSize() const;

	const Type &GetType() const;

	MemoryType GetMemoryType() const;

	void Fill(const void *data, size_t size, uint64_t offset);

	void SetDebugName(const char *name);

protected:
	void Swap(Buffer &other)
	{
		std::swap(_size, other._size);
		std::swap(_type, other._type);
		std::swap(_memoryType, other._memoryType);
	}

	size_t _size;

	BufferType _type;

	MemoryType _memoryType;
};

using SuperBuffer = Buffer;

namespace Interface
{
    using Buffer = SuperBuffer;
}

}
