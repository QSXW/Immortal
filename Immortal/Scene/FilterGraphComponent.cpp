/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "FilterGraphComponent.h"
#include "Filter/ScaleFilter.h"

#include <algorithm>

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
    maxNodeLength{ other.maxNodeLength },
    output{ other.output },
    workingTextureFormat{ other.workingTextureFormat },
    intermediateTextureFormat{ other.intermediateTextureFormat },
    workingFormatNode{ other.workingFormatNode },
    workingInputFormat{ other.workingInputFormat },
    automaticDisplayTransform{ other.automaticDisplayTransform },
    outputMipmaps{ other.outputMipmaps },
    pictureWorkingColorTransformAdded{ other.pictureWorkingColorTransformAdded },
    pictureDisplayTransformAdded{ other.pictureDisplayTransformAdded }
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
    // The cache is mutex-protected and contains only completed intermediates.
    // Keep it across parameter snapshots to avoid full-image allocation churn.
    snapshot->completedTextureCache = completedTextureCache;
    for (const auto &node : nodes)
    {
        if (!node || !node->Enabled())
            continue;
        auto copy = node->CreateExecutionSnapshot();
        if (!copy)
            return {};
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
            cache->sourceWidth = input[0]->GetWidth();
            cache->sourceHeight = input[0]->GetHeight();
            cache->sourceFormat = input[0]->GetFormat();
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
        node->Preprocess();
        node->Run(nextInputs, asyncComputeThread);
        node->PostProcess();
        node->SetOutputMipmaps(previousMipmaps);
        node->SetOutputTextureFormat(previousFormat);
        node->SetTextureAllocator({});

        const std::vector<Ref<Texture>> outputs = node->GetOutput();
        if (outputs.empty())
        {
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
    for (size_t i = 0; i < executionNodes.size(); ++i)
    {
        executeNode(executionNodes[i], i == displayProducerIndex);
    }

    // A bypassed final node may leave a single-mip result. It is displayable
    // as-is; allocating and copying another full-size image just to add mips
    // increases latency and the peak working set on large photographs.

    for (const auto &out : nextInputs)
    {
        if (!out || writtenOutputs.find(out.Get()) == writtenOutputs.end())
        {
            continue;
        }
        Ref<Texture> taskOutput = out;
        if (outputMipmaps && taskOutput->GetMipLevels() > 1)
        {
            asyncComputeThread->Execute<RecordingTask>([taskOutput](CommandBuffer *commandBuffer) {
                if (commandBuffer)
                {
                    commandBuffer->GenerateMipMaps(taskOutput, Filter::Linear);
                }
            });
        }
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
    }

    output = nextInputs;
    // Retain at most the two working intermediates, only after their fence.
    // A fixed byte cutoff forced camera-sized surfaces to be allocated again
    // on every slider event; it did not reduce the live working set.
    asyncComputeThread->Execute<ExecutionCompletedTask>([resources, cache, cacheGeneration] {
        constexpr size_t maxCachedTextures = 2;
        std::lock_guard lock{ cache->mutex };
        if (cache->generation != cacheGeneration)
        {
            return;
        }
        for (auto &texture : resources->reusableTextures)
        {
            while (cache->textures.size() >= maxCachedTextures)
            {
                cache->textures.erase(cache->textures.begin());
            }
            const TextureType type = resources->textureTypes.at(texture.Get());
            cache->textures.push_back({ std::move(texture), type });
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

    {
        std::lock_guard lock{ cache.mutex };
        for (auto it = cache.textures.begin(); it != cache.textures.end(); ++it)
        {
            const Ref<Texture> &candidate = it->texture;
            if (candidate->RefCount() == 1 && candidate->GetFormat() == format &&
                candidate->GetWidth() == width && candidate->GetHeight() == height &&
                candidate->GetMipLevels() == mipLevels && candidate->GetArrayLayers() == arrayLayers &&
                it->type == type)
            {
                Ref<Texture> result = std::move(it->texture);
                cache.textures.erase(it);
                resources.ownedTextures.insert(result.Get());
                resources.producers[result.Get()] = producer;
                resources.textureTypes[result.Get()] = type;
                return result;
            }
        }
    }

    Ref<Texture> result = device
        ? Ref<Texture>{ device->CreateTexture(format, width, height, mipLevels, arrayLayers, type) }
        : Ref<Texture>{};
    if (result)
    {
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
