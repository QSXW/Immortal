#include "FFHardwareContextInternal.h"
#if HAVE_FFMPEG && defined(_WIN32)
#define IMMORTAL_QSV_MEMTYPE_VIDEO_MEMORY_DECODER_TARGET 0x0010
#define IMMORTAL_QSV_MEMTYPE_SHARED_RESOURCE 0x0008
namespace Immortal
{
namespace Vision
{
namespace FFHardwareContext
{
static bool IsQsvD3D11InteropEnabled()
{
    static const bool enabled = [] {
        const char *value = std::getenv("MONTAGE_ENABLE_QSV_D3D11_INTEROP");
        if (!value)
        {
            return true;
        }

        return value[0] == '1' || value[0] == 'y' || value[0] == 'Y' ||
            value[0] == 't' || value[0] == 'T';
    }();
    return enabled;
}
struct QsvFramesContextAbi
{
    void *surfaces = nullptr;
    int nbSurfaces = 0;
    int frameType = 0;
    void *info = nullptr;
};

#pragma pack(push, 4)
struct QsvFrameIdAbi
{
    uint16_t temporalId = 0;
    uint16_t priorityId = 0;
    uint16_t dependencyId = 0;
    uint16_t qualityId = 0;
};

#pragma pack(pop)

#pragma pack(push, 4)

struct QsvFrameInfoAbi
{
    uint32_t reserved[4]{};
    uint16_t channelId = 0;
    uint16_t bitDepthLuma = 0;
    uint16_t bitDepthChroma = 0;
    uint16_t shift = 0;
    QsvFrameIdAbi frameId{};
    uint32_t fourCC = 0;
    union
    {
        struct
        {
            uint16_t width;
            uint16_t height;
            uint16_t cropX;
            uint16_t cropY;
            uint16_t cropW;
            uint16_t cropH;
        } frame;
        struct
        {
            uint64_t bufferSize;
            uint32_t reserved5;
        } buffer;
    } parameters{};
    uint32_t frameRateExtN = 0;
    uint32_t frameRateExtD = 0;
    uint16_t reserved3 = 0;
    uint16_t aspectRatioW = 0;
    uint16_t aspectRatioH = 0;
    uint16_t picStruct = 0;
    uint16_t chromaFormat = 0;
    uint16_t reserved2 = 0;
};
#pragma pack(pop)

#pragma pack(push, 8)
struct QsvFrameDataAbi
{
    union
    {
        void *extParam;
        uint64_t reserved2;
    } extensions{};
    uint16_t numExtParam = 0;
    uint16_t reserved[9]{};
    uint16_t memType = 0;
    uint16_t pitchHigh = 0;
    uint64_t timeStamp = 0;
    uint32_t frameOrder = 0;
    uint16_t locked = 0;
    uint16_t pitch = 0;
    void *y = nullptr;
    void *uv = nullptr;
    void *v = nullptr;
    void *a = nullptr;
    void *memId = nullptr;
    uint16_t corrupted = 0;
    uint16_t dataFlag = 0;
};

struct QsvFrameSurfaceAbi
{
    union
    {
        void *frameInterface;
        uint32_t reserved[2];
    } header{};
    union
    {
        struct
        {
            uint8_t minor;
            uint8_t major;
        } versionFields;
        uint16_t version = 0;
    } version{};
    uint16_t reserved1[3]{};
    QsvFrameInfoAbi info{};
    QsvFrameDataAbi data{};
};
#pragma pack(pop)

struct QsvHandlePairAbi
{
    void *first = nullptr;
    void *second = nullptr;
};

static_assert(offsetof(QsvFrameDataAbi, memId) == 80,
    "QSV mfxFrameData ABI changed: MemId offset is no longer compatible");
static_assert(offsetof(QsvFrameSurfaceAbi, data) == 88,
    "QSV mfxFrameSurface1 ABI changed: Data offset is no longer compatible");

static bool GetQsvD3D11Surface(
    const AVFrame *source,
    ID3D11Texture2D **texture,
    uint32_t *subresourceIndex)
{
    if (!source || !texture || !subresourceIndex || !source->data[3])
    {
        return false;
    }

    const auto *surface = reinterpret_cast<const QsvFrameSurfaceAbi *>(
        source->data[3]);
    const auto *pair = reinterpret_cast<const QsvHandlePairAbi *>(
        surface->data.memId);
    if (!pair || !pair->first)
    {
        return false;
    }

    const uintptr_t rawIndex = reinterpret_cast<uintptr_t>(pair->second);
    *texture = reinterpret_cast<ID3D11Texture2D *>(pair->first);

    *subresourceIndex = rawIndex == static_cast<uintptr_t>(0xFFFFFFFFu)
        ? 0u
        : static_cast<uint32_t>(rawIndex);
    return true;
}

struct QsvD3D11InteropContext
{
    D3D::ComPtr<ID3D11Device> d3d11Device;
    D3D::ComPtr<ID3D11DeviceContext> d3d11Context;
    D3D::ComPtr<ID3D11DeviceContext4> d3d11Context4;
    D3D::ComPtr<ID3D11Device5> d3d11Device5;
    D3D::ComPtr<ID3D11Fence> d3d11Fence;
    D3D::ComPtr<ID3D12Fence> d3d12Fence;

