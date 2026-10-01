#pragma once

#include "Filter.h"
#include "Vision/Types.h"

namespace Immortal
{

// This layout is mirrored by HLSL/dolby_vision.hlsl. Keep all scalar members
// 32-bit so StructuredBuffer addressing is identical on D3D12 and Vulkan.
struct DolbyVisionShaderParameters
{
    uint32_t enabled = 0;
    uint32_t nlqActive = 0;
    uint32_t elAvailable = 0;
    uint32_t sceneRefresh = 0;
    uint32_t blBitDepth = 0;
    uint32_t reserved[3]{};

    uint32_t numPivots[3]{};
    uint32_t method[3][8]{};
    uint32_t polyOrder[3][8]{};
    float pivots[3][9]{};
    float polyCoeffs[3][8][3]{};
    uint32_t mmrOrder[3][8]{};
    float mmrConstant[3][8]{};
    float mmrCoeffs[3][8][3][7]{};

    float nlqOffset[3]{};
    float nlqSlope[3]{};
    float nlqThreshold[3]{};
    float yccToRgb[3][3]{};
    float yccToRgbOffset[3]{};
    float rgbToLms[3][3]{};
};

static_assert(sizeof(DolbyVisionShaderParameters) == 2960,
    "DolbyVisionShaderParameters must match HLSL/dolby_vision.hlsl offsets");

class DolbyVisionFilter final : public FilterNode
{
public:
    Ref<FilterNode> CreateExecutionSnapshot() const override { return CopyExecutionSnapshot(*this); }

    explicit DolbyVisionFilter(Device *device);

    bool IsAvailable() const
    {
        return device && pipeline;
    }

    void SetMetadata(const Vision::DolbyVisionMetadataProperty *metadata);

    void SetEnhancementLayer(const Ref<Texture> &layer)
    {
        enhancementLayer = layer;
        parameters.elAvailable = enhancementLayer ? 1 : 0;
    }

    bool HasMetadata() const
    {
        return parameters.enabled != 0;
    }

    void Run(
        const std::vector<Ref<Texture>> &input,
        AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread()) override;

private:
    void CreateOutput(const Ref<Texture> &input);
    void SetPassthroughOutput(const std::vector<Ref<Texture>> &input);

private:
    Device *device = nullptr;
    Ref<Pipeline> pipeline;
    Ref<Texture> enhancementLayer;
    DolbyVisionShaderParameters parameters{};
};

}
