/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "FilterGraphComponent.h"
#include "Filter/ScaleFilter.h"

#include <algorithm>
#include <stdexcept>

namespace Immortal
{

FilterGraphComponent::FilterGraphComponent(Device *device) :
    device{ device },
    transferNode{},
    nodes{},
    maxNodeLength{}
{
}

FilterGraphComponent::FilterGraphComponent(const FilterGraphComponent &other) :
    device{ other.device },
    transferNode{ other.transferNode },
    nodes{ other.nodes },
    outputTransformNode{ other.outputTransformNode },
    previewBaseNode{ other.previewBaseNode },
    maxNodeLength{ other.maxNodeLength },
    output{ other.output },
    workingTextureFormat{ other.workingTextureFormat },
    intermediateTextureFormat{ other.intermediateTextureFormat },
    workingFormatNode{ other.workingFormatNode },
    workingInputFormat{ other.workingInputFormat },
    automaticDisplayTransform{ other.automaticDisplayTransform },
    outputMipmaps{ other.outputMipmaps },
    pictureWorkingColorTransformAdded{ other.pictureWorkingColorTransformAdded },
    pictureDisplayTransformAdded{ other.pictureDisplayTransformAdded },
    previewCaching{ other.previewCaching },
    completedTextureCache{ other.previewCaching ? other.completedTextureCache : std::make_shared<CompletedTextureCache>() }
{
}

FilterGraphComponent::~FilterGraphComponent()
{
    for (auto &texture : output)
    {
        Graphics::ReleaseResource(texture);
    }
    nodes = {};
}

std::shared_ptr<FilterGraphComponent> FilterGraphComponent::CreateExecutionSnapshot() const
{
    auto snapshot = std::make_shared<FilterGraphComponent>(device);
    snapshot->workingTextureFormat = workingTextureFormat;
    snapshot->intermediateTextureFormat = intermediateTextureFormat;
    snapshot->automaticDisplayTransform = automaticDisplayTransform;
    snapshot->outputMipmaps = outputMipmaps;
    snapshot->pictureWorkingColorTransformAdded = pictureWorkingColorTransformAdded;
    snapshot->pictureDisplayTransformAdded = pictureDisplayTransformAdded;
    // Keep it across parameter snapshots to avoid full-image allocation churn.
    snapshot->completedTextureCache = completedTextureCache;
    snapshot->previewCaching = previewCaching;
    for (const auto &node : nodes)
    {
        if (!node || !node->Enabled())
            continue;
        auto copy = node->CreateExecutionSnapshot();
        if (!copy)
            return {};
        if (node == previewBaseNode)
            snapshot->previewBaseNode = copy;
        snapshot->nodes.emplace_back(std::move(copy));
    }
    if (outputTransformNode && outputTransformNode->Enabled())
    {
        snapshot->outputTransformNode = outputTransformNode->CreateExecutionSnapshot();
        if (!snapshot->outputTransformNode)
            return {};
    }
    return snapshot;
}

void FilterGraphComponent::ReleaseCompletedOutputs()
{
    output.clear();
    transferNode.SetOutput({});
    if (workingFormatNode)
    {
        workingFormatNode->SetTextureAllocator({});
        workingFormatNode->SetOutput({});
    }
    if (outputTransformNode)
    {
        outputTransformNode->SetTextureAllocator({});
        outputTransformNode->SetOutput({});
    }
    for (auto &node : nodes)
    {
        if (node)
        {
            node->SetTextureAllocator({});
            node->SetOutput({});
        }
    }
}

void FilterGraphComponent::Execute(AsyncComputeThread *asyncComputeThread)
{
    std::vector<Ref<Texture>> nextInputs;
    nextInputs.insert(nextInputs.end(), transferNode.GetOutput().begin(), transferNode.GetOutput().end());
    Execute(nextInputs, asyncComputeThread);
}

void FilterGraphComponent::Execute(const std::vector<Picture> &input, AsyncComputeThread *asyncComputeThread)
{
    std::vector<Ref<Texture>> nextInputs;
    const bool previousMipmaps = transferNode.SetOutputMipmaps(outputMipmaps);
    const Format previousFormat = transferNode.SetOutputTextureFormat(
        intermediateTextureFormat != Format::None ? intermediateTextureFormat : workingTextureFormat);
    for (auto &picture : input)
    {
        transferNode.Upload(picture, asyncComputeThread);
        nextInputs.insert(nextInputs.end(), transferNode.GetOutput().begin(), transferNode.GetOutput().end());
    }
    transferNode.SetOutputMipmaps(previousMipmaps);
    transferNode.SetOutputTextureFormat(previousFormat);
    Execute(nextInputs, asyncComputeThread);
}

void FilterGraphComponent::Execute(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread)
{
    if (!asyncComputeThread)
    {
        return;
    }

    const bool cachePreview = previewCaching && input.size() == 1 && input[0];
    transferNode.SetOutput(input);
    std::vector<Ref<Texture>> nextInputs = input;
    auto resources = std::make_shared<ExecutionResources>();
    const auto cache = completedTextureCache;
    uint64_t cacheGeneration = 0;
    if (!input.empty() && input[0])
    {
        std::lock_guard lock{ cache->mutex };
        if (cache->sourceWidth != input[0]->GetWidth() ||
            cache->sourceHeight != input[0]->GetHeight() ||
            cache->sourceFormat != input[0]->GetFormat())
        {
            cache->textures.clear();
            cache->presentationTextures.clear();
            cache->previewSource.Reset();
            cache->previewState.clear();
            cache->baseOutputs.clear();
            cache->baseLength = 0;
            cache->prefixOutputs.clear();
            cache->prefixLength = 0;
            cache->previewOutputs.clear();
            cache->sourceWidth = input[0]->GetWidth();
            cache->sourceHeight = input[0]->GetHeight();
            cache->sourceFormat = input[0]->GetFormat();
            ++cache->generation;
        }
        if (cachePreview && (cache->previewSource != input[0] ||
            cache->previewFormat != workingTextureFormat || cache->previewMipmaps != outputMipmaps))
        {
            cache->previewSource = input[0];
            cache->previewFormat = workingTextureFormat;
            cache->previewMipmaps = outputMipmaps;
            cache->previewState.clear();
            cache->baseOutputs.clear();
            cache->baseLength = 0;
            cache->prefixOutputs.clear();
            cache->prefixLength = 0;
            cache->previewOutputs.clear();
            ++cache->generation;
        }
        cacheGeneration = cache->generation;
    }
    std::vector<Ref<FilterNode>> executionNodes = nodes;
    std::unordered_set<Texture *> writtenOutputs;

    // Normalize a single packed source through a persistent ScaleFilter.
    // Planar YUV inputs retain their explicit plane conversion.
    if (workingTextureFormat != Format::None && nextInputs.size() == 1 && nextInputs[0])
    {
        const Format inputFormat = nextInputs[0]->GetFormat();
        if (inputFormat != workingTextureFormat)
        {
            if (!workingFormatNode || workingInputFormat != inputFormat)
            {
                workingFormatNode = Ref<FilterNode>{ new ScaleFilter(
                    device, inputFormat, workingTextureFormat, 0, 0,
                    ColorSpace::BT709, false) };
                workingInputFormat = inputFormat;
            }
            executionNodes.insert(executionNodes.begin(), workingFormatNode);
        }
    }

    if (outputTransformNode)
    {
        executionNodes.emplace_back(outputTransformNode);
    }
    size_t firstExecutionNode = 0;
    size_t baseLength = 0;
    std::vector<Ref<Texture>> baseOutputs;
    size_t checkpointLength = 0;
    std::vector<Ref<Texture>> checkpointOutputs;
    std::vector<Ref<FilterNode>> previewState;
    if (cachePreview)
    {
        executionNodes.erase(std::remove_if(executionNodes.begin(), executionNodes.end(),
            [](const Ref<FilterNode> &node) { return !node || !node->Enabled(); }), executionNodes.end());
        const auto baseNode = std::find(executionNodes.begin(), executionNodes.end(), previewBaseNode);
        if (baseNode != executionNodes.end())
            baseLength = static_cast<size_t>(baseNode - executionNodes.begin()) + 1;
        for (const auto &node : executionNodes)
            previewState.push_back(node->CreateExecutionSnapshot());
        std::lock_guard lock{cache->mutex};
        size_t commonPrefix = 0;
        while (commonPrefix < previewState.size() && commonPrefix < cache->previewState.size() &&
            previewState[commonPrefix] && cache->previewState[commonPrefix] &&
            previewState[commonPrefix]->SupportsTransientOutput() &&
            previewState[commonPrefix]->HasSameExecutionState(*cache->previewState[commonPrefix]))
            ++commonPrefix;
        const bool reusableBase = baseLength > 0 && cache->baseLength == baseLength &&
            commonPrefix >= baseLength && !cache->baseOutputs.empty();
        if (commonPrefix == executionNodes.size() && commonPrefix == cache->previewState.size() &&
            (baseLength == 0 || reusableBase) && !cache->previewOutputs.empty())
        {
            output = cache->previewOutputs;
            return;
        }
        checkpointLength = std::min(commonPrefix, executionNodes.empty() ? size_t{} : executionNodes.size() - 1);
        if (reusableBase)
        {
            firstExecutionNode = baseLength;
            nextInputs = baseOutputs = cache->baseOutputs;
            if (checkpointLength == baseLength)
                checkpointOutputs = nextInputs;
        }
        if (cache->prefixLength > 0 && cache->prefixLength >= firstExecutionNode &&
            cache->prefixLength <= checkpointLength && !cache->prefixOutputs.empty() &&
            (baseLength == 0 || reusableBase || cache->prefixLength < baseLength))
        {
            firstExecutionNode = cache->prefixLength;
            nextInputs = cache->prefixOutputs;
            if (checkpointLength == firstExecutionNode)
                checkpointOutputs = nextInputs;
        }
    }
    // Release every prior transient owner before the first cache lookup.
    // Neutral nodes can all retain the same forwarded texture; clearing only
    // the current producer made an otherwise completed cache entry unusable.
    for (const auto &node : executionNodes)
    {
        if (node && node->SupportsTransientOutput())
        {
            node->SetOutput({});
        }
    }
    const bool automaticBarriers = device && device->GetBackendAPI() == BackendAPI::D3D12;
    const auto lastEnabled = std::find_if(executionNodes.rbegin(), executionNodes.rend(),
        [](const Ref<FilterNode> &node) { return node && node->Enabled(); });
    const size_t displayProducerIndex = outputMipmaps && lastEnabled != executionNodes.rend()
        ? static_cast<size_t>(lastEnabled.base() - executionNodes.begin() - 1)
        : executionNodes.size();
    const auto executeNode = [&](const Ref<FilterNode> &node, bool displayOutput)
    {
        if (!node)
        {
            return;
        }

        const bool transient = node->SupportsTransientOutput();
        if (transient)
        {
            // Opt-in filters snapshot their task resources in Run(). Clearing
            // here guarantees a new destination for every in-flight frame.
            node->SetOutput({});
            node->SetTextureAllocator([
                this,
                resources,
                cache,
                producer = node.Get()](Format format, uint32_t width, uint32_t height,
                    uint16_t mipLevels, uint16_t arrayLayers, TextureType type) {
                return AcquireTexture(device, *resources, *cache, producer, format, width, height,
                    mipLevels, arrayLayers, type);
            });
        }
        else
        {
            node->SetTextureAllocator({});
        }

        if (!node->Enabled())
        {
            node->SetTextureAllocator({});
            return;
        }

        const bool previousMipmaps = node->SetOutputMipmaps(displayOutput);
        const Format previousFormat = node->SetOutputTextureFormat(
            intermediateTextureFormat != Format::None ? intermediateTextureFormat : workingTextureFormat);
        if (profileCallback)
            profileCallback("node", node.Get(), true, asyncComputeThread);
        node->Preprocess();
        node->Run(nextInputs, asyncComputeThread);
        node->PostProcess();
        if (profileCallback)
            profileCallback("node", node.Get(), false, asyncComputeThread);
        node->SetOutputMipmaps(previousMipmaps);
        node->SetOutputTextureFormat(previousFormat);
        node->SetTextureAllocator({});

        const std::vector<Ref<Texture>> outputs = node->GetOutput();
        if (outputs.empty())
        {
            if (cachePreview)
                throw std::runtime_error("Picture preview filter produced no output");
            return;
        }

        const std::vector<Ref<Texture>> previousInputs = nextInputs;
        for (const auto &out : outputs)
        {
            // Out-of-place nodes can bypass themselves by forwarding an
            // input. That is not a write (the source may be displayed by UI).
            // Non-transient RAW nodes can genuinely modify inputs in place.
            if (!out || (transient && std::any_of(previousInputs.begin(), previousInputs.end(), [&out](const Ref<Texture> &source) {
                    return source.Get() == out.Get();
                })))
            {
                continue;
            }
            writtenOutputs.insert(out.Get());
            Ref<Texture> taskOutput = out;
            if (!automaticBarriers)
            {
                asyncComputeThread->Execute<RecordingTask>([taskOutput](CommandBuffer *commandBuffer) {
                    if (commandBuffer)
                    {
                        commandBuffer->MemoryBarrier(taskOutput);
                    }
                });
            }
        }

        // The current node has recorded its read of the old inputs. Recycle
        // only textures whose producer can detach its member output safely.
        for (const auto &previous : previousInputs)
        {
            if (!previous || resources->ownedTextures.find(previous.Get()) == resources->ownedTextures.end())
            {
                continue;
            }
            const bool remainsInOutputs = std::any_of(outputs.begin(), outputs.end(), [&previous](const Ref<Texture> &candidate) {
                return candidate && candidate.Get() == previous.Get();
            });
            if (remainsInOutputs)
            {
                continue;
            }

            auto producerIt = resources->producers.find(previous.Get());
            FilterNode *producer = producerIt == resources->producers.end() ? nullptr : producerIt->second;
            if (!producer || !producer->SupportsTransientOutput())
            {
                continue;
            }

            producer->SetOutput({});
            const bool alreadyPooled = std::any_of(resources->reusableTextures.begin(),
                resources->reusableTextures.end(), [&previous](const Ref<Texture> &candidate) {
                    return candidate && candidate.Get() == previous.Get();
                });
            if (!alreadyPooled)
            {
                resources->reusableTextures.emplace_back(previous);
            }
            if (!automaticBarriers)
            {
                asyncComputeThread->Execute<RecordingTask>([previous](CommandBuffer *commandBuffer) {
                    if (commandBuffer)
                    {
                        commandBuffer->MemoryBarrier(previous);
                    }
                });
            }
        }

        nextInputs = outputs;
        for (const auto &out : nextInputs)
        {
            if (out && resources->ownedTextures.find(out.Get()) != resources->ownedTextures.end())
            {
                resources->producers[out.Get()] = node.Get();
            }
        }
    };
    Ref<Texture> comparison;
    for (size_t i = firstExecutionNode; i < executionNodes.size(); ++i)
    {
        const bool split = !cachePreview && cache->recyclePresentation && previewBaseNode &&
            executionNodes[i] == previewBaseNode;
        executeNode(executionNodes[i], i == displayProducerIndex || (split && outputMipmaps));
        if (split && nextInputs.size() == 1 && nextInputs.front())
        {
            comparison = nextInputs.front();
            if (resources->ownedTextures.erase(comparison.Get()))
                resources->retainedTextures.push_back(comparison);
        }
        if (cachePreview && !executionNodes[i]->CanCacheExecutionResult())
            previewState[i] = nullptr;
        if (cachePreview && i + 1 == baseLength)
        {
            baseOutputs = nextInputs;
            for (const auto &texture : baseOutputs)
                if (resources->ownedTextures.erase(texture.Get()) != 0)
                    resources->retainedTextures.push_back(texture);
        }
        if (cachePreview && i + 1 == checkpointLength)
        {
            checkpointOutputs = nextInputs;
            for (const auto &texture : checkpointOutputs)
                if (resources->ownedTextures.erase(texture.Get()) != 0)
                    resources->retainedTextures.push_back(texture);
        }
    }

    // A bypassed final node may leave a single-mip result. It is displayable
    // as-is; allocating and copying another full-size image just to add mips
    // increases latency and the peak working set on large photographs.

    auto publish = [&](const Ref<Texture> &out) {
        if (!out || writtenOutputs.find(out.Get()) == writtenOutputs.end())
            return;
        Ref<Texture> taskOutput = out;
        if (outputMipmaps && taskOutput->GetMipLevels() > 1)
        {
            if (profileCallback)
                profileCallback("mipmaps", nullptr, true, asyncComputeThread);
            asyncComputeThread->Execute<RecordingTask>([taskOutput](CommandBuffer *commandBuffer) {
                if (commandBuffer)
                {
                    commandBuffer->GenerateMipMaps(taskOutput, Filter::Linear);
                }
            });
            if (profileCallback)
                profileCallback("mipmaps", nullptr, false, asyncComputeThread);
        }
        if (profileCallback)
            profileCallback("publish_barrier", nullptr, true, asyncComputeThread);
        asyncComputeThread->Execute<RecordingTask>([taskOutput](CommandBuffer *commandBuffer) {
            if (commandBuffer)
            {
                commandBuffer->SetImageLayout(
                    taskOutput,
                    ImageLayout::General,
                    PipelineStage::ComputeShading,
                    PipelineStage::All);
            }
        });
        if (profileCallback)
            profileCallback("publish_barrier", nullptr, false, asyncComputeThread);
    };
    for (const auto &out : nextInputs) publish(out);
    if (comparison && std::find(nextInputs.begin(), nextInputs.end(), comparison) == nextInputs.end())
        publish(comparison);

    output = nextInputs;
    asyncComputeThread->Execute<ExecutionCompletedTask>([
        resources, cache, cacheGeneration, retainPreview = cachePreview,
        baseLength, baseOutputs = std::move(baseOutputs),
        previewState = std::move(previewState), checkpointLength,
        checkpointOutputs = std::move(checkpointOutputs), completedOutputs = output] () mutable {
        std::lock_guard lock{cache->mutex};
        if (cache->generation != cacheGeneration)
            return;
        const auto sameShape = [](const CachedTexture &entry, const Ref<Texture> &texture, TextureType type) {
            return entry.type == type && entry.texture->GetFormat() == texture->GetFormat() &&
                entry.texture->GetWidth() == texture->GetWidth() && entry.texture->GetHeight() == texture->GetHeight() &&
                entry.texture->GetMipLevels() == texture->GetMipLevels() &&
                entry.texture->GetArrayLayers() == texture->GetArrayLayers();
        };
        for (auto &texture : resources->reusableTextures)
        {
            const TextureType type = resources->textureTypes.at(texture.Get());
            const size_t limit = retainPreview ? 4 : 2;
            if (retainPreview && std::count_if(cache->textures.begin(), cache->textures.end(),
                [&](const CachedTexture &entry) { return sameShape(entry, texture, type); }) >= 2)
            {
                const auto oldest = std::find_if(cache->textures.begin(), cache->textures.end(),
                    [&](const CachedTexture &entry) { return sameShape(entry, texture, type); });
                cache->textures.erase(oldest);
            }
            while (cache->textures.size() >= limit)
                cache->textures.erase(cache->textures.begin());
            cache->textures.push_back({std::move(texture), type});
        }
        if (retainPreview || cache->recyclePresentation)
        {
            std::vector<Ref<Texture>> retained = std::move(resources->retainedTextures);
            for (const auto &texture : completedOutputs)
                if (texture && resources->ownedTextures.contains(texture.Get()) &&
                    std::none_of(retained.begin(), retained.end(), [&](const Ref<Texture> &entry) { return entry == texture; }))
                    retained.push_back(texture);
            for (const auto &texture : retained)
            {
                size_t idleTextures = 0;
                auto &pool = cache->presentationTextures;
                for (auto it = pool.end(); it != pool.begin();)
                {
                    --it;
                    if (it->texture->RefCount() == 1 && ++idleTextures > (retainPreview ? 2u : 1u))
                        it = pool.erase(it);
                }
                pool.push_back({texture, resources->textureTypes.at(texture.Get())});
            }
            if (!retainPreview) return;
            cache->previewState = std::move(previewState);
            cache->baseOutputs = std::move(baseOutputs);
            cache->baseLength = cache->baseOutputs.empty() ? 0 : baseLength;
            cache->prefixOutputs = std::move(checkpointOutputs);
            cache->prefixLength = cache->prefixOutputs.empty() ? 0 : checkpointLength;
            cache->previewOutputs = std::move(completedOutputs);
        }
    });
}

Ref<Texture> FilterGraphComponent::AcquireTexture(
    Device *device,
    ExecutionResources &resources,
    CompletedTextureCache &cache,
    FilterNode *producer,
    Format format,
    uint32_t width,
    uint32_t height,
    uint16_t mipLevels,
    uint16_t arrayLayers,
    TextureType type)
{
    for (auto it = resources.reusableTextures.begin(); it != resources.reusableTextures.end(); ++it)
    {
        const Ref<Texture> &candidate = *it;
        if (candidate && candidate->GetFormat() == format &&
            candidate->GetWidth() == width && candidate->GetHeight() == height &&
            candidate->GetMipLevels() == mipLevels && candidate->GetArrayLayers() == arrayLayers &&
            resources.textureTypes[candidate.Get()] == type)
        {
            Ref<Texture> result = candidate;
            resources.reusableTextures.erase(it);
            resources.producers[result.Get()] = producer;
            return result;
        }
    }

    Ref<Texture> completedTexture;
    {
        std::lock_guard lock{cache.mutex};
        for (auto *pool : {&cache.textures, &cache.presentationTextures})
        {
            for (auto it = pool->begin(); it != pool->end(); ++it)
            {
                const Ref<Texture> &candidate = it->texture;
                if (candidate->RefCount() == 1 && candidate->GetFormat() == format &&
                    candidate->GetWidth() == width && candidate->GetHeight() == height &&
                    candidate->GetMipLevels() == mipLevels && candidate->GetArrayLayers() == arrayLayers &&
                    it->type == type)
                {
                    completedTexture = std::move(it->texture);
                    ++cache.textureReuses;
                    pool->erase(it);
                    break;
                }
            }
            if (completedTexture) break;
        }
    }
    if (completedTexture)
    {
        completedTexture->WaitLockRelease();
        resources.ownedTextures.insert(completedTexture.Get());
        resources.producers[completedTexture.Get()] = producer;
        resources.textureTypes[completedTexture.Get()] = type;
        return completedTexture;
    }

    Ref<Texture> result = device
        ? Ref<Texture>{ device->CreateTexture(format, width, height, mipLevels, arrayLayers, type) }
        : Ref<Texture>{};
    if (result)
    {
        {
            std::lock_guard lock{cache.mutex};
            ++cache.textureAllocations;
        }
        resources.ownedTextures.insert(result.Get());
        resources.producers[result.Get()] = producer;
        resources.textureTypes[result.Get()] = type;
    }
    return result;
}

void FilterGraphComponent::Execute(FilterGraphComponent &input, AsyncComputeThread *asyncComputeThread)
{
    Execute(input.output, asyncComputeThread);
}

void FilterGraphComponent::InvalidateRenderedOutput()
{
    if (outputTransformNode && outputTransformNode->Enabled())
    {
        outputTransformNode->InvalidateOutput();
        return;
    }
    for (auto nodeIt = nodes.rbegin(); nodeIt != nodes.rend(); ++nodeIt)
    {
        const auto &nodeOutput = (*nodeIt)->GetOutput();
        bool isRenderedOutput = false;
        for (auto &candidate : nodeOutput)
        {
            if (!candidate)
            {
                continue;
            }
            for (auto &rendered : output)
            {
                if (rendered && candidate.Get() == rendered.Get())
                {
                    isRenderedOutput = true;
                    break;
                }
            }
            if (isRenderedOutput)
            {
                break;
            }
        }

        if (isRenderedOutput)
        {
            (*nodeIt)->InvalidateOutput();
            return;
        }
    }
}

const Ref<Texture> &FilterGraphComponent::QueryOutput(size_t index) const
{
    if (index >= output.size())
    {
        static Ref<Texture> empty;
        return empty;
    }
    return output[index];
}

const std::vector<Ref<Texture>> &FilterGraphComponent::QueryOutputs() const
{
    return output;
}

}
