#pragma once

#include "Common.h"
#include "Graphics/TextureView.h"
#include "Handle.h"

namespace Immortal
{
namespace Vulkan
{

class Device;
class Texture;
class IMMORTAL_API TextureView : public SuperTextureView, public Handle<VkImageView>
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

    VkDescriptorImageInfo GetDescriptorInfo(VkDescriptorType descriptorType) const;

private:
    Device *device;

    VkImageView storageHandle;
};

}
}
