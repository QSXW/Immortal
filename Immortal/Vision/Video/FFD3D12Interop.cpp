#include "FFHardwareContextInternal.h"
#if HAVE_FFMPEG && defined(_WIN32)
namespace Immortal
{
namespace Vision
{
namespace FFHardwareContext
{
static CodecError CreateD3D12Device(AVBufferRef **device)
{
    if (!device)
    {
        return CodecError::InvalidArguments;
    }

    auto *graphicsDevice = Graphics::GetDevice();
    auto *d3d12Device = graphicsDevice
        ? dynamic_cast<D3D12::Device *>(graphicsDevice)
        : nullptr;
    if (!d3d12Device || !d3d12Device->GetBackendHandle())
    {
        return CodecError::ExternalFailed;
    }

    AVBufferRef *newDevice = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D12VA);
    if (!newDevice)
    {
        return CodecError::OutOfMemory;
    }

    auto *deviceContext = reinterpret_cast<AVHWDeviceContext *>(newDevice->data);
    auto *d3d12vaContext = deviceContext
        ? reinterpret_cast<AVD3D12VADeviceContext *>(deviceContext->hwctx)
        : nullptr;
    auto *nativeDevice = static_cast<ID3D12Device *>(graphicsDevice->GetBackendHandle());
    if (!d3d12vaContext || !nativeDevice)
    {
        av_buffer_unref(&newDevice);
        return CodecError::ExternalFailed;
    }

    d3d12vaContext->device = nativeDevice;
    d3d12vaContext->heap_flags |= D3D12_HEAP_FLAG_SHARED;
    nativeDevice->AddRef();

    const int result = av_hwdevice_ctx_init(newDevice);
    if (result < 0)
    {
        LOG::WARN(
            "Failed to initialize D3D12VA on the selected graphics device ({}).",
            result);
        av_buffer_unref(&newDevice);
        return result == AVERROR(ENOMEM)
            ? CodecError::OutOfMemory
            : CodecError::ExternalFailed;
    }

    av_buffer_unref(device);
    *device = newDevice;
    return CodecError::Success;
}

static CodecError PrepareD3D12FramesForCodedDimensions(AVCodecContext *context)
{
    if (!context || !context->hw_device_ctx ||
        context->coded_width <= 0 || context->coded_height <= 0 ||
        (context->coded_width == context->width &&
         context->coded_height == context->height))
    {
        return CodecError::Success;
    }

    AVBufferRef *frames = nullptr;
    const int parametersResult = avcodec_get_hw_frames_parameters(
        context,
        context->hw_device_ctx,
        AV_PIX_FMT_D3D12,
        &frames);
    if (parametersResult < 0 || !frames)
    {
        LOG::WARN(
            "Failed to prepare a D3D12VA frame pool for coded dimensions {}x{} "
            "(visible {}x{}), error {}.",
            context->coded_width,
            context->coded_height,
            context->width,
            context->height,
            parametersResult);
        av_buffer_unref(&frames);
        return parametersResult < 0
            ? FromFFmpegError(parametersResult) : CodecError::ExternalFailed;
    }

    auto *framesContext = reinterpret_cast<AVHWFramesContext *>(frames->data);
    framesContext->width = context->coded_width;
    framesContext->height = context->coded_height;
    if (framesContext->hwctx)
    {
        auto *d3d12Frames = reinterpret_cast<AVD3D12VAFramesContext *>(
            framesContext->hwctx);
        d3d12Frames->heap_flags |= D3D12_HEAP_FLAG_SHARED;
    }

    const int initResult = av_hwframe_ctx_init(frames);
    if (initResult < 0)
    {
        LOG::WARN(
            "Failed to initialize D3D12VA frame pool for coded dimensions {}x{}, "
            "error {}.",
            context->coded_width,
            context->coded_height,
            initResult);
        av_buffer_unref(&frames);
        return FromFFmpegError(initResult);
    }

    av_buffer_unref(&context->hw_frames_ctx);
    context->hw_frames_ctx = frames;

    LOG::DEBUG(
        "Prepared D3D12VA frame pool at coded {}x{} for visible {}x{} video.",
        context->coded_width,
        context->coded_height,
        context->width,
        context->height);
    return CodecError::Success;
}

struct D3D12FrameProducer : IObject
{
    AVFrame *source = nullptr;

