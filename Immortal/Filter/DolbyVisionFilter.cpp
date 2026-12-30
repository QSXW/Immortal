#include "DolbyVisionFilter.h"

#include "Shared/Log.h"

#include <algorithm>
#include <cstring>

namespace Immortal
{

namespace
{

// Keep the workgroup small enough for the per-pixel PQ/MMR path.  The
// reshape shader has considerably higher register pressure than the regular
// colour conversion shaders; a 32x32 group can occupy the whole wave budget
// on some D3D12 drivers and turn a slow frame into a TDR.
constexpr uint32_t kThreadGroupSize = 8;

static uint32_t DispatchGroups(uint32_t value)
{
    return std::max<uint32_t>(1, (value + kThreadGroupSize - 1) / kThreadGroupSize);
}

}

DolbyVisionFilter::DolbyVisionFilter(Device *device) :
    FilterNode{},
    device{ device }
{
    if (!device)
    {
        return;
    }

    Ref<Shader> shader = Graphics::CreateShaderByName("dolby_vision");
    if (!shader)
    {
        LOG_ERROR("[DolbyVisionFilter] Failed to create dolby_vision shader");
        return;
    }

    pipeline = device->CreateComputePipeline(shader);
    if (!pipeline)
    {
        LOG_ERROR("[DolbyVisionFilter] Failed to create compute pipeline");
        return;
    }

}

void DolbyVisionFilter::SetMetadata(const Vision::DolbyVisionMetadataProperty *metadata)
{
    parameters = {};
	// EL presence belongs to the bound resource, not to the RPU syntax field.
	// A profile can carry an EL bit depth while the decoded stream has no EL
	// plane. Preserve only the actual texture binding across per-frame metadata
	// updates.
	parameters.elAvailable = enhancementLayer ? 1u : 0u;
	if (!metadata || !metadata->IsProcessable())
	{
		return;
	}

	parameters.enabled = 1;
    parameters.nlqActive = metadata->nlqActive ? 1 : 0;
    parameters.sceneRefresh = metadata->sceneRefresh ? 1 : 0;
    parameters.blBitDepth = metadata->blBitDepth;

    for (uint32_t component = 0; component < 3; ++component)
    {
        const Vision::DolbyVisionReshapingComponent &source = metadata->components[component];
        parameters.numPivots[component] = std::min<uint32_t>(source.numPivots, 9);
        for (uint32_t pivot = 0; pivot < 9; ++pivot)
        {
            parameters.pivots[component][pivot] = source.pivots[pivot];
        }
        for (uint32_t piece = 0; piece < 8; ++piece)
        {
            parameters.method[component][piece] = source.method[piece];
            parameters.polyOrder[component][piece] = source.polyOrder[piece];
            parameters.mmrOrder[component][piece] = source.mmrOrder[piece];
            parameters.mmrConstant[component][piece] = source.mmrConstant[piece];
            for (uint32_t coefficient = 0; coefficient < 3; ++coefficient)
            {
                parameters.polyCoeffs[component][piece][coefficient] =
                    source.polyCoeffs[piece][coefficient];
            }
            for (uint32_t order = 0; order < 3; ++order)
            {
                for (uint32_t coefficient = 0; coefficient < 7; ++coefficient)
                {
                    parameters.mmrCoeffs[component][piece][order][coefficient] =
                        source.mmrCoeffs[piece][order][coefficient];
                }
            }
        }
        parameters.nlqOffset[component] = metadata->nlqOffset[component];
        parameters.nlqSlope[component] = metadata->nlqSlope[component];
        parameters.nlqThreshold[component] = metadata->nlqThreshold[component];
    }

    std::memcpy(parameters.yccToRgb, metadata->yccToRgb, sizeof(parameters.yccToRgb));
    std::memcpy(parameters.yccToRgbOffset, metadata->yccToRgbOffset, sizeof(parameters.yccToRgbOffset));
    std::memcpy(parameters.rgbToLms, metadata->rgbToLms, sizeof(parameters.rgbToLms));
}

void DolbyVisionFilter::CreateOutput(const Ref<Texture> &input)
{
    for (auto &texture : output)
    {
        // The per-dispatch completion task retains this through the compute
        // fence. Keep the replacement on the normal deferred-release path as
        // well while a frame changes extent or format.
        Graphics::ReleaseResource(texture);
    }
    output.clear();
    if (!device || !input)
    {
        return;
    }
    output.emplace_back(CreateOutputTexture(device, Format::R32G32B32A32_SFLOAT,
        input->GetWidth(),
        input->GetHeight(),
        1,
        1,
        TextureType::Storage));
}

void DolbyVisionFilter::SetPassthroughOutput(
    const std::vector<Ref<Texture>> &input)
{
    // A metadata gap can switch this node from reshape output back to the
    // decoded input. Retire any old output that is not also an input; dropping
    // it directly can destroy a resource still referenced by the previous GPU
    // dispatch.
    for (const auto &oldTexture : output)
    {
        if (!oldTexture)
        {
            continue;
        }
        const bool reusedByInput = std::any_of(
            input.begin(), input.end(),
            [&oldTexture](const Ref<Texture> &candidate) {
                return candidate && candidate.Get() == oldTexture.Get();
            });
        if (!reusedByInput)
        {
            Graphics::ReleaseResource(oldTexture);
        }
    }
    output = input;
}

void DolbyVisionFilter::Run(
    const std::vector<Ref<Texture>> &input,
    AsyncComputeThread *asyncComputeThread)
{
    if (!asyncComputeThread || !pipeline || input.empty() || !input[0])
    {
        SetPassthroughOutput(input);
        return;
    }

    if (!parameters.enabled)
    {
        SetPassthroughOutput(input);
        return;
    }

    // A new invocation must not overwrite a destination still in flight.
    CreateOutput(input[0]);
    if (output.empty() || !output[0])
    {
        SetPassthroughOutput(input);
        return;
    }

    Ref<Buffer> taskParameterBuffer = device->CreateBuffer(
        BufferType::Storage,
        sizeof(DolbyVisionShaderParameters),
        MemoryType::Host,
        sizeof(uint32_t));
    Ref<DescriptorSet> taskDescriptorSet = device->CreateDescriptorSet(pipeline);
    if (!taskParameterBuffer || !taskDescriptorSet)
    {
        SetPassthroughOutput(input);
        return;
    }

    void *mapped = nullptr;
    taskParameterBuffer->Map(&mapped, sizeof(parameters), 0);
    if (!mapped)
    {
        SetPassthroughOutput(input);
        return;
    }
    std::memcpy(mapped, &parameters, sizeof(parameters));
    taskParameterBuffer->Unmap();

    const Ref<Texture> taskInput = input[0];
    const Ref<Texture> taskEnhancement = enhancementLayer ? enhancementLayer : input[0];
    const Ref<Texture> taskOutput = output[0];
    taskDescriptorSet->Set(0, taskInput);
    taskDescriptorSet->Set(1, taskParameterBuffer);
    taskDescriptorSet->Set(2, taskEnhancement);
    taskDescriptorSet->Set(3, taskOutput);

    const Ref<Pipeline> taskPipeline = pipeline;
    asyncComputeThread->Execute<RecordingTask>([
        taskPipeline,
        taskDescriptorSet,
        taskParameterBuffer,
        taskInput,
        taskEnhancement,
        taskOutput](CommandBuffer *commandBuffer) {
        if (!commandBuffer)
        {
            return;
        }
        commandBuffer->SetImageLayout(
            taskOutput,
            ImageLayout::General,
            PipelineStage::All,
            PipelineStage::ComputeShading);
        commandBuffer->SetPipeline(taskPipeline);
        commandBuffer->SetDescriptorSet(taskDescriptorSet);
        commandBuffer->Dispatch(
            DispatchGroups(taskOutput->GetWidth()),
            DispatchGroups(taskOutput->GetHeight()),
            1);
    });

    // D3D12 command buffers retain descriptor GPU handles, rather than the
    // caller-owned DescriptorSet and its resources. Keep every object used by
    // this dispatch alive until the async queue fence has completed.
    asyncComputeThread->Execute<ExecutionCompletedTask>([
        taskPipeline,
        taskDescriptorSet,
        taskParameterBuffer,
        taskInput,
        taskEnhancement,
        taskOutput] {});
}

}
