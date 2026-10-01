#include "Shader.h"

#include <stack>

#include "Device.h"
#include "FileSystem/RF.h"
#include "Shared/DLLLoader.h"
#include "Graphics/DirectXShaderCompiler.h"
#include "Graphics/SPIRVReflector.h"

namespace Immortal
{
namespace Vulkan
{

static constexpr const char *SpirvCacheVersion = "vulkan-storage-image-formats-v3";

static std::string GetSpirvCacheName(const std::string &shaderName)
{
    return shaderName + ":" + SpirvCacheVersion;
}

void CacheSpirv(const std::filesystem::path &path, const std::string &shaderName, const std::string &src, const std::vector<uint8_t> &spirv, uint32_t identifierSize, const uint8_t *identifier)
{
    if (path.empty())
    {
        return;
    }
    const std::string filename = std::to_string(std::hash<std::string>{}(GetSpirvCacheName(shaderName))) + ".spirv";
    RF rf{ path / filename, Stream::Mode::Write };

    if (!rf.Writable())
    {
        return;
    }

    size_t srcHash = std::hash<std::string>{}(src);
    rf.Append(&srcHash);
    rf.Append(spirv);
	rf.Append(&identifierSize);
	rf.Append(identifier, identifierSize);
    rf.Write();
}

bool ReadSpirv(const std::filesystem::path &path, const std::string &shaderName, const std::string &src, std::vector<uint8_t> &spirv, uint32_t *pIdentifierSize, uint8_t *identifier)
{
    if (path.empty())
    {
        return false;
    }
    const std::string filename = std::to_string(std::hash<std::string>{}(GetSpirvCacheName(shaderName))) + ".spirv";
    RF rf{ path / filename, Stream::Mode::Read };
    if (!rf.Readable())
    {
        return false;
    }

    auto &chunks = rf.Read();
    if (chunks.size() < 2 || chunks.size() > 4)
    {
        LOG::WARN("Cached spirv file corrupted!");
        return false;
    }
    auto hash = *(const size_t *)(chunks[0].ptr);
    if (hash != std::hash<std::string>{}(src))
    {
        return false;
    }

    spirv.resize(chunks[1].size);
    memcpy(spirv.data(), chunks[1].ptr, chunks[1].size);

    if (chunks.size() == 4)
    {
		*pIdentifierSize = *(const uint32_t *)(chunks[2].ptr);
		memcpy(identifier, chunks[3].ptr, chunks[3].size);
    }

    return true;
}

static inline VkShaderStageFlagBits CAST(ShaderStage stage)
{
    switch (stage)
    {
        case ShaderStage::Vertex:
            return VK_SHADER_STAGE_VERTEX_BIT;
        case ShaderStage::Mesh:
            return VK_SHADER_STAGE_MESH_BIT_EXT;
        case ShaderStage::Pixel:
            return VK_SHADER_STAGE_FRAGMENT_BIT;
        case ShaderStage::Geometry:
            return VK_SHADER_STAGE_GEOMETRY_BIT;
        case ShaderStage::TesselationEvaluation:
            return VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
        case ShaderStage::TesselationControl:
            return VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
        case ShaderStage::Compute:
            return VK_SHADER_STAGE_COMPUTE_BIT;
        default:
            return VK_SHADER_STAGE_ALL;
    }
}

Shader::Shader(Device *device, const std::string &name, ShaderStage stage, const std::string &source, const std::string &entryPoint) :
    Super{},
    device{ device },
    spirv{},
    pushConstantRanges{},
    descriptorSetLayoutBindings{},
    entryPoint{ entryPoint },
    stage{ CAST(stage) },
    identifierSize{},
    identifier{}
{
    Load(name, stage, source, entryPoint);
}

Shader::Shader(Device *device, ShaderStage stage, const uint8_t *binary, uint32_t size) :
    Super{},
    device{ device },
    spirv{},
    pushConstantRanges{},
    descriptorSetLayoutBindings{},
    entryPoint{},
    stage{ CAST(stage) },
    identifierSize{},
    identifier{}
{
    ThrowIf(!binary || size < 5 * sizeof(uint32_t) || size % sizeof(uint32_t), "Invalid SPIR-V binary size");
    uint32_t magic = 0;
    memcpy(&magic, binary, sizeof(magic));
    ThrowIf(magic != 0x07230203u, "Invalid SPIR-V binary header");

    spirv.assign(binary, binary + size);
    Construct();
}

Shader::~Shader()
{
    if (device)
    {
        device->DestroyAsync(handle);
        handle = VK_NULL_HANDLE;
        device = nullptr;
    }
}

void Shader::ConstructShaderModule()
{
	VkShaderModuleCreateInfo createInfo{
    	.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
	    .pNext    = nullptr,
	    .flags    = {},
	    .codeSize = spirv.size(),
	    .pCode    = (uint32_t *)spirv.data(),
    };
	Check(device->Create(&createInfo, &handle));
}

void Shader::GetPipelineShaderStageCreateInfo(VkPipelineShaderStageCreateInfo *pPipelineShaderStageCreateInfo, VkPipelineShaderStageModuleIdentifierCreateInfoEXT *pIdentifierCreateInfo)
{
    VkPipelineShaderStageCreateInfo createInfo{
	    .sType               = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
	    .pNext               = nullptr,
	    .flags               = 0,
	    .stage               = GetStage(),
	    .module              = handle,
	    .pName               = GetEntryPoint(),
	    .pSpecializationInfo = nullptr,
    };

    if (handle == VK_NULL_HANDLE)
    {
		VkPipelineShaderStageModuleIdentifierCreateInfoEXT pipelineShaderStageModuleIdentifierCreateInfo = {
            .sType          = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_MODULE_IDENTIFIER_CREATE_INFO_EXT,
            .pNext          = nullptr,
            .identifierSize = identifierSize,
            .pIdentifier    = identifier
		};

		*pIdentifierCreateInfo = pipelineShaderStageModuleIdentifierCreateInfo;
		createInfo.pNext = (void *)pIdentifierCreateInfo;
    }

    *pPipelineShaderStageCreateInfo = createInfo;
}

void Shader::Load(const std::string &name, ShaderStage stage, const std::string &source, const std::string &entryPoint)
{
    const auto &cachePath = device->Get<PhysicalDevice>().Get<Instance>()->GetShaderCacheDirectory();
    const bool flexibleImageFormats = device->SupportsFlexibleStorageImageFormats();
    const std::string cacheName = name + (flexibleImageFormats ? ":unformatted" : ":typed");

    std::string error;
	VkShaderModuleCreateInfo createInfo = {
	    .sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
	    .pNext    = nullptr,
	    .flags    = {},
	    .codeSize = 0,
	    .pCode    = nullptr,
	};

    if (!ReadSpirv(cachePath, cacheName, source, spirv, &identifierSize, identifier))
    {
		DirectXShaderCompiler compiler{};
		if (!compiler.Compile(name, ShaderSourceType::HLSL, ShaderBinaryType::SPIRV, stage, source.size(), source.data(), entryPoint.c_str(), spirv, error, nullptr, 0, true, flexibleImageFormats))
        {
            LOG::FATAL("Failed to compiler Shader => {0}\n{1}", name, error);

            throw RuntimeException(error.c_str());
            return;
        }

        createInfo.codeSize = spirv.size();
		createInfo.pCode = (const uint32_t *) spirv.data();
        VkShaderModuleIdentifierEXT shaderModuleIdentifier{VK_STRUCTURE_TYPE_SHADER_MODULE_IDENTIFIER_EXT};
        if (device->IsEnabled(VK_EXT_SHADER_MODULE_IDENTIFIER_EXTENSION_NAME))
        {
		    device->GetShaderModuleCreateInfoIdentifierEXT(&createInfo, &shaderModuleIdentifier);
        }

        CacheSpirv(cachePath, cacheName, source, spirv, shaderModuleIdentifier.identifierSize, shaderModuleIdentifier.identifier);
    }

    Construct();
}

void Shader::Construct()
{
	ThrowIf(!SPRIVReflector::Reflect(spirv.data(), spirv.size(), descriptorSetLayoutBindings, pushConstantRanges, stage, &entryPoint),
		"SPIR-V has no unique matching shader entry point");

    if (!identifierSize)
    {
		ConstructShaderModule();
    }

    for (auto &descriptorSetLayoutBinding : descriptorSetLayoutBindings)
    {
		descriptorSetLayoutBinding.stageFlags = stage;
    }
    for (auto &pushConstantRanges : pushConstantRanges)
    {
        pushConstantRanges.stageFlags = stage;
    }
}

}
}
