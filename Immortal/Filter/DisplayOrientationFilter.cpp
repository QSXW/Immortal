/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "DisplayOrientationFilter.h"

#include <string>

namespace Immortal
{

namespace
{

int NormalizeDisplayRotation(int rotation)
{
	rotation %= 360;
	return rotation < 0 ? -rotation : rotation;
}

}

DisplayOrientationFilter::DisplayOrientationFilter(Device *device, int hflip, int vflip, int anticlockwiseRotation) :
    FilterNode{},
    device{ device },
	hflip{ hflip != 0 },
	vflip{ vflip != 0 },
	anticlockwiseRotation{ NormalizeDisplayRotation(anticlockwiseRotation) }
{}

void DisplayOrientationFilter::Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread)
{
    if (!asyncComputeThread || input.empty() || !device) return;
	if (!hflip && !vflip && anticlockwiseRotation == 0)
	{
		output = input;
		return;
	}



    const std::string pipelineName = "display_orientation." + std::to_string(hflip) + "." +
        std::to_string(vflip) + "." + std::to_string(anticlockwiseRotation);
    if (!pipeline)
        pipeline = Graphics::GetPipeline(pipelineName);
	if (!pipeline)
	{
		Stream stream{String{ "Assets/Shaders/hlsl/flip.hlsl", StringEncoding::ASCII }, StreamMode::Read};
		if (!stream.Readable())
		{
			LOG::ERR("Failed to open `{}`", stream.GetFilePath());
			return;
		}

		std::string source;
		stream.Read(source);

		uint32_t numMacro = 0;
		ShaderMacro macros[4] = {};
		if (hflip)
		{
			macros[numMacro++] = { "HFLIP", nullptr };
		}
		if (vflip)
		{
			macros[numMacro++] = { "VFLIP", nullptr };
		}

		const int rotation = anticlockwiseRotation;
		if (rotation == 90)
		{
			macros[numMacro++] = { "ROTATE_90", nullptr };
		}
		else if (rotation == 180)
		{
			macros[numMacro++] = { "ROTATE_180", nullptr };
		}
		else if (rotation == 270)
		{
			macros[numMacro++] = { "ROTATE_270", nullptr };
		}

		URef<Shader> shader = device->CreateShader("Flip", ShaderStage::Compute, source, "Flip", macros, numMacro);
		pipeline = device->CreateComputePipeline(shader);
        if (pipeline)
            Graphics::StorePipeline(pipelineName, pipeline);
	}

    if (!pipeline) return;
    InvalidateOutput();
    const Ref<Pipeline> taskPipeline = pipeline;
    const std::vector<Ref<Texture>> taskInput = input;
    std::vector<Ref<DescriptorSet>> taskDescriptorSets;
    for (const auto &texture : taskInput)
    {
        if (!texture)
        {
            output.clear();
            return;
        }
        uint32_t width = texture->GetWidth();
        uint32_t height = texture->GetHeight();
        if (anticlockwiseRotation == 90 || anticlockwiseRotation == 270)
            std::swap(width, height);
        Ref<Texture> target = CreateOutputTexture(device, texture->GetFormat(), width, height,
            Texture::CalculateMipmapLevels(width, height), 1, TextureType::Storage);
        Ref<DescriptorSet> descriptors = device->CreateDescriptorSet(taskPipeline);
        if (!target || !descriptors)
        {
            output.clear();
            return;
        }
        descriptors->Set(0, texture);
        descriptors->Set(1, target);
        output.emplace_back(target);
        taskDescriptorSets.emplace_back(descriptors);
    }
    const std::vector<Ref<Texture>> taskOutput = output;
    asyncComputeThread->Execute<RecordingTask>([
        taskPipeline, taskDescriptorSets, taskInput, taskOutput](CommandBuffer *commandBuffer) {
        if (!commandBuffer) return;
        commandBuffer->SetPipeline(taskPipeline);
        for (size_t i = 0; i < taskOutput.size(); ++i)
        {
            commandBuffer->SetImageLayout(
                taskOutput[i],
                ImageLayout::General,
                PipelineStage::All,
                PipelineStage::ComputeShading);
            commandBuffer->SetDescriptorSet(taskDescriptorSets[i]);
            commandBuffer->Dispatch((taskOutput[i]->GetWidth() + 31) / 32,
                (taskOutput[i]->GetHeight() + 31) / 32, 1);
        }
    });
    asyncComputeThread->Execute<ExecutionCompletedTask>([
        taskPipeline, taskDescriptorSets, taskInput, taskOutput] {});
}

}
