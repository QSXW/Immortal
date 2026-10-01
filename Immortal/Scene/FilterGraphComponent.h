/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#pragma once

#include "Component.h"
#include "Filter/DisplayOrientationFilter.h"
#include "Filter/GaussianBlurFilter.h"
#include "Filter/Lut3DFilter.h"
#include "Filter/ScaleFilter.h"
#include "Filter/Transfer.h"

#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace Immortal
{

struct FilterGraphComponent : public Component
{
public:
	DEFINE_COMPONENT_TYPE(Filter)

	FilterGraphComponent(Device *device = Graphics::GetDevice());

	FilterGraphComponent(const FilterGraphComponent &other);

	~FilterGraphComponent();

    std::shared_ptr<FilterGraphComponent> CreateExecutionSnapshot() const;

	template <class T, class... Args>
	Ref<FilterNode> &Insert(int index, Args &&...args)
	{
		FilterNode *node = new T(device, std::forward<Args>(args)...);
		nodes.insert(nodes.begin() + index, std::move(node));
		return nodes[index];
	}

	template <class T, class... Args>
	Ref<FilterNode> &Emplace(Args &&...args)
	{
		FilterNode *node = new T(device, std::forward<Args>(args)...);
		nodes.emplace_back(node);
		return nodes.back();
	}

	Ref<FilterNode> GetNode(size_t index)
	{
		return nodes[index];
	}

	template <class T>
	void EmplaceBack(Ref<T> &node)
	{
		nodes.emplace_back(node);
	}

	void Merge(FilterGraphComponent &other)
	{
		nodes.insert(nodes.end(), other.nodes.begin(), other.nodes.end());
        // Merging consumes the other graph's complete output. Materialize its
        // boundary here so a later encoder/ICC node receives that encoding.
        if (other.outputTransformNode)
        {
            nodes.emplace_back(other.outputTransformNode);
        }
	}

	size_t GetNodeSize() const
	{
		return nodes.size();
	}

    void Execute(AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread());

	void Execute(const std::vector<Picture> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread());

	void Execute(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread());

	void Execute(FilterGraphComponent &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread());

	// Picture editing uses a float working surface for every image, regardless
	// of the source bit depth.  The graph converts a single packed input before
	// the first node; planar YUV inputs are intentionally left to their explicit
	// YUV->RGB ScaleFilter.
	void SetWorkingTextureFormat(Format format)
	{
		if (workingTextureFormat != format)
		{
			workingFormatNode = nullptr;
			workingInputFormat = Format::None;
            // Storage precision does not change the existing color transforms.
		}
		workingTextureFormat = format;
	}

	void SetAutomaticDisplayTransform(bool value)
	{
		automaticDisplayTransform = value;
	}

    // RAW graphs keep their Bayer input untouched, but can still select the
    // float precision of demosaicing and subsequent RGBA intermediates.
    void SetIntermediateTextureFormat(Format format)
    {
        intermediateTextureFormat = format;
    }

    // Intermediates always have one mip. Disable the final mip chain as well
    // when the graph feeds another compute graph or an encoder, rather than UI.
    void SetOutputMipmaps(bool value)
    {
        outputMipmaps = value;
    }

    // A boundary transform runs once, after every processing node, including
    // nodes appended by a later graph fragment. It participates in the same
    // transient allocation lifetime as ordinary nodes.
    void SetOutputTransform(const Ref<FilterNode> &node)
    {
        outputTransformNode = node;
    }

	Format GetWorkingTextureFormat() const
	{
		return workingTextureFormat;
	}

	void InvalidateRenderedOutput();

    // Only call from an async-compute completion callback. The GPU has then
    // consumed these references, so they may be dropped without queuing the
    // generic Ref<Texture> deferred-release path.
    void ReleaseCompletedOutputs();

	const Ref<Texture> &QueryOutput(size_t filterNodeInstance = 0) const;

	const std::vector<Ref<Texture>> &QueryOutputs() const;

public:
	Device *device;

	TransferNode transferNode;

	std::vector<Ref<FilterNode>> nodes;

    Ref<FilterNode> outputTransformNode;

	size_t maxNodeLength;

	std::vector<Ref<Texture>> output;

	Format workingTextureFormat = Format::None;
    Format intermediateTextureFormat = Format::None;
	Ref<FilterNode> workingFormatNode;
	Format workingInputFormat = Format::None;
	bool automaticDisplayTransform = true;
	bool outputMipmaps = true;
	bool pictureWorkingColorTransformAdded = false;
	bool pictureDisplayTransformAdded = false;

    // Per-submit state prevents a preview frame from recycling a texture that
    // is still owned by an older command batch. Only filters opting into
    // SupportsTransientOutput may release their member output into this pool.
    struct ExecutionResources
    {
        std::vector<Ref<Texture>> reusableTextures;
        std::unordered_set<Texture *> ownedTextures;
        std::unordered_map<Texture *, FilterNode *> producers;
        std::unordered_map<Texture *, TextureType> textureTypes;
    };

    struct CachedTexture
    {
        Ref<Texture> texture;
        TextureType type;
    };

    struct CompletedTextureCache
    {
        std::mutex mutex;
        std::vector<CachedTexture> textures;
        uint32_t sourceWidth = 0;
        uint32_t sourceHeight = 0;
        Format sourceFormat = Format::None;
        uint64_t generation = 0;
    };

    // Only completed, exclusively owned intermediates can be reused across
    // submissions. Published outputs and external sources never enter here.
    std::shared_ptr<CompletedTextureCache> completedTextureCache =
        std::make_shared<CompletedTextureCache>();

    static Ref<Texture> AcquireTexture(
        Device *device,
        ExecutionResources &resources,
        CompletedTextureCache &cache,
        FilterNode *producer,
        Format format,
        uint32_t width,
        uint32_t height,
        uint16_t mipLevels,
        uint16_t arrayLayers,
        TextureType type);
};

}
