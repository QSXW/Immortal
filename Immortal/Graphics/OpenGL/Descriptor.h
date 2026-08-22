#pragma once

#include "Common.h"

namespace Immortal
{
namespace OpenGL
{

enum class DescriptorType
{
    None,
    UniformBuffer,
    StorageBuffer,
    Sampler,
    SamplerImage2D,
    Image2D,
    SamplerBuffer,
    ImageBuffer,
    MaxTypes
};

struct Descriptor
{
    uint32_t handle{};

    uint32_t binding{};

	uint64_t offset{};

	uint64_t size{};

    DescriptorType type{ DescriptorType::None };

    GL_FORMAT format{ GL_FORMAT_INVALID };

    bool layered{};
};

}
}