    AVBufferRef *d3d11DeviceRef = nullptr;
    AVBufferRef *qsvFrames = nullptr;
    AVBufferRef *d3d11Frames = nullptr;
    AVPixelFormat swFormat = AV_PIX_FMT_NONE;
    int width = 0;
    int height = 0;
    uint64_t nextFenceValue = 0;
    bool prepared = false;
    bool enabled = true;
    std::mutex mutex;
};

static void DestroyQsvD3D11Interop(
    QsvD3D11InteropContext **interop)
{
    if (!interop || !*interop)
    {
        return;
    }

    auto *state = *interop;
    av_buffer_unref(&state->d3d11Frames);
    av_buffer_unref(&state->qsvFrames);
    av_buffer_unref(&state->d3d11DeviceRef);
    state->d3d12Fence.Reset();
    state->d3d11Fence.Reset();
    state->d3d11Context4.Reset();
    state->d3d11Device5.Reset();
    state->d3d11Context.Reset();
    state->d3d11Device.Reset();
    delete state;
    *interop = nullptr;
}

static int FindDxgiAdapterIndex(IDXGIAdapter1 *selectedAdapter)
{
    if (!selectedAdapter)
    {
        return -1;
    }

    DXGI_ADAPTER_DESC1 selectedDesc{};
    if (FAILED(selectedAdapter->GetDesc1(&selectedDesc)))
    {
        return -1;
    }

    IDXGIFactory1 *factory = nullptr;
    if (FAILED(selectedAdapter->GetParent(
            IID_PPV_ARGS(&factory))) || !factory)
    {
        return -1;
    }

    int selectedIndex = -1;
    for (UINT index = 0; ; ++index)
    {
        IDXGIAdapter1 *candidate = nullptr;
        const HRESULT result = factory->EnumAdapters1(index, &candidate);
        if (result == DXGI_ERROR_NOT_FOUND)
        {
            break;
        }
        if (FAILED(result) || !candidate)
        {
            continue;
        }

        DXGI_ADAPTER_DESC1 candidateDesc{};
        const bool matches = SUCCEEDED(candidate->GetDesc1(&candidateDesc)) &&
            candidateDesc.AdapterLuid.HighPart ==
                selectedDesc.AdapterLuid.HighPart &&
            candidateDesc.AdapterLuid.LowPart ==
                selectedDesc.AdapterLuid.LowPart;
        candidate->Release();
        if (matches)
        {
            selectedIndex = static_cast<int>(index);
            break;
        }
    }

    factory->Release();
    return selectedIndex;
}

static CodecError CreateQsvD3D11Interop(
    DecoderContext *context,
    const AVCodec *codec)
{
    if (!context || !codec || !IsIntelAdapter())
    {
        return CodecError::NotImplement;
    }

    auto *graphicsDevice = Graphics::GetDevice();
    auto *d3d12Device = graphicsDevice
        ? dynamic_cast<D3D12::Device *>(graphicsDevice)
        : nullptr;
    auto *nativeDevice = d3d12Device
        ? static_cast<ID3D12Device *>(d3d12Device->GetBackendHandle())
        : nullptr;
    if (!nativeDevice || !d3d12Device->GetAdapter())
    {
        return CodecError::ExternalFailed;
    }

    const int adapterIndex = FindDxgiAdapterIndex(d3d12Device->GetAdapter());
    if (adapterIndex < 0)
    {
        LOG::DEBUG(
            "Could not match the Intel D3D12 renderer adapter to a DXGI "
            "adapter index for QSV.");
        return CodecError::ExternalFailed;
    }

    auto *state = new (std::nothrow) QsvD3D11InteropContext{};
    if (!state)
    {
        return CodecError::OutOfMemory;
    }

    AVBufferRef *d3d11DeviceRef = nullptr;
    const std::string adapterName = std::to_string(adapterIndex);
    const int d3d11Result = av_hwdevice_ctx_create(
        &d3d11DeviceRef,
        AV_HWDEVICE_TYPE_D3D11VA,
        adapterName.c_str(),
        nullptr,
        0);
    if (d3d11Result < 0 || !d3d11DeviceRef)
    {
        LOG::DEBUG(
            "Failed to create FFmpeg's D3D11 child device on renderer "
            "adapter {} ({}).",
            adapterIndex,
            d3d11Result);
        av_buffer_unref(&d3d11DeviceRef);
        DestroyQsvD3D11Interop(&state);
        return d3d11Result < 0
            ? FromFFmpegError(d3d11Result) : CodecError::ExternalFailed;
    }

    auto *d3d11Context = reinterpret_cast<AVHWDeviceContext *>(
        d3d11DeviceRef->data);
    auto *d3d11HwContext = d3d11Context
        ? reinterpret_cast<AVD3D11VADeviceContext *>(d3d11Context->hwctx)
        : nullptr;
    if (!d3d11HwContext)
    {
        av_buffer_unref(&d3d11DeviceRef);
        DestroyQsvD3D11Interop(&state);
        return CodecError::ExternalFailed;
    }

    state->d3d11Device = d3d11HwContext->device;
    state->d3d11Context = d3d11HwContext->device_context;
    if (!state->d3d11Device || !state->d3d11Context ||
        FAILED(state->d3d11Context.As(&state->d3d11Context4)) ||
        FAILED(state->d3d11Device.As(&state->d3d11Device5)))
    {
        av_buffer_unref(&d3d11DeviceRef);
        DestroyQsvD3D11Interop(&state);
        return CodecError::NotImplement;
    }

    if (FAILED(state->d3d11Device5->CreateFence(
            0,
            D3D11_FENCE_FLAG_SHARED,
            IID_PPV_ARGS(state->d3d11Fence.ReleaseAndGetAddressOf()))))
    {
        av_buffer_unref(&d3d11DeviceRef);
        DestroyQsvD3D11Interop(&state);
        return CodecError::ExternalFailed;
    }

    HANDLE fenceHandle = nullptr;
    HRESULT result = state->d3d11Fence->CreateSharedHandle(
        nullptr,
        GENERIC_ALL,
        nullptr,
        &fenceHandle);
    if (FAILED(result) || !fenceHandle)
    {
        av_buffer_unref(&d3d11DeviceRef);
        DestroyQsvD3D11Interop(&state);
        return CodecError::ExternalFailed;
    }
    result = nativeDevice->OpenSharedHandle(
        fenceHandle,
        IID_PPV_ARGS(state->d3d12Fence.ReleaseAndGetAddressOf()));
    CloseHandle(fenceHandle);
    if (FAILED(result))
    {
        av_buffer_unref(&d3d11DeviceRef);
        DestroyQsvD3D11Interop(&state);
        return CodecError::ExternalFailed;
    }

    AVBufferRef *qsvDevice = nullptr;
    const int qsvResult = av_hwdevice_ctx_create_derived(
        &qsvDevice,
        AV_HWDEVICE_TYPE_QSV,
        d3d11DeviceRef,
        0);
    if (qsvResult < 0 || !qsvDevice)
    {
        LOG::DEBUG(
            "Failed to derive QSV from the native D3D11 device ({}).",
            qsvResult);
        av_buffer_unref(&d3d11DeviceRef);
        av_buffer_unref(&qsvDevice);
        DestroyQsvD3D11Interop(&state);
        return qsvResult < 0
            ? FromFFmpegError(qsvResult) : CodecError::ExternalFailed;
    }

    state->d3d11DeviceRef = av_buffer_ref(d3d11DeviceRef);
    av_buffer_unref(&d3d11DeviceRef);
    if (!state->d3d11DeviceRef)
    {
        av_buffer_unref(&qsvDevice);
        DestroyQsvD3D11Interop(&state);
        return CodecError::OutOfMemory;
    }

    context->device = qsvDevice;
    context->deviceType = AV_HWDEVICE_TYPE_QSV;
    context->qsvD3D11Interop = state;
    LOG::DEBUG(
        "Created Intel QSV native D3D11 shared-resource bridge for {}.",
        av_get_pix_fmt_name(context->pixelFormat)
            ? av_get_pix_fmt_name(context->pixelFormat)
            : "qsv");
    return CodecError::Success;
}

static CodecError PrepareQsvD3D11Frames(
    DecoderContext *context,
    AVCodecContext *codec)
{
    if (!context || !codec || !context->qsvD3D11Interop ||
        !context->qsvD3D11Interop->enabled ||
        !context->device)
    {
        return CodecError::InvalidArguments;
    }

    auto *state = context->qsvD3D11Interop;
    const AVPixelFormat swFormat = codec->sw_pix_fmt != AV_PIX_FMT_NONE
        ? codec->sw_pix_fmt
        : codec->pix_fmt;
    const int width = (codec->coded_width + 31) & ~31;
    const int height = (codec->coded_height + 31) & ~31;
    if (swFormat == AV_PIX_FMT_NONE || width <= 0 || height <= 0)
    {
        return CodecError::ExternalFailed;
    }

    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->prepared && state->qsvFrames &&
        state->swFormat == swFormat && state->width == width &&
        state->height == height)
    {
        AVBufferRef *frames = av_buffer_ref(state->qsvFrames);
        if (!frames)
        {
            return CodecError::OutOfMemory;
        }
        av_buffer_unref(&codec->hw_frames_ctx);
        codec->hw_frames_ctx = frames;
        return CodecError::Success;
    }

