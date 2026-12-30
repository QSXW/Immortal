#pragma once

#include "Common.h"
#include "Descriptor.h"
#include "Graphics/RenderTarget.h"
#include "Algorithm/LightArray.h"
#include "Texture.h"

namespace Immortal
{
namespace D3D11
{

class Device;
class IMMORTAL_API RenderTarget : public SuperRenderTarget
{
public:
    using Super = SuperRenderTarget;
    D3D11_SWAPPABLE(RenderTarget)

public:
    RenderTarget();

    RenderTarget(
        Device *device,
        uint32_t width,
        uint32_t height,
        const Format *pColorAttachmentFormats,
        uint32_t colorAttachmentCount,
        Format depthAttachmentFormat,
        uint32_t sampleCount);

    virtual ~RenderTarget() override;

	virtual void Resize(uint32_t width, uint32_t height) override;

	SuperTexture *GetColorAttachment(uint32_t index) override;

	SuperTexture *GetDepthAttachment() override;

    void AddColorAttachment(Texture &&texture);

    void ClearAttachments();

public:
    const LightArray<Texture> &GetColorAttachments() const
    {
        return colorAttachments;
    }

    const Texture &InternalGetDepthAttachment() const
    {
        return depthAttachment;
    }

    void Swap(RenderTarget &other)
    {
        std::swap(colorAttachments, other.colorAttachments);
        std::swap(depthAttachment,  other.depthAttachment );
        std::swap(device,           other.device          );
        std::swap(width,            other.width           );
        std::swap(height,           other.height          );
        std::swap(colorFormats,     other.colorFormats    );
        std::swap(depthFormat,      other.depthFormat     );
        std::swap(sampleCount,      other.sampleCount     );
    }

protected:
    void Construct(uint32_t width, uint32_t height);

protected:
    Device *device;

    uint32_t width;

    uint32_t height;

    std::vector<Format> colorFormats;

    Format depthFormat;

    uint32_t sampleCount;

    LightArray<Texture> colorAttachments;

    Texture depthAttachment;
};

}
}
