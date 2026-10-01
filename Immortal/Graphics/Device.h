#pragma once

#include "Core.h"
#include "Types.h"
#include "Format.h"
#include "QueryPool.h"
#include "Shared/IObject.h"
#include "ViewDescription.h"

namespace Immortal
{

class Queue;
class Buffer;
class BufferView;
class Texture;
class TextureView;
class Window;
class Swapchain;
class CommandBuffer;
class Sampler;
class Shader;
class GPUEvent;
class QueryPool;
class GraphicsPipeline;
class ComputePipeline;
class RenderTarget;
class Pipeline;
class Texture;
class DescriptorSet;
class RenderTarget;
class IMMORTAL_API Device
{
public:
    virtual ~Device() = default;

    /**
     * @brief Get the backend handle
     *
     * Vulkan: VkDevice
     * OpenGL: A pointer to GLFWwindow
     * D3D11:  A pointer to ID3D11Device
     * D3D12:  A pointer to ID3D12Device
     */
    virtual Anonymous GetBackendHandle() const = 0;

    /**
     * @brief Get the backend API Vulkan/OpenGL/D3D11/D3D12/Metal...
     */
    virtual BackendAPI GetBackendAPI() = 0;

    // Whether the same float storage-image shader can use both RGBA16F and RGBA32F.
    virtual bool SupportsFlexibleStorageImageFormats() const { return true; }

    /**
     * @brief create command queue
     * The graphics queue is available for executing render/compute/copy commands
     * The compute queue is available for compute/copy commands
     * The Transfer queue is only available for copy commands
     * The VideoDecoding queue is availale for video decoding commands
     * The VideoEncoding queue is availale for video encoding commands
     */
    virtual Queue *CreateQueue(QueueType type, QueuePriority priority = QueuePriority::Normal) = 0;

    /**
     * @brief Create a command buffer for commands recording
     * If the D3D12 backend is used. The type of the queue must be set the same as
     * the queue that executing this command buffer.
     */
    virtual CommandBuffer *CreateCommandBuffer(QueueType type = QueueType::Graphics) = 0;

    // AsyncComputeThread may record on a worker thread even when it submits
    // to the graphics queue. Backends with thread-affine/immediate contexts
    // can override this to allocate a worker-safe command buffer without
    // changing the UI command-buffer path.
    virtual CommandBuffer *CreateCommandBufferForAsync(QueueType type)
    {
		return CreateCommandBuffer(type);
    }

    /**
     * @brief Create a swapchain
     * @param             queue The queue that used to submit the commmand buffer that renders something into the render target the this swapchain
     * @param window      The pointer to the Window for surface creation
     * @param format      The render target format of the swapchain
     * @param bufferCount The number of the back buffer
     * @param mode         VerticalSync or None
     * @param hdrMode     Automatic, forced SDR, or forced HDR presentation
     */
    virtual Swapchain *CreateSwapchain(Queue *queue, Window *window, Format format, uint32_t bufferCount, SwapchainMode mode, SwapchainHDRMode hdrMode = SwapchainHDRMode::Disabled) = 0;

    /**
     * @brief Create a sampler
     */
    virtual Sampler *CreateSampler(Filter filter, AddressMode addressMode, CompareOperation compareOperation = CompareOperation::Never, float minLod = 0.0f, float maxLod = 16.0f)
    {
        return CreateSampler(filter, filter, filter, addressMode, compareOperation, minLod, maxLod);
    }

    /**
     * @brief Create a sampler with independent mip/min/mag filters.
     */
    virtual Sampler *CreateSampler(
        Filter mipFilter,
        Filter minFilter,
        Filter magFilter,
        AddressMode addressMode,
        CompareOperation compareOperation = CompareOperation::Never,
        float minLod = 0.0f,
        float maxLod = 16.0f) = 0;

    /**
     * @brief Create a shader
     * @param name       The name of the specific shader source, which is useful for error logging
     * @param state      The stage for the specific shader source
     * @param source     The shader source code
     * @param entryPoint The entry point of the shader program
     */
	virtual Shader *CreateShader(const std::string &name, ShaderStage stage, const std::string &source, const std::string &entryPoint, const ShaderMacro *pMacro = nullptr, uint32_t numMacro = 0) = 0;
    
