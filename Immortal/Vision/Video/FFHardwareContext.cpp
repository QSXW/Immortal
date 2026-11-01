#include "FFHardwareContextInternal.h"

#if HAVE_FFMPEG
namespace Immortal
{
namespace Vision
{
namespace FFHardwareContext
{
#ifdef _WIN32
static uint32_t RendererVendorId()
{
    auto *device = dynamic_cast<D3D12::Device *>(Graphics::GetDevice());
    DXGI_ADAPTER_DESC description{};
    return device && device->GetAdapter() &&
        SUCCEEDED(device->GetAdapter()->GetDesc(&description))
        ? description.VendorId : 0;
}

bool IsNvidiaAdapter()
{
    return RendererVendorId() == 0x10DE;
}

bool IsIntelAdapter()
{
    return RendererVendorId() == 0x8086;
}
#endif

static const char *BackendName(DecoderBackend backend)
{
    switch (backend)
    {
    case DecoderBackend::D3D12VA: return "D3D12VA";
    case DecoderBackend::Nvdec: return "NVDEC";
    case DecoderBackend::Qsv: return "QSV";
    case DecoderBackend::VideoToolbox: return "VideoToolbox";
    default: return "software";
    }
}

static const char *StageName(DecoderStage stage)
{
    switch (stage)
    {
    case DecoderStage::Selecting: return "selection";
    case DecoderStage::Configuring: return "configuration";
    case DecoderStage::InitializingInterop: return "interop initialization";
    case DecoderStage::Opening: return "decoder opening";
    case DecoderStage::AwaitingFrames: return "first frame";
    case DecoderStage::PreparingFrames: return "frame preparation";
    case DecoderStage::Ready: return "decoding";
    default: return "inactive";
    }
}

static CodecError FailStage(DecoderContext *context, CodecError error)
{
    LOG::WARN("Decoder {} / {} failed during {} ({}).",
        BackendName(context->selected.backend),
        context->operations ? context->operations->name : "unselected",
        StageName(context->stage), static_cast<int>(error));
    context->stage = DecoderStage::Failed;
    context->error = error;
    return error;
}

static AVPixelFormat FindHardwarePixelFormat(
    const AVCodec *codec, AVHWDeviceType type)
{
    AVPixelFormat selected = AV_PIX_FMT_NONE;
    for (int index = 0; codec; ++index)
    {
        const AVCodecHWConfig *config = avcodec_get_hw_config(codec, index);
        if (!config)
        {
            break;
        }
        if (config->device_type == type &&
            (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
        {
            if (selected == AV_PIX_FMT_NONE)
            {
                selected = config->pix_fmt;
            }
#ifdef _WIN32
            if (config->pix_fmt == AV_PIX_FMT_CUARRAY)
            {
                return config->pix_fmt;
            }
#endif
        }
    }
    return selected;
}

static const AVCodec *FindNamedDecoder(AVCodecID id, DecoderBackend backend)
{
    static constexpr struct
    {
        AVCodecID id;
        const char *qsv;
        const char *cuvid;
    } names[] = {
        { AV_CODEC_ID_H264,       "h264_qsv",  "h264_cuvid" },
        { AV_CODEC_ID_HEVC,       "hevc_qsv",  "hevc_cuvid" },
        { AV_CODEC_ID_AV1,        "av1_qsv",   "av1_cuvid" },
        { AV_CODEC_ID_MJPEG,      "mjpeg_qsv", "mjpeg_cuvid" },
        { AV_CODEC_ID_MPEG1VIDEO, nullptr,     "mpeg1_cuvid" },
        { AV_CODEC_ID_MPEG2VIDEO, "mpeg2_qsv", "mpeg2_cuvid" },
        { AV_CODEC_ID_VC1,        "vc1_qsv",   "vc1_cuvid" },
        { AV_CODEC_ID_VP8,        "vp8_qsv",   "vp8_cuvid" },
        { AV_CODEC_ID_VP9,        "vp9_qsv",   "vp9_cuvid" },
    };
    for (const auto &entry : names)
    {
        if (entry.id == id)
        {
            const char *name = backend == DecoderBackend::Qsv
                ? entry.qsv : entry.cuvid;
            return name ? avcodec_find_decoder_by_name(name) : nullptr;
        }
    }
    return nullptr;
}

static bool SupportsD3D12Layout(const AVCodecParameters *parameters)
{
    if (!parameters)
    {
        return true;
    }
    const auto format = static_cast<AVPixelFormat>(parameters->format);
    const AVPixFmtDescriptor *description = av_pix_fmt_desc_get(format);
    if (description && !(description->flags & AV_PIX_FMT_FLAG_HWACCEL))
    {
        if ((description->flags & AV_PIX_FMT_FLAG_RGB) ||
            description->log2_chroma_w != 1 || description->log2_chroma_h != 1 ||
            description->comp[0].depth > 10)
        {
            return false;
        }
        if (parameters->codec_id == AV_CODEC_ID_H264 &&
            description->comp[0].depth > 8)
        {
            return false;
        }
    }
    if (parameters->codec_id == AV_CODEC_ID_H264)
    {
        const int profile = parameters->profile &
            ~(AV_PROFILE_H264_CONSTRAINED | AV_PROFILE_H264_INTRA);
        return parameters->profile == AV_PROFILE_UNKNOWN ||
            (profile != AV_PROFILE_H264_HIGH_10 &&
             profile != AV_PROFILE_H264_HIGH_422 &&
             profile != AV_PROFILE_H264_HIGH_444 &&
             profile != AV_PROFILE_H264_HIGH_444_PREDICTIVE);
    }
    if (parameters->codec_id == AV_CODEC_ID_HEVC)
    {
        return parameters->profile == AV_PROFILE_UNKNOWN ||
            parameters->profile == AV_PROFILE_HEVC_MAIN ||
            parameters->profile == AV_PROFILE_HEVC_MAIN_10 ||
            parameters->profile == AV_PROFILE_HEVC_MAIN_STILL_PICTURE;
    }
    return true;
}

static void AppendCandidate(
    DecoderContext *context,
    const AVCodec *codec,
    DecoderBackend backend,
    DecoderInterop interop,
    AVHWDeviceType deviceType)
{
    if (!codec || context->candidateCount == context->candidates.size())
    {
        return;
    }
    const AVPixelFormat pixelFormat = deviceType == AV_HWDEVICE_TYPE_NONE
        ? AV_PIX_FMT_NONE : FindHardwarePixelFormat(codec, deviceType);
    if (deviceType != AV_HWDEVICE_TYPE_NONE && pixelFormat == AV_PIX_FMT_NONE)
    {
        return;
    }
    context->candidates[context->candidateCount++] = {
        codec, backend, interop, deviceType, pixelFormat
    };
}

static CodecError BuildDecoderPlan(
    DecoderContext *context, AVCodecID id, bool softwareOnly)
{
    context->stage = DecoderStage::Selecting;
    const AVCodec *native = id == AV_CODEC_ID_PNG
        ? avcodec_find_decoder_by_name("png") : avcodec_find_decoder(id);
    if (!native)
    {
        return CodecError::NotImplement;
    }
    const AVCodecParameters *parameters = context->stream
        ? context->stream->codecpar : nullptr;
    if (!softwareOnly && parameters && parameters->codec_type == AVMEDIA_TYPE_VIDEO)
    {
#ifdef _WIN32
        const uint32_t vendor = RendererVendorId();
        const auto appendD3D12 = [&] {
            if (SupportsD3D12Layout(parameters))
            {
                AppendCandidate(context, native, DecoderBackend::D3D12VA,
                    DecoderInterop::D3D12, AV_HWDEVICE_TYPE_D3D12VA);
            }
        };
        const auto appendQsv = [&](bool direct) {
            const AVCodec *qsv = FindNamedDecoder(id, DecoderBackend::Qsv);
            if (direct)
            {
                AppendCandidate(context, qsv, DecoderBackend::Qsv,
                    DecoderInterop::QsvD3D11D3D12, AV_HWDEVICE_TYPE_QSV);
            }
            AppendCandidate(context, qsv, DecoderBackend::Qsv,
                DecoderInterop::Host, AV_HWDEVICE_TYPE_QSV);
        };
        if (vendor == 0x8086)
        {
            appendQsv(true);
            appendD3D12();
        }
        else
        {
            appendD3D12();
            if (vendor == 0x10DE)
            {
                AppendCandidate(context, FindNamedDecoder(id, DecoderBackend::Nvdec),
                    DecoderBackend::Nvdec, DecoderInterop::CudaD3D12, AV_HWDEVICE_TYPE_CUDA);
                AppendCandidate(context, native, DecoderBackend::Nvdec,
                    DecoderInterop::CudaD3D12, AV_HWDEVICE_TYPE_CUDA);
                appendQsv(false);
            }
        }
#elif defined(__APPLE__)
        auto *graphicsDevice = Graphics::GetDevice();
        AppendCandidate(context, native, DecoderBackend::VideoToolbox,
            graphicsDevice && graphicsDevice->GetBackendAPI() == BackendAPI::Metal
                ? DecoderInterop::VideoToolbox : DecoderInterop::Host,
            AV_HWDEVICE_TYPE_VIDEOTOOLBOX);
#endif
    }
    AppendCandidate(context, native, DecoderBackend::Software,
        DecoderInterop::Host, AV_HWDEVICE_TYPE_NONE);
    return CodecError::Success;
}

static CodecError InitializeFFmpegDevice(DecoderContext *context, AVCodecContext *)
{
    if (context->deviceType == AV_HWDEVICE_TYPE_NONE)
    {
        return CodecError::Success;
    }
    return FromFFmpegError(av_hwdevice_ctx_create(&context->device,
        context->deviceType, context->deviceType == AV_HWDEVICE_TYPE_QSV ? "auto" : nullptr,
        nullptr, 0));
}

static CodecError PrepareDefaultFrames(DecoderContext *, AVCodecContext *)
{
    return CodecError::Success;
}

static CodecError MapHostFrame(DecoderContext *, AVFrame *destination, const AVFrame *source, int)
{
    const auto *description = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(source->format));
    if (!description || !(description->flags & AV_PIX_FMT_FLAG_HWACCEL))
    {
        return FromFFmpegError(av_frame_ref(destination, source));
    }
    const int result = av_hwframe_transfer_data(destination, source, 0);
    return FromFFmpegError(result < 0 ? result : av_frame_copy_props(destination, source));
}

static CodecError MapVideoToolboxFrame(DecoderContext *, AVFrame *destination, const AVFrame *source, int flags)
{
    return FromFFmpegError(av_hwframe_map(destination, source, flags));
}

static void ReleaseDefaultInterop(DecoderContext *)
{
}

static const InteropOperations &ResolveInterop(DecoderInterop interop)
{
    static const InteropOperations host = {
        "host", false, InitializeFFmpegDevice, PrepareDefaultFrames,
        MapHostFrame, ReleaseDefaultInterop, ReleaseDefaultInterop
    };
    static const InteropOperations videoToolbox = {
        "VideoToolbox", true, InitializeFFmpegDevice, PrepareDefaultFrames,
        MapVideoToolboxFrame, ReleaseDefaultInterop, ReleaseDefaultInterop
    };
    switch (interop)
    {
#ifdef _WIN32
    case DecoderInterop::D3D12: return GetD3D12InteropOperations();
    case DecoderInterop::CudaD3D12: return GetCudaInteropOperations();
    case DecoderInterop::QsvD3D11D3D12: return GetQsvInteropOperations();
#endif
    case DecoderInterop::VideoToolbox: return videoToolbox;
    default: return host;
    }
}

static bool OffersFormat(const AVPixelFormat *formats, AVPixelFormat requested)
{
    for (const AVPixelFormat *format = formats;
         format && *format != AV_PIX_FMT_NONE; ++format)
    {
        if (*format == requested)
        {
            return true;
        }
    }
    return false;
}

static AVPixelFormat SelectDecoderPixelFormat(AVCodecContext *codec, const AVPixelFormat *formats)
{
    auto *context = static_cast<DecoderContext *>(codec->opaque);
    if (!context || !context->operations || context->stage == DecoderStage::Failed)
    {
        return AV_PIX_FMT_NONE;
    }
    if (!OffersFormat(formats, context->pixelFormat))
    {
#ifdef _WIN32
        if (context->selected.backend == DecoderBackend::Nvdec &&
            OffersFormat(formats, AV_PIX_FMT_CUDA))
        {
            context->pixelFormat = AV_PIX_FMT_CUDA;
        }
        else
#endif
        {
            FailStage(context, CodecError::UnsupportFormat);
            return AV_PIX_FMT_NONE;
        }
    }
    context->stage = DecoderStage::PreparingFrames;
    const CodecError result = context->operations->prepare(context, codec);
    if (result != CodecError::Success || !OffersFormat(formats, context->pixelFormat))
    {
        FailStage(context, result == CodecError::Success ? CodecError::UnsupportFormat : result);
        return AV_PIX_FMT_NONE;
    }
    context->stage = DecoderStage::Ready;
    return context->pixelFormat;
}

static void ReleaseActiveDecoder(DecoderContext *context, AVCodecContext **codec)
{
    if (context->operations)
    {
        context->operations->detach(context);
    }
    avcodec_free_context(codec);
    if (context->operations)
    {
        context->operations->destroy(context);
    }
    av_buffer_unref(&context->device);
    context->operations = nullptr;
    context->deviceType = AV_HWDEVICE_TYPE_NONE;
    context->pixelFormat = AV_PIX_FMT_NONE;
}

static CodecError ConfigureDecoder(DecoderContext *context, AVCodecContext **codec)
{
    context->stage = DecoderStage::Configuring;
    *codec = avcodec_alloc_context3(context->selected.codec);
    if (!*codec)
    {
        return CodecError::OutOfMemory;
    }
    if (context->stream)
    {
        const int result = avcodec_parameters_to_context(*codec, context->stream->codecpar);
        if (result < 0)
        {
            return FromFFmpegError(result);
        }
        (*codec)->pkt_timebase = context->stream->time_base;
    }
    (*codec)->thread_count = context->deviceType == AV_HWDEVICE_TYPE_NONE ? 16 : 1;
    if (context->deviceType == AV_HWDEVICE_TYPE_NONE &&
        (*codec)->codec_id == AV_CODEC_ID_DNXHD &&
        (context->selected.codec->capabilities & AV_CODEC_CAP_SLICE_THREADS))
    {



        (*codec)->thread_type = FF_THREAD_SLICE;
    }
    (*codec)->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
    return CodecError::Success;
}

static CodecError InitializeInterop(DecoderContext *context, AVCodecContext *codec)
{
    context->stage = DecoderStage::InitializingInterop;
    context->operations = &ResolveInterop(context->selected.interop);
    const CodecError result = context->operations->initialize(context, codec);
    if (result != CodecError::Success)
    {
        return result;
    }
    if (context->device)
    {
        codec->hw_device_ctx = av_buffer_ref(context->device);
        if (!codec->hw_device_ctx)
        {
            return CodecError::OutOfMemory;
        }
        codec->opaque = context;
        codec->get_format = SelectDecoderPixelFormat;
    }
    return CodecError::Success;
}

static CodecError OpenConfiguredDecoder(DecoderContext *context, AVCodecContext *codec)
{
    context->stage = DecoderStage::Opening;
    const int result = avcodec_open2(codec, context->selected.codec, nullptr);
    if (context->stage == DecoderStage::Failed)
    {
        return context->error;
    }
    if (result < 0)
    {
        return FromFFmpegError(result);
    }
    if (context->stage != DecoderStage::Ready)
    {
        context->stage = context->device ? DecoderStage::AwaitingFrames : DecoderStage::Ready;
    }
    return CodecError::Success;
}

CodecError OpenNextDecoder(DecoderContext *context, AVCodecContext **codec)
{
    if (!context || !codec)
    {
        return CodecError::InvalidArguments;
    }
    if (context->nextCandidate >= context->candidateCount)
    {
        return CodecError::NotImplement;
    }
    ReleaseActiveDecoder(context, codec);
    while (context->nextCandidate < context->candidateCount)
    {
        context->selected = context->candidates[context->nextCandidate++];
        context->deviceType = context->selected.deviceType;
        context->pixelFormat = context->selected.pixelFormat;
        context->error = CodecError::Success;
        CodecError result = ConfigureDecoder(context, codec);
        if (result == CodecError::Success)
        {
            result = InitializeInterop(context, *codec);
        }
        if (result == CodecError::Success)
        {
            result = OpenConfiguredDecoder(context, *codec);
        }
        if (result == CodecError::Success)
        {
            LOG::DEBUG("Decoder {} opened: codec='{}', interop='{}', frames='{}'.",
                BackendName(context->selected.backend), context->selected.codec->name,
                context->operations->name, StageName(context->stage));
            return result;
        }
        if (context->stage == DecoderStage::InitializingInterop &&
            result == CodecError::UnsupportFormat)
        {
            while (context->nextCandidate < context->candidateCount &&
                context->candidates[context->nextCandidate].backend == context->selected.backend &&
                context->candidates[context->nextCandidate].interop == context->selected.interop)
            {
                ++context->nextCandidate;
            }
        }
        if (context->stage != DecoderStage::Failed)
        {
            FailStage(context, result);
        }
        ReleaseActiveDecoder(context, codec);
        if (result == CodecError::OutOfMemory)
        {
            return result;
        }
    }
    return context->error;
}

CodecError OpenDecoder(DecoderContext *context, AVCodecContext **codec,
    int codecId, const AVStream *stream, bool softwareOnly)
{
    if (!context || !codec)
    {
        return CodecError::InvalidArguments;
    }
    CloseDecoder(context, codec);
    context->stream = stream;
    const CodecError result = BuildDecoderPlan(context, static_cast<AVCodecID>(codecId), softwareOnly);
    return result == CodecError::Success ? OpenNextDecoder(context, codec) : result;
}

void CloseDecoder(DecoderContext *context, AVCodecContext **codec)
{
    if (context && codec)
    {
        ReleaseActiveDecoder(context, codec);
        *context = {};
    }
}

bool CanFallbackDecoder(const DecoderContext *context)
{
    return context && context->selected.backend != DecoderBackend::Software &&
        context->error != CodecError::OutOfMemory &&
        context->nextCandidate < context->candidateCount;
}

bool UsesDirectDeviceMemory(const DecoderContext *context)
{
    return context && context->operations && context->operations->directDeviceMemory;
}

CodecError MapDecoderFrame(DecoderContext *context, AVFrame *destination,
    const AVFrame *source, int flags)
{
    if (!context || !context->operations || !destination || !source)
    {
        return CodecError::InvalidArguments;
    }
    av_frame_unref(destination);
    if (context->stage == DecoderStage::Failed)
    {
        return context->error;
    }
    const CodecError result = context->operations->map(context, destination, source, flags);
    if (result != CodecError::Success)
    {
        return FailStage(context, result);
    }
    context->stage = DecoderStage::Ready;
    return result;
}

AVPixelFormat GetFrameSoftwareFormat(const AVFrame *frame)
{
    if (!frame)
    {
        return AV_PIX_FMT_NONE;
    }
    const auto format = static_cast<AVPixelFormat>(frame->format);
    const auto *description = av_pix_fmt_desc_get(format);
    if (description && (description->flags & AV_PIX_FMT_FLAG_HWACCEL) &&
        frame->hw_frames_ctx && frame->hw_frames_ctx->data)
    {
        return reinterpret_cast<const AVHWFramesContext *>(frame->hw_frames_ctx->data)->sw_format;
    }
    return format;
}

}
}
}
#endif
