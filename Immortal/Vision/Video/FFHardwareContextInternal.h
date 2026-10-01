#pragma once

#include "FFHardwareContext.h"

#if HAVE_FFMPEG
#include "Render/Graphics.h"
#include "Shared/Log.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/buffer.h>
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <libavutil/pixdesc.h>
}

#ifdef _WIN32
#include "Graphics/D3D12/Device.h"
#include "Graphics/D3D12/Texture.h"
#include <windows.h>
#include <d3d11.h>
#include <d3d11_3.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>
extern "C" {
#include <libavutil/hwcontext_d3d12va.h>
#include <libavutil/hwcontext_d3d11va.h>
}
#endif

namespace Immortal
{
namespace Vision
{
namespace FFHardwareContext
{
struct InteropOperations
{
    const char *name;
    bool directDeviceMemory;
    CodecError (*initialize)(DecoderContext *, AVCodecContext *);
    CodecError (*prepare)(DecoderContext *, AVCodecContext *);
    CodecError (*map)(DecoderContext *, AVFrame *, const AVFrame *, int);
    void (*detach)(DecoderContext *);
    void (*destroy)(DecoderContext *);
};

inline CodecError FromFFmpegError(int result)
{
    return result >= 0 ? CodecError::Success :
        result == AVERROR(ENOMEM) ? CodecError::OutOfMemory :
        result == AVERROR(ENOSYS) ? CodecError::NotImplement :
        CodecError::ExternalFailed;
}

#ifdef _WIN32
bool IsNvidiaAdapter();
bool IsIntelAdapter();
const InteropOperations &GetD3D12InteropOperations();
const InteropOperations &GetCudaInteropOperations();
const InteropOperations &GetQsvInteropOperations();

struct MappedD3D12Frame
{
    AVD3D12VAFrame frame{};
    uint32_t magic = 0;
    AVFrame *source = nullptr;
    uint32_t resourceCount = 0;
    ID3D12Resource *resources[D3D12FrameInfo::kMaxResources]{};
    uint32_t resourceWidths[D3D12FrameInfo::kMaxResources]{};
    uint32_t resourceHeights[D3D12FrameInfo::kMaxResources]{};
    bool texturePlanes = false;
};

static constexpr uint32_t kMappedD3D12FrameMagic = 0x4D445346;

void FreeMappedD3D12Frame(void *, uint8_t *data);
CodecError PublishD3D12Frame(
    AVFrame *destination,
    const AVFrame *source,
    MappedD3D12Frame *mapped,
    AVBufferRef *frames);
#endif

}
}
}
#endif
