#include "DescriptorSet.h"
#include "Common.h"
#include "Buffer.h"
#include "BufferView.h"
#include "Texture.h"
#include "TextureView.h"
#include "Sampler.h"
#include "Pipeline.h"

namespace Immortal
{
namespace D3D11
{

DescriptorSet::DescriptorSet(Pipeline *pipeline)
    : pipeline{ pipeline }
{

}

DescriptorSet::~DescriptorSet()
{

}

void DescriptorSet::Set(uint32_t slot, SuperBuffer *_buffer)
{
	Buffer *buffer = InterpretAs<Buffer>(_buffer);
	bufferDescriptorTable[slot] = *buffer;
}

static bool IsUnorderedAccess(D3D_SHADER_INPUT_TYPE type)
{
	switch (type)
	{
	case D3D_SIT_UAV_RWTYPED:
	case D3D_SIT_UAV_RWSTRUCTURED:
	case D3D_SIT_UAV_RWBYTEADDRESS:
	case D3D_SIT_UAV_APPEND_STRUCTURED:
	case D3D_SIT_UAV_CONSUME_STRUCTURED:
	case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
		return true;
	default:
		return false;
	}
}

void DescriptorSet::Set(uint32_t slot, SuperBufferView *_view)
{
	BufferView *view = InterpretAs<BufferView>(_view);
	const bool unorderedAccess = IsUnorderedAccess(pipeline->GetResourceType(slot));
	const ViewUsage requiredUsage = unorderedAccess ? ViewUsage::ShaderWrite : ViewUsage::ShaderRead;
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("D3D11 buffer view does not support the access required by descriptor slot {}", slot);
		return;
	}
	if (unorderedAccess)
	{
		shaderResourceViewTable.erase(slot);
		unorderedAccessViewTable[slot] = view->GetUAV();
	}
	else
	{
		unorderedAccessViewTable.erase(slot);
		shaderResourceViewTable[slot] = view->GetDescriptor();
	}
}

void DescriptorSet::Set(uint32_t slot, SuperTexture *_texture)
{
	Texture *texture = InterpretAs<Texture>(_texture);
	if (IsUnorderedAccess(pipeline->GetResourceType(slot)))
	{
		shaderResourceViewTable.erase(slot);
		unorderedAccessViewTable[slot] = texture->GetUAV();
	}
	else
	{
		unorderedAccessViewTable.erase(slot);
		shaderResourceViewTable[slot] = texture->GetDescriptor();
	}
}

void DescriptorSet::Set(uint32_t slot, SuperTextureView *_view)
{
	TextureView *view = InterpretAs<TextureView>(_view);
	const bool unorderedAccess = IsUnorderedAccess(pipeline->GetResourceType(slot));
	const ViewUsage requiredUsage = unorderedAccess ? ViewUsage::ShaderWrite : ViewUsage::ShaderRead;
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("D3D11 texture view does not support the access required by descriptor slot {}", slot);
		return;
	}
	if (unorderedAccess)
	{
		shaderResourceViewTable.erase(slot);
		unorderedAccessViewTable[slot] = view->GetUAV();
	}
	else
	{
		unorderedAccessViewTable.erase(slot);
		shaderResourceViewTable[slot] = view->GetDescriptor();
	}
}

void DescriptorSet::Set(uint32_t slot, SuperSampler *_sampler)
{
	Sampler *sampler = InterpretAs<Sampler>(_sampler);
	samplerDescriptorTable[slot] = *sampler;
}

}
}
