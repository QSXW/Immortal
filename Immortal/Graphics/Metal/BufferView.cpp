#include "BufferView.h"

#include "Buffer.h"

namespace Immortal
{
namespace Metal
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
    bufferHandle{ buffer ? buffer->GetHandle()->retain() : nullptr },
    textureHandle{}
{
    const uint32_t stride = GetByteStride();
    SLASSERT(buffer && stride && GetSize() && "A buffer view requires a valid, non-empty buffer range");
    SLASSERT(!buffer || !stride || GetOffset() % stride == 0 && "A buffer view offset must be aligned to its element stride");

    if (!bufferHandle || !stride || !GetSize() || GetOffset() % stride != 0)
    {
        return;
    }
	if (GetUsage() == ViewUsage::None)
	{
		bufferHandle->release();
		bufferHandle = nullptr;
		return;
	}
	if (GetFormat() == Format::None)
	{
		AddSupportedUsage(GetUsage());
		return;
	}

	const NS::UInteger elementCount = GetSize() / stride;
	const MTL::PixelFormat pixelFormat = GetFormat();
    const NS::UInteger alignment = bufferHandle->device()->minimumTextureBufferAlignmentForPixelFormat(pixelFormat);
	SLASSERT(alignment && "The Metal pixel format cannot be used for a texture-buffer view");
	if (!alignment)
	{
		return;
	}
    const NS::UInteger bytesPerRow = SLALIGN(elementCount * stride, alignment);
	SLASSERT(GetOffset() % alignment == 0 && "A Metal texture-buffer view offset is not aligned");
	SLASSERT(GetOffset() + bytesPerRow <= bufferHandle->length() && "The Metal buffer is too small for an aligned texture-buffer view");
    if (GetOffset() % alignment != 0 || GetOffset() + bytesPerRow > bufferHandle->length())
    {
        return;
    }

    MTL::TextureDescriptor *descriptor = MTL::TextureDescriptor::alloc()->init();
    descriptor->setTextureType(MTL::TextureTypeTextureBuffer);
    descriptor->setPixelFormat(pixelFormat);
    descriptor->setWidth(elementCount);
    descriptor->setResourceOptions(bufferHandle->resourceOptions());
	MTL::TextureUsage usage = MTL::TextureUsageUnknown;
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead))
	{
		usage |= MTL::TextureUsageShaderRead;
	}
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite))
    {
        usage |= MTL::TextureUsageShaderWrite;
    }
    descriptor->setUsage(usage);

	textureHandle = bufferHandle->newTexture(descriptor, GetOffset(), bytesPerRow);
    descriptor->release();
    SLASSERT(textureHandle && "Failed to create a Metal texture-buffer view");
	if (textureHandle)
	{
		AddSupportedUsage(GetUsage());
	}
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