    AVBufferRef *frames = av_hwframe_ctx_alloc(context->device);
    if (!frames)
    {
        return CodecError::OutOfMemory;
    }
    auto *framesContext = reinterpret_cast<AVHWFramesContext *>(frames->data);
    framesContext->format = AV_PIX_FMT_QSV;
    framesContext->sw_format = swFormat;
    framesContext->width = width;
    framesContext->height = height;

    framesContext->initial_pool_size = 0;
    auto *qsvFrames = reinterpret_cast<QsvFramesContextAbi *>(
        framesContext->hwctx);
    if (!qsvFrames)
    {
        av_buffer_unref(&frames);
        return CodecError::ExternalFailed;
    }
    qsvFrames->frameType =
        IMMORTAL_QSV_MEMTYPE_VIDEO_MEMORY_DECODER_TARGET |
        IMMORTAL_QSV_MEMTYPE_SHARED_RESOURCE;

    const int initResult = av_hwframe_ctx_init(frames);
    if (initResult < 0)
    {
        av_buffer_unref(&frames);
        return initResult == AVERROR(ENOMEM)
            ? CodecError::OutOfMemory
            : CodecError::ExternalFailed;
    }

    AVBufferRef *d3d11Frames = nullptr;
    const int deriveResult = av_hwframe_ctx_create_derived(
        &d3d11Frames,
        AV_PIX_FMT_D3D11,
        state->d3d11DeviceRef,
        frames,
        AV_HWFRAME_MAP_READ);
    if (deriveResult < 0 || !d3d11Frames)
    {
        LOG::DEBUG(
            "QSV D3D11 frame derivation is unavailable for {}; using the "
            "surface-handle mapping path (error {}).",
            av_get_pix_fmt_name(swFormat) ? av_get_pix_fmt_name(swFormat) : "unknown",
            deriveResult);
        av_buffer_unref(&d3d11Frames);
        if (deriveResult == AVERROR(ENOMEM))
        {
            av_buffer_unref(&frames);
            return CodecError::OutOfMemory;
        }
    }

