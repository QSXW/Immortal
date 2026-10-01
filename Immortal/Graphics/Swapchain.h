#pragma once

#include "Core.h"
#include "Types.h"
#include "Shared/IObject.h"

namespace Immortal
{

class GPUEvent;
class RenderTarget;
class IMMORTAL_API Swapchain : public IObject
{
public:
    using Mode = SwapchainMode;

public:
	virtual ~Swapchain() = default;

    virtual void PrepareNextFrame() = 0;

    virtual void Resize(uint32_t width, uint32_t height) = 0;

    virtual RenderTarget *GetCurrentRenderTarget() = 0;

    virtual bool SetHDRMode(SwapchainHDRMode value)
    {
        hdrMode = value;
        return value != SwapchainHDRMode::Enabled;
    }

    virtual bool SupportsHDR() const
    {
        return false;
    }

    bool IsHDR() const
    {
        return hdr;
    }

    SwapchainHDRMode GetHDRMode() const
    {
        return hdrMode;
    }

protected:
    SwapchainMode mode = SwapchainMode::None;

    bool hdr = false;

    SwapchainHDRMode hdrMode = SwapchainHDRMode::Disabled;
};

using SuperSwapchain = Swapchain;

}
