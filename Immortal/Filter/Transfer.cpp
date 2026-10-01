/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "Transfer.h"
#include "Vision/Common/SamplingFactor.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>
#include <glm/gtc/packing.hpp>

#ifdef _WIN32
#include "Vision/Video/FFHardwareContext.h"
#include "Graphics/D3D/Interface.h"
#include <d3d12.h>
#endif

namespace Immortal
{

constexpr size_t kLuma = 0;
constexpr size_t kCbCr = 1;

struct TransferProxyData
{
    uint32_t width;
    uint32_t height;
    uint32_t rowPitch;
    size_t   size;
    Format   format;
};

static bool IsPackedRgb(Format format);
static Ref<Texture> UploadPackedRgbAsFloat(
    const Picture &picture,
    AsyncComputeThread *asyncComputeThread,
    bool outputMipmaps,
    Format outputFormat);

static float HalfToFloat(uint16_t value)
{
    const uint32_t sign = uint32_t(value & 0x8000u) << 16;
    uint32_t exponent = (value >> 10) & 0x1fu;
    uint32_t mantissa = value & 0x03ffu;
    uint32_t bits = 0;

    if (exponent == 0)
    {
        if (mantissa == 0)
        {
            bits = sign;
        }
        else
        {
            int32_t normalizedExponent = -14;
            while ((mantissa & 0x0400u) == 0)
            {
                mantissa <<= 1;
                --normalizedExponent;
            }
            mantissa &= 0x03ffu;
            bits = sign |
                uint32_t(normalizedExponent + 127) << 23 |
                mantissa << 13;
        }
    }
    else if (exponent == 0x1fu)
    {
        bits = sign | 0x7f800000u | (mantissa << 13);
    }
    else
    {
        bits = sign | ((exponent + 112u) << 23) | (mantissa << 13);
    }

    float result = 0.0f;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

static void FillComponentFormat(Format format, Format *formats)
{
	if (format == Format::Y210 || format == Format::Y216)
	{
		formats[kLuma] = Format::RGBA16;
	}
	else if (format == Format::R8G8B8_UNORM || format == Format::ARGB)
	{
		formats[kLuma] = Format::R8G8B8A8_UNORM;
	}
	else if (format == Format::B8G8R8_UNORM)
	{
		formats[kLuma] = Format::B8G8R8A8_UNORM;
	}
	else if (format.IsType(Format::NV))
    {
		if (format.IsType(Format::HightBitDepth))
	    {
		    formats[kLuma] = Format::R16;
		    formats[kCbCr] = Format::RG16;
	    }
	    else
	    {
		    formats[kLuma] = Format::R8;
		    formats[kCbCr] = Format::RG8;
	    }
    }
    else if (format.IsType(Format::YUV))
    {
		if (format.IsType(Format::HightBitDepth))
		{
			formats[kLuma] = Format::R16;
			formats[1]     = Format::R16;
            formats[2]     = Format::R16;
		}
		else
		{
			formats[kLuma] = Format::R8;
			formats[1]     = Format::R8;
            formats[2]     = Format::R8;
		}
    }
}

TransferNode::TransferNode() :
    FilterNode{},
    buffer{}
{

}

TransferNode::~TransferNode()
{
	Graphics::ReleaseResource(buffer);
}

TransferNode::TransferNode(const TransferNode &other)
{
    output = other.output;
    buffer = other.buffer;
}

void TransferNode::Upload(const Picture &picture, AsyncComputeThread *asyncComputeThread)
{
    if (!picture || !asyncComputeThread)
    {
        output.clear();
        return;
    }
    auto &format = picture.GetFormat();

#ifdef _WIN32
    // Tagged frames already carry SRV-backed Texture views over the decoded
    // D3D12 resource. Retaining those views avoids creating or copying a
    // second texture; the legacy branch below only creates equivalent views.
    const bool textureFrame =
        reinterpret_cast<uintptr_t>(picture[Vision::FFHardwareContext::D3D12FrameInfo::kTextureFrameTagIndex]) ==
        Vision::FFHardwareContext::D3D12FrameInfo::kTextureFrameTag;
    const uint32_t texturePlaneCount = textureFrame
        ? std::min<uint32_t>(
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                picture[Vision::FFHardwareContext::D3D12FrameInfo::kTextureFramePlaneCountIndex])),
            Vision::FFHardwareContext::D3D12FrameInfo::kMaxResources)
        : 0u;
    const bool directD3D12Format = textureFrame ||
        format == Format::NV12 || format == Format::P010 ||
        format == Format::P012 || format == Format::P016 ||
        format == Format::P210 || format == Format::P212 ||
        format == Format::P216 || format == Format::NV16 ||
        format == Format::NV24 ||
        format == Format::P410 || format == Format::P412 ||
        format == Format::P416 || format == Format::Y210 ||
        format == Format::Y216;
    if (picture.GetMemoryType() == Vision::PictureMemoryType::Device &&
        directD3D12Format && asyncComputeThread && Graphics::GetDevice() &&
        Graphics::GetDevice()->GetBackendAPI() == BackendAPI::D3D12 &&
        picture[0] && picture[1])
    {
        for (auto &texture : output)
        {
            Graphics::ReleaseResource(texture);
        }
        output.clear();
        output.resize(textureFrame
            ? std::min<uint32_t>(texturePlaneCount, Vision::FFHardwareContext::D3D12FrameInfo::kMaxResources)
            : 2u);
        if (textureFrame && !texturePlaneCount)
        {
            LOG::ERR("TransferNode received a tagged D3D12 frame with no texture planes");
            return;
        }
        if (textureFrame)
        {
            // FFCodec stores engine Texture wrappers in this tagged layout;
            // Graphics::CreateTexture(Picture, plane) expects a raw
            // ID3D12Resource and would reinterpret the wrapper as a COM object.
            output[0] = Ref<Texture>{reinterpret_cast<Texture *>(picture[0])};
            for (uint32_t plane = 1; plane < output.size(); ++plane)
            {
                output[plane] = Ref<Texture>{reinterpret_cast<Texture *>(picture[plane])};
            }
        }
        else
        {
            output[0] = Graphics::CreateTexture(picture, static_cast<size_t>(0));
            output[1] = Graphics::CreateTexture(picture, static_cast<size_t>(1));
        }
        const bool texturesReady = std::all_of(
            output.begin(),
            output.end(),
            [](const Ref<Texture> &texture) { return !!texture; });
        if (texturesReady)
        {
            const uint32_t fenceIndex = textureFrame ? texturePlaneCount : 1u;
            const uint32_t valueIndex = fenceIndex + 1;
            D3D::ComPtr<ID3D12Fence> fence = reinterpret_cast<ID3D12Fence *>(
                picture[fenceIndex]);
            const uint64_t value = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(
                picture[valueIndex]));
            asyncComputeThread->Execute<QueueTask>([fence, value](Queue *_queue) {
                auto *queue = _queue
                    ? reinterpret_cast<ID3D12CommandQueue *>(_queue->GetBackendHandle())
                    : nullptr;
                if (!queue || !fence || FAILED(queue->Wait(fence.Get(), value)))
                {
                    LOG::ERR("Failed to wait D3D12VA fence `{}` and value `{}`", (void *)fence.Get(), value);
                }
            });
            return;
        }

