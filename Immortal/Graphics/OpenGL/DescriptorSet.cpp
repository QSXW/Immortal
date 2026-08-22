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
namespace OpenGL
{

static ViewUsage GetRequiredViewUsage(DescriptorType type)
{
	return type == DescriptorType::StorageBuffer ||
	       type == DescriptorType::Image2D ||
	       type == DescriptorType::ImageBuffer ? ViewUsage::ShaderWrite : ViewUsage::ShaderRead;
}

DescriptorSet::DescriptorSet(Pipeline *pipeline) :
    descriptors{ pipeline->GetDescriptors() },
    sampler{}
{

}

DescriptorSet::~DescriptorSet()
{

}

void DescriptorSet::Set(uint32_t slot, SuperBuffer *_buffer)
{
	if (descriptors.size() <= slot)
	{
		descriptors.resize(slot + 1);
	}

	Buffer *buffer = InterpretAs<Buffer>(_buffer);
	descriptors[slot].handle  = *buffer;
	descriptors[slot].binding = slot;
	descriptors[slot].offset = 0;
	descriptors[slot].size = buffer->GetSize();
	descriptors[slot].type    = (buffer->GetType() & BufferType::Storage) ? DescriptorType::StorageBuffer : DescriptorType::UniformBuffer;
}

void DescriptorSet::Set(uint32_t slot, SuperBufferView *_view)
{
	if (descriptors.size() <= slot)
	{
		descriptors.resize(slot + 1);
	}

	BufferView *view = InterpretAs<BufferView>(_view);
	const ViewUsage requiredUsage = GetRequiredViewUsage(descriptors[slot].type);
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("OpenGL buffer view does not support the access required by descriptor slot {}", slot);
		return;
	}
	const DescriptorType reflectedType = descriptors[slot].type;
	const bool expectsTexelView = reflectedType == DescriptorType::SamplerBuffer || reflectedType == DescriptorType::ImageBuffer;
	const bool expectsBufferView = reflectedType == DescriptorType::UniformBuffer || reflectedType == DescriptorType::StorageBuffer;
	if ((expectsTexelView && !view->IsTexelView()) || (expectsBufferView && view->IsTexelView()))
	{
		LOG::ERR("OpenGL buffer view kind does not match descriptor slot {}", slot);
		return;
	}
	if (view->IsTexelView())
	{
		descriptors[slot].handle = view->GetTextureHandle();
		descriptors[slot].type = descriptors[slot].type == DescriptorType::ImageBuffer ? DescriptorType::ImageBuffer : DescriptorType::SamplerBuffer;
		descriptors[slot].format = view->GetNativeFormat();
	}
	else
	{
		descriptors[slot].handle = view->GetBufferHandle();
		if (!expectsBufferView)
		{
			descriptors[slot].type = DescriptorType::StorageBuffer;
		}
	}
	descriptors[slot].binding = slot;
	descriptors[slot].offset = view->GetOffset();
	descriptors[slot].size = view->GetSize();
}

void DescriptorSet::Set(uint32_t slot, SuperTexture *_texture)
{
	if (descriptors.size() <= slot)
	{
		descriptors.resize(slot + 1);
	}

    Texture *texture = InterpretAs<Texture>(_texture);
	descriptors[slot].handle  = *texture;
	descriptors[slot].binding = slot;
	descriptors[slot].format  = texture->GetFormat();
	descriptors[slot].layered = texture->GetArrayLayers() > 1;
	if (descriptors[slot].type == DescriptorType::None)
	{
		descriptors[slot].type = DescriptorType::SamplerImage2D;
	}
}

void DescriptorSet::Set(uint32_t slot, SuperTextureView *_view)
{
	if (descriptors.size() <= slot)
	{
		descriptors.resize(slot + 1);
	}

	TextureView *view = InterpretAs<TextureView>(_view);
	const ViewUsage requiredUsage = GetRequiredViewUsage(descriptors[slot].type);
	if (!view || !view->Supports(requiredUsage))
	{
		LOG::ERR("OpenGL texture view does not support the access required by descriptor slot {}", slot);
		return;
	}
	descriptors[slot].handle = *view;
	descriptors[slot].binding = slot;
	descriptors[slot].format = view->GetNativeFormat();
	descriptors[slot].layered = view->GetArrayLayerCount() > 1;
	if (descriptors[slot].type == DescriptorType::None)
	{
		descriptors[slot].type = DescriptorType::SamplerImage2D;
	}
}

void DescriptorSet::Set(uint32_t slot, SuperSampler *_sampler)
{
	sampler = *InterpretAs<Sampler>(_sampler);
}

void DescriptorSet::BindDescriptorTable()
{
	for (size_t i = 0;  i < descriptors.size(); i++)
	{
		auto &desciptor = descriptors[i];
		if (!desciptor.handle)
		{
			continue;
		}
		switch (desciptor.type)
		{
			case DescriptorType::UniformBuffer:
				glBindBufferRange(GL_UNIFORM_BUFFER, desciptor.binding, desciptor.handle, GLintptr(desciptor.offset), GLsizeiptr(desciptor.size));
				break;
			case DescriptorType::StorageBuffer:
				glBindBufferRange(GL_SHADER_STORAGE_BUFFER, desciptor.binding, desciptor.handle, GLintptr(desciptor.offset), GLsizeiptr(desciptor.size));
				break;
			case DescriptorType::Sampler:
				glBindSampler(desciptor.binding, desciptor.handle);
				break;
			case DescriptorType::SamplerImage2D:
				glBindTextureUnit(desciptor.binding, desciptor.handle);
				if (sampler)
				{
					glBindSampler(desciptor.binding, sampler);
				}
				break;
			case DescriptorType::Image2D:
				glBindImageTexture(desciptor.binding, desciptor.handle, 0, desciptor.layered, 0, GL_WRITE_ONLY, desciptor.format);
				if (sampler)
				{
					glBindSampler(desciptor.binding, sampler);
				}
				break;
			case DescriptorType::SamplerBuffer:
				glBindTextureUnit(desciptor.binding, desciptor.handle);
				break;
			case DescriptorType::ImageBuffer:
				glBindImageTexture(desciptor.binding, desciptor.handle, 0, GL_FALSE, 0, GL_READ_WRITE, desciptor.format);
				break;
			default:
				break;
		}		
	}
}

}
}
