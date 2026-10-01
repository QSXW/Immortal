#pragma once

#include "Graphics/Device.h"
#include "Graphics/LightGraphics.h"

namespace Immortal
{
namespace OpenGL
{

class IMMORTAL_API Device : public SuperDevice
{
public:
	using SuperDevice::CreateBuffer;

	Device();

	virtual ~Device() override;

    virtual Anonymous GetBackendHandle() const override;

    virtual BackendAPI GetBackendAPI() override;

    virtual SuperQueue *CreateQueue(QueueType type, QueuePriority priority = QueuePriority::Normal) override;

    virtual SuperCommandBuffer *CreateCommandBuffer(QueueType type) override;

    virtual SuperSwapchain *CreateSwapchain(SuperQueue *queue, Window *window, Format format, uint32_t bufferCount, SwapchainMode mode, SwapchainHDRMode hdrMode) override;

    virtual SuperSampler *CreateSampler(Filter filter, AddressMode addressMode, CompareOperation compareOperation = CompareOperation::Never, float minLod = .0f, float maxLod = 16.0f) override;

    virtual SuperSampler *CreateSampler(
        Filter mipFilter,
        Filter minFilter,
        Filter magFilter,
        AddressMode addressMode,
        CompareOperation compareOperation = CompareOperation::Never,
        float minLod = .0f,
        float maxLod = 16.0f) override;

    virtual SuperShader *CreateShader(const std::string &name, ShaderStage stage, const std::string &source, const std::string &entryPoint, const ShaderMacro *pMacro = nullptr, uint32_t numMacro = 0) override;

    virtual SuperGraphicsPipeline *CreateGraphicsPipeline() override;

    virtual SuperComputePipeline *CreateComputePipeline(SuperShader *shader) override;

    virtual SuperBuffer *CreateBuffer(BufferType type, size_t size) override;

    virtual SuperBuffer *CreateBuffer(BufferType type, size_t size, MemoryType memoryType, uint32_t byteStride = 1) override;

    virtual SuperBufferView *CreateBufferView(SuperBuffer *buffer, Format format, uint32_t byteStride) override;

	virtual SuperBufferView *CreateBufferView(SuperBuffer *buffer, const BufferViewDescription &description) override;

    virtual SuperTexture *CreateTexture(Format format, uint32_t width, uint32_t height, uint16_t mipLevels = 1, uint16_t arrayLayers = 1, TextureType type = TextureType::None) override;

    virtual SuperTextureView *CreateTextureView(
        SuperTexture *texture,
        uint32_t baseMipLevel = 0,
        uint32_t baseArrayLayer = 0,
        uint32_t mipLevelCount = 0,
        uint32_t arrayLayerCount = 0) override;

	virtual SuperTextureView *CreateTextureView(SuperTexture *texture, const TextureViewDescription &description) override;

    virtual SuperDescriptorSet *CreateDescriptorSet(SuperPipeline *pipeline) override;

    virtual SuperGPUEvent *CreateGPUEvent(const std::string &name) override;

    virtual SuperRenderTarget *CreateRenderTarget(uint32_t width, uint32_t height, const Format *pColorAttachmentFormats, uint32_t colorAttachmentCount, Format depthAttachmentFormat = {}, const ClearValue *pClearValues = nullptr, uint32_t sampleCount = 1) override;

protected:
	bool loaded;
};

}
}