        for (auto &texture : output)
        {
            Graphics::ReleaseResource(texture);
        }
        output.clear();
        if (textureFrame)
        {
            LOG::ERR("TransferNode could not retain the tagged D3D12 texture frame");
            return;
        }
    }
#endif

    SamplingFactor factors[SamplingFactor::kMaxSublayer] = {};
    GetSamplingFactor(format, factors);
        
    bool isRgb = format == Format::R8G8B8_UNORM ||
        format == Format::B8G8R8_UNORM ||
        format == Format::ARGB;
    Format formats[SamplingFactor::kMaxSublayer] = {};
    const Format floatOutputFormat = ResolveOutputTextureFormat(Format::R32G32B32A32_SFLOAT);
    if (format == Format::R32G32B32A32_SFLOAT && floatOutputFormat == format)
    {
        const size_t rowBytes = size_t{ picture.GetWidth() } * 4u * sizeof(float);
        const size_t alignedStride = (size_t{ picture.GetStride() } + TextureAlignment - 1) /
            TextureAlignment * TextureAlignment;
        if (picture.GetMemoryType() != Vision::PictureMemoryType::System ||
            !picture.GetData() || !picture.GetWidth() || !picture.GetHeight() ||
            picture.GetStride() < rowBytes ||
            alignedStride > std::numeric_limits<uint32_t>::max() / picture.GetHeight())
        {
            output.clear();
            return;
        }
        if (output.size() != 1 || !output[0] ||
            output[0]->GetWidth() != picture.GetWidth() ||
            output[0]->GetHeight() != picture.GetHeight())
        {
            for (auto &texture : output)
            {
                Graphics::ReleaseResource(texture);
            }
            output.clear();
            output.resize(1);
        }
        output[0] = Graphics::CreateTexture(
            Format::R32G32B32A32_SFLOAT,
            picture.GetWidth(),
            picture.GetHeight(),
            picture.GetStride(0),
            picture.GetData(),
            asyncComputeThread,
            outputMipmaps ? 0 : 1);
        return;
    }

    if (IsPackedRgb(format) || format == Format::R32G32B32A32_SFLOAT)
    {
        if (output.size() != 1 || !output[0] ||
            output[0]->GetWidth() != picture.GetWidth() ||
            output[0]->GetHeight() != picture.GetHeight() ||
            output[0]->GetFormat() != floatOutputFormat)
        {
            for (auto &texture : output)
            {
                Graphics::ReleaseResource(texture);
            }
            output.clear();
            output.resize(1);
        }
        output[0] = UploadPackedRgbAsFloat(picture, asyncComputeThread, outputMipmaps, floatOutputFormat);
        return;
    }
	if (format.IsType(Format::YUV) || isRgb)
    {
        FillComponentFormat(format, formats);
    }
    else
    {
        if (output.empty())
        {
            output.resize(1);
        }
        output[0] = Graphics::CreateTexture(picture, asyncComputeThread);
        return;
    }

    std::array<TransferProxyData, SamplingFactor::kMaxSublayer> data{};
    size_t totalSize = 0;
    size_t planeCount = 0;
    while (planeCount < data.size() && formats[planeCount] != Format::None)
    {
        planeCount++;
    }
    if (!planeCount)
    {
        LOG::ERR("TransferNode cannot determine component formats for {}", format.GetString());
        return;
    }

    size_t texelSize = format.IsType(Format::HightBitDepth) ? 8 : 4;
    for (size_t i = 0; i < planeCount; i++)
    {
        data[i].format = formats[i];
        if (!picture.GetStride(i) ||
            (picture.GetMemoryType() == Vision::PictureMemoryType::System && !picture.GetData(i)))
        {
            LOG::ERR("TransferNode cannot upload plane {} of format {}", i, format.GetString());
            return;
        }
        data[i].width    = picture.GetWidth()  >> factors[i].x;
        data[i].height   = picture.GetHeight() >> factors[i].y;
        const size_t minimumRowPitch = data[i].width * data[i].format.GetTexelSize();
        if (!isRgb && picture.GetMemoryType() == Vision::PictureMemoryType::System &&
            picture.GetStride(i) < minimumRowPitch)
        {
            LOG::ERR(
                "TransferNode plane {} of format {} has stride {}, but {} bytes are required",
                i,
                format.GetString(),
                picture.GetStride(i),
                minimumRowPitch);
            return;
        }
        data[i].rowPitch = SLALIGN(
            isRgb ? data[i].width * texelSize : std::max<size_t>(picture.GetStride(i), minimumRowPitch),
            TextureAlignment);
        data[i].size     = SLALIGN(data[i].rowPitch * data[i].height, 512);
        totalSize += data[i].size;
    }

    uint32_t width  = picture.GetWidth();
    uint32_t height = picture.GetHeight();
    bool recreateOutput = output.size() != planeCount;
    for (size_t i = 0; !recreateOutput && i < planeCount; i++)
    {
        recreateOutput = !output[i] ||
                         output[i]->GetFormat() != data[i].format ||
                         output[i]->GetWidth() != data[i].width ||
                         output[i]->GetHeight() != data[i].height;
    }

    if (recreateOutput)
    {
        auto device = Graphics::GetDevice();
        for (auto &texture : output)
        {
            Graphics::ReleaseResource(texture);
        }
        output.clear();
        output.reserve(planeCount);
        for (size_t i = 0; i < planeCount; i++)
        {
			output.emplace_back(device->CreateTexture(data[i].format, data[i].width, data[i].height, 1, 1, TextureType::TransferDestination | TextureType::Storage));
        }
    }

    std::vector<Ref<Texture>> uploadOutputs = output;
    Ref<Buffer> uploadBuffer;
    if (picture.GetMemoryType() == Vision::PictureMemoryType::System)
    {
        uploadBuffer = Graphics::GetCachedBuffer(BufferType::TransferSource, totalSize);
    }

