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

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		if (!Supports(usage))
		{
			return nullptr;
		}
		return GetFormat() == Format::None ? ToAnonymousHandle(descriptor.buffer) : ToAnonymousHandle(handle);
	}

	VkBuffer GetBufferHandle() const
	{
		return IsValid() ? descriptor.buffer : VK_NULL_HANDLE;
	}

    VkBufferView GetTexelBufferView() const
    {
		return IsValid() ? handle : VK_NULL_HANDLE;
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
