#include "BufferView.h"

#include "Buffer.h"

namespace Immortal
{
namespace Metal
{

BufferView::BufferView(Buffer *buffer, Format format, uint32_t byteStride) :
    SuperBufferView{ buffer, format, format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride },
    bufferHandle{ buffer ? buffer->GetHandle()->retain() : nullptr },
    textureHandle{}
{
    const uint32_t stride = format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride;
    SLASSERT(buffer && stride && "A buffer view requires a valid buffer and byte stride");
    SLASSERT(!buffer || buffer->GetSize() >= stride && "A buffer view requires at least one complete element");

    if (!bufferHandle || !stride || buffer->GetSize() < stride || format == Format::None)
    {
        return;
    }

    const NS::UInteger elementCount = buffer->GetSize() / stride;
    const MTL::PixelFormat pixelFormat = format;
    const NS::UInteger alignment = bufferHandle->device()->minimumTextureBufferAlignmentForPixelFormat(pixelFormat);
    const NS::UInteger bytesPerRow = SLALIGN(elementCount * stride, alignment);
    SLASSERT(bytesPerRow <= bufferHandle->length() && "The Metal buffer is too small for an aligned texture-buffer view");
    if (bytesPerRow > bufferHandle->length())
    {
        return;
    }

    MTL::TextureDescriptor *descriptor = MTL::TextureDescriptor::alloc()->init();
    descriptor->setTextureType(MTL::TextureTypeTextureBuffer);
    descriptor->setPixelFormat(pixelFormat);
    descriptor->setWidth(elementCount);
    descriptor->setResourceOptions(bufferHandle->resourceOptions());
    MTL::TextureUsage usage = MTL::TextureUsageShaderRead;
    if (buffer->GetType() & BufferType::Storage)
    {
        usage |= MTL::TextureUsageShaderWrite;
    }
    descriptor->setUsage(usage);

    textureHandle = bufferHandle->newTexture(descriptor, 0, bytesPerRow);
    descriptor->release();
    SLASSERT(textureHandle && "Failed to create a Metal texture-buffer view");
}

BufferView::~BufferView()
{
    if (textureHandle)
    {
        textureHandle->release();
        textureHandle = nullptr;
    }
    if (bufferHandle)
    {
        bufferHandle->release();
        bufferHandle = nullptr;
    }
}

}
}
