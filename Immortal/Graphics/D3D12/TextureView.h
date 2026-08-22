#pragma once

#include "Common.h"
#include "Descriptor.h"
#include "Graphics/TextureView.h"
#include "Handle.h"

namespace Immortal
{
namespace D3D12
{

class DescriptorHeap;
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

    virtual ~TextureView() override;

    D3D12_CPU_DESCRIPTOR_HANDLE GetDescriptor(D3D12_DESCRIPTOR_RANGE_TYPE type) const
    {
        if (type == D3D12_DESCRIPTOR_RANGE_TYPE_SRV || type == D3D12_DESCRIPTOR_RANGE_TYPE_UAV)
        {
            return descriptor[type];
        }
        return {};
    }

private:
    Descriptor descriptor;

    DescriptorHeap *descriptorHeap;
};

}
}
