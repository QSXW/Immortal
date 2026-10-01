#include "DescriptorSet.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "Buffer.h"
#include "BufferView.h"
#include "Texture.h"
#include "TextureView.h"
#include "Sampler.h"
#include "Pipeline.h"

namespace Immortal
{
namespace D3D12
{

static __forceinline void SetDescriptorSlot(DescriptorSet *descriptorSet, Descriptor baseDescriptor, uint32_t slot, D3D12_CPU_DESCRIPTOR_HANDLE descriptor, D3D12_DESCRIPTOR_HEAP_TYPE heapType)
{
	auto device = descriptorSet->GetDevice();
	device->CopyDescriptors(1, baseDescriptor[slot], descriptor, heapType);
}

DescriptorSet::DescriptorSet(Device *device, Pipeline *pipeline) :
	NonDispatchableHandle{ device },
    descriptorHeaps{},
    descriptors{},
    descriptorCount{},
	pipeline{ pipeline },
	textureBindings{}
{
	for (uint32_t i = 0; i < SL_ARRAY_LENGTH(descriptorHeaps); i++)
	{
		D3D12_DESCRIPTOR_HEAP_TYPE type = (D3D12_DESCRIPTOR_HEAP_TYPE)i;
		descriptorCount[i] = pipeline->GetDescriptorCount(type);
		if (descriptorCount[i] > 0)
		{
			device->AllocateShaderVisibleDescriptor(
				type,
				&descriptorHeaps[type],
				&descriptors[type],
			    descriptorCount[i]);
		}
	}
}

DescriptorSet::DescriptorSet(Device *device, uint32_t descriptorCount, D3D12_DESCRIPTOR_HEAP_TYPE type) :
    NonDispatchableHandle{device},
    descriptorHeaps{},
    descriptors{},
    descriptorCount{descriptorCount},
	pipeline{},
	textureBindings{}
{
	if (descriptorCount > 0)
	{
		device->AllocateShaderVisibleDescriptor(
		    type,
		    &descriptorHeaps[type],
		    &descriptors[type],
		    descriptorCount);
	}
}

DescriptorSet::~DescriptorSet()
{
	for (uint32_t i = 0; i < SL_ARRAY_LENGTH(descriptorHeaps); i++)
	{
		if (descriptorHeaps[i])
		{
			device->FreeShaderVisibleDescriptor((D3D12_DESCRIPTOR_HEAP_TYPE)i, descriptorHeaps[i], descriptors[i].descriptor, descriptorCount[i]);
		}
	}
}

bool DescriptorSet::ResolveDescriptor(uint32_t slot, D3D12_DESCRIPTOR_RANGE_TYPE *rangeType, uint32_t *descriptorIndex) const
{
	if (!pipeline || !pipeline->GetDescriptorBinding(slot, rangeType, descriptorIndex))
	{
		LOG::ERR("D3D12 descriptor slot {} is not declared by the pipeline", slot);
		return false;
	}

	return true;
}

bool DescriptorSet::ResolveDescriptor(uint32_t slot, D3D12_DESCRIPTOR_RANGE_TYPE rangeType, uint32_t *descriptorIndex) const
{
	if (!pipeline)
	{
		LOG::ERR("D3D12 descriptor slot {} has no pipeline metadata", slot);
		return false;
	}

	if (rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER)
	{
		if (pipeline->GetDescriptorIndex(rangeType, slot, descriptorIndex))
		{
			return true;
		}
	}
	else
	{
		D3D12_DESCRIPTOR_RANGE_TYPE reflectedRangeType;
		if (pipeline->GetDescriptorBinding(slot, &reflectedRangeType, descriptorIndex) && reflectedRangeType == rangeType)
		{
			return true;
		}
	}

	LOG::ERR("D3D12 descriptor slot {} does not match range type {}", slot, uint32_t(rangeType));
	return false;
}

void DescriptorSet::Set(uint32_t slot, SuperBuffer *buffer)
{
	ClearResourceBinding(slot);
	constexpr auto type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, &rangeType, &descriptorIndex))
	{
		return;
	}
	auto descriptor = InterpretAs<Buffer>(buffer)->GetDescriptor();
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, D3D12_CPU_DESCRIPTOR_HANDLE(descriptor[rangeType]), type);
	bufferBindings.push_back({ slot, InterpretAs<Buffer>(buffer), rangeType });
}

