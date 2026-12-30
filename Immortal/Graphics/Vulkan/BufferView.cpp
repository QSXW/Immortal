#include "BufferView.h"

#include "Buffer.h"
#include "Device.h"
#include "Shared/Log.h"

namespace Immortal
{
namespace Vulkan
{

BufferView::BufferView(Device *device, Buffer *buffer, Format format, uint32_t byteStride) :
	BufferView{ device, buffer, BufferViewDescription{
		.format = format,
		.byteStride = byteStride,
	} }
{

}

BufferView::BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description) :
    SuperBufferView{ buffer, description },
    Handle{},
    device{ device },
    descriptor{}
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
		return;
	}

    descriptor = {
        .buffer = *buffer,
		.offset = GetOffset(),
		.range = GetSize(),
    };
	const VkBufferUsageFlags bufferUsage = buffer->GetUsage();
	const bool texel = GetFormat() != Format::None;
	ViewUsage supportedUsage = ViewUsage::None;
	const VkBufferUsageFlags readUsage = texel ? VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT :
	                                             VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	const VkBufferUsageFlags writeUsage = texel ? VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT : VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead) && (bufferUsage & readUsage))
	{
		supportedUsage |= ViewUsage::ShaderRead;
	}
	else if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead))
	{
		LOG::ERR("Vulkan buffer was not created for a shader-readable view");
	}
	if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite) && (bufferUsage & writeUsage))
	{
		supportedUsage |= ViewUsage::ShaderWrite;
	}
	else if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite))
	{
		LOG::ERR("Vulkan buffer was not created for a shader-writable view");
	}
	if (supportedUsage == ViewUsage::None)
	{
		return;
	}

	if (texel)
    {
        const VkDeviceSize range = GetSize();
        SLASSERT(range && "A typed buffer view requires at least one complete element");
        if (!range)
        {
            return;
        }

        VkBufferViewCreateInfo createInfo{
            .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = {},
            .buffer = *buffer,
			.format = GetFormat(),
			.offset = GetOffset(),
            .range = range,
        };
        Check(device->CreateBufferView(&createInfo, &handle));
    }
	AddSupportedUsage(supportedUsage);
}

BufferView::~BufferView()
{
    if (device && handle)
    {
        device->DestroyBufferView(handle, nullptr);
        handle = VK_NULL_HANDLE;
    }
}

}
}