    ~D3D12FrameProducer()
    {
        av_frame_free(&source);
    }
};

struct D3D12FrameOwner
{
    std::shared_ptr<D3D12FrameProducer> producer;
    Ref<Texture> textures[D3D12FrameInfo::kMaxResources]{};
};

static void ReleaseD3D12FrameOwner(void *opaque)
{
    delete static_cast<D3D12FrameOwner *>(opaque);
}

void FreeMappedD3D12Frame(void *, uint8_t *data)
{
    if (!data)
    {
        return;
    }

    auto *mapped = reinterpret_cast<MappedD3D12Frame *>(data);
    if (mapped->source)
    {
        av_frame_free(&mapped->source);
    }
    if (mapped->resourceCount)
    {
        for (uint32_t i = 0; i < mapped->resourceCount; ++i)
        {
            if (mapped->resources[i])
            {
                mapped->resources[i]->Release();
            }
        }
    }
    else if (mapped->frame.texture)
    {
        mapped->frame.texture->Release();
    }
    if (mapped->frame.sync_ctx.fence)
    {
        mapped->frame.sync_ctx.fence->Release();
    }
    delete mapped;
}

bool IsDirectD3D12Frame(const AVFrame *frame)
{
    auto *graphicsDevice = Graphics::GetDevice();
    return frame && frame->format == AV_PIX_FMT_D3D12 && frame->data[0] &&
        graphicsDevice &&
        graphicsDevice->GetBackendAPI() == BackendAPI::D3D12;
}

void ReleaseD3D12FrameInfo(D3D12FrameInfo *info)
{
    if (!info)
    {
        return;
    }

    if (info->releaseLifetime && info->lifetime)
    {
        info->releaseLifetime(info->lifetime);
    }
    info->lifetime = nullptr;
    info->releaseLifetime = nullptr;
    info->textureCount = 0;
    info->texturePlanes = false;
    for (auto &texture : info->textures)
    {
        texture = nullptr;
    }
}

static bool DescribeD3D12PicturePlane(
    AVPixelFormat format,
    uint32_t width,
    uint32_t height,
    uint32_t plane,
    Format &planeFormat,
    uint32_t &planeWidth,
    uint32_t &planeHeight)
{
    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(format);
    if (!descriptor || plane >= D3D12FrameInfo::kMaxResources)
    {
        return false;
    }

    if (format == AV_PIX_FMT_Y210 || format == AV_PIX_FMT_Y216)
    {
        if (plane != 0)
        {
            return false;
        }

        planeFormat = Format::RGBA16;
        planeWidth = (width + 1u) >> 1;
        planeHeight = height;
        return true;
    }

    const bool highBitDepth = descriptor->comp[0].depth > 8;
    const bool semiPlanar =
        format == AV_PIX_FMT_NV12 || format == AV_PIX_FMT_P010 ||
        format == AV_PIX_FMT_P012 || format == AV_PIX_FMT_P016 ||
        format == AV_PIX_FMT_NV16 || format == AV_PIX_FMT_P210 ||
        format == AV_PIX_FMT_P212 || format == AV_PIX_FMT_P216 ||
        format == AV_PIX_FMT_NV24 || format == AV_PIX_FMT_P410 ||
        format == AV_PIX_FMT_P412 || format == AV_PIX_FMT_P416;

    if (semiPlanar)
    {
        const bool chromaPlane = plane == 1;
        const uint32_t chromaShiftX = chromaPlane ? descriptor->log2_chroma_w : 0;
        const uint32_t chromaShiftY = chromaPlane ? descriptor->log2_chroma_h : 0;
        planeWidth = (width + ((1u << chromaShiftX) - 1u)) >> chromaShiftX;
        planeHeight = (height + ((1u << chromaShiftY) - 1u)) >> chromaShiftY;
        if (plane > 1)
        {
            return false;
        }

        if (plane == 0)
        {
            planeFormat = highBitDepth ? Format::R16 : Format::R8;
        }
        else
        {
            planeFormat = highBitDepth ? Format::RG16 : Format::RG8;
        }
        return true;
    }

    if (!(descriptor->flags & AV_PIX_FMT_FLAG_PLANAR) ||
        descriptor->comp[0].depth <= 0)
    {
        return false;
    }

    int component = -1;
    for (int i = 0; i < descriptor->nb_components; ++i)
    {
        if (descriptor->comp[i].plane == static_cast<int>(plane))
        {
            component = i;
            break;
        }
    }
    if (component < 0)
    {
        return false;
    }

    const uint32_t chromaShiftX = plane == 0 ? 0u : descriptor->log2_chroma_w;
    const uint32_t chromaShiftY = plane == 0 ? 0u : descriptor->log2_chroma_h;
    planeWidth = (width + ((1u << chromaShiftX) - 1u)) >> chromaShiftX;
    planeHeight = (height + ((1u << chromaShiftY) - 1u)) >> chromaShiftY;
    planeFormat = highBitDepth ? Format::R16 : Format::R8;
    return true;
}

static bool IsCompatiblePlaneView(
    const D3D12_RESOURCE_DESC &resource,
    Format format,
    uint32_t plane,
    uint32_t arraySlice)
{
    if (resource.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
        resource.MipLevels != 1 || resource.SampleDesc.Count != 1 ||
        arraySlice >= resource.DepthOrArraySize ||
        (resource.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
    {
        return false;
    }
    switch (resource.Format)
    {
    case DXGI_FORMAT_NV12:
        return (plane == 0 && format == Format::R8) ||
            (plane == 1 && format == Format::RG8);
    case DXGI_FORMAT_P010:
    case DXGI_FORMAT_P016:
        return (plane == 0 && format == Format::R16) ||
            (plane == 1 && format == Format::RG16);
    case DXGI_FORMAT_Y210:
    case DXGI_FORMAT_Y216:
        return plane == 0 && format == Format::RGBA16;
    default:
        return plane == 0 && resource.Format == static_cast<DXGI_FORMAT>(format);
    }
}

static CodecError CreateD3D12FrameTextures(
    const AVFrame *frame,
    D3D12FrameInfo *info)
{
    if (!frame || !info)
    {
        return CodecError::InvalidArguments;
    }

    auto *graphicsDevice = Graphics::GetDevice();
    auto *d3d12Device = graphicsDevice
        ? dynamic_cast<D3D12::Device *>(graphicsDevice)
        : nullptr;
    if (!d3d12Device)
    {
        return CodecError::ExternalFailed;
    }

    auto producer = std::shared_ptr<D3D12FrameProducer>{
        new (std::nothrow) D3D12FrameProducer{},
        [](D3D12FrameProducer *value) { delete value; }};
    auto *frameOwner = new (std::nothrow) D3D12FrameOwner{};
    if (!producer || !frameOwner)
    {
        delete frameOwner;
        return CodecError::OutOfMemory;
    }

    producer->source = av_frame_clone(frame);
    if (!producer->source)
    {
        delete frameOwner;
        return CodecError::OutOfMemory;
    }
    frameOwner->producer = producer;

    const bool customResources = info->texturePlanes;
    const AVPixelFormat describeFormat = GetFrameSoftwareFormat(frame);

    const uint32_t count = std::min<uint32_t>(
        info->textureCount ? info->textureCount : info->resourceCount,
        D3D12FrameInfo::kMaxResources);
    for (uint32_t plane = 0; plane < count; ++plane)
    {
        ID3D12Resource *nativeResource =
            reinterpret_cast<ID3D12Resource *>(info->resources[plane]);
        if (!nativeResource)
        {
            nativeResource = reinterpret_cast<ID3D12Resource *>(info->texture);
        }
        if (!nativeResource && info->texturePlanes)
        {
            nativeResource = reinterpret_cast<ID3D12Resource *>(info->resources[0]);
        }
        if (!nativeResource)
        {
            ReleaseD3D12FrameOwner(frameOwner);
            return CodecError::ExternalFailed;
        }

        Format planeFormat{};
        uint32_t planeWidth = frame->width;
        uint32_t planeHeight = frame->height;
        uint32_t arraySlice = info->subresourceIndex;
        if (customResources)
        {
            const uint32_t encodedFormat = info->textureFormats[plane];
            planeFormat = encodedFormat
                ? Format{ static_cast<Format::ValueType>(encodedFormat) }
                : Format{ Format::R16 };
            planeWidth = info->textureWidths[plane]
                ? info->textureWidths[plane]
                : frame->width;
            planeHeight = info->textureHeights[plane]
                ? info->textureHeights[plane]
                : frame->height;
        }
        else if (!DescribeD3D12PicturePlane(
                       describeFormat,
                       frame->width,
                       frame->height,
                       plane,
                       planeFormat,
                       planeWidth,
                       planeHeight))
        {
            ReleaseD3D12FrameOwner(frameOwner);
            return CodecError::UnsupportFormat;
        }

        Microsoft::WRL::ComPtr<ID3D12Resource> resource = nativeResource;
        if (!IsCompatiblePlaneView(resource->GetDesc(), planeFormat,
                customResources ? 0u : plane, customResources ? 0u : arraySlice))
        {
            ReleaseD3D12FrameOwner(frameOwner);
            return CodecError::UnsupportFormat;
        }
        Ref<Texture> texture{new (std::nothrow) D3D12::Texture(
            d3d12Device,
            resource,
            planeFormat,
            planeWidth,
            planeHeight,
            customResources ? 0u : plane,
            customResources ? 0u : arraySlice,
            nullptr)};
        auto *nativeTexture = dynamic_cast<D3D12::Texture *>(texture.Get());
        if (!texture || !nativeTexture)
        {
            ReleaseD3D12FrameOwner(frameOwner);
            return CodecError::OutOfMemory;
        }

        nativeTexture->SetExternalLifetime(producer);

        frameOwner->textures[plane] = texture;
        info->textures[plane] = texture.Get();
        info->textureFormats[plane] =
            static_cast<uint32_t>(static_cast<Format::ValueType>(planeFormat));
        info->textureWidths[plane] = planeWidth;
        info->textureHeights[plane] = planeHeight;
    }

    info->textureCount = count;
    info->lifetime = frameOwner;
    info->releaseLifetime = ReleaseD3D12FrameOwner;
    return CodecError::Success;
}

CodecError GetD3D12FrameInfo(
    const AVFrame *frame,
    D3D12FrameInfo *info)
{
    if (!info)
    {
        return CodecError::InvalidArguments;
    }
    *info = {};
    if (!IsDirectD3D12Frame(frame))
    {
        return CodecError::NotImplement;
    }

    const auto *d3d12Frame =
        reinterpret_cast<const AVD3D12VAFrame *>(frame->data[0]);
    if (!d3d12Frame || !d3d12Frame->texture)
    {
        return CodecError::ExternalFailed;
    }

    info->texture = d3d12Frame->texture;
    info->fence = d3d12Frame->sync_ctx.fence;
    info->fenceValue = d3d12Frame->sync_ctx.fence_value;
    info->subresourceIndex = d3d12Frame->subresource_index;

    info->resourceCount = 1;
    info->resources[0] = d3d12Frame->texture;
    AVPixelFormat swFormat = AV_PIX_FMT_NONE;
    if (frame->hw_frames_ctx && frame->hw_frames_ctx->data)
    {
        const auto *frames = reinterpret_cast<const AVHWFramesContext *>(
            frame->hw_frames_ctx->data);
        swFormat = frames->sw_format;
    }
    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(swFormat);

    const MappedD3D12Frame *mapped = nullptr;
    if (frame->buf[0] && frame->buf[0]->data &&
        frame->buf[0]->size >= sizeof(MappedD3D12Frame))
    {
        const auto *candidate = reinterpret_cast<const MappedD3D12Frame *>(
            frame->buf[0]->data);
        if (candidate->magic == kMappedD3D12FrameMagic)
        {
            mapped = candidate;
        }
    }
    if (mapped && mapped->texturePlanes && mapped->source)
    {
        info->texturePlanes = true;
        info->resourceCount = std::min<uint32_t>(
            mapped->resourceCount,
            D3D12FrameInfo::kMaxResources);
        if (info->resourceCount == 0)
        {
            return CodecError::ExternalFailed;
        }
        info->textureCount = info->resourceCount;
        for (uint32_t plane = 0; plane < info->resourceCount; ++plane)
        {
            if (!mapped->resources[plane] || !mapped->resourceWidths[plane] ||
                !mapped->resourceHeights[plane])
            {
                return CodecError::ExternalFailed;
            }
            info->resources[plane] = mapped->resources[plane];
            Format planeFormat{};
            uint32_t planeWidth = mapped->resourceWidths[plane];
            uint32_t planeHeight = mapped->resourceHeights[plane];
            if (!DescribeD3D12PicturePlane(
                    swFormat,
                    frame->width,
                    frame->height,
                    plane,
                    planeFormat,
                    planeWidth,
                    planeHeight))
            {
                return CodecError::NotImplement;
            }
            info->textureFormats[plane] = static_cast<uint32_t>(
                static_cast<Format::ValueType>(planeFormat));
            info->textureWidths[plane] = mapped->resourceWidths[plane];
            info->textureHeights[plane] = mapped->resourceHeights[plane];
        }
    }

    if (!info->texturePlanes && descriptor &&
        (descriptor->flags & AV_PIX_FMT_FLAG_PLANAR) &&
        descriptor->nb_components > 1 &&
        !(descriptor->flags & AV_PIX_FMT_FLAG_RGB))
    {
        const uint32_t planeCount = descriptor->nb_components >= 3 &&
            descriptor->comp[1].plane != descriptor->comp[2].plane ? 3u : 2u;
        info->resourceCount = planeCount;
        info->resourceCount = std::min<uint32_t>(
            info->resourceCount,
            D3D12FrameInfo::kMaxResources);
        info->textureCount = info->resourceCount;
        for (uint32_t i = 0; i < info->resourceCount; ++i)
        {
            info->resources[i] = d3d12Frame->texture;
        }
    }

    const CodecError textureResult = CreateD3D12FrameTextures(
        frame, info);
    if (textureResult != CodecError::Success)
    {
        ReleaseD3D12FrameInfo(info);
        return textureResult;
    }
    return CodecError::Success;
}

CodecError PublishD3D12Frame(AVFrame *destination, const AVFrame *source,
    MappedD3D12Frame *mapped, AVBufferRef *frames)
{
    if (!mapped || !frames)
    {
        FreeMappedD3D12Frame(nullptr, reinterpret_cast<uint8_t *>(mapped));
        av_buffer_unref(&frames);
        return CodecError::OutOfMemory;
    }
    mapped->source = av_frame_clone(source);
    if (!mapped->source)
    {
        FreeMappedD3D12Frame(nullptr, reinterpret_cast<uint8_t *>(mapped));
        av_buffer_unref(&frames);
        return CodecError::OutOfMemory;
    }
    AVBufferRef *buffer = av_buffer_create(reinterpret_cast<uint8_t *>(mapped),
        sizeof(*mapped), FreeMappedD3D12Frame, nullptr, AV_BUFFER_FLAG_READONLY);
    if (!buffer)
    {
        FreeMappedD3D12Frame(nullptr, reinterpret_cast<uint8_t *>(mapped));
        av_buffer_unref(&frames);
        return CodecError::OutOfMemory;
    }
    const int result = av_frame_copy_props(destination, source);
    if (result < 0)
    {
        av_buffer_unref(&buffer);
        av_buffer_unref(&frames);
        av_frame_unref(destination);
        return FromFFmpegError(result);
    }
    av_buffer_unref(&destination->hw_frames_ctx);
    destination->hw_frames_ctx = frames;
    destination->format = AV_PIX_FMT_D3D12;
    destination->width = source->width;
    destination->height = source->height;
    destination->buf[0] = buffer;
    destination->data[0] = reinterpret_cast<uint8_t *>(&mapped->frame);
    destination->extended_data = destination->data;
    std::copy(std::begin(source->linesize), std::end(source->linesize), destination->linesize);
    return CodecError::Success;
}

static CodecError InitializeD3D12Interop(DecoderContext *context, AVCodecContext *)
{
    return CreateD3D12Device(&context->device);
}

static CodecError PrepareD3D12Interop(DecoderContext *, AVCodecContext *codec)
{
    return PrepareD3D12FramesForCodedDimensions(codec);
}

static CodecError MapD3D12Interop(DecoderContext *, AVFrame *destination,
    const AVFrame *source, int)
{
    return FromFFmpegError(av_frame_ref(destination, source));
}

static void ReleaseD3D12Interop(DecoderContext *)
{
}

const InteropOperations &GetD3D12InteropOperations()
{
    static const InteropOperations operations = {
        "D3D12VA", true, InitializeD3D12Interop, PrepareD3D12Interop,
        MapD3D12Interop, ReleaseD3D12Interop, ReleaseD3D12Interop
    };
    return operations;
}

}
}
}
#endif
