#pragma once

#include "Graphics/Texture.h"

#include "Common.h"
#include "Descriptor.h"
#include "Resource.h"
#include "Handle.h"

namespace Immortal
{
namespace D3D12
{

class Device;
class RenderContext;
class IMMORTAL_API Texture : public SuperTexture, public Resource, public NonDispatchableHandle
{
public:
    using Super = SuperTexture;

public:
	Texture(Device *device, const ComPtr<ID3D12Resource> &, D3D12_RESOURCE_STATES state);

    Texture(Device *device, Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type, uint32_t sampleCount = 1, const ClearValue *pOptimizedClearValue = nullptr);

    virtual ~Texture() override;

    virtual void SetName(const char *name) override;

    D3D12_CPU_DESCRIPTOR_HANDLE GetDescriptor(uint32_t subresource = 0);

    D3D12_CPU_DESCRIPTOR_HANDLE GetUAVDescriptor(uint32_t subresource);

public:
    DXGI_FORMAT GetFormat() const
    {
		return format;
    }

protected:
	void Construct(Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type, uint32_t sampleCount, const ClearValue *pOptimizedClearValue = nullptr);

    void ConstructShaderResourceView();

    void ConstructDepthShaderResourceView();

protected:
    DXGI_FORMAT format;

    Descriptor descriptor;

    Descriptor uav;

    DescriptorHeap *descriptorHeap;

    DescriptorHeap *uavDescriptorHeap;
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
	uint64_t memoryProfileToken = 0;
#endif
};

}
}
