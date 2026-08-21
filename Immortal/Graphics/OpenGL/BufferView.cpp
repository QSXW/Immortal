#include "BufferView.h"

#include "Buffer.h"

namespace Immortal
{
namespace OpenGL
{

BufferView::BufferView(Buffer *buffer, Format format, uint32_t byteStride) :
    SuperBufferView{ buffer, format, format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride },
    bufferHandle{ buffer ? uint32_t(*buffer) : 0 },
    textureHandle{},
    nativeFormat{ format != Format::None ? GL_FORMAT(format) : GL_FORMAT_INVALID }
{
    const uint32_t stride = format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride;
    SLASSERT(buffer && stride && "A buffer view requires a valid buffer and byte stride");
    if (!buffer || !stride)
    {
        return;
    }

	SLASSERT(buffer->GetSize() >= stride && "A buffer view requires at least one complete element");
	if (buffer->GetSize() < stride || format == Format::None)
	{
		return;
	}

    glCreateTextures(GL_TEXTURE_BUFFER, 1, &textureHandle);
    glTextureBuffer(textureHandle, nativeFormat, bufferHandle);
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