    virtual Shader *CreateShader(ShaderStage stage, ShaderBinaryType type, const uint8_t *binary, uint32_t size)
    {
		return nullptr;
    }

    /**
     * @brief Create a graphics pipeline
     */
    virtual GraphicsPipeline *CreateGraphicsPipeline() = 0;

    /**
	 * @brief Create a compute pipeline
     * @param shader The shader that is loaded into the compute pipeline
	 */
    virtual ComputePipeline *CreateComputePipeline(Shader *shader) = 0;

    /**
     * @brief Create a buffer
     * @param size The size of the buffer
     * @param type The type of the buffer
     */
	virtual Buffer *CreateBuffer(BufferType type, size_t size) = 0;

    /**
	 * @brief Create a buffer with format
	 * @param size The size of the buffer
	 * @param type The type of the buffer
     * @param format of the buffer data
	 */
	virtual Buffer *CreateBuffer(BufferType type, size_t size, MemoryType memoryType, Format format)
    {
		return CreateBuffer(type, size, memoryType, format != Format::None ? format.GetTexelSize() : 1);
    }

    Buffer *CreateBuffer(BufferType type, size_t size, MemoryType memoryType, Format::ValueType format)
    {
        return CreateBuffer(type, size, memoryType, Format{ format });
    }

	virtual Buffer *CreateBuffer(BufferType type, size_t size, MemoryType memoryType, uint32_t byteStride = 1) = 0;

	virtual BufferView *CreateBufferView(Buffer *buffer, const BufferViewDescription &description) = 0;

	virtual BufferView *CreateBufferView(Buffer *buffer, Format format, uint32_t byteStride)
	{
		return CreateBufferView(buffer, BufferViewDescription{
			.format = format,
			.byteStride = byteStride,
		});
	}

    /**
	 * @brief Create a texture
	 */
    virtual Texture *CreateTexture(Format format, uint32_t width, uint32_t height, uint16_t mipLevels = 1, uint16_t arrayLayers = 1, TextureType type = TextureType::None) = 0;

    /**
     * @brief Create a texture view over a mip/layer subresource range.
     * A zero mip or layer count selects all remaining subresources.
     */
	virtual TextureView *CreateTextureView(Texture *texture, const TextureViewDescription &description) = 0;

    virtual TextureView *CreateTextureView(
        Texture *texture,
        uint32_t baseMipLevel = 0,
        uint32_t baseArrayLayer = 0,
        uint32_t mipLevelCount = 0,
        uint32_t arrayLayerCount = 0)
    {
		return CreateTextureView(texture, TextureViewDescription{
			.baseMipLevel = baseMipLevel,
			.mipLevelCount = mipLevelCount,
			.baseArrayLayer = baseArrayLayer,
			.arrayLayerCount = arrayLayerCount,
		});
    }

    /**
     * @brief Create a descriptor set, which is used to bind all of the resources that the pipeline will used at once
     */
    virtual DescriptorSet *CreateDescriptorSet(Pipeline *pipeline) = 0;

    /**
     * @brief Create a gpu event for synchronization.
     */
    virtual GPUEvent *CreateGPUEvent(const std::string &name = {}) = 0;

    /**
     * @brief Create a query pool.
     *
     * Backends without timestamp-query support return nullptr.
     */
    virtual QueryPool *CreateQueryPool(QueryType type, uint32_t count)
    {
		(void)type;
		(void)count;
		return nullptr;
    }

    QueryPool *CreateQueryPool(uint32_t count)
    {
		return CreateQueryPool(QueryType::Timestamp, count);
    }

    /**
     * @brief Create a render target
     */
	virtual RenderTarget *CreateRenderTarget(uint32_t width, uint32_t height, const Format *pColorAttachmentFormats, uint32_t colorAttachmentCount, Format depthAttachmentFormat = {}, const ClearValue *pClearValues = nullptr, uint32_t sampleCount = 1) = 0;
};

using SuperDevice = Device;

}
