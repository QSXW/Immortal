#pragma once

#include "Common.h"
#include "Resource.h"
#include "Descriptor.h"
#include "DescriptorHeap.h"
#include "Graphics/Swapchain.h"

namespace Immortal
{

class Window;
namespace D3D12
{

class GPUEvent;
class Queue;
class RenderContext;
class Device;
class DescriptorHeap;
class RenderTarget;
class IMMORTAL_API Swapchain : public SuperSwapchain, public NonDispatchableHandle
{
public:
    enum class BitDepth
    {
        _8  = 0,
        _10,
        _16,
        Count
    };

    static inline constexpr UINT64 SWAP_CHAIN_BUFFER_COUNT = 3;

    using Primitive = IDXGISwapChain4;
    D3D_OPERATOR_HANDLE()
    D3D_SWAPPABLE(Swapchain)

public:
    Swapchain();

    Swapchain(Device *device, Queue *queue, Window *window, const DXGI_SWAP_CHAIN_DESC1 &desc, SwapchainMode mode, SwapchainHDRMode hdrMode, bool enableHDR);

    Swapchain(Device *device, Queue *queue, HWND hWnd, const DXGI_SWAP_CHAIN_DESC1 &desc, SwapchainMode mode, SwapchainHDRMode hdrMode, bool enableHDR);

    virtual ~Swapchain() override;

    virtual void PrepareNextFrame() override;

    virtual void Resize(uint32_t width, uint32_t height) override;

    virtual SuperRenderTarget *GetCurrentRenderTarget() override;

    virtual bool SetHDRMode(SwapchainHDRMode value) override;

    virtual bool SupportsHDR() const override
    {
        return true;
    }

    void CreateRenderTarget();

    void ClearRenderTarget();

public:
    void Present()
    {
		DX_CHECK(Present((UINT) mode, 0));
    }

    void ResizeBuffers(UINT width, UINT height, DXGI_FORMAT newFormat, UINT flags, UINT bufferCount = 0)
    {
        DX_CHECK(handle->ResizeBuffers(
            bufferCount,
            width,
            height,
            newFormat,
            flags
        ));
    }

    UINT AcquireCurrentBackBufferIndex()
    {
        bufferIndex = handle->GetCurrentBackBufferIndex();
        return bufferIndex;
    }

    uint32_t GetCurrentFrameIndex() const
    {
        return bufferIndex;
    }

    void AccessBackBuffer(UINT index, ID3D12Resource **pRenderTarget)
    {
        DX_CHECK(handle->GetBuffer(index, IID_PPV_ARGS(pRenderTarget)));
    }

    void SetMaximumFrameLatency(UINT maxLatency)
    {
        DX_CHECK(handle->SetMaximumFrameLatency(maxLatency));
    }

    HANDLE FrameLatencyWaitableObject()
    {
        return handle->GetFrameLatencyWaitableObject();
    }

    ComPtr<IDXGISwapChain1> Handle()
    {
        return handle;
    }

    HRESULT Present(UINT syncInterval, UINT flags)
    {
        return handle->Present(syncInterval, flags);
    }

    bool CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE colorSpace, UINT *pSupport)
    {
        return SUCCEEDED(handle->CheckColorSpaceSupport(colorSpace, pSupport));
    }

    void Set(DXGI_COLOR_SPACE_TYPE colorSpace)
    {
        DX_CHECK(handle->SetColorSpace1(colorSpace));
    }

    void Set(DXGI_HDR_METADATA_TYPE type, UINT size, void *pMetaData)
    {
        DX_CHECK(handle->SetHDRMetaData(type, size, pMetaData));
    }

    void GetDesc(DXGI_SWAP_CHAIN_DESC1 *desc)
    {
        handle->GetDesc1(desc);
    }

    void Swap(Swapchain &other)
    {
        NonDispatchableHandle::Swap(other);
        std::swap(mode,          other.mode         );
        std::swap(hdr,           other.hdr          );
        std::swap(hdrMode,       other.hdrMode      );
        std::swap(renderTargets, other.renderTargets);
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
        std::swap(memoryProfileBackBufferTokens, other.memoryProfileBackBufferTokens);
#endif
        std::swap(bufferIndex,   other.bufferIndex  );
    }

protected:
    bool IsSystemHDREnabled() const;

    std::vector<URef<RenderTarget>> renderTargets;

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    std::vector<uint64_t> memoryProfileBackBufferTokens;
#endif

    uint32_t bufferIndex = 0;
};

}
}
