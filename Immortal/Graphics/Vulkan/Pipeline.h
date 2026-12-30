#pragma once

#include "Common.h"

#include "Graphics/RenderTarget.h"
#include "Graphics/Pipeline.h"
#include "Graphics/Texture.h"
#include "Shader.h"
#include "Buffer.h"
#include "PipelineLayout.h"
#include "Descriptor.h"
#include "DescriptorPool.h"
#include "DescriptorHeap.h"
#include "Barrier.h"
#include "Handle.h"

#include <queue>

namespace Immortal
{
namespace Vulkan
{

class Device;
class CommandBuffer;

class Pipeline : public virtual SuperPipeline, public Handle<VkPipeline>
{
public:
    using Super = SuperPipeline;

    struct DescriptorSetPack
    {
        static constexpr size_t Size = 3;

        uint32_t Sync = 0;

        VkDescriptorSet DescriptorSets[Size];
    };

    VKCPP_SWAPPABLE(Pipeline)

public:
	Pipeline(Device *device = nullptr, VkPipelineBindPoint bindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS);

    virtual ~Pipeline() override;

public:
	void ConstructPipelineLayout(const std::vector<VkDescriptorSetLayoutBinding> &descriptorSetLayoutBindings, const std::vector<VkPushConstantRange> &pushConstantRanges);

    void Destroy();

    VkPipelineLayout GetPipelineLayout() const
    {
		return pipelineLayout;
    }

    VkDescriptorSetLayout GetDescriptorSetLayout() const
    {
		return descriptorSetLayout;
    }

    VkPipelineBindPoint GetBindPoint() const
    {
		return bindPoint;
    }

    void SetBindPoint(VkPipelineBindPoint value)
    {
		bindPoint = value;
    }

    const std::vector<VkDescriptorType> &GetDescriptorTypes() const
    {
		return bindDescriptorTypes;
    }

    const std::vector<VkDescriptorSetLayoutBinding> &GetDescriptorBindings() const
    {
        return descriptorBindings;
    }

    bool UsesDescriptorHeap() const { return usesDescriptorHeap; }
    uint32_t GetHeapDescriptorCount(bool sampler) const { return heapDescriptorCounts[sampler]; }
    uint32_t GetHeapPushOffset() const { return heapPushOffset; }
    const std::vector<uint32_t> &GetHeapDescriptorIndices() const { return heapDescriptorIndices; }

    void Swap(Pipeline &other)
    {
		Handle::Swap(other);
		std::swap(device,              other.device             );
		std::swap(pipelineCache,       other.pipelineCache      );
		std::swap(pipelineLayout,      other.pipelineLayout     );
		std::swap(descriptorSetLayout, other.descriptorSetLayout);
		std::swap(bindPoint,           other.bindPoint          );
		std::swap(bindDescriptorTypes, other.bindDescriptorTypes);
        std::swap(descriptorBindings, other.descriptorBindings);
        std::swap(usesDescriptorHeap, other.usesDescriptorHeap);
        std::swap(heapDescriptorCounts, other.heapDescriptorCounts);
        std::swap(heapDescriptorIndices, other.heapDescriptorIndices);
        std::swap(heapMappings, other.heapMappings);
        std::swap(heapPushOffset, other.heapPushOffset);
    }

protected:
    bool ConstructDescriptorHeapLayout(const std::vector<VkDescriptorSetLayoutBinding> &bindings, const std::vector<VkPushConstantRange> &pushConstants);
    void MapHeapShaderStage(VkPipelineShaderStageCreateInfo &stage, VkShaderDescriptorSetAndBindingMappingInfoEXT &mappingInfo) const;

    bool usesDescriptorHeap = false;
    std::array<uint32_t, 2> heapDescriptorCounts{};
    std::vector<uint32_t> heapDescriptorIndices;
    std::vector<VkDescriptorSetAndBindingMappingEXT> heapMappings;
    uint32_t heapPushOffset = 0;

    Device *device{ nullptr };

    VkPipelineCache pipelineCache{VK_NULL_HANDLE};

    PipelineLayout pipelineLayout;

    VkDescriptorSetLayout descriptorSetLayout;

    VkPipelineBindPoint bindPoint;

    std::vector<VkDescriptorType> bindDescriptorTypes;
    std::vector<VkDescriptorSetLayoutBinding> descriptorBindings;
};

class GraphicsPipeline : public Pipeline, public SuperGraphicsPipeline
{
public:
    using NativeSuper = Vulkan::Pipeline;

    using Super = SuperGraphicsPipeline;

    static constexpr VkPipelineBindPoint BindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;

    struct State
    {
        VkPipelineVertexInputStateCreateInfo vertexInput;

        VkPipelineInputAssemblyStateCreateInfo inputAssembly;

        VkPipelineRasterizationStateCreateInfo rasterization;

        VkPipelineColorBlendStateCreateInfo colorBlend;

        VkPipelineDepthStencilStateCreateInfo depthStencil;

        VkPipelineViewportStateCreateInfo viewport;

        VkPipelineMultisampleStateCreateInfo multiSample;

        VkPipelineDynamicStateCreateInfo dynamic;

        std::vector<VkVertexInputAttributeDescription> inputAttributeDescriptions;

        std::vector<VkVertexInputBindingDescription> vertexInputBidings;
    };

public:
    GraphicsPipeline(Device *device);

    GraphicsPipeline(Device *device, Ref<Shader::Super> shader);

    GraphicsPipeline(Device *device, Shader *shader);

    virtual ~GraphicsPipeline() override;

    virtual void Construct(SuperShader **ppShader, size_t shaderCount, const InputElementDescription &description, const std::vector<Format> &outputDescription) override;
};

class ComputePipeline : public Pipeline, public SuperComputePipeline
{
public:
    using NativeSuper = Vulkan::Pipeline;

    using Super = SuperComputePipeline;

    static constexpr VkPipelineBindPoint BindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;

public:
	ComputePipeline(Device *device, Shader *shader);

	ComputePipeline(Device *device, SuperShader *shader);

    virtual ~ComputePipeline() override;
};

}
}