#ifdef _WIN32
    if (picture.GetMemoryType() == Vision::PictureMemoryType::Device)
    {
        D3D::ComPtr<ID3D12Fence> fence =
            reinterpret_cast<ID3D12Fence *>(picture[1]);
        uint64_t value = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(picture[2]));
        asyncComputeThread->Execute<QueueTask>([fence, value](Queue *_queue) {
            auto *queue = _queue
                ? reinterpret_cast<ID3D12CommandQueue *>(_queue->GetBackendHandle())
                : nullptr;
            if (!queue || !fence || FAILED(queue->Wait(fence.Get(), value)))
            {
                LOG::ERR("Failed to wait fence `{}` and value `{}`", (void *)fence.Get(), value);
            }
        });
    }
#endif

    asyncComputeThread->Execute<RecordingTask>([picture, uploadOutputs, uploadBuffer, data, planeCount, totalSize, isRgb, width, height](CommandBuffer *commandBuffer) {
        if (!commandBuffer)
        {
            LOG::ERR("TransferNode upload was recorded without an active command buffer");
            return;
        }
#ifdef _WIN32
        if (picture.GetMemoryType() == Vision::PictureMemoryType::Device)
        {
            auto *source = reinterpret_cast<ID3D12Resource *>(picture[0]);
            if (!source)
            {
                LOG::ERR("TransferNode received a device picture without a D3D12 resource");
                return;
            }

            const D3D12_RESOURCE_DESC sourceDesc = source->GetDesc();
            const UINT mipLevels = std::max<UINT>(1, sourceDesc.MipLevels);
            const UINT arraySize = std::max<UINT>(1, sourceDesc.DepthOrArraySize);
            const UINT arraySlice = static_cast<UINT>(reinterpret_cast<uintptr_t>(picture[3]));
            if (arraySlice >= arraySize)
            {
                LOG::ERR("TransferNode received D3D12VA array slice {} for an array with {} slices", arraySlice, arraySize);
                return;
            }

            for (size_t i = 0; i < planeCount; i++)
            {
                // D3D12 subresources are ordered by mip, array slice, then plane.
                const UINT sourceSubresource = arraySlice * mipLevels +
                    static_cast<UINT>(i) * mipLevels * arraySize;
                commandBuffer->CopyPlatformSpecificSubresource(uploadOutputs[i], 0, source, sourceSubresource);
            }
        }
        else
#endif  
        {
            uint8_t *mapped = nullptr;
            uploadBuffer->Map((void **) &mapped, totalSize, 0);
            size_t offset = 0;
            for (size_t i = 0; i < planeCount; i++)
            {
				auto &planeFormat = data[i].format;
				if (isRgb)
				{
					if (picture.GetFormat() == Format::ARGB)
                    {
						for (int y = 0; y < height; y++)
						{
						    uint8_t  *src = &picture.GetData(i)[y * picture.GetStride()];
							uint32_t *dst = (uint32_t *) &mapped[y * data[i].rowPitch];
							for (int x = 0; x < width; x++)
							{
								*dst++ = (src[0] << 24) | (src[3] << 16) | (src[2] << 8) | src[1];
								src += 4;
							}
						}
                    }
					else
                    {
					    for (int y = 0; y < height; y++)
					    {
						    uint8_t  *src = &picture.GetData(i)[y * picture.GetStride()];
						    uint32_t *dst = (uint32_t *)&mapped[y * data[i].rowPitch];
                            for (int x = 0; x < width; x++)
						    {
							    *dst++ = (0xff << 24) | (src[2] << 16) | (src[1] << 8) | src[0];
							    src += 3;
						    }
					    }
                    }
				}
				else
				{
					Graphics::MemoryCopyImage(mapped + offset, data[i].rowPitch, picture[i], picture.GetStride(i), planeFormat, data[i].width, data[i].height);
				}
				commandBuffer->CopyBufferToImage(uploadOutputs[i], 0, uploadBuffer, data[i].rowPitch, offset);
                offset += data[i].size;
            }
            uploadBuffer->Unmap();
        }
    });

    asyncComputeThread->Execute<ExecutionCompletedTask>([picture, uploadOutputs, uploadBuffer]() {
        if (uploadBuffer)
        {
            Graphics::ReleaseCachedBuffer(BufferType::TransferSource, uploadBuffer);
        }
    });
}