    AVBufferRef *codecFrames = av_buffer_ref(frames);
    if (!codecFrames)
    {
        av_buffer_unref(&d3d11Frames);
        av_buffer_unref(&frames);
        return CodecError::OutOfMemory;
    }
    av_buffer_unref(&codec->hw_frames_ctx);
    codec->hw_frames_ctx = codecFrames;

    av_buffer_unref(&state->d3d11Frames);
    av_buffer_unref(&state->qsvFrames);
    state->qsvFrames = frames;
    state->d3d11Frames = d3d11Frames;
    state->swFormat = swFormat;
    state->width = width;
    state->height = height;
    state->prepared = true;
    LOG::DEBUG(
        "Prepared QSV shared native-D3D11 frame pool for {}x{} ({}, "
        "initial_pool_size={} / dynamic).",
        width,
        height,
        av_get_pix_fmt_name(swFormat) ? av_get_pix_fmt_name(swFormat) : "unknown",
        framesContext->initial_pool_size);
    LOG::DEBUG(
        "QSV native D3D11 interop is ready; decoded surfaces will be shared "
        "with D3D12 without a system-memory transfer.");
    return CodecError::Success;
}

static CodecError MapQsvD3D11Frame(
    AVFrame *destination,
    const AVFrame *source,
    QsvD3D11InteropContext *interop,
    int flags)
{
    if (!destination || !source || !interop || !interop->enabled ||
        source->format != AV_PIX_FMT_QSV)
    {
        return CodecError::NotImplement;
    }
    if (flags & AV_HWFRAME_MAP_WRITE)
    {
        return CodecError::NotImplement;
    }

    av_frame_unref(destination);

    AVBufferRef *d3d11Frames = nullptr;
    {
        std::lock_guard<std::mutex> lock(interop->mutex);
        if (interop->d3d11Frames)
        {
            d3d11Frames = av_buffer_ref(interop->d3d11Frames);
        }
    }
    AVFrame *d3d11Frame = nullptr;
    ID3D11Texture2D *d3d11Texture = nullptr;
    uint32_t subresourceIndex = 0;
    if (d3d11Frames)
    {
        d3d11Frame = av_frame_alloc();
        if (!d3d11Frame)
        {
            av_buffer_unref(&d3d11Frames);
            return CodecError::OutOfMemory;
        }
        d3d11Frame->format = AV_PIX_FMT_D3D11;
        d3d11Frame->width = source->width;
        d3d11Frame->height = source->height;
        d3d11Frame->hw_frames_ctx = d3d11Frames;
        const int mapResult = av_hwframe_map(d3d11Frame, source, flags);
        if (mapResult < 0 || !d3d11Frame->data[0])
        {
            av_frame_free(&d3d11Frame);
            d3d11Frames = nullptr;
            if (mapResult == AVERROR(ENOMEM))
            {
                return CodecError::OutOfMemory;
            }

        }
        else
        {
            d3d11Texture = reinterpret_cast<ID3D11Texture2D *>(
                d3d11Frame->data[0]);
            subresourceIndex = d3d11Frame->data[1]
                ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                    d3d11Frame->data[1]))
                : 0;
        }
    }
    if (!d3d11Texture && !GetQsvD3D11Surface(
                 source,
                 &d3d11Texture,
                 &subresourceIndex))
    {
        return CodecError::ExternalFailed;
    }

