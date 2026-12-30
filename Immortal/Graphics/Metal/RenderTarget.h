#pragma once

#include "Core.h"
#include "Graphics/RenderTarget.h"

#include "Common.h"
#include "Metal/MTLTexture.hpp"
#include "Texture.h"

namespace Immortal
{
namespace Metal
{

class Device;
class Texture;
class IMMORTAL_API RenderTarget : public SuperRenderTarget
{
public:
    using Super = SuperRenderTarget;
    METAL_SWAPPABLE(RenderTarget)

public:
    RenderTarget(Device *device = nullptr);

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

	virtual SuperTexture *GetColorAttachment(uint32_t index) override;

	virtual SuperTexture *GetDepthAttachment() override;

public:
    void SetColorAttachment(MTL::Texture *texture);

public:
    const std::vector<Texture> &InternalGetColorAttachments() const
    {
		return attachments.color;
    }

    const Texture &InternalGetDepthAttachment() const
    {
		return attachments.depth;
    }

    uint32_t GetWidth() const
    {
		return width;
    }

    uint32_t GetHeight() const
    {
		return height;
    }

    void Swap(RenderTarget &other)
    {
        std::swap(attachments, other.attachments);
        std::swap(device, other.device);
        std::swap(width, other.width);
        std::swap(height, other.height);
        std::swap(colorFormats, other.colorFormats);
        std::swap(depthFormat, other.depthFormat);
        std::swap(sampleCount, other.sampleCount);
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

    struct
    {
        std::vector<Texture> color;

	    Texture depth;
    } attachments;
};

}
}
