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

    if (GetFormat() != Format::None)
    {
		const VkBufferUsageFlags bufferUsage = buffer->GetUsage();
		if (HasViewUsage(GetUsage(), ViewUsage::ShaderRead) && !(bufferUsage & VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT))
		{
			LOG::ERR("Vulkan buffer was not created for a shader-readable texel view");
			return;
		}
		if (HasViewUsage(GetUsage(), ViewUsage::ShaderWrite) && !(bufferUsage & VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT))
		{
			LOG::ERR("Vulkan buffer was not created for a shader-writable texel view");
			return;
		}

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
