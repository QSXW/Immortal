#include "Pipeline.h"
#include "Device.h"
#include "RenderTarget.h"
#include "Texture.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace Immortal
{
namespace Vulkan
{

VkPrimitiveTopology CAST(GraphicsPipeline::PrimitiveType type)
{
    switch (type)
    {
    case GraphicsPipeline::PrimitiveType::Point:
        return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case GraphicsPipeline::PrimitiveType::Line:
        return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case GraphicsPipeline::PrimitiveType::Triangles:
    default:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
}

Pipeline::Pipeline(Device *device, VkPipelineBindPoint bindPoint) :
    device{ device },
    pipelineCache{ VK_NULL_HANDLE },
    pipelineLayout{},
    descriptorSetLayout{ VK_NULL_HANDLE },
    bindPoint{ bindPoint }
{

}

Pipeline::~Pipeline()
{
    Destroy();
}

void Pipeline::Destroy()
{
    if (device)
    {
	    device->Destroy(descriptorSetLayout);
        device->Destroy((VkPipelineLayout)pipelineLayout);
        device->DestroyAsync(handle);
        handle = VK_NULL_HANDLE;
        device = nullptr;
    }
}

void Pipeline::ConstructPipelineLayout(const std::vector<VkDescriptorSetLayoutBinding> &descriptorSetLayoutBindings, const std::vector<VkPushConstantRange> &pushConstantRanges)
{
	uint32_t maxBindingExclusive = 0;
	for (const auto &b : descriptorSetLayoutBindings)
	{
		maxBindingExclusive = (std::max)(maxBindingExclusive, b.binding + b.descriptorCount);
	}
	descriptorBindings = descriptorSetLayoutBindings;
	bindDescriptorTypes.assign(maxBindingExclusive, VK_DESCRIPTOR_TYPE_MAX_ENUM);
	for (size_t i = 0; i < descriptorSetLayoutBindings.size(); i++)
	{
		auto &descriptorSetLayout = descriptorSetLayoutBindings[i];
		for (uint32_t element = 0; element < descriptorSetLayout.descriptorCount; element++)
		{
			bindDescriptorTypes[descriptorSetLayout.binding + element] = descriptorSetLayout.descriptorType;
		}
    }

    usesDescriptorHeap = ConstructDescriptorHeapLayout(descriptorSetLayoutBindings, pushConstantRanges);
    if (usesDescriptorHeap)
    {
        return;
    }

    VkDescriptorSetLayoutCreateInfo descriptorSetLayoutCreateInfo = {
        .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .pNext        = nullptr,
	    .bindingCount = uint32_t(descriptorSetLayoutBindings.size()),
	    .pBindings    = descriptorSetLayoutBindings.data(),
    };

    Check(device->Create(&descriptorSetLayoutCreateInfo, &descriptorSetLayout));

    VkPipelineLayoutCreateInfo pipelineLayoutCreateInfo = {
        .sType                   = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .pNext                   = nullptr,
        .flags                   = 0,
        .setLayoutCount          = 1,
        .pSetLayouts             = &descriptorSetLayout,
        .pushConstantRangeCount  = uint32_t(pushConstantRanges.size()),
        .pPushConstantRanges     = pushConstantRanges.data()
    };
    
    PipelineLayout{
	    *device,
	    &pipelineLayoutCreateInfo
    }.Swap(pipelineLayout);
}

bool Pipeline::ConstructDescriptorHeapLayout(const std::vector<VkDescriptorSetLayoutBinding> &bindings, const std::vector<VkPushConstantRange> &pushConstants)
{
    heapMappings.clear();
    heapDescriptorCounts = {};
    heapDescriptorIndices.assign(bindDescriptorTypes.size(), 0);
    heapPushOffset = 0;
    if (!device->IsDescriptorHeapEnabled())
    {
        return false;
    }
    uint64_t pushEnd = 0;
    for (const auto &range : pushConstants)
    {
        pushEnd = (std::max)(pushEnd, uint64_t(range.offset) + range.size);
    }
    pushEnd = (pushEnd + 3) & ~uint64_t(3);
    if (pushEnd + 2 * sizeof(uint32_t) > device->GetDescriptorHeapProperties().maxPushDataSize)
    {
        LOG::WARN("Vulkan pipeline has no push data space for heap offsets; using descriptor sets");
        return false;
    }
    heapPushOffset = uint32_t(pushEnd);
    for (const auto &binding : bindings)
    {
        // The public descriptor API supplies separate images and samplers.
        // Preserve the legacy path for layouts outside that interface.
        if (!binding.descriptorCount || binding.pImmutableSamplers ||
            binding.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
            binding.descriptorType > VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT)
        {
            LOG::WARN("Vulkan descriptor layout requires the descriptor set path");
            return false;
        }
        const bool sampler = binding.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER;
        const uint32_t stride = device->GetDescriptorHeapStride(sampler);
        auto &count = heapDescriptorCounts[sampler];
        const uint64_t nextCount = uint64_t(count) + binding.descriptorCount;
        if (nextCount * stride > (std::numeric_limits<uint32_t>::max)())
        {
            return false;
        }
        for (uint32_t element = 0; element < binding.descriptorCount; element++)
        {
            heapDescriptorIndices[binding.binding + element] = count + element;
        }
        VkDescriptorSetAndBindingMappingEXT mapping{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_AND_BINDING_MAPPING_EXT };
        mapping.descriptorSet = 0;
        mapping.firstBinding = binding.binding;
        mapping.bindingCount = 1;
        mapping.resourceMask = VK_SPIRV_RESOURCE_TYPE_ALL_EXT;
        mapping.source = VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_PUSH_INDEX_EXT;
        mapping.sourceData.pushIndex.heapOffset = count * stride;
        mapping.sourceData.pushIndex.pushOffset = heapPushOffset + (sampler ? sizeof(uint32_t) : 0);
        // Push the allocation's byte offset, so page padding and reservations
        // do not need to be baked into the pipeline or shader.
        mapping.sourceData.pushIndex.heapIndexStride = 1;
        mapping.sourceData.pushIndex.heapArrayStride = stride;
        heapMappings.push_back(mapping);
        count = uint32_t(nextCount);
    }
    return true;
}

void Pipeline::MapHeapShaderStage(VkPipelineShaderStageCreateInfo &stage, VkShaderDescriptorSetAndBindingMappingInfoEXT &mappingInfo) const
{
    if (usesDescriptorHeap)
    {
        mappingInfo.sType = VK_STRUCTURE_TYPE_SHADER_DESCRIPTOR_SET_AND_BINDING_MAPPING_INFO_EXT;
        mappingInfo.pNext = stage.pNext;
        mappingInfo.mappingCount = uint32_t(heapMappings.size());
        mappingInfo.pMappings = heapMappings.data();
        stage.pNext = &mappingInfo;
    }
}

GraphicsPipeline::GraphicsPipeline(Device *device) :
    Pipeline{ device }
{
	SetBindPoint(VK_PIPELINE_BIND_POINT_GRAPHICS);
}

GraphicsPipeline::GraphicsPipeline(Device *device, Ref<Shader::Super> shader) :
    Pipeline{ device }
{

}

GraphicsPipeline::GraphicsPipeline(Device *device, Shader *shader) :
    Pipeline{ device }
{

}

GraphicsPipeline::~GraphicsPipeline()
{

}

void GraphicsPipeline::Construct(SuperShader **_ppShader, size_t shaderCount, const InputElementDescription &description, const std::vector<Format> &outputDescription)
{
    std::vector<VkPipelineShaderStageCreateInfo> stageCreateInfo;
    stageCreateInfo.reserve(shaderCount);

    std::vector<VkPushConstantRange> pushConstantRanges;
	std::vector<VkDescriptorSetLayoutBinding> descriptorSetLayoutBindings;
    std::vector<VkPipelineShaderStageModuleIdentifierCreateInfoEXT> pipelineShaderStageModuleIdentifierCreateInfos(shaderCount);

    bool isShaderModuleIdentifierEnabled = false;
    Shader **ppShader = (Shader **)(_ppShader);
    for (size_t i = 0; i < shaderCount; i++)
    {
        Shader *shader = ppShader[i];
        VkPipelineShaderStageCreateInfo pipelineShaderStageCreateInfo{};

		shader->GetPipelineShaderStageCreateInfo(&pipelineShaderStageCreateInfo, &pipelineShaderStageModuleIdentifierCreateInfos[i]);
		stageCreateInfo.emplace_back(pipelineShaderStageCreateInfo);

        if (pipelineShaderStageModuleIdentifierCreateInfos[i].identifierSize > 0)
        {
		    isShaderModuleIdentifierEnabled = true;
        }

        pushConstantRanges.insert(pushConstantRanges.end(), shader->GetPushConstantRanges().begin(), shader->GetPushConstantRanges().end());

        for (auto &binding : shader->GetDescriptorSetLayoutBinding())
        {
			size_t j = 0;
            for (; j < descriptorSetLayoutBindings.size(); j++)
            {
                if (binding.binding == descriptorSetLayoutBindings[j].binding)
                {
					descriptorSetLayoutBindings[j].stageFlags |= binding.stageFlags;
					break;
                }
            }
            if (j == descriptorSetLayoutBindings.size())
            {
				descriptorSetLayoutBindings.emplace_back(binding);
            }
        }
		// descriptorSetLayoutBindings.insert(descriptorSetLayoutBindings.end(), shader->GetDescriptorSetLayoutBinding().begin(), shader->GetDescriptorSetLayoutBinding().end());
    }

    ConstructPipelineLayout(descriptorSetLayoutBindings, pushConstantRanges);

    std::vector<VkShaderDescriptorSetAndBindingMappingInfoEXT> heapMappingInfos(shaderCount);
    for (size_t i = 0; i < shaderCount; i++)
    {
        MapHeapShaderStage(stageCreateInfo[i], heapMappingInfos[i]);
    }

    std::vector<VkVertexInputAttributeDescription> vertexInputAttributeDescriptions;
    vertexInputAttributeDescriptions.reserve(description.Size());
	for (uint32_t i = 0; i < description.Size(); i++)
    {
        vertexInputAttributeDescriptions.emplace_back(VkVertexInputAttributeDescription{
		    .location = i,
            .binding  = 0,
            .format   = description[i].GetFormat(),
            .offset   = description[i].GetOffset(),
        });
    }

    VkVertexInputBindingDescription vertexInputBindingDescription = {
        .binding   = 0,
		.stride    = description.GetStride(),
		.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
    };

    VkPipelineInputAssemblyStateCreateInfo inputAssemblyStateCreateInfo = {
		.sType                  = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .pNext                  = nullptr,
        .flags                  = 0,
		.topology               = CAST(PrimitiveType::Triangles),
        .primitiveRestartEnable = VK_FALSE,
    };

    VkPipelineVertexInputStateCreateInfo vertexInputStateCreateInfo = {
		.sType                           = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .pNext                           = nullptr,
        .flags                           = 0,
        .vertexBindingDescriptionCount   = 1,
        .pVertexBindingDescriptions      = &vertexInputBindingDescription,
		.vertexAttributeDescriptionCount = uint32_t(vertexInputAttributeDescriptions.size()),
		.pVertexAttributeDescriptions = vertexInputAttributeDescriptions.data()
    };

    VkPipelineRasterizationStateCreateInfo rasterizationStateCreateInfo = {
	    .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .pNext                   = nullptr, 
        .flags                   = 0,
        .depthClampEnable        = VK_FALSE,
        .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode             = VK_POLYGON_MODE_FILL,
        .cullMode                = VK_CULL_MODE_NONE,
        .frontFace               = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .depthBiasEnable         = VK_FALSE,
        .depthBiasConstantFactor = 0,
        .depthBiasClamp          = 0,
        .depthBiasSlopeFactor    = 0,
        .lineWidth               = 1.0f,
    };
	if (flags & Pipeline::State::ShadowPass)
	{
		rasterizationStateCreateInfo.cullMode = VK_CULL_MODE_NONE;
		rasterizationStateCreateInfo.depthBiasEnable = VK_TRUE;
	}

	size_t colorBlendSize = outputDescription.size();
	if (outputDescription.back().IsDepth())
    {
		colorBlendSize--;
    }

	std::vector<VkPipelineColorBlendAttachmentState> colorBlendAttachmentStates;
	colorBlendAttachmentStates.resize(colorBlendSize);
	for (size_t i = 0; i < colorBlendAttachmentStates.size(); i++)
    {
		auto &colorBlendAttachmentState = colorBlendAttachmentStates[i];

		colorBlendAttachmentState.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (!i && flags & Pipeline::State::Blend)
        {
            colorBlendAttachmentState.blendEnable         = VK_TRUE;
            colorBlendAttachmentState.colorBlendOp        = VK_BLEND_OP_ADD;
            colorBlendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            colorBlendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            colorBlendAttachmentState.alphaBlendOp        = VK_BLEND_OP_ADD;
            colorBlendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            colorBlendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        }
        else
        {
			colorBlendAttachmentState.blendEnable = VK_FALSE;
        }
    }

    VkPipelineColorBlendStateCreateInfo colorBlendStateCreateInfo = {
        .sType              = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .pNext              = nullptr,
        .flags              = 0,
        .logicOpEnable      = {},
        .logicOp            = {},
	    .attachmentCount    = uint32_t(colorBlendAttachmentStates.size()),
        .pAttachments       = colorBlendAttachmentStates.data(), 
	    .blendConstants     = { 1.0f, 1.0f, 1.0f, 1.0f }
	};

    VkPipelineDepthStencilStateCreateInfo depthStencilStateCreateInfo = {
        .sType                 = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .pNext                 = nullptr,
	    .flags                 = {},
        .depthTestEnable       = flags & Pipeline::State::Depth ? VK_TRUE : VK_FALSE,
	    .depthWriteEnable      = depthStencilStateCreateInfo.depthTestEnable,
        .depthCompareOp        = VK_COMPARE_OP_LESS_OR_EQUAL,
        .depthBoundsTestEnable = VK_FALSE,
        .stencilTestEnable     = VK_FALSE,
        .front                 = {
            .failOp      = VK_STENCIL_OP_KEEP,
            .passOp      = VK_STENCIL_OP_KEEP,
	        .depthFailOp = {},
            .compareOp   = VK_COMPARE_OP_ALWAYS,
	        .compareMask = {},
            .writeMask   = {},
            .reference   = {},
        },
        .back            = depthStencilStateCreateInfo.front,
        .minDepthBounds  = 0,
        .maxDepthBounds  = 0,
	};


    VkPipelineViewportStateCreateInfo viewportStateCreateInfo = {
        .sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .pNext         = nullptr,
        .flags         = 0,
        .viewportCount = 1,
        .pViewports    = {},
        .scissorCount  = 1,
	    .pScissors     = {},
	};

    VkPipelineMultisampleStateCreateInfo multisampleStateCreateInfo = {
		.sType                 = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .pNext                 = nullptr,
        .flags                 = 0,
	    .rasterizationSamples  = VK_SAMPLE_COUNT_1_BIT,
        .sampleShadingEnable   = {},
        .minSampleShading      = {},
        .pSampleMask           = {},
	    .alphaToCoverageEnable = {},
        .alphaToOneEnable      = {},
	};

    std::vector<VkDynamicState> dynamicStates = {
	    VK_DYNAMIC_STATE_VIEWPORT,
	    VK_DYNAMIC_STATE_SCISSOR,
	    VK_DYNAMIC_STATE_BLEND_CONSTANTS,
    };
	if (flags & Pipeline::State::ShadowPass)
	{
		dynamicStates.push_back(VK_DYNAMIC_STATE_DEPTH_BIAS);
	}

    VkPipelineDynamicStateCreateInfo dynamicStateCreateInfo = {
        .sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .pNext             = nullptr,
        .flags             = 0,
		.dynamicStateCount = uint32_t(dynamicStates.size()),
        .pDynamicStates    = dynamicStates.data(),
    };

    VkFormat depthAttachmentFormat   = VK_FORMAT_UNDEFINED;
	VkFormat stencilAttachmentFormat = VK_FORMAT_UNDEFINED;
    LightArray<VkFormat> colorAttachmentFormats;
    for (auto &format : outputDescription)
    {
        if (format.IsDepth())
        {
			depthAttachmentFormat = format;
        }
        else
        {
			colorAttachmentFormats.emplace_back(format);
        }
    }

    VkPipelineRenderingCreateInfoKHR renderingCreateInfoKHR {
        .sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR,
        .pNext                   = nullptr,
        .viewMask                = {},
        .colorAttachmentCount    = uint32_t(colorAttachmentFormats.size()),
	    .pColorAttachmentFormats = colorAttachmentFormats.data(),
        .depthAttachmentFormat   = depthAttachmentFormat,
        .stencilAttachmentFormat = stencilAttachmentFormat,
    };

    VkGraphicsPipelineCreateInfo createInfo = {
        .sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext               = &renderingCreateInfoKHR,
        .flags               = 0,
	    .stageCount          = uint32_t(stageCreateInfo.size()),
        .pStages             = stageCreateInfo.data(),
        .pVertexInputState   = description.Size() == 0 ? nullptr : &vertexInputStateCreateInfo,
	    .pInputAssemblyState = description.Size() == 0 ? nullptr : &inputAssemblyStateCreateInfo,
        .pTessellationState  = nullptr,
        .pViewportState      = &viewportStateCreateInfo,
        .pRasterizationState = &rasterizationStateCreateInfo,
        .pMultisampleState   = &multisampleStateCreateInfo,
        .pDepthStencilState  = &depthStencilStateCreateInfo,
        .pColorBlendState    = &colorBlendStateCreateInfo,
        .pDynamicState       = &dynamicStateCreateInfo,
        .layout              = usesDescriptorHeap ? VK_NULL_HANDLE : VkPipelineLayout(pipelineLayout),
        .renderPass          = VK_NULL_HANDLE,
        .subpass             = 0,
        .basePipelineHandle  = VK_NULL_HANDLE,
        .basePipelineIndex   = 0,
    };

    if (isShaderModuleIdentifierEnabled)
    {
		createInfo.flags |= VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT;
    }

    VkPipelineCreateFlags2CreateInfoKHR heapFlags{ VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR };
    if (usesDescriptorHeap)
    {
        heapFlags.flags = VkPipelineCreateFlags2KHR(createInfo.flags) | VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT;
        heapFlags.pNext = createInfo.pNext;
        createInfo.pNext = &heapFlags;
    }

    VkResult result = device->CreatePipelines(pipelineCache, 1, &createInfo, &handle);
    if (result == VK_PIPELINE_COMPILE_REQUIRED_EXT)
    {
		for (size_t i = 0; i < shaderCount; i++)
		{
			Shader *shader = ppShader[i];
			shader->ConstructShaderModule();
			shader->GetPipelineShaderStageCreateInfo(&stageCreateInfo[i], nullptr);
            MapHeapShaderStage(stageCreateInfo[i], heapMappingInfos[i]);
		}
		createInfo.flags = {};
        heapFlags.flags = VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT;
		result = device->CreatePipelines(pipelineCache, 1, &createInfo, &handle);
    }
	Check(result);
}

ComputePipeline::ComputePipeline(Device *device, Shader *shader) :
    Pipeline{ device, VK_PIPELINE_BIND_POINT_COMPUTE }
{
    THROWIF(shader->GetStage() != VK_SHADER_STAGE_COMPUTE_BIT, "Init compute pipeline with incorrect shader source type");

    ConstructPipelineLayout(shader->GetDescriptorSetLayoutBinding(), shader->GetPushConstantRanges());

    VkPipelineShaderStageCreateInfo shaderStageCreateInfo{};
	VkPipelineShaderStageModuleIdentifierCreateInfoEXT shaderStageModuleIdentifierCreateInfo{};
	shader->GetPipelineShaderStageCreateInfo(&shaderStageCreateInfo, &shaderStageModuleIdentifierCreateInfo);

    VkShaderDescriptorSetAndBindingMappingInfoEXT heapMappingInfo{};
    MapHeapShaderStage(shaderStageCreateInfo, heapMappingInfo);

    VkComputePipelineCreateInfo createInfo{
        .sType              = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .pNext              = nullptr,
        .flags              = {},
        .stage              = shaderStageCreateInfo,
        .layout             = usesDescriptorHeap ? VK_NULL_HANDLE : VkPipelineLayout(pipelineLayout),
        .basePipelineHandle = VK_NULL_HANDLE,
        .basePipelineIndex  = 0,
    };

    if (shaderStageModuleIdentifierCreateInfo.identifierSize)
    {
		createInfo.flags |= VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT;
    }

    VkPipelineCreateFlags2CreateInfoKHR heapFlags{ VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR };
    if (usesDescriptorHeap)
    {
        heapFlags.flags = VkPipelineCreateFlags2KHR(createInfo.flags) | VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT;
        createInfo.pNext = &heapFlags;
    }

    VkResult result = device->CreatePipelines(pipelineCache, 1, &createInfo, &handle);
	if (result == VK_PIPELINE_COMPILE_REQUIRED_EXT)
    {
		createInfo.flags = {};
        heapFlags.flags = VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT;
		shader->ConstructShaderModule();
		shader->GetPipelineShaderStageCreateInfo(&createInfo.stage, nullptr);
        MapHeapShaderStage(createInfo.stage, heapMappingInfo);
		result = device->CreatePipelines(pipelineCache, 1, &createInfo, &handle);
    }
	Check(result);
}

ComputePipeline::ComputePipeline(Device *device, SuperShader *shader) :
    ComputePipeline{ device, InterpretAs<Shader>(shader) }
{

}

ComputePipeline::~ComputePipeline()
{

}

}
}
