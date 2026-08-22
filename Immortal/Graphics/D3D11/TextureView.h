#pragma once

#include "Common.h"
#include "Descriptor.h"
#include "Graphics/TextureView.h"
#include "Handle.h"

namespace Immortal
{
namespace D3D11
{

class Device;
class Texture;
class IMMORTAL_API TextureView : public SuperTextureView, public NonDispatchableHandle
{
public:
    TextureView(
        Device *device,
        Texture *texture,
        uint32_t baseMipLevel,
        uint32_t baseArrayLayer,
        uint32_t mipLevelCount,
        uint32_t arrayLayerCount);

	TextureView(Device *device, Texture *texture, const TextureViewDescription &description);

    virtual ~TextureView() override = default;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		if (usage == ViewUsage::ShaderRead && Supports(usage))
		{
			return descriptor.Handle();
		}
		if (usage == ViewUsage::ShaderWrite && Supports(usage))
		{
			return uav.Handle();
		}
		return nullptr;
	}

	SRV *GetShaderResourceView() const
	{
		return descriptor.Handle();
	}

	UAV *GetUnorderedAccessView() const
	{
		return uav.Handle();
	}

    const Descriptor<SRV> &GetDescriptor() const
    {
        return descriptor;
    }

    const Descriptor<UAV> &GetUAV() const
    {
        return uav;
    }

private:
    Descriptor<SRV> descriptor;

    Descriptor<UAV> uav;
};

}
}
