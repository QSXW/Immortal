#include "RenderTarget.h"
#include "Device.h"
#include "Metal/MTLTexture.hpp"
#include "Texture.h"

namespace Immortal
{
namespace Metal
{

RenderTarget::RenderTarget(Device *device) :
    device{ device },
    width{},
    height{},
    colorFormats{},
    depthFormat{ Format::None },
    sampleCount{ 1 },
    attachments{}
{

}

RenderTarget::RenderTarget(
    Device *device,
    uint32_t width,
    uint32_t height,
    const Format *pColorAttachmentFormats,
    uint32_t colorAttachmentCount,
    Format depthAttachmentFormat,
    uint32_t sampleCount) :
    device{ device },
    width{},
    height{},
    colorFormats{},
    depthFormat{ depthAttachmentFormat },
    sampleCount{ std::max(sampleCount, 1u) },
    attachments{}
{
    if (pColorAttachmentFormats && colorAttachmentCount)
    {
        colorFormats.assign(pColorAttachmentFormats, pColorAttachmentFormats + colorAttachmentCount);
    }
    Construct(width, height);
}

RenderTarget::~RenderTarget()
{

}

void RenderTarget::Resize(UINT32 width, UINT32 height)
{
	Construct(width, height);
}

SuperTexture *RenderTarget::GetColorAttachment(uint32_t index)
{
	return &attachments.color[index];
}

SuperTexture *RenderTarget::GetDepthAttachment()
{
	return attachments.depth ? &attachments.depth : nullptr;
}

void RenderTarget::SetColorAttachment(MTL::Texture *texture)
{
    attachments.color.clear();
    if (!texture)
    {
        width = 0;
        height = 0;
        return;
    }

    width = uint32_t(texture->width());
    height = uint32_t(texture->height());
    attachments.color.emplace_back(std::move(Texture{ texture }));
}

void RenderTarget::Construct(uint32_t newWidth, uint32_t newHeight)
{
    SLASSERT(device && newWidth && newHeight && "A render target requires a device and non-zero dimensions");
    if (!device || !newWidth || !newHeight)
    {
        return;
    }

    attachments.color.clear();
    attachments.depth = {};
    width = newWidth;
    height = newHeight;

    for (const Format &format : colorFormats)
    {
        attachments.color.emplace_back(
            device,
            format,
            width,
            height,
            1,
            1,
            TextureType::ColorAttachment,
            sampleCount);
    }

    if (depthFormat != Format::None)
    {
        attachments.depth = Texture{
            device,
            depthFormat,
            width,
            height,
            1,
            1,
            TextureType::DepthStencilAttachment,
            sampleCount
        };
    }
}

}
}
