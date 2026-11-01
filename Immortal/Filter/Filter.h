/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#pragma once

#include "Graphics/LightGraphics.h"
#include "Render/Graphics.h"

#include <functional>
#include <cstring>
#include <type_traits>
#include <utility>
namespace Immortal
{

class FilterNode : public IObject
{
public:
	using TextureAllocator = std::function<Ref<Texture>(Format, uint32_t, uint32_t, uint16_t, uint16_t, TextureType)>;

	SL_ENABLE_COPY(FilterNode)

public:
    FilterNode() :
	    output{},
	    enabled{true}
    {

    }

    virtual ~FilterNode()
    {
        for (auto &o : output)
        {
			Graphics::ReleaseResource(o);
        }
    }

    FilterNode(const FilterNode &other) :
	    output{ other.output },
	    outputMipmaps{ other.outputMipmaps },
	    outputTextureFormat{ other.outputTextureFormat },
	    enabled{ other.enabled }
    {

    }

    virtual void Preprocess()
    {

    }

    virtual void Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread())
    {

    }

    virtual void PostProcess()
    {

    }

    // UI-owned nodes may change while a worker prepares the next submission.
    // Implementations copy authoring state, never an in-flight output or allocator.
    // A null snapshot means that this node does not support worker execution.
    virtual Ref<FilterNode> CreateExecutionSnapshot() const
    {
        return {};
    }

    // A graph may detach this node's output after the first consumer has been
    // recorded and use the texture as the next destination.  The opt-in is
    // deliberately conservative: each Run/pass must own an immutable descriptor
    // set and snapshot its parameters before returning. Completion tasks retain
    // the pipeline and every bound texture, buffer, view and sampler through the
    // GPU fence; retaining the descriptor alone does not retain its bindings.
    // In-place operations and nodes not following this contract do not opt in.
    virtual bool SupportsTransientOutput() const
    {
        return false;
    }




    virtual bool HasSameExecutionState(const FilterNode &other) const
    {
        return false;
    }



    virtual bool CanCacheExecutionResult() const { return true; }

    virtual const std::vector<Ref<Texture>> &GetOutput() const
    {
		return output;
    }

    void SetOutput(const std::vector<Ref<Texture>> &value)
    {
		output = value;
    }

    // FilterGraphComponent installs a per-execution allocator here.  Filters
    // keep their normal allocation path when they are used on their own, but
    // graph execution can recycle an intermediate texture once its producer
    // has no remaining consumer.
    void SetTextureAllocator(TextureAllocator value)
    {
        textureAllocator = std::move(value);
    }

    // Compute consumers read mip 0. A graph enables the requested mip chain
    // only at its presentation boundary. Return the old policy for nested use.
    bool SetOutputMipmaps(bool value)
    {
        return std::exchange(outputMipmaps, value);
    }

    Format SetOutputTextureFormat(Format value)
    {
        return std::exchange(outputTextureFormat, value);
    }

    Format GetOutputTextureFormat() const { return outputTextureFormat; }

    Format ResolveOutputTextureFormat(Format format) const
    {
        const bool floatRGBA = format == Format::R32G32B32A32_SFLOAT ||
            format == Format::R16G16B16A16_SFLOAT;
        const bool floatPolicy = outputTextureFormat == Format::R32G32B32A32_SFLOAT ||
            outputTextureFormat == Format::R16G16B16A16_SFLOAT;
        return floatRGBA && floatPolicy ? outputTextureFormat : format;
    }

    Ref<Texture> CreateOutputTexture(
        Device *device,
        Format format,
        uint32_t width,
        uint32_t height,
        uint16_t mipLevels = 1,
        uint16_t arrayLayers = 1,
        TextureType type = TextureType::Storage,
        bool exactFormat = false) const
    {
        // Statistics/readback layouts can opt out; integer and planar outputs
        // are never affected by the image-storage precision policy.
        if (!exactFormat)
            format = ResolveOutputTextureFormat(format);
        if (!outputMipmaps)
        {
            mipLevels = 1;
        }
        if (textureAllocator)
        {
            return textureAllocator(format, width, height, mipLevels, arrayLayers, type);
        }
        return device ? Ref<Texture>{ device->CreateTexture(format, width, height, mipLevels, arrayLayers, type) } : Ref<Texture>{};
    }

	void InvalidateOutput()
	{
		for (auto &texture : output)
		{
			Graphics::ReleaseResource(texture);
		}
		output.clear();
	}

    const bool &Enabled() const
    {
		return enabled;
    }

    void Enabled(const bool &v)
    {
		enabled = v;
    }

public:
    void Swap(FilterNode &other)
    {
		output.swap(other.output);
		std::swap(outputMipmaps, other.outputMipmaps);
		std::swap(outputTextureFormat, other.outputTextureFormat);
		std::swap(enabled, other.enabled);
    }

protected:
    template <class T>
    static bool SameParameterBytes(const T &a, const T &b)
    {
        static_assert(std::is_trivially_copyable_v<T>);

        return std::memcmp(&a, &b, sizeof(T)) == 0;
    }

    template <class T>
    static Ref<FilterNode> CopyExecutionSnapshot(const T &source)
    {
        Ref<FilterNode> snapshot{ new T(source) };
        snapshot->SetOutput({});
        snapshot->SetTextureAllocator({});
        return snapshot;
    }

    std::vector<Ref<Texture>> output;

    TextureAllocator textureAllocator;

    bool outputMipmaps = true;

    Format outputTextureFormat = Format::None;

    bool enabled;
};

}
