#include "BufferView.h"

#include "Buffer.h"
#include "Device.h"

namespace Immortal
{
namespace Vulkan
{

BufferView::BufferView(Device *device, Buffer *buffer, Format format, uint32_t byteStride) :
    SuperBufferView{ buffer, format, format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride },
    Handle{},
    device{ device },
    descriptor{}
{
    const uint32_t stride = format != Format::None ? uint32_t(format.GetTexelSize()) : byteStride;
    SLASSERT(buffer && stride && "A buffer view requires a valid buffer and byte stride");
    if (!buffer || !stride)
    {
        return;
    }

    SLASSERT(buffer->GetSize() >= stride && "A buffer view requires at least one complete element");
    if (buffer->GetSize() < stride)
    {
        return;
    }

    descriptor = {
        .buffer = *buffer,
        .offset = 0,
        .range = buffer->GetSize(),
    };

    if (format != Format::None)
    {
        const VkDeviceSize range = VkDeviceSize(buffer->GetSize() / stride * stride);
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
            .format = format,
            .offset = 0,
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
