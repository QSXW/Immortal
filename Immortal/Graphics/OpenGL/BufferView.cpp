#include "BufferView.h"

#include "Buffer.h"

namespace Immortal
{
namespace OpenGL
{

BufferView::BufferView(Buffer *buffer, Format format, uint32_t byteStride) :
	BufferView{ buffer, BufferViewDescription{
		.format = format,
		.byteStride = byteStride,
	} }
{

}

BufferView::BufferView(Buffer *buffer, const BufferViewDescription &description) :
    SuperBufferView{ buffer, description },
    bufferHandle{ buffer ? uint32_t(*buffer) : 0 },
    textureHandle{},
    nativeFormat{ GetFormat() != Format::None ? GL_FORMAT(GetFormat()) : GL_FORMAT_INVALID }
{
    const uint32_t stride = GetByteStride();
    SLASSERT(buffer && stride && GetSize() && "A buffer view requires a valid, non-empty buffer range");
    SLASSERT(!buffer || !stride || GetOffset() % stride == 0 && "A buffer view offset must be aligned to its element stride");
    if (!buffer || !stride || !GetSize() || GetOffset() % stride != 0)
    {
        return;
    }

	if (GetUsage() == ViewUsage::None)
	{
		bufferHandle = 0;
		return;
	}

	if (GetFormat() == Format::None)
	{
		GLint offsetAlignment = 1;
		glGetIntegerv(
			(buffer->GetType() & BufferType::Storage) ? GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT : GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT,
			&offsetAlignment);
		SLASSERT(GetOffset() % uint64_t(offsetAlignment) == 0 && "An OpenGL buffer view offset is not aligned");
		if (GetOffset() % uint64_t(offsetAlignment) != 0)
		{
			bufferHandle = 0;
			return;
		}
		AddSupportedUsage(GetUsage());
		return;
	}

	GLint offsetAlignment = 1;
	glGetIntegerv(GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT, &offsetAlignment);
	SLASSERT(GetOffset() % uint64_t(offsetAlignment) == 0 && "An OpenGL texture-buffer view offset is not aligned");
	if (GetOffset() % uint64_t(offsetAlignment) != 0)
	{
		return;
	}
	GLint maxTexels = 0;
	glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
	SLASSERT(GetSize() / stride <= uint64_t(maxTexels) && "An OpenGL texture-buffer view exceeds the native texel limit");
	if (GetSize() / stride > uint64_t(maxTexels))
	{
		return;
	}

    glCreateTextures(GL_TEXTURE_BUFFER, 1, &textureHandle);
    glTextureBufferRange(textureHandle, nativeFormat, bufferHandle, GLintptr(GetOffset()), GLsizeiptr(GetSize()));
	if (textureHandle)
	{
		AddSupportedUsage(GetUsage());
	}
}

BufferView::~BufferView()
{
    if (textureHandle)
    {
        glDeleteTextures(1, &textureHandle);
        textureHandle = 0;
    }
}

}
}
