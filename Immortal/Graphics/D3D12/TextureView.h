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

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		D3D12_CPU_DESCRIPTOR_HANDLE nativeHandle{};
		if (usage == ViewUsage::ShaderRead)
		{
			nativeHandle = GetShaderResourceView();
		}
		else if (usage == ViewUsage::ShaderWrite)
		{
			nativeHandle = GetUnorderedAccessView();
		}
		return reinterpret_cast<Anonymous>(nativeHandle.ptr);
	}

    D3D12_CPU_DESCRIPTOR_HANDLE GetDescriptor(D3D12_DESCRIPTOR_RANGE_TYPE type) const
    {
		if (type == D3D12_DESCRIPTOR_RANGE_TYPE_SRV)
        {
			return GetShaderResourceView();
        }
		if (type == D3D12_DESCRIPTOR_RANGE_TYPE_UAV)
		{
			return GetUnorderedAccessView();
		}
        return {};
    }

	D3D12_CPU_DESCRIPTOR_HANDLE GetShaderResourceView() const
	{
		if (Supports(ViewUsage::ShaderRead))
		{
			return descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_SRV];
		}
		return {};
	}

	D3D12_CPU_DESCRIPTOR_HANDLE GetUnorderedAccessView() const
	{
		if (Supports(ViewUsage::ShaderWrite))
		{
			return descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_UAV];
		}
		return {};
	}

private:
    Descriptor descriptor;

    DescriptorHeap *descriptorHeap;
};

}
}
