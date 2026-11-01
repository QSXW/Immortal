#include "Render2D.h"

#include "Graphics.h"
#include "OrthographicCamera.h"
#include "FileSystem/FileSystem.h"
#include <array>
#include <algorithm>

namespace Immortal
{

Render2D::Render2D() :
    rectIndexCount{},
    commandBuffer{}
{
    auto device = Graphics::GetDevice();
	URef<Shader> vertexShader = Graphics::GetShaderByName("Render2D_VS", ShaderStage::Vertex, "VSMain");
	URef<Shader> pixelShader  = Graphics::GetShaderByName("Render2D_PS", ShaderStage::Pixel , "PSMain");

    Shader *shaders[] = { vertexShader, pixelShader };
	pipeline = device->CreateGraphicsPipeline();
	pipeline->Enable(Pipeline::State::Blend | Pipeline::State::Depth);
	pipeline->Construct(shaders,
        SL_ARRAY_LENGTH(shaders),
        {
            { Format::VECTOR3,  "POSITION"      },
            { Format::VECTOR4,  "COLOR"         },
            { Format::VECTOR2,  "TEXCOORD"      },
            { Format::FLOAT,    "INDEX"         },
            { Format::FLOAT,    "TILING_FACTOR" },
            { Format::R32_UINT, "OBJECT_ID"     },
            { Format::FLOAT,    "PREVIOUS_INDEX" },
            { Format::FLOAT,    "TEXTURE_BLEND"  }
        },
        {
            Format::RGBA8,
            Format::Depth24Stencil8
        }
    );

	pointSampler  = device->CreateSampler(Filter::Nearest, AddressMode::Clamp);
	linearSampler = device->CreateSampler(Filter::Nearest, Filter::Linear, Filter::Linear, AddressMode::Clamp, CompareOperation::Never, 0.0f, 0.0f);
	sampler = linearSampler;

    indexBuffer  = device->CreateBuffer(BufferType::Index,  sizeof(uint32_t)   * MaxIndices );

    uint32_t *ptr = {};
	indexBuffer->Map((void **)&ptr, indexBuffer->GetSize(), 0);
    for (uint32_t i = 0, offset = 0; i < MaxIndices; i += 6)
    {
        ptr[i + 0] = offset + 0;
        ptr[i + 1] = offset + 1;
        ptr[i + 2] = offset + 2;

        ptr[i + 3] = offset + 2;
        ptr[i + 4] = offset + 3;
        ptr[i + 5] = offset + 0;

        offset += 4;
    }
	indexBuffer->Unmap();
}

Render2D::~Render2D()
{
    // Convert to the virtual Pipeline base before deferred destruction.
    Graphics::ReleaseResource(Ref<Pipeline>{ pipeline });
}

void Render2D::Flush()
{
    if (!commandBuffer || !rectIndexCount)
    {
        return;
    }

    // Both bindings and vertex data are immutable until this graphics draw
    // finishes. A compute completion fence cannot retire these resources.
    auto device = Graphics::GetDevice();
    GObject<Buffer> vertexBuffer{ device->CreateBuffer(
        BufferType::Vertex, vertices.size() * sizeof(RectVertex)) };
    vertexBuffer->Fill(vertices.data(), vertices.size() * sizeof(RectVertex), 0);
    GObject<DescriptorSet> descriptorSet{ device->CreateDescriptorSet(pipeline) };
    descriptorSet->Set(0, sampler);
    // Initialize the entire shader array, including unused slots in this batch.
    for (uint32_t i = 0; i < MaxTextureSlots; ++i)
    {
        descriptorSet->Set(i + 1, textures[i < textureIndex ? i : 0]);
    }
    for (uint32_t i = 0; i < textureIndex; ++i)
    {
        // Descriptor sets do not own textures. Keep each binding alive using
        // the same graphics-frame retirement as the local GObjects above.
        Graphics::ReleaseResource(textures[i]);
    }

    uint32_t indexCount = rectIndexCount;
	Buffer *buffers[] = { vertexBuffer };
	commandBuffer->SetPipeline(pipeline);
	commandBuffer->SetVertexBuffers(0, 1, buffers, sizeof(RectVertex));
	commandBuffer->SetIndexBuffer(indexBuffer, Format::R32_UINT);
	commandBuffer->SetDescriptorSet(descriptorSet);
	commandBuffer->PushConstants(ShaderStage::Vertex, &viewProjection, sizeof(viewProjection), 0);
	commandBuffer->DrawIndexedInstance(indexCount, 1, 0, 0, 0);
}

void Render2D::StartBatch()
{
    rectIndexCount = 0;
    vertices.clear();
    for (uint32_t i = 0; i < textureIndex; ++i)
    {
        textures[i].Reset();
    }
    textureIndex   = 0;
}

void Render2D::NextBatch()
{
    Flush();
    StartBatch();
}

void Render2D::BeginScene(CommandBuffer *_commandBuffer, const Camera &camera)
{
	commandBuffer = _commandBuffer;
	const OrthographicCamera &orthographicCamera = (const OrthographicCamera &)camera;
    if (orthographicCamera.GetZoomLevel() <= 0.001)
    {
        sampler = pointSampler;
    }
    else
    {
        sampler = linearSampler;
    }

    viewProjection = camera.ViewProjection();
	StartBatch();
}

void Render2D::EndScene()
{
	NextBatch();
	commandBuffer = nullptr;
}

void Render2D::DrawRect(const Matrix4 &transform, const Vector4 &color, int object)
{
	DrawRect(transform, Graphics::Preset()->Textures.White, 1.0f, color, object);
}

void Render2D::DrawRect(const Matrix4 &transform, const Ref<Texture> &texture, float tilingFactor,
    const Vector4 &tintColor, int object, const Ref<Texture> &previousTexture, float textureBlend)
{
    if (!commandBuffer || !texture)
    {
        return;
    }

	Graphics::SetSyncEvent((Ref<Texture> &)texture);
    const bool blendTextures = previousTexture && previousTexture != texture && textureBlend < 1.0f;
    if (blendTextures)
        Graphics::SetSyncEvent((Ref<Texture> &)previousTexture);
    constexpr size_t RectVertexCount = 4;
    static Vector2 textureCoords[] = {
        { 0.0f, 0.0f },
        { 1.0f, 0.0f },
        { 1.0f, 1.0f },
        { 0.0f, 1.0f }
    };

    static Matrix4 RectVertexPosition = {
		{ -0.5f, -0.5f, 0.0f, 1.0f },
	    {  0.5f, -0.5f, 0.0f, 1.0f },
	    {  0.5f,  0.5f, 0.0f, 1.0f },
	    { -0.5f,  0.5f, 0.0f, 1.0f },
    };

    if (rectIndexCount >= MaxIndices || textureIndex + (blendTextures ? 2 : 1) > MaxTextureSlots)
    {
        NextBatch();
    }

    int index = 0;
	for (; index < textureIndex; index++)
    {
		if (textures[index] == texture)
        {
			break;
        }
    }

    if (index == textureIndex)
    {
		index = textureIndex++;
		textures[index] = texture;
    }

    int previousIndex = index;
    if (blendTextures)
    {
        previousIndex = 0;
        while (previousIndex < textureIndex && textures[previousIndex] != previousTexture)
            ++previousIndex;
        if (previousIndex == textureIndex)
            textures[textureIndex++] = previousTexture;
    }

    for (size_t i = 0; i < RectVertexCount; ++i)
    {
        auto &vertex = vertices.emplace_back();
        vertex.Position     = Vector4{ transform * RectVertexPosition[i] };
        vertex.Color        = tintColor;
        vertex.TexCoord     = textureCoords[i];
        vertex.TexIndex     = index;
        vertex.TilingFactor = tilingFactor;
        vertex.Object       = object;
        vertex.PreviousTexIndex = previousIndex;
        vertex.TextureBlend = blendTextures ? std::clamp(textureBlend, 0.0f, 1.0f) : 1.0f;
    }

    rectIndexCount += 6;
}

}
