#include "Swapchain.h"
#include "Device.h"
#include "DescriptorHeap.h"
#include "Queue.h"
#include "Texture.h"
#include "RenderTarget.h"
#include "Window.h"
#include "Memory/MemoryAllocator.h"
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
#include <cstdio>
#endif

namespace Immortal
{
namespace D3D12
{

Swapchain::Swapchain() :
    NonDispatchableHandle{},
    renderTargets{},
    bufferIndex{}
{

}

Swapchain::Swapchain(Device *device, Queue *queue, Window *window, const DXGI_SWAP_CHAIN_DESC1 &desc, SwapchainMode mode, SwapchainHDRMode hdrMode, bool enableHDR) :
    Swapchain{ device, queue, (HWND)window->GetBackendHandle(), desc, mode, hdrMode, enableHDR }
{

}

Swapchain::Swapchain(Device *device, Queue *queue, HWND hWnd, const DXGI_SWAP_CHAIN_DESC1 &desc, SwapchainMode swapchainMode, SwapchainHDRMode requestedHDRMode, bool enableHDR) :
    NonDispatchableHandle{ device }
{
    mode = swapchainMode;
	hdrMode = requestedHDRMode;

    auto dxgiFactory = device->GetDXGIFactory();
    ComPtr<IDXGISwapChain1> swapchain1;
    DX_CHECK(dxgiFactory->CreateSwapChainForHwnd(
        *queue,
        hWnd,
        &desc,
        nullptr,
        nullptr,
        &swapchain1
    ));

    DX_CHECK(swapchain1.As(&handle));

	if (enableHDR)
	{
		constexpr DXGI_COLOR_SPACE_TYPE scRGBColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
		UINT colorSpaceSupport = 0;
		if (SUCCEEDED(handle->CheckColorSpaceSupport(scRGBColorSpace, &colorSpaceSupport)) &&
		    (colorSpaceSupport & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) != 0)
		{
			hdr = SUCCEEDED(handle->SetColorSpace1(scRGBColorSpace));
		}
	}

    renderTargets.resize(desc.BufferCount);
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    memoryProfileBackBufferTokens.resize(desc.BufferCount);
#endif
    CreateRenderTarget();

    DX_CHECK(dxgiFactory->MakeWindowAssociation(hWnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER));
}

Swapchain::~Swapchain()
{
    ClearRenderTarget();
    handle.Reset();
}

void Swapchain::CreateRenderTarget()
{
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    memoryProfileBackBufferTokens.resize(renderTargets.size());
#endif
    for (int i = 0; i < renderTargets.size(); i++)
    {
        ComPtr<ID3D12Resource> resource = nullptr;
        handle->GetBuffer(i, IID_PPV_ARGS(&resource));

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
        const D3D12_RESOURCE_DESC resourceDesc = resource->GetDesc();
        const uint64_t allocationSize = device->Handle()->GetResourceAllocationInfo(0, 1, &resourceDesc).SizeInBytes;
        char description[128]{};
        std::snprintf(description, sizeof(description), "%llux%u dxgi_format=%u",
            static_cast<unsigned long long>(resourceDesc.Width), resourceDesc.Height, static_cast<unsigned>(resourceDesc.Format));
        memoryProfileBackBufferTokens[i] = MemoryProfileRecordExternalAllocation("d3d12.swapchain", allocationSize, description);
#endif

#ifdef _DEBUG
        std::wstring name = L"Swapchain::RenderTarget" + std::to_wstring(i);
        DX_CHECK(resource->SetName(name.c_str()));
#endif

        /* Back buffers start in COMMON; BeginRenderTarget emits COMMON -> RENDER_TARGET. */
        Ref<Texture> texture = new Texture{ device, resource, D3D12_RESOURCE_STATE_COMMON};
        renderTargets[i] = new RenderTarget{  device };
        renderTargets[i]->SetColorAttachment(0, texture);
		renderTargets[i]->BuildRenderTargetView();
    }
}

void MessageCallbackFunc(D3D12_MESSAGE_CATEGORY category, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID ID, LPCSTR pDescription, void *pContext);

void Swapchain::PrepareNextFrame()
{
	device->PollInfoQueue();
    AcquireCurrentBackBufferIndex();
}

void Swapchain::Resize(uint32_t width, uint32_t height)
{
    DXGI_SWAP_CHAIN_DESC desc{};
    DX_CHECK(handle->GetDesc(&desc));

    ClearRenderTarget();
    DX_CHECK(handle->ResizeBuffers(desc.BufferCount, width, height, DXGI_FORMAT_UNKNOWN, desc.Flags));
    CreateRenderTarget();
}

bool Swapchain::IsSystemHDREnabled() const
{
	ComPtr<IDXGIOutput> output;
	if (FAILED(handle->GetContainingOutput(output.GetAddressOf())))
	{
		return false;
	}

	ComPtr<IDXGIOutput6> output6;
	if (FAILED(output.As(&output6)))
	{
		return false;
	}

	DXGI_OUTPUT_DESC1 desc{};
	if (FAILED(output6->GetDesc1(&desc)))
	{
		return false;
	}

	return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 ||
	       desc.ColorSpace == DXGI_COLOR_SPACE_RGB_STUDIO_G2084_NONE_P2020;
}

bool Swapchain::SetHDRMode(SwapchainHDRMode value)
{
	const bool enableHDR = value == SwapchainHDRMode::Enabled ||
	                       (value == SwapchainHDRMode::Automatic && IsSystemHDREnabled());
	hdrMode = value;
	if (enableHDR == hdr)
	{
		return true;
	}

	DXGI_SWAP_CHAIN_DESC1 desc{};
	if (FAILED(handle->GetDesc1(&desc)))
	{
		return false;
	}

	ClearRenderTarget();
	const DXGI_FORMAT targetFormat = enableHDR
	    ? DXGI_FORMAT_R16G16B16A16_FLOAT
	    : DXGI_FORMAT_B8G8R8A8_UNORM;
	HRESULT result = handle->ResizeBuffers(desc.BufferCount, desc.Width, desc.Height, targetFormat, desc.Flags);
	if (FAILED(result))
	{
		CreateRenderTarget();
		return false;
	}

	if (enableHDR)
	{
		constexpr DXGI_COLOR_SPACE_TYPE scRGBColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
		UINT support = 0;
		result = handle->CheckColorSpaceSupport(scRGBColorSpace, &support);
		if (SUCCEEDED(result) && (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) != 0)
		{
			result = handle->SetColorSpace1(scRGBColorSpace);
		}
		else
		{
			result = DXGI_ERROR_UNSUPPORTED;
		}

		if (FAILED(result))
		{
			LOG::WARN("Unable to enable FP16 scRGB presentation (HRESULT 0x{:08x}); restoring the SDR swapchain.", (uint32_t)result);
			HRESULT rollback = handle->ResizeBuffers(
			    desc.BufferCount,
			    desc.Width,
			    desc.Height,
			    DXGI_FORMAT_B8G8R8A8_UNORM,
			    desc.Flags);
			if (FAILED(rollback))
			{
				throw RuntimeException("Unable to restore the SDR swapchain after HDR setup failed");
			}
			handle->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
			hdr = false;
			CreateRenderTarget();
			return false;
		}
	}
	else
	{
		handle->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
	}

	hdr = enableHDR;
	bufferIndex = handle->GetCurrentBackBufferIndex();
	CreateRenderTarget();
	return true;
}

SuperRenderTarget *Swapchain::GetCurrentRenderTarget()
{
    return renderTargets[bufferIndex];
}

void Swapchain::ClearRenderTarget()
{
    for (auto &r : renderTargets)
    {
        r.Reset();
        r = nullptr;
    }

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    for (const uint64_t token : memoryProfileBackBufferTokens)
    {
        MemoryProfileRecordExternalRelease(token);
    }
    memoryProfileBackBufferTokens.clear();
#endif
}

}
}
