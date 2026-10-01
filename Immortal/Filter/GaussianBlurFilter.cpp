/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "GaussianBlurFilter.h"

#include <array>

namespace Immortal
{

constexpr size_t kHorizontal = 0;
constexpr size_t kVertical   = 1;
GaussianBlurFilter::GaussianBlurFilter(Device *device, float sigma, int kernalSize, float verticalSigma, int verticalKernalSize) :
    FilterNode{},
    device{device}
{
    URef<Shader> shader = Graphics::CreateShaderByName("GaussianBlur", "Blur");
    if (!shader)
    {
        return;
    }

    CalculateGaussianKernal(device, stagingKernalBuffer[kHorizontal], sigma, kernalSize);
    if (!stagingKernalBuffer[kHorizontal]) return;
	kernal[kHorizontal] = device->CreateBuffer(BufferType::ConstantBuffer, stagingKernalBuffer[kHorizontal]->GetSize(), MemoryType::Device, Format::R32_SFLOAT);

    if (!verticalSigma)
    {
        verticalSigma = sigma;
    }
    if (!verticalKernalSize)
    {
        verticalKernalSize = kernalSize;
    }

    if (verticalSigma != sigma || verticalKernalSize != kernalSize)
    {
        CalculateGaussianKernal(device, stagingKernalBuffer[kVertical], verticalSigma, verticalKernalSize);
        if (!stagingKernalBuffer[kVertical]) return;
        kernal[kVertical] = device->CreateBuffer(BufferType::ConstantBuffer, stagingKernalBuffer[kVertical]->GetSize(), MemoryType::Device, Format::R32_SFLOAT);
    }
    else
    {
        stagingKernalBuffer[kVertical] = stagingKernalBuffer[kHorizontal];
        kernal[kVertical] = kernal[kHorizontal];
    }

    kernalSizes[kHorizontal] = kernalSize;
    kernalSizes[kVertical]   = verticalKernalSize;

    pipelines[kHorizontal] = device->CreateComputePipeline(shader);
    pipelines[kVertical]   = device->CreateComputePipeline(shader);

    sampler = device->CreateSampler(Filter::Linear, AddressMode::Mirror);
}

void GaussianBlurFilter::Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread)
{
    if (!asyncComputeThread || input.empty() || !pipelines[kHorizontal] ||
        !pipelines[kVertical] || !kernal[kHorizontal] || !kernal[kVertical] || !sampler)
    {
        return;
    }
    InvalidateOutput();
    const std::array<Ref<Pipeline>, 2> taskPipelines{ pipelines[0], pipelines[1] };
    const std::array<Ref<Buffer>, 2> taskKernels{ kernal[0], kernal[1] };
    const std::array<Ref<Buffer>, 2> taskUploads{ stagingKernalBuffer[0], stagingKernalBuffer[1] };
    const std::array<int, 2> taskKernelSizes{ kernalSizes[0], kernalSizes[1] };
    const Ref<Sampler> taskSampler = sampler;
    const std::vector<Ref<Texture>> taskInput = input;
    std::vector<Ref<Texture>> taskTemporary;
    std::vector<Ref<DescriptorSet>> taskHorizontalSets;
    std::vector<Ref<DescriptorSet>> taskVerticalSets;
    for (const auto &texture : taskInput)
    {
        if (!texture)
        {
            output.clear();
            return;
        }
        const uint32_t width = texture->GetWidth();
        const uint32_t height = texture->GetHeight();
        Ref<Texture> target = CreateOutputTexture(device, Format::R32G32B32A32_SFLOAT,
            width, height, Texture::CalculateMipmapLevels(width, height), 1, TextureType::Storage);
        Ref<Texture> temporary = CreateOutputTexture(device, Format::R32G32B32A32_SFLOAT,
            width, height, 1, 1, TextureType::Storage);
        Ref<DescriptorSet> horizontal = device->CreateDescriptorSet(taskPipelines[kHorizontal]);
        Ref<DescriptorSet> vertical = device->CreateDescriptorSet(taskPipelines[kVertical]);
        if (!target || !temporary || !horizontal || !vertical)
        {
            output.clear();
            return;
        }
        horizontal->Set(0, texture);
        horizontal->Set(1, temporary);
        horizontal->Set(2, taskKernels[kHorizontal]);
        horizontal->Set(3, taskSampler);
        vertical->Set(0, temporary);
        vertical->Set(1, target);
        vertical->Set(2, taskKernels[kVertical]);
        vertical->Set(3, taskSampler);
        output.emplace_back(target);
        taskTemporary.emplace_back(temporary);
        taskHorizontalSets.emplace_back(horizontal);
        taskVerticalSets.emplace_back(vertical);
    }
    const std::vector<Ref<Texture>> taskOutput = output;
    stagingKernalBuffer[0] = {};
    stagingKernalBuffer[1] = {};
    asyncComputeThread->Execute<RecordingTask>([
        taskPipelines, taskKernels, taskUploads, taskKernelSizes, taskSampler,
        taskInput, taskOutput, taskTemporary, taskHorizontalSets, taskVerticalSets]
        (CommandBuffer *commandBuffer) {
        if (!commandBuffer) return;
        for (size_t i = 0; i < taskUploads.size(); ++i)
        {
            if (taskUploads[i] && (i == 0 || taskKernels[i] != taskKernels[0]))
                commandBuffer->MemoryCopy(taskKernels[i], 0, taskUploads[i], 0, taskUploads[i]->GetSize());
        }
        for (size_t i = 0; i < taskInput.size(); ++i)
        {
            const uint32_t groupsX = (taskOutput[i]->GetWidth() + 15) / 16;
            const uint32_t groupsY = (taskOutput[i]->GetHeight() + 15) / 16;
            struct { int direction; int kernelSize; } ps{ 0, taskKernelSizes[kHorizontal] };
            commandBuffer->SetImageLayout(
                taskTemporary[i],
                ImageLayout::General,
                PipelineStage::All,
                PipelineStage::ComputeShading);
            commandBuffer->SetPipeline(taskPipelines[kHorizontal]);
            commandBuffer->SetDescriptorSet(taskHorizontalSets[i]);
            commandBuffer->PushConstants(ShaderStage::Compute, &ps, sizeof(ps), 0);
            commandBuffer->Dispatch(groupsX, groupsY, 1);
            commandBuffer->MemoryBarrier(taskTemporary[i]);
            ps.direction = 1;
            ps.kernelSize = taskKernelSizes[kVertical];
            commandBuffer->SetImageLayout(
                taskOutput[i],
                ImageLayout::General,
                PipelineStage::All,
                PipelineStage::ComputeShading);
            commandBuffer->SetPipeline(taskPipelines[kVertical]);
            commandBuffer->SetDescriptorSet(taskVerticalSets[i]);
            commandBuffer->PushConstants(ShaderStage::Compute, &ps, sizeof(ps), 0);
            commandBuffer->Dispatch(groupsX, groupsY, 1);
        }
    });
    asyncComputeThread->Execute<ExecutionCompletedTask>([
        taskPipelines, taskKernels, taskUploads, taskSampler, taskInput,
        taskOutput, taskTemporary, taskHorizontalSets, taskVerticalSets] {});
}

void GaussianBlurFilter::CalculateGaussianKernal(Device *device, Ref<Buffer> &buffer, float sigma, int size)
{
	buffer = device->CreateBuffer(BufferType::TransferSource, SLALIGN(size * sizeof(float), TextureAlignment));
    if (!buffer) return;

    float *kernal = nullptr;
    buffer->Map((void **)&kernal, buffer->GetSize(), 0);
    if (!kernal)
    {
        buffer.Reset();
        return;
    }
    Math::GenerateGaussianKernal(kernal, size, sigma);
    buffer->Unmap();
}

}