    D3D::ComPtr<IDXGIResource1> dxgiResource;
    if (!d3d11Texture || FAILED(d3d11Texture->QueryInterface(
            IID_PPV_ARGS(dxgiResource.ReleaseAndGetAddressOf()))))
    {
        av_frame_free(&d3d11Frame);
        return CodecError::ExternalFailed;
    }

    HANDLE sharedHandle = nullptr;
    bool closeSharedHandle = true;
    HRESULT result = dxgiResource->CreateSharedHandle(
        nullptr,
        DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
        nullptr,
        &sharedHandle);
    if (FAILED(result) || !sharedHandle)
    {
        if (sharedHandle)
        {
            CloseHandle(sharedHandle);
            sharedHandle = nullptr;
        }

        D3D::ComPtr<IDXGIResource> legacyResource;
        if (SUCCEEDED(d3d11Texture->QueryInterface(
                IID_PPV_ARGS(legacyResource.ReleaseAndGetAddressOf()))) &&
            SUCCEEDED(legacyResource->GetSharedHandle(&sharedHandle)) &&
            sharedHandle)
        {
            closeSharedHandle = false;
        }
        else
        {
            av_frame_free(&d3d11Frame);
            return CodecError::ExternalFailed;
        }
    }

    auto *graphicsDevice = Graphics::GetDevice();
    auto *d3d12Device = graphicsDevice
        ? dynamic_cast<D3D12::Device *>(graphicsDevice)
        : nullptr;
    auto *nativeDevice = d3d12Device
        ? static_cast<ID3D12Device *>(d3d12Device->GetBackendHandle())
        : nullptr;
    D3D::ComPtr<ID3D12Resource> resource;
    result = nativeDevice
        ? nativeDevice->OpenSharedHandle(
            sharedHandle,
            IID_PPV_ARGS(resource.ReleaseAndGetAddressOf()))
        : E_FAIL;
    if (closeSharedHandle)
    {
        CloseHandle(sharedHandle);
    }
    if (FAILED(result) || !resource)
    {
        av_frame_free(&d3d11Frame);
        return CodecError::ExternalFailed;
    }

