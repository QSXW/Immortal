#pragma once

#include "Graphics/DescriptorSet.h"
#include "Graphics/BufferView.h"
#include "Graphics/TextureView.h"
#include "Descriptor.h"
#include "Handle.h"

#include <vector>

namespace Immortal
{
namespace D3D12
{

class Device;
class Pipeline;
class DescriptorHeap;
class Texture;
class Buffer;
class IMMORTAL_API DescriptorSet : public SuperDescriptorSet, public NonDispatchableHandle
{
public:
	static constexpr uint32_t MaxDescrpitorHeapType = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER + 1;

	struct TextureBinding
	{
		uint32_t slot;
		Texture *texture;
		D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
	};

	struct BufferBinding
	{
		uint32_t slot;
		Buffer *buffer;
		D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
	};

public:
	DescriptorSet(Device *device, Pipeline *pipeline);

	DescriptorSet(Device *device, uint32_t descriptorCount, D3D12_DESCRIPTOR_HEAP_TYPE type);

    virtual ~DescriptorSet() override;

	virtual void Set(uint32_t slot, SuperBuffer *buffer) override;

	virtual void Set(uint32_t slot, SuperBufferView *view) override;

	virtual void Set(uint32_t slot, SuperTexture *texture) override;

	virtual void Set(uint32_t slot, SuperTextureView *view) override;

	void SetUavMip(uint32_t slot, SuperTexture *texture, uint32_t mipSlice) override;

	virtual void Set(uint32_t slot, SuperSampler *sampler) override;

	void Set(uint32_t slot, D3D12_CPU_DESCRIPTOR_HANDLE descriptor, D3D12_DESCRIPTOR_HEAP_TYPE heapType, D3D12_DESCRIPTOR_RANGE_TYPE rangeType);

public:
	DescriptorHeap *GetDescriptorHeap(D3D12_DESCRIPTOR_HEAP_TYPE type) const
    {
		return descriptorHeaps[type];
    }

	ShaderVisibleDescriptor GetDescriptors(D3D12_DESCRIPTOR_HEAP_TYPE type) const
	{
		return descriptors[type];
	}

	const std::vector<TextureBinding> &GetTextureBindings() const
	{
		return textureBindings;
	}

	const std::vector<BufferBinding> &GetBufferBindings() const
	{
		return bufferBindings;
	}

protected:
	bool ResolveDescriptor(uint32_t slot, D3D12_DESCRIPTOR_RANGE_TYPE *rangeType, uint32_t *descriptorIndex) const;

	bool ResolveDescriptor(uint32_t slot, D3D12_DESCRIPTOR_RANGE_TYPE rangeType, uint32_t *descriptorIndex) const;

	void TrackTextureBinding(uint32_t slot, Texture *texture, D3D12_DESCRIPTOR_RANGE_TYPE rangeType);

	void ClearResourceBinding(uint32_t slot);

protected:
	Pipeline *pipeline;

	DescriptorHeap *descriptorHeaps[MaxDescrpitorHeapType];

    ShaderVisibleDescriptor descriptors[MaxDescrpitorHeapType];

	uint32_t descriptorCount[MaxDescrpitorHeapType];

	std::vector<TextureBinding> textureBindings;
	std::vector<BufferBinding> bufferBindings;
};

}
}
