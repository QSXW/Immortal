#include "DescriptorSet.h"
#include "Device.h"
#include "Buffer.h"
#include "BufferView.h"
#include "Texture.h"
#include "TextureView.h"
#include "Sampler.h"
#include "Pipeline.h"

namespace Immortal
{
namespace Metal
{

template <class T, class S, class M>
inline void SetTemplate(uint32_t slot, S *s, std::vector<M> &data)
{
	T *t = InterpretAs<T>(s);
	if (slot >= data.size())
	{
		data.resize(slot + 1);
	}
    data[slot] = *t;
}

template <class T, class M>
void SetResource(MTL::RenderCommandEncoder *renderCommandEncoder, const std::vector<M> &data)
{
	for (size_t i = 0; i < data.size(); i++)
	{
		if (data[i])
		{
			if constexpr (std::is_same_v<T, Texture>)
			{
				renderCommandEncoder->setFragmentTexture(data[i], i);
			}
			else if constexpr (std::is_same_v<T, Sampler>)
			{
				renderCommandEncoder->setFragmentSamplerState(data[i], i);
			}
			else if constexpr (std::is_same_v<T, Buffer>)
			{
				renderCommandEncoder->setVertexBuffer(data[i].handle, data[i].offset, i);
				renderCommandEncoder->setFragmentBuffer(data[i].handle, data[i].offset, i);
			}
		}
	}
}

template <class T, class M>
void SetResource(MTL::ComputeCommandEncoder *computeCommandEncoder, const std::vector<M> &data)
{
	for (size_t i = 0; i < data.size(); i++)
	{
		if (data[i])
		{
			if constexpr (std::is_same_v<T, Texture>)
			{
				computeCommandEncoder->setTexture(data[i], i);
			}
			else if constexpr (std::is_same_v<T, Sampler>)
			{
				computeCommandEncoder->setSamplerState(data[i], i);
			}
			else if constexpr (std::is_same_v<T, Buffer>)
			{
				computeCommandEncoder->setBuffer(data[i].handle, data[i].offset, i);
			}
		}
	}
}

DescriptorSet::DescriptorSet(Device *device, Pipeline *pipeline) :
    buffers{},
    textures{},
    samplers{}
{

}

DescriptorSet::~DescriptorSet()
{

}

void DescriptorSet::Set(uint32_t slot, SuperBuffer *_buffer)
{
	Buffer *buffer = InterpretAs<Buffer>(_buffer);
	if (slot >= buffers.size())
	{
		buffers.resize(slot + 1);
	}
	buffers[slot] = {
		.handle = *buffer,
		.offset = 0,
	};
}

void DescriptorSet::Set(uint32_t slot, SuperBufferView *_view)
{
	BufferView *view = InterpretAs<BufferView>(_view);
	if (!view || !view->IsValid())
	{
		LOG::ERR("Cannot bind an invalid Metal buffer view at slot {}", slot);
		return;
	}
	if (view->IsTexelView())
	{
		if (slot >= textures.size())
		{
			textures.resize(slot + 1);
		}
		textures[slot] = view->GetTextureHandle();
		if (slot < buffers.size())
		{
			buffers[slot] = {};
		}
	}
	else
	{
		if (slot >= buffers.size())
		{
			buffers.resize(slot + 1);
		}
		buffers[slot] = {
			.handle = view->GetBufferHandle(),
			.offset = NS::UInteger(view->GetOffset()),
		};
		if (slot < textures.size())
		{
			textures[slot] = nullptr;
		}
	}
}

void DescriptorSet::Set(uint32_t slot, SuperTexture *_texture)
{
	SetTemplate<Texture>(slot, _texture, textures);
}

void DescriptorSet::Set(uint32_t slot, SuperTextureView *_view)
{
	TextureView *view = InterpretAs<TextureView>(_view);
	if (!view || !view->IsValid())
	{
		LOG::ERR("Cannot bind an invalid Metal texture view at slot {}", slot);
		return;
	}
	if (slot >= textures.size())
	{
		textures.resize(slot + 1);
	}
	textures[slot] = view->GetHandle();
}

void DescriptorSet::Set(uint32_t slot, SuperSampler *_sampler)
{
	SetTemplate<Sampler>(slot, _sampler, samplers);
}

void DescriptorSet::Set(MTL::RenderCommandEncoder *renderCommandEncoder)
{
	SetResource<Buffer>(renderCommandEncoder, buffers);
	SetResource<Texture>(renderCommandEncoder, textures);
	SetResource<Sampler>(renderCommandEncoder, samplers);
}

void DescriptorSet::Set(MTL::ComputeCommandEncoder *computeEncodeEncoder)
{
	SetResource<Buffer>(computeEncodeEncoder,  buffers);
	SetResource<Texture>(computeEncodeEncoder, textures);
	SetResource<Sampler>(computeEncodeEncoder, samplers);
}

}
}