    uint64_t fenceValue = 0;
    D3D::ComPtr<ID3D12Fence> fence;
    {
        std::lock_guard<std::mutex> lock(interop->mutex);
        if (!interop->d3d11Context4 || !interop->d3d11Fence ||
            !interop->d3d12Fence)
        {
            av_frame_free(&d3d11Frame);
            return CodecError::ExternalFailed;
        }
        fenceValue = ++interop->nextFenceValue;
        if (FAILED(interop->d3d11Context4->Signal(
                interop->d3d11Fence.Get(),
                fenceValue)))
        {
            av_frame_free(&d3d11Frame);
            return CodecError::ExternalFailed;
        }

        interop->d3d11Context->Flush();
        fence = interop->d3d12Fence;
    }

    auto *mapped = new (std::nothrow) MappedD3D12Frame{};
    if (!mapped)
    {
        av_frame_free(&d3d11Frame);
        return CodecError::OutOfMemory;
    }
    mapped->magic = kMappedD3D12FrameMagic;
    mapped->frame.texture = resource.Detach();
    mapped->frame.subresource_index = subresourceIndex;
    mapped->frame.sync_ctx.fence = fence.Detach();
    mapped->frame.sync_ctx.event = nullptr;
    mapped->frame.sync_ctx.fence_value = fenceValue;
    mapped->frame.flags = AV_D3D12VA_FRAME_FLAG_NONE;
    av_frame_free(&d3d11Frame);

    AVBufferRef *frames = source->hw_frames_ctx
        ? av_buffer_ref(source->hw_frames_ctx) : nullptr;
    return PublishD3D12Frame(destination, source, mapped, frames);
}

static CodecError InitializeQsvInterop(DecoderContext *context, AVCodecContext *codec)
{
    return IsQsvD3D11InteropEnabled()
        ? CreateQsvD3D11Interop(context, codec->codec)
        : CodecError::NotImplement;
}

static CodecError PrepareQsvInterop(DecoderContext *context, AVCodecContext *codec)
{
    return PrepareQsvD3D11Frames(context, codec);
}

static CodecError MapQsvInterop(DecoderContext *context, AVFrame *destination,
    const AVFrame *source, int flags)
{
    return MapQsvD3D11Frame(destination, source, context->qsvD3D11Interop, flags);
}

static void DetachQsvInterop(DecoderContext *context)
{
    if (auto *state = context->qsvD3D11Interop)
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        av_buffer_unref(&state->d3d11Frames);
        av_buffer_unref(&state->qsvFrames);
        state->width = 0;
        state->height = 0;
        state->prepared = false;
    }
}

static void DestroyQsvInterop(DecoderContext *context)
{
    DestroyQsvD3D11Interop(&context->qsvD3D11Interop);
}

const InteropOperations &GetQsvInteropOperations()
{
    static const InteropOperations operations = {
        "QSV/D3D11/D3D12", true, InitializeQsvInterop, PrepareQsvInterop,
        MapQsvInterop, DetachQsvInterop, DestroyQsvInterop
    };
    return operations;
}

}
}
}
#endif
