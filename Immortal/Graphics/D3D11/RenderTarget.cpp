#include "RenderTarget.h"
#include "Device.h"
#include "Texture.h"

namespace Immortal
{
namespace D3D11
{

RenderTarget::RenderTarget() :
    device{},
    width{},
    height{},
    colorFormats{},
    depthFormat{ Format::None },
    sampleCount{ 1 },
    colorAttachments{},
    depthAttachment{}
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
    colorAttachments{},
    depthAttachment{}
{
    if (pColorAttachmentFormats && colorAttachmentCount)
    {
        colorFormats.assign(pColorAttachmentFormats, pColorAttachmentFormats + colorAttachmentCount);
    }
    Construct(width, height);
}

RenderTarget::~RenderTarget()
{
	ClearAttachments();
}

void RenderTarget::Resize(UINT32 width, UINT32 height)
{
    Construct(width, height);
}

SuperTexture *RenderTarget::GetColorAttachment(uint32_t index)
{
	return &colorAttachments[index];
}

SuperTexture *RenderTarget::GetDepthAttachment()
{
	return depthAttachment ? & depthAttachment : nullptr;
}

void RenderTarget::AddColorAttachment(Texture &&texture)
{
	colorAttachments.clear();
	width = texture.GetWidth();
	height = texture.GetHeight();
	colorAttachments.emplace_back(std::move(texture));
}

void RenderTarget::ClearAttachments()
{
	depthAttachment = std::move(Texture{});
	colorAttachments.clear();
}

void RenderTarget::Construct(uint32_t newWidth, uint32_t newHeight)
{
    SLASSERT(device && newWidth && newHeight && "A render target requires a device and non-zero dimensions");
    if (!device || !newWidth || !newHeight)
    {
        return;
    }

    ClearAttachments();
    width = newWidth;
    height = newHeight;

    for (const Format &format : colorFormats)
    {
        colorAttachments.emplace_back(Texture{
            device,
            format,
            width,
            height,
            1,
            1,
            TextureType::ColorAttachment,
            sampleCount
        });
    }

    if (depthFormat != Format::None)
    {
        depthAttachment = Texture{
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
