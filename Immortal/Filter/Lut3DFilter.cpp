/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "Lut3DFilter.h"

namespace Immortal
{

constexpr size_t kMaxLineSize = 512;
enum class ParseResult
{
    InvalidData,
    Value,
    Text
};

static inline bool IsSpace(int c)
{
    return c == ' ' ||
           c == '\f' ||
           c == '\n' ||
           c == '\r' ||
           c == '\t' ||
           c == '\v';
}

static int SkipLine(const char *p)
{
    while (*p && IsSpace(*p))
    {
        p++;
    }
    return !*p || *p == '#';
}

static ParseResult ParseText(std::fstream &stream, char *line, Vector3 &minValues, Vector3 &maxValues)
{
    do
    {
        stream.getline(line, kMaxLineSize);
        if (!strncmp(line, "DOMAIN_", 7))
        {
            Vector3 *v = NULL;
            if (!strncmp(line + 7, "MIN ", 4))
            {
                v = &minValues;
            }
            else if (!strncmp(line + 7, "MAX ", 4))
            {
                v = &maxValues;
            }
            if (!v)
            {
                return ParseResult::InvalidData;
            }
            if (sscanf(line + 11, "%f %f %f", &v->r, &v->g, &v->b) != 3)
            {
                return ParseResult::InvalidData;
            }

            return ParseResult::Text;
        }
        else if (!strncmp(line, "TITLE", 5))
        {
            return ParseResult::Text;
        }
    } while (SkipLine(line));

    return ParseResult::Value;
}

static inline const char *GetEntryPoint(Lut3DFilter::Type type)
{
    switch (type)
    {
        case Lut3DFilter::Type::Nearest:
            return "InterpolateNearest";

        case Lut3DFilter::Type::Trilinear:
            return "InterpolateTrilinear";

        case Lut3DFilter::Type::Tetrahedral:
            return "InterpolateTetrahedral";

        case Lut3DFilter::Type::Tricubic:
            return "InterpolateTricubic";

        default:
            return nullptr;
    }
}

static inline const char *GetShaderName(Lut3DFilter::Type type)
{
    switch (type)
    {
        case Lut3DFilter::Type::Nearest:
            return "lut_nearest";

        case Lut3DFilter::Type::Trilinear:
            return "lut_trilinear";

        case Lut3DFilter::Type::Tetrahedral:
            return "lut_tetrahedral";

        case Lut3DFilter::Type::Tricubic:
            return "lut_tricubic";

        default:
            return nullptr;
    }
}

static bool LoadCube(Device *device, const String &path, Ref<Buffer> &stagingLut, int &lutSize)
{
	std::fstream file(std::filesystem::path{ path.GetWString() }, std::ios::in);
	if (!file.is_open())
    {
        return false;
    }

    Vector3 min = { 0.0f, 0.0f, 0.0f };
    Vector3 max = { 1.0f, 1.0f, 1.0f};

    char line[kMaxLineSize];
	while (file.getline(line, kMaxLineSize))
    {
        if (!strncmp(line, "LUT_3D_SIZE", 11))
        {
            int size   = std::atoi(line + 12);
            if (size < 2 || size > 256)
            {
                LOG::ERR("unsupported LUT_3D_SIZE - `{}`", size);
				return false;
            }
			int size2d = size * size;

            lutSize = size;

            size_t lutWidth = size2d * size;
			stagingLut = device->CreateBuffer(BufferType::TransferSource, SLALIGN(lutWidth * sizeof(Vector3), TextureAlignment));
			if (!stagingLut)
			{
				return false;
			}

			Vector3 *data = nullptr;
            stagingLut->Map((void **) &data, stagingLut->GetSize(), 0);
			if (!data)
			{
				stagingLut = {};
				return false;
			}
            for (int k = 0; k < size; k++)
            {
                for (int j = 0; j < size; j++)
                {
                    for (int i = 0; i < size; i++)
                    {
                        ParseResult ret = ParseResult::Value;
                        do
                        {
                            ret = ParseText(file, line, min, max);
                            if (ret == ParseResult::InvalidData)
                            {
								stagingLut->Unmap();
								stagingLut = {};
                                return false;
                            }
                        } while (ret == ParseResult::Text);

                        Vector3 *rgb = &data[i * size2d + j * size + k];
                        if (sscanf(line, "%f %f %f", &rgb->r, &rgb->g, &rgb->b) != 3)
                        {
							stagingLut->Unmap();
							stagingLut = {};
                            return false;
                        }
                    }
                }
            }
            stagingLut->Unmap();
        }
    }

    return true;
}

Lut3DFilter::Lut3DFilter(Device *device, const String &filepath, Type type) :
    FilterNode{},
    device{ device },
    type{ type },
    lutSize{}
{
	if (!SetType(type))
	{
		return;
	}

	if (!LoadLutFile(filepath))
	{
		return;
	}
}

bool Lut3DFilter::SetType(Type nextType)
{
	if (type == nextType && pipeline)
	{
		return true;
	}

	auto entryPoint = GetEntryPoint(nextType);
	auto shaderName = GetShaderName(nextType);
	if (!entryPoint || !shaderName)
	{
		LOG::ERR("Incorrect lut3d type specified - `{}`", uint32_t(nextType));
		return false;
	}
	Ref<Pipeline> nextPipeline = Graphics::GetPipeline(shaderName);
	if (!nextPipeline)
	{
		URef<Shader> shader = Graphics::CreateShaderByName(shaderName, entryPoint);
		if (!shader)
		{
			return false;
		}
		nextPipeline = device->CreateComputePipeline(shader);
		if (!nextPipeline)
		{
			return false;
		}
		Graphics::StorePipeline(shaderName, nextPipeline);
    }
	type = nextType;
	pipeline = nextPipeline;
	return true;
}

Lut3DFilter::~Lut3DFilter()
{

}

bool Lut3DFilter::LoadLutFile(const String &filepath)
{
	if (!pipeline)
	{
		return false;
	}

	Ref<Buffer> nextStagingLut;
	int nextLutSize = 0;
	if (!LoadCube(device, filepath, nextStagingLut, nextLutSize) || !nextStagingLut || nextLutSize < 2)
	{
		return false;
	}

	stagingLut = nextStagingLut;
	lutSize = nextLutSize;
    uploadedLut = std::make_shared<UploadedLut>();
	return true;
}

bool Lut3DFilter::Ready() const
{
	return pipeline && lutSize >= 2 && (stagingLut || lut);
}

void Lut3DFilter::Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread)
{
    if (!asyncComputeThread || !Ready() || input.size() != 1 || !input[0])
    {
        return;
    }
    const Ref<Pipeline> taskPipeline = pipeline;
    const Ref<DescriptorSet> taskDescriptorSet = device->CreateDescriptorSet(taskPipeline);
    if (!taskDescriptorSet)
    {
        return;
    }
    const uint32_t width = input[0]->GetWidth();
    const uint32_t height = input[0]->GetHeight();
    InvalidateOutput();
    output.emplace_back(CreateOutputTexture(device, Format::R32G32B32A32_SFLOAT,
        width, height, Texture::CalculateMipmapLevels(width, height), 1, TextureType::Storage));
    if (!output[0])
    {
        output.clear();
        return;
    }

    Ref<Buffer> taskUpload = stagingLut;
    const auto taskUploadedLut = uploadedLut;
    if (taskUpload)
    {
        std::lock_guard lock{ taskUploadedLut->mutex };
        if (taskUploadedLut->buffer)
        {
            lut = taskUploadedLut->buffer;
            taskUpload = nullptr;
            stagingLut = nullptr;
        }
    }
    if (taskUpload)
    {
        // A newly selected LUT gets a new buffer even when its size matches.
        // Old descriptors continue to reference their original immutable LUT.
        lut = device->CreateBuffer(BufferType::Storage,
            SLALIGN(taskUpload->GetSize(), TextureAlignment), MemoryType::Device, sizeof(Vector3));
        if (!lut)
        {
            output.clear();
            return;
        }
        stagingLut = {};
    }
    if (!lut)
    {
        output.clear();
        return;
    }
    const Ref<Buffer> taskLut = lut;
    const Ref<Texture> taskInput = input[0];
    const Ref<Texture> taskOutput = output[0];
    const int taskLutSize = lutSize;
    taskDescriptorSet->Set(0, taskInput);
    taskDescriptorSet->Set(1, taskOutput);
    taskDescriptorSet->Set(2, taskLut);
    asyncComputeThread->Execute<RecordingTask>([
        taskPipeline, taskDescriptorSet, taskLut, taskInput, taskOutput, taskLutSize, taskUpload]
        (CommandBuffer *commandBuffer) {
        if (!commandBuffer)
        {
            return;
        }
        if (taskUpload)
        {
            commandBuffer->MemoryCopy(taskLut, 0, taskUpload, 0, taskUpload->GetSize());
        }
        commandBuffer->SetImageLayout(
            taskOutput,
            ImageLayout::General,
            PipelineStage::All,
            PipelineStage::ComputeShading);
        struct
        {
            int lutSize;
            int lutSize2;
            int lutSize3;
        } pushConstant{
            taskLutSize, taskLutSize * taskLutSize, taskLutSize * taskLutSize * taskLutSize
        };
        commandBuffer->SetPipeline(taskPipeline);
        commandBuffer->SetDescriptorSet(taskDescriptorSet);
        commandBuffer->PushConstants(ShaderStage::Compute, &pushConstant, sizeof(pushConstant), 0);
        commandBuffer->Dispatch((taskOutput->GetWidth() + 31) / 32,
            (taskOutput->GetHeight() + 31) / 32, 1);
    });
    asyncComputeThread->Execute<ExecutionCompletedTask>([
        taskPipeline, taskDescriptorSet, taskLut, taskInput, taskOutput, taskUpload, taskUploadedLut] {
        if (taskUpload)
        {
            std::lock_guard lock{ taskUploadedLut->mutex };
            taskUploadedLut->buffer = taskLut;
        }
    });
}

}
