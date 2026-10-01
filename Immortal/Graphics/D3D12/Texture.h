#pragma once

#include "Graphics/Texture.h"

#include "Common.h"
#include "Descriptor.h"
#include "Resource.h"
#include "Handle.h"

#include <memory>
#include <utility>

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
	Texture(Device *device,
		const ComPtr<ID3D12Resource> &resource,
		Format format,
		uint32_t width,
		uint32_t height,
		uint32_t planeSlice,
		uint32_t arraySlice,
		IObject *keepAlive,
		D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON);
	Texture(Device *device,
		const ComPtr<ID3D12Resource> &resource,
		Format format,
		uint32_t width,
		uint32_t height,
		uint32_t strideBytes,
		uint64_t offsetBytes,
		uint64_t sizeBytes,
		D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON);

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

	const Format &GetEngineFormat() const
	{
		return Super::GetFormat();
	}

	uint32_t GetViewPlaneSlice() const
	{
		return viewPlaneSlice;
	}

	uint32_t GetViewArraySlice() const
	{
		return viewArraySlice;
	}

	bool IsExternalPlaneView() const
	{
		return externalPlaneView;
	}

	bool IsLinearBufferView() const override
	{
		return linearBufferView;
	}

	uint32_t GetLinearStrideBytes() const override
	{
		return linearStrideBytes;
	}

	uint64_t GetLinearOffsetBytes() const
	{
		return linearOffsetBytes;
	}

	uint64_t GetLinearSizeBytes() const
	{
		return linearSizeBytes;
	}

	// Keeps the producer AVFrame alive while a view is consumed by a later
	// graphics queue submission. This is separate from the legacy IObject
	// keep-alive used by Picture-backed views.
	void SetExternalLifetime(std::shared_ptr<void> lifetime)
	{
		externalLifetime = std::move(lifetime);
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

	Ref<IObject> externalKeepAlive;
	std::shared_ptr<void> externalLifetime;

	uint32_t viewPlaneSlice = 0;
	uint32_t viewArraySlice = 0;
	bool externalPlaneView = false;
	bool linearBufferView = false;
	uint32_t linearStrideBytes = 0;
	uint64_t linearOffsetBytes = 0;
	uint64_t linearSizeBytes = 0;

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
	uint64_t memoryProfileToken = 0;
#endif
};

}
}