void DescriptorSet::Set(uint32_t slot, SuperBufferView *view)
{
	ClearResourceBinding(slot);
	constexpr auto type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, &rangeType, &descriptorIndex))
	{
		return;
	}
	if (rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_CBV)
	{
		LOG::ERR("D3D12 descriptor slot {} does not accept a buffer view", slot);
		return;
	}
	BufferView *bufferView = InterpretAs<BufferView>(view);
	const ViewUsage requiredUsage = rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_UAV ? ViewUsage::ShaderWrite : ViewUsage::ShaderRead;
	if (!bufferView || !bufferView->Supports(requiredUsage))
	{
		LOG::ERR("D3D12 buffer view does not support the access required by descriptor slot {}", slot);
		return;
	}
	D3D12_CPU_DESCRIPTOR_HANDLE descriptorHandle = bufferView->GetDescriptor(rangeType);
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, descriptorHandle, type);
	bufferBindings.push_back({ slot, InterpretAs<Buffer>(bufferView->GetBuffer()), rangeType });
}

void DescriptorSet::Set(uint32_t slot, SuperTexture *_texture)
{
	ClearResourceBinding(slot);
	Texture *texture = InterpretAs<Texture>(_texture);
	constexpr auto type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;

	D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, &rangeType, &descriptorIndex) || rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_CBV)
	{
		LOG::ERR("D3D12 descriptor slot {} does not accept a texture", slot);
		return;
	}
	D3D12_CPU_DESCRIPTOR_HANDLE descriptorHandle = rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_UAV ? texture->GetUAVDescriptor(0) : texture->GetDescriptor();
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, descriptorHandle, type);
	TrackTextureBinding(slot, texture, rangeType);
}

void DescriptorSet::Set(uint32_t slot, SuperTextureView *_view)
{
	ClearResourceBinding(slot);
	TextureView *view = InterpretAs<TextureView>(_view);
	constexpr auto type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, &rangeType, &descriptorIndex) || rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_CBV)
	{
		LOG::ERR("D3D12 descriptor slot {} does not accept a texture view", slot);
		return;
	}
	const ViewUsage requiredUsage = rangeType == D3D12_DESCRIPTOR_RANGE_TYPE_UAV ? ViewUsage::ShaderWrite : ViewUsage::ShaderRead;
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("D3D12 texture view does not support the access required by descriptor slot {}", slot);
		return;
	}
	Texture *texture = InterpretAs<Texture>(view->GetTexture());
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, view->GetDescriptor(rangeType), type);
	TrackTextureBinding(slot, texture, rangeType);
}

void DescriptorSet::SetUavMip(uint32_t slot, SuperTexture *_texture, uint32_t mipSlice)
{
	ClearResourceBinding(slot);
	Texture *texture = InterpretAs<Texture>(_texture);
	constexpr auto type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, D3D12_DESCRIPTOR_RANGE_TYPE_UAV, &descriptorIndex))
	{
		return;
	}
	const uint32_t maxMip = texture->GetMipLevels() > 0u ? (uint32_t)texture->GetMipLevels() - 1u : 0u;
	const uint32_t mip = mipSlice > maxMip ? maxMip : mipSlice;
	D3D12_CPU_DESCRIPTOR_HANDLE descriptorHandle = texture->GetUAVDescriptor(mip);
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, descriptorHandle, type);
	TrackTextureBinding(slot, texture, D3D12_DESCRIPTOR_RANGE_TYPE_UAV);
}

void DescriptorSet::TrackTextureBinding(uint32_t slot, Texture *texture, D3D12_DESCRIPTOR_RANGE_TYPE rangeType)
{
	for (auto &binding : textureBindings)
	{
		if (binding.slot == slot)
		{
			binding.texture = texture;
			binding.rangeType = rangeType;
			return;
		}
	}

	textureBindings.push_back({ slot, texture, rangeType });
}

void DescriptorSet::ClearResourceBinding(uint32_t slot)
{
	for (auto it = textureBindings.begin(); it != textureBindings.end(); ++it)
	{
		if (it->slot == slot)
		{
			textureBindings.erase(it);
			break;
		}
	}
	for (auto it = bufferBindings.begin(); it != bufferBindings.end(); ++it)
	{
		if (it->slot == slot)
		{
			bufferBindings.erase(it);
			break;
		}
	}
}

void DescriptorSet::Set(uint32_t slot, SuperSampler *sampler)
{
	constexpr auto type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, &descriptorIndex))
	{
		return;
	}
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, D3D12_CPU_DESCRIPTOR_HANDLE(InterpretAs<Sampler>(sampler)->GetDescriptor()), type);
}

void DescriptorSet::Set(uint32_t slot, D3D12_CPU_DESCRIPTOR_HANDLE descriptor, D3D12_DESCRIPTOR_HEAP_TYPE type, D3D12_DESCRIPTOR_RANGE_TYPE rangeType)
{
	if (rangeType != D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER)
		ClearResourceBinding(slot);
	uint32_t descriptorIndex;
	if (!ResolveDescriptor(slot, rangeType, &descriptorIndex))
	{
		return;
	}
	SetDescriptorSlot(this, descriptors[type], descriptorIndex, descriptor, type);
}

}
}
