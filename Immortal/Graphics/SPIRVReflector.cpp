#include "SPIRVReflector.h"

#include "Core.h"
#include <spirv_glsl.hpp>

namespace Immortal
{

static inline VkDescriptorSetLayoutBinding GetDescriptorSetLayout(spirv_cross::CompilerGLSL *glsl, spirv_cross::Resource &resource, VkDescriptorType descriptorType)
{
	spirv_cross::SPIRType type = glsl->get_type(resource.type_id);
    if (type.image.dim == spv::DimBuffer)
    {
        if (descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
        {
            descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
        }
        else if (descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
        {
            descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        }
    }
	VkDescriptorSetLayoutBinding binding = {
		.binding            = glsl->get_decoration(resource.id, spv::DecorationBinding),
		.descriptorType     = descriptorType,
		.descriptorCount    = type.array.empty() ? 1 : type.array[0],
		.stageFlags         = {},
		.pImmutableSamplers = nullptr,
	};

	return binding;
}

static VkShaderStageFlagBits GetShaderStage(spv::ExecutionModel model)
{
	switch (model)
	{
		case spv::ExecutionModelVertex:                 return VK_SHADER_STAGE_VERTEX_BIT;
		case spv::ExecutionModelTessellationControl:    return VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
		case spv::ExecutionModelTessellationEvaluation: return VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
		case spv::ExecutionModelGeometry:               return VK_SHADER_STAGE_GEOMETRY_BIT;
		case spv::ExecutionModelFragment:               return VK_SHADER_STAGE_FRAGMENT_BIT;
		case spv::ExecutionModelGLCompute:              return VK_SHADER_STAGE_COMPUTE_BIT;
		case spv::ExecutionModelMeshNV:
		case spv::ExecutionModelMeshEXT:                return VK_SHADER_STAGE_MESH_BIT_EXT;
		default:                                      return VK_SHADER_STAGE_ALL;
	}
}

bool SPRIVReflector::Reflect(const void *spriv, size_t size, std::vector<VkDescriptorSetLayoutBinding> &descriptorSetLayoutBindings, std::vector<VkPushConstantRange> &pushConstantRanges, VkShaderStageFlagBits stage, std::string *entryPoint)
{
	URef<spirv_cross::CompilerGLSL> glsl{ new spirv_cross::CompilerGLSL{ (const uint32_t *) spriv, size / sizeof(uint32_t) } };
	if (!glsl)
	{
		return false;
	}

	if (entryPoint)
	{
		const auto entries = glsl->get_entry_points_and_stages();
		const spirv_cross::EntryPoint *selected = nullptr;
		for (const auto &entry : entries)
		{
			if (GetShaderStage(entry.execution_model) != stage ||
				(!entryPoint->empty() && entry.name != *entryPoint))
			{
				continue;
			}
			if (selected)
			{
				return false;
			}
			selected = &entry;
		}
		if (!selected)
		{
			return false;
		}
		glsl->set_entry_point(selected->name, selected->execution_model);
		*entryPoint = selected->name;
	}

	URef<spirv_cross::ShaderResources> spirvResources{ new spirv_cross::ShaderResources{ glsl->get_shader_resources() } };
	if (!spirvResources)
	{
		return false;
	}

	for (auto &resource : spirvResources->uniform_buffers)
	{
		descriptorSetLayoutBindings.emplace_back(GetDescriptorSetLayout(glsl, resource, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER));
	}
	for (auto &resource : spirvResources->separate_images)
	{
		descriptorSetLayoutBindings.emplace_back(GetDescriptorSetLayout(glsl, resource, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE));
	}
	for (auto &resource : spirvResources->separate_samplers)
	{
		descriptorSetLayoutBindings.emplace_back(GetDescriptorSetLayout(glsl, resource, VK_DESCRIPTOR_TYPE_SAMPLER));
	}
	for (auto &resource : spirvResources->storage_images)
	{
		descriptorSetLayoutBindings.emplace_back(GetDescriptorSetLayout(glsl, resource, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE));
	}
	for (auto &resource : spirvResources->storage_buffers)
	{
		descriptorSetLayoutBindings.emplace_back(GetDescriptorSetLayout(glsl, resource, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER));
	}
	for (auto &resource : spirvResources->push_constant_buffers)
	{
		spirv_cross::SPIRType type = glsl->get_type(resource.base_type_id);
		pushConstantRanges.emplace_back(VkPushConstantRange{
			.stageFlags = {},
			.offset     = 0,
			.size       = uint32_t(glsl->get_declared_struct_size(type)),
		});
	}

	return true;
}

};
