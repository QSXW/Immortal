#pragma once

#include <ImmortalConfig.h>
#include "Vision/Common/Error.h"

#include <array>
#include <cstdint>

struct AVFrame;
struct AVBufferRef;
struct AVCodec;
struct AVCodecContext;
struct AVStream;

#if HAVE_FFMPEG
extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/pixfmt.h>
}

namespace Immortal
{
namespace Vision
{
namespace FFHardwareContext
{
enum class DecoderBackend
{
    Software,
    D3D12VA,
    Nvdec,
    Qsv,
    VideoToolbox,
};

enum class DecoderInterop
{
    Host,
    D3D12,
    CudaD3D12,
    QsvD3D11D3D12,
    VideoToolbox,
};

enum class DecoderStage
{
    Idle,
    Selecting,
    Configuring,
    InitializingInterop,
    Opening,
    AwaitingFrames,
    PreparingFrames,
    Ready,
    Failed,
};

struct DecoderCandidate
{
    const AVCodec *codec = nullptr;
    DecoderBackend backend = DecoderBackend::Software;
    DecoderInterop interop = DecoderInterop::Host;
    AVHWDeviceType deviceType = AV_HWDEVICE_TYPE_NONE;
    AVPixelFormat pixelFormat = AV_PIX_FMT_NONE;
};

struct InteropOperations;
#ifdef _WIN32
struct CudaD3D12InteropContext;
struct QsvD3D11InteropContext;
#endif

struct DecoderContext
{
    std::array<DecoderCandidate, 8> candidates{};
    uint32_t candidateCount = 0;
    uint32_t nextCandidate = 0;
    DecoderCandidate selected{};
    DecoderStage stage = DecoderStage::Idle;
    CodecError error = CodecError::Success;
    const AVStream *stream = nullptr;
    const InteropOperations *operations = nullptr;
    AVBufferRef *device = nullptr;
    AVHWDeviceType deviceType = AV_HWDEVICE_TYPE_NONE;
    AVPixelFormat pixelFormat = AV_PIX_FMT_NONE;
#ifdef _WIN32
    CudaD3D12InteropContext *cudaD3D12Interop = nullptr;
    QsvD3D11InteropContext *qsvD3D11Interop = nullptr;
#endif
};

CodecError OpenDecoder(
    DecoderContext *context,
    AVCodecContext **codec,
    int codecId,
    const AVStream *stream,
    bool softwareOnly);

CodecError OpenNextDecoder(DecoderContext *context, AVCodecContext **codec);

void CloseDecoder(DecoderContext *context, AVCodecContext **codec);

bool CanFallbackDecoder(const DecoderContext *context);

bool UsesDirectDeviceMemory(const DecoderContext *context);

CodecError MapDecoderFrame(
    DecoderContext *context,
    AVFrame *destination,
    const AVFrame *source,
    int flags = 0);

AVPixelFormat GetFrameSoftwareFormat(const AVFrame *frame);

#ifdef _WIN32
struct D3D12FrameInfo
{
    static constexpr uint32_t kMaxResources = 4;

    static constexpr uintptr_t kTextureFrameTag =
        static_cast<uintptr_t>(0x4947544652414D45ull);
    static constexpr uint32_t kTextureFrameTagIndex = 6;
    static constexpr uint32_t kTextureFramePlaneCountIndex = 7;

    void *texture = nullptr;
    void *fence = nullptr;
    uint64_t fenceValue = 0;
    uint32_t subresourceIndex = 0;
    uint32_t resourceCount = 0;
    void *resources[kMaxResources]{};

    uint32_t textureCount = 0;
    void *textures[kMaxResources]{};
    uint32_t textureFormats[kMaxResources]{};
    uint32_t textureWidths[kMaxResources]{};
    uint32_t textureHeights[kMaxResources]{};

    bool texturePlanes = false;
    void *lifetime = nullptr;
    void (*releaseLifetime)(void *) = nullptr;
};

void ReleaseD3D12FrameInfo(D3D12FrameInfo *info);

bool IsDirectD3D12Frame(const AVFrame *frame);

CodecError GetD3D12FrameInfo(
    const AVFrame *frame,
    D3D12FrameInfo *info);
#endif

}
}
}
#endif