static bool IsPackedRgb(Format format)
{
    return format == Format::R8G8B8_UNORM ||
        format == Format::R8G8B8_SRGB ||
        format == Format::B8G8R8_UNORM ||
        format == Format::B8G8R8_SRGB ||
        format == Format::R8G8B8A8_UNORM ||
        format == Format::B8G8R8A8_UNORM ||
        format == Format::R8G8B8A8_SRGB ||
        format == Format::B8G8R8A8_SRGB ||
        format == Format::ARGB ||
        format == Format::RGBA16 ||
        format == Format::R16G16B16A16_UNORM ||
        format == Format::R16G16B16A16_SFLOAT;
}

static Ref<Texture> UploadPackedRgbAsFloat(
    const Picture &picture,
    AsyncComputeThread *asyncComputeThread,
    bool outputMipmaps,
    Format outputFormat)
{
    if (!picture || picture.GetMemoryType() != Vision::PictureMemoryType::System ||
        !picture.GetData() || !picture.GetWidth() || !picture.GetHeight())
    {
        return {};
    }

    const Format format = picture.GetFormat();
    const bool sixteenBit = format == Format::RGBA16 ||
        format == Format::R16G16B16A16_UNORM;
    const bool sourceFloat = format == Format::R16G16B16A16_SFLOAT;
    const bool sourceFloat32 = format == Format::R32G32B32A32_SFLOAT;
    const bool outputHalf = outputFormat == Format::R16G16B16A16_SFLOAT;
    const bool threeChannel = format == Format::R8G8B8_UNORM || format == Format::R8G8B8_SRGB ||
        format == Format::B8G8R8_UNORM || format == Format::B8G8R8_SRGB;
    const uint32_t sourceChannels = threeChannel ? 3u : 4u;
    const uint32_t sourceBytes = sourceChannels * (sourceFloat32 ? sizeof(float) : (sourceFloat || sixteenBit)
        ? sizeof(uint16_t)
        : sizeof(uint8_t));
    const size_t pixelBytes = 4u * (outputHalf ? sizeof(uint16_t) : sizeof(float));
    const size_t floatRowBytes = size_t{ picture.GetWidth() } * pixelBytes;
    const size_t minimumStride = size_t{ picture.GetWidth() } * sourceBytes;
    // Graphics::CreateTexture currently uses a 32-bit aligned upload size.
    // Check before narrowing, including row alignment and the full image.
    const size_t alignedRowBytes = (floatRowBytes + TextureAlignment - 1) /
        TextureAlignment * TextureAlignment;
    if (!picture.GetStride() || picture.GetStride() < minimumStride ||
        alignedRowBytes > std::numeric_limits<uint32_t>::max() / picture.GetHeight())
    {
        return {};
    }
    const uint32_t uploadPitch = static_cast<uint32_t>(alignedRowBytes);
    const size_t uploadSize = alignedRowBytes * picture.GetHeight();
    const Ref<Buffer> uploadBuffer = Graphics::GetCachedBuffer(BufferType::TransferSource, uploadSize);
    if (!uploadBuffer)
    {
        return {};
    }
    uint8_t *mapped = nullptr;
    uploadBuffer->Map(reinterpret_cast<void **>(&mapped), uploadSize, 0);
    if (!mapped)
    {
        Graphics::ReleaseCachedBuffer(BufferType::TransferSource, uploadBuffer);
        return {};
    }

    // Expand directly into the upload buffer. A separate float image would
    // duplicate hundreds of MiB for a camera still, just to copy it again.
    for (uint32_t y = 0; y < picture.GetHeight(); ++y)
    {
        const uint8_t *row = picture.GetData() + size_t{ y } * picture.GetStride();
        for (uint32_t x = 0; x < picture.GetWidth(); ++x)
        {
            const uint8_t *source = row + size_t{ x } * sourceBytes;
            float destination[4];
            if (sourceFloat32)
            {
                std::memcpy(destination, source, sizeof(destination));
            }
            else if (sourceFloat)
            {
                uint16_t values[4]{};
                std::memcpy(values, source, sizeof(values));
                destination[0] = HalfToFloat(values[0]);
                destination[1] = HalfToFloat(values[1]);
                destination[2] = HalfToFloat(values[2]);
                destination[3] = HalfToFloat(values[3]);
            }
            else if (sixteenBit)
            {
                uint16_t values[4]{};
                std::memcpy(values, source, sizeof(values));
                destination[0] = values[0] / 65535.0f;
                destination[1] = values[1] / 65535.0f;
                destination[2] = values[2] / 65535.0f;
                destination[3] = values[3] / 65535.0f;
            }
            else
            {
                const bool argb = format == Format::ARGB;
                const bool bgr = format == Format::B8G8R8_UNORM || format == Format::B8G8R8_SRGB ||
                    format == Format::B8G8R8A8_UNORM || format == Format::B8G8R8A8_SRGB;
                const uint8_t *values = source;
                destination[0] = values[argb ? 1 : (bgr ? 2 : 0)] / 255.0f;
                destination[1] = values[argb ? 2 : 1] / 255.0f;
                destination[2] = values[argb ? 3 : (bgr ? 0 : 2)] / 255.0f;
                destination[3] = threeChannel ? 1.0f : values[argb ? 0 : 3] / 255.0f;
            }
            uint8_t *target = mapped + size_t{ y } * uploadPitch + size_t{ x } * pixelBytes;
            if (outputHalf)
            {
                const uint16_t packed[4]{
                    glm::packHalf1x16(destination[0]), glm::packHalf1x16(destination[1]),
                    glm::packHalf1x16(destination[2]), glm::packHalf1x16(destination[3]) };
                std::memcpy(target, packed, sizeof(packed));
            }
            else
                std::memcpy(target, destination, sizeof(destination));
        }
    }

    uploadBuffer->Unmap();
    const Ref<Texture> texture = Graphics::GetDevice()->CreateTexture(
        outputFormat,
        picture.GetWidth(),
        picture.GetHeight(),
        outputMipmaps ? Texture::CalculateMipmapLevels(picture.GetWidth(), picture.GetHeight()) : 1,
        1,
        TextureType::Storage);
    if (!texture)
    {
        Graphics::ReleaseCachedBuffer(BufferType::TransferSource, uploadBuffer);
        return {};
    }
    asyncComputeThread->Execute<RecordingTask>([texture, uploadBuffer, uploadPitch](CommandBuffer *commandBuffer) {
        if (commandBuffer)
        {
            commandBuffer->CopyBufferToImage(texture, 0, uploadBuffer, uploadPitch);
            if (texture->GetMipLevels() > 1)
                commandBuffer->GenerateMipMaps(texture, Filter::Linear);
        }
    });
    asyncComputeThread->Execute<ExecutionCompletedTask>([texture, uploadBuffer] {
        Graphics::ReleaseCachedBuffer(BufferType::TransferSource, uploadBuffer);
    });
    return texture;
}

}
