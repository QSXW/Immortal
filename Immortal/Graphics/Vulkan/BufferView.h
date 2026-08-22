#pragma once

#include "Common.h"
#include "Graphics/BufferView.h"
#include "Handle.h"

namespace Immortal
{
namespace Vulkan
{

class Buffer;
class Device;
class IMMORTAL_API BufferView : public SuperBufferView, public Handle<VkBufferView>
{
public:
    BufferView(Device *device, Buffer *buffer, Format format, uint32_t byteStride);

	BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description);

    virtual ~BufferView() override;

    VkBufferView GetTexelBufferView() const
    {
        return handle;
    }

    const VkDescriptorBufferInfo &GetDescriptorInfo() const
    {
        return descriptor;
    }

private:
    Device *device;

    VkDescriptorBufferInfo descriptor;
};

}
}
