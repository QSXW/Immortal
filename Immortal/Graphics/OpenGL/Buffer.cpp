#include "Buffer.h"

#include "Common.h"

namespace Immortal
{
namespace OpenGL
{

static Buffer::BindPointType SelectBindPoint(BufferType type)
{
	if (type & BufferType::Storage)
	{
		return GL_SHADER_STORAGE_BUFFER;
	}
	if (type & BufferType::Index)
	{
		return GL_ELEMENT_ARRAY_BUFFER;
	}
	if (type & BufferType::Vertex)
	{
		return GL_ARRAY_BUFFER;
	}
	if (type & BufferType::TransferSource)
	{
		return GL_COPY_READ_BUFFER;
	}
	if (type & BufferType::TransferDestination)
	{
		return GL_COPY_WRITE_BUFFER;
	}
	return GL_UNIFORM_BUFFER;
}

Buffer::Buffer(uint64_t size, Type type, MemoryType memoryType) :
	Super{ type, size, memoryType },
	bindPoint{ SelectBindPoint(type) },
	mapped{}
{
	if (memoryType == MemoryType::Host &&
		(type == BufferType::TransferSource || type == BufferType::TransferDestination))
    {
		memory.resize(size);
		return;
    }

    glCreateBuffers(1, &handle);
    glBindBuffer(bindPoint, handle);
	glBufferData(bindPoint, size, nullptr, memoryType == MemoryType::Host ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    glBindBuffer(bindPoint, 0);
}

Buffer::Buffer(uint64_t size, const void *data, Type type, MemoryType memoryType) :
    Super{ type, size, memoryType },
    Handle{},
	bindPoint{ SelectBindPoint(type) },
	mapped{}
{
    glCreateBuffers(1, &handle);
    glBindBuffer(bindPoint, handle);
	glBufferData(bindPoint, size, data, memoryType == MemoryType::Host ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    glBindBuffer(bindPoint, 0);
}

Buffer::~Buffer()
{
	if (handle)
    {
		glDeleteBuffers(1, &handle);
    }
}

Anonymous Buffer::GetBackendHandle() const
{
	return (void *)(uint64_t)handle;
}

void Buffer::Map(void **ppData, size_t size, uint64_t offset)
{
	*ppData = nullptr;
	if (GetMemoryType() == MemoryType::Device)
	{
		LOG::ERR("Cannot map a device-local OpenGL buffer");
		return;
	}
	if (offset > GetSize() || size > GetSize() - offset)
	{
		LOG::ERR("OpenGL buffer map range exceeds the allocation");
		return;
	}
    if (handle)
    {
		glBindBuffer(bindPoint, handle);
		*ppData = glMapBufferRange(bindPoint, GLintptr(offset), GLsizeiptr(size), GL_MAP_READ_BIT | GL_MAP_WRITE_BIT);
		mapped = *ppData != nullptr;
		if (!mapped)
		{
			glBindBuffer(bindPoint, Handle::Invalid);
		}
		return;
    }

    if (memory.empty())
    {
		memory.resize(GetSize());
    }

    *ppData = &memory[offset];
}

void Buffer::Unmap()
{
	if (handle && mapped)
	{
		glUnmapBuffer(bindPoint);
		glBindBuffer(bindPoint, Handle::Invalid);
		mapped = false;
    }
}

void Buffer::Update(uint64_t size, const void *data, uint64_t offset)
{
	glBindBuffer(bindPoint, handle);
	glBufferSubData(bindPoint, offset, size, data);
	glBindBuffer(bindPoint, Handle::Invalid);
}

}
}
