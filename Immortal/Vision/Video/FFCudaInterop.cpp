#include "FFHardwareContextInternal.h"
#if HAVE_FFMPEG && defined(_WIN32)
#if __has_include(<ffnvcodec/dynlink_cuda.h>)
extern "C" {
#include <ffnvcodec/dynlink_cuda.h>
#include <ffnvcodec/dynlink_cuviddec.h>
#include <libavutil/hwcontext_cuda.h>
#include <libavutil/opt.h>
}
#ifndef CUDA_EXTERNAL_MEMORY_DEDICATED
#define CUDA_EXTERNAL_MEMORY_DEDICATED 0x1u
#endif
#define IMMORTAL_HAS_CUDA_D3D12_INTEROP 1
#else
#define IMMORTAL_HAS_CUDA_D3D12_INTEROP 0
#endif
namespace Immortal
{
namespace Vision
{
namespace FFHardwareContext
{
#if IMMORTAL_HAS_CUDA_D3D12_INTEROP
static constexpr CUresult kCudaErrorOutOfMemory = static_cast<CUresult>(2);

struct CudaD3D12InteropApi
{
    HMODULE module = nullptr;

    tcuInit *cuInit = nullptr;
    tcuDeviceGetCount *cuDeviceGetCount = nullptr;
    tcuDeviceGet *cuDeviceGet = nullptr;
    tcuDeviceGetLuid *cuDeviceGetLuid = nullptr;
    tcuCtxPushCurrent_v2 *cuCtxPushCurrent = nullptr;
    tcuCtxPopCurrent_v2 *cuCtxPopCurrent = nullptr;

    tcuGetErrorName *cuGetErrorName = nullptr;
    tcuGetErrorString *cuGetErrorString = nullptr;
    tcuImportExternalMemory *cuImportExternalMemory = nullptr;
    tcuExternalMemoryGetMappedMipmappedArray
        *cuExternalMemoryGetMappedMipmappedArray = nullptr;
    tcuMipmappedArrayGetLevel *cuMipmappedArrayGetLevel = nullptr;
    tcuMipmappedArrayDestroy *cuMipmappedArrayDestroy = nullptr;
    tcuDestroyExternalMemory *cuDestroyExternalMemory = nullptr;
    tcuMemcpy2DAsync_v2 *cuMemcpy2DAsync = nullptr;
    tcuImportExternalSemaphore *cuImportExternalSemaphore = nullptr;
    tcuSignalExternalSemaphoresAsync *cuSignalExternalSemaphoresAsync = nullptr;
    tcuDestroyExternalSemaphore *cuDestroyExternalSemaphore = nullptr;

    template<typename T>
    bool Load(T &function, const char *name)
    {
        function = reinterpret_cast<T>(GetProcAddress(module, name));
        return function != nullptr;
    }

    bool Open()
    {
        module = LoadLibraryW(L"nvcuda.dll");
        if (!module)
        {
            return false;
        }

        const bool required = Load(cuInit, "cuInit") &&
            Load(cuDeviceGetCount, "cuDeviceGetCount") &&
            Load(cuDeviceGet, "cuDeviceGet") &&
            Load(cuDeviceGetLuid, "cuDeviceGetLuid") &&

            (Load(cuCtxPushCurrent, "cuCtxPushCurrent_v2") ||
                Load(cuCtxPushCurrent, "cuCtxPushCurrent")) &&
            (Load(cuCtxPopCurrent, "cuCtxPopCurrent_v2") ||
                Load(cuCtxPopCurrent, "cuCtxPopCurrent")) &&
            Load(cuImportExternalMemory, "cuImportExternalMemory") &&
            Load(cuExternalMemoryGetMappedMipmappedArray,
                "cuExternalMemoryGetMappedMipmappedArray") &&
            Load(cuMipmappedArrayGetLevel, "cuMipmappedArrayGetLevel") &&
            Load(cuMipmappedArrayDestroy, "cuMipmappedArrayDestroy") &&
            Load(cuDestroyExternalMemory, "cuDestroyExternalMemory") &&
            Load(cuMemcpy2DAsync, "cuMemcpy2DAsync_v2") &&
            Load(cuImportExternalSemaphore, "cuImportExternalSemaphore") &&
            Load(cuSignalExternalSemaphoresAsync,
                "cuSignalExternalSemaphoresAsync") &&
            Load(cuDestroyExternalSemaphore, "cuDestroyExternalSemaphore");

        if (required)
        {
            Load(cuGetErrorName, "cuGetErrorName");
            Load(cuGetErrorString, "cuGetErrorString");
        }
        return required;
    }

    void Close()
    {
        if (module)
        {
            FreeLibrary(module);
            module = nullptr;
        }
    }
};

static std::string DescribeCudaResult(
    const CudaD3D12InteropApi &api,
    CUresult result)
{
    const char *name = nullptr;
    const char *description = nullptr;
    if (api.cuGetErrorName &&
        api.cuGetErrorName(result, &name) == CUDA_SUCCESS && name)
    {
        if (api.cuGetErrorString &&
            api.cuGetErrorString(result, &description) == CUDA_SUCCESS &&
            description)
        {
            return std::string{name} + " (" + description + ")";
        }
        return std::string{name};
    }
    return std::to_string(static_cast<int>(result));
}

static constexpr CUarray_format kCudaFormatNv12 = CU_AD_FORMAT_NV12;
static constexpr CUarray_format kCudaFormatP016 = CU_AD_FORMAT_P016;
static constexpr unsigned int kCudaArraySurfaceLdSt = CUDA_ARRAY3D_SURFACE_LDST;
static constexpr unsigned int kCudaArrayVideoEncodeDecode =
    CUDA_ARRAY3D_VIDEO_ENCODE_DECODE;

struct CudaD3D12InteropFormat
{
    DXGI_FORMAT dxgiFormat = DXGI_FORMAT_UNKNOWN;
    CUarray_format cudaFormat = static_cast<CUarray_format>(0x01);
    unsigned int cudaChannels = 3;
    unsigned int cudaArrayFlags =
        kCudaArraySurfaceLdSt | kCudaArrayVideoEncodeDecode;
};

struct CudaD3D12InteropSurface
{
    D3D::ComPtr<ID3D12Resource> resource;
    CUexternalMemory externalMemory = nullptr;
    CUmipmappedArray mipmappedArray = nullptr;
    CUarray array = nullptr;
};

struct CudaD3D12InteropSurfaceRef
{
    size_t index = 0;
    uint64_t generation = 0;
};

struct CudaD3D12TextureFrame
{
    static constexpr uint32_t kMaxResources = D3D12FrameInfo::kMaxResources;

    CudaD3D12InteropSurface planes[kMaxResources]{};
    uint32_t planeCount = 0;
};

struct CudaD3D12InteropFramePool
{
    std::mutex mutex;
    std::vector<CUarray> arrays;
    std::vector<size_t> available;
};

static constexpr size_t kCudaD3D12CuarraySurfaceCount = 32;

struct CudaD3D12InteropArrayFrame
{
    AVCUDAArrayFrameDescriptor descriptor{};
    CudaD3D12InteropFramePool *pool = nullptr;
    size_t surfaceIndex = 0;
};

static void FreeCudaD3D12InteropArrayFrame(void *, uint8_t *data)
{
    auto *frame = reinterpret_cast<CudaD3D12InteropArrayFrame *>(data);
    if (!frame)
    {
        return;
    }

    if (frame->pool)
    {
        std::lock_guard<std::mutex> lock(frame->pool->mutex);
        frame->pool->available.push_back(frame->surfaceIndex);
    }

    delete frame;
}

static AVBufferRef *AllocateCudaD3D12InteropArrayFrame(
    void *opaque,
    size_t size)
{
    auto *pool = static_cast<CudaD3D12InteropFramePool *>(opaque);
    if (!pool || size < sizeof(AVCUDAArrayFrameDescriptor))
    {
        return nullptr;
    }

    size_t surfaceIndex = 0;
    CUarray array = nullptr;
    {
        std::lock_guard<std::mutex> lock(pool->mutex);
        if (pool->available.empty())
        {
            return nullptr;
        }

        surfaceIndex = pool->available.back();
        pool->available.pop_back();
        array = pool->arrays[surfaceIndex];
    }

    auto *frame = new (std::nothrow) CudaD3D12InteropArrayFrame{};
    if (!frame)
    {
        std::lock_guard<std::mutex> lock(pool->mutex);
        pool->available.push_back(surfaceIndex);
        return nullptr;
    }

    frame->descriptor.array = array;
    frame->descriptor.index = static_cast<intptr_t>(surfaceIndex);
    frame->pool = pool;
    frame->surfaceIndex = surfaceIndex;

    AVBufferRef *buffer = av_buffer_create(
        reinterpret_cast<uint8_t *>(frame),
        sizeof(*frame),
        FreeCudaD3D12InteropArrayFrame,
        nullptr,
        0);
    if (!buffer)
    {
        FreeCudaD3D12InteropArrayFrame(
            nullptr,
            reinterpret_cast<uint8_t *>(frame));
    }

    return buffer;
}

static void FreeCudaD3D12InteropFramePool(void *opaque)
{
    delete static_cast<CudaD3D12InteropFramePool *>(opaque);
}

static void FreeCudaD3D12InteropFrames(AVHWFramesContext *context)
{
    if (!context)
    {
        return;
    }

    av_buffer_pool_uninit(&context->pool);
}

struct CudaD3D12InteropContext
{
    CudaD3D12InteropApi api;
    CUcontext cudaContext = nullptr;
    CUdevice cudaDeviceId = 0;
    CUstream cudaStream = nullptr;

    AVBufferRef *cudaDeviceRef = nullptr;
    D3D::ComPtr<ID3D12Device> d3d12Device;
    D3D::ComPtr<ID3D12Fence> fence;
    CUexternalSemaphore semaphore = nullptr;
    uint64_t nextFenceValue = 0;
    AVPixelFormat swFormat = AV_PIX_FMT_NONE;
    int width = 0;
    int height = 0;
    AVBufferRef *frames = nullptr;
    std::vector<CudaD3D12InteropSurface> surfaces;
    std::unordered_map<uintptr_t, CudaD3D12InteropSurfaceRef> arrayToSurface;
    std::vector<CudaD3D12TextureFrame> textureSurfaces;
    std::unordered_map<uintptr_t, CudaD3D12InteropSurfaceRef> texturePointerToSurface;
    bool textureResourceBridge = false;
    uint64_t generation = 0;
    bool cleanupPending = false;
    mutable std::mutex mutex;
};

static std::mutex *GetDeferredCudaInteropMutex()
{
    static std::mutex mutex;
    return &mutex;
}

static std::vector<CudaD3D12InteropContext *> *GetDeferredCudaInteropStates()
{
    static std::vector<CudaD3D12InteropContext *> states;
    return &states;
}

static bool DestroyCudaD3D12InteropState(
    CudaD3D12InteropContext *interop);

static void DetachCudaD3D12InteropFrameRef(AVBufferRef **frames);
static void DetachCudaD3D12InteropFrames(
    CudaD3D12InteropContext *interop);

static void DeferCudaD3D12InteropState(
    CudaD3D12InteropContext *interop)
{
    if (!interop)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> stateLock(interop->mutex);
        interop->cleanupPending = true;
    }
    std::lock_guard<std::mutex> lock(*GetDeferredCudaInteropMutex());
    auto *states = GetDeferredCudaInteropStates();
    if (std::find(states->begin(), states->end(), interop) == states->end())
    {
        states->push_back(interop);
    }
}

static void ForgetDeferredCudaD3D12InteropState(
    CudaD3D12InteropContext *interop)
{
    if (!interop)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(*GetDeferredCudaInteropMutex());
    auto *states = GetDeferredCudaInteropStates();
    states->erase(
        std::remove(states->begin(), states->end(), interop),
        states->end());
}

static void RetryDeferredCudaD3D12InteropStates()
{
    std::vector<CudaD3D12InteropContext *> pending;
    {
        std::lock_guard<std::mutex> lock(*GetDeferredCudaInteropMutex());
        pending.swap(*GetDeferredCudaInteropStates());
    }
    for (auto *interop : pending)
    {
        if (!DestroyCudaD3D12InteropState(interop))
        {
            DeferCudaD3D12InteropState(interop);
        }
    }
}

static bool DescribeCudaD3D12Format(
    AVPixelFormat format,
    CudaD3D12InteropFormat &result)
{
    switch (format)
    {
    case AV_PIX_FMT_NV12:
        result.dxgiFormat = DXGI_FORMAT_NV12;
        result.cudaFormat = kCudaFormatNv12;
        return true;
    case AV_PIX_FMT_P010:
        result.dxgiFormat = DXGI_FORMAT_P010;
        result.cudaFormat = kCudaFormatP016;
        return true;
    case AV_PIX_FMT_P012:
    case AV_PIX_FMT_P016:
        result.dxgiFormat = DXGI_FORMAT_P016;
        result.cudaFormat = kCudaFormatP016;
        return true;
    case AV_PIX_FMT_NV16:

        return false;
    default:

        return false;
    }
}

static bool DescribeCudaD3D12TexturePlane(
    AVPixelFormat format,
    int width,
    int height,
    uint32_t plane,
    CudaD3D12InteropFormat &result,
    uint32_t &planeWidth,
    uint32_t &planeHeight,
    uint32_t &bytesPerSample)
{
    if (width <= 0 || height <= 0 || plane >= CudaD3D12TextureFrame::kMaxResources)
    {
        return false;
    }

    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(format);
    if (!descriptor || !(descriptor->flags & AV_PIX_FMT_FLAG_PLANAR) ||
        descriptor->flags & AV_PIX_FMT_FLAG_RGB ||
        descriptor->nb_components < 2)
    {
        return false;
    }

    const int depth = descriptor->comp[0].depth;
    if (depth != 8 && depth != 10 && depth != 12 && depth != 16)
    {
        return false;
    }

    const bool planar = descriptor->log2_chroma_w == 0 &&
        descriptor->log2_chroma_h == 0 &&
        descriptor->nb_components >= 3 &&
        descriptor->comp[1].plane != descriptor->comp[2].plane;
    const uint32_t planeCount = planar ? 3u : 2u;
    if (plane >= planeCount)
    {
        return false;
    }

    const int shiftX = plane == 0 ? 0 : descriptor->log2_chroma_w;
    const int shiftY = plane == 0 ? 0 : descriptor->log2_chroma_h;
    planeWidth = static_cast<uint32_t>(
        (width + ((1 << shiftX) - 1)) >> shiftX);
    planeHeight = static_cast<uint32_t>(
        (height + ((1 << shiftY) - 1)) >> shiftY);
    bytesPerSample = depth > 8 ? 2u : 1u;

    result = {};
    result.cudaChannels = planar ? 1u : (plane == 0 ? 1u : 2u);
    result.cudaFormat = bytesPerSample == 2
        ? CU_AD_FORMAT_UNSIGNED_INT16
        : CU_AD_FORMAT_UNSIGNED_INT8;
    result.cudaArrayFlags = kCudaArraySurfaceLdSt;
    if (bytesPerSample == 2)
    {
        result.dxgiFormat = result.cudaChannels == 1
            ? DXGI_FORMAT_R16_UNORM
            : DXGI_FORMAT_R16G16_UNORM;
    }
    else
    {
        result.dxgiFormat = result.cudaChannels == 1
            ? DXGI_FORMAT_R8_UNORM
            : DXGI_FORMAT_R8G8_UNORM;
    }

    if (planar)
    {
        for (int component = 0; component < descriptor->nb_components; ++component)
        {
            if (descriptor->comp[component].plane == static_cast<int>(plane) &&
                descriptor->comp[component].step != static_cast<int>(bytesPerSample))
            {
                return false;
            }
        }
        return true;
    }

    return descriptor->nb_components >= 3 &&
        descriptor->comp[1].plane == 1 && descriptor->comp[2].plane == 1 &&
        descriptor->comp[1].step == static_cast<int>(bytesPerSample * 2);
}

static AVPixelFormat GetNvdecCuarraySoftwareFormat(
    const AVCodecContext *context,
    bool cudaArrayLayout)
{
    if (!context)
    {
        return AV_PIX_FMT_NONE;
    }

    const AVPixelFormat requestedFormat = context->sw_pix_fmt != AV_PIX_FMT_NONE
        ? context->sw_pix_fmt
        : context->pix_fmt;
    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(
        requestedFormat);
    if (!descriptor || descriptor->flags & AV_PIX_FMT_FLAG_RGB)
    {
        return AV_PIX_FMT_NONE;
    }

    const int depth = descriptor->comp[0].depth;
    const bool is444 = descriptor->log2_chroma_w == 0 &&
        descriptor->log2_chroma_h == 0;
    const bool is422 = descriptor->log2_chroma_w == 1 &&
        descriptor->log2_chroma_h == 0;
    if (is444)
    {
        switch (depth)
        {
        case 8: return cudaArrayLayout ? AV_PIX_FMT_NV24 : AV_PIX_FMT_YUV444P;
        case 10: return cudaArrayLayout ? AV_PIX_FMT_P410 : AV_PIX_FMT_YUV444P10MSB;
        case 12: return cudaArrayLayout ? AV_PIX_FMT_P412 : AV_PIX_FMT_YUV444P12MSB;
        case 16: return cudaArrayLayout ? AV_PIX_FMT_P416 : AV_PIX_FMT_YUV444P16;
        default: return AV_PIX_FMT_NONE;
        }
    }

    if (is422)
    {
        switch (depth)
        {
        case 8: return AV_PIX_FMT_NV16;
        case 10: return AV_PIX_FMT_P210;
        case 12: return AV_PIX_FMT_P212;
        case 16: return AV_PIX_FMT_P216;
        default: return AV_PIX_FMT_NONE;
        }
    }

    switch (depth)
    {
    case 8: return AV_PIX_FMT_NV12;
    case 10: return AV_PIX_FMT_P010;
    case 12: return AV_PIX_FMT_P012;
    default: return AV_PIX_FMT_NONE;
    }
}

static int FindCudaDeviceForAdapter(
    CudaD3D12InteropApi &api,
    IDXGIAdapter1 *adapter)
{
    if (!adapter || api.cuInit(0) != CUDA_SUCCESS)
    {
        return -1;
    }

    DXGI_ADAPTER_DESC adapterDesc{};
    if (FAILED(adapter->GetDesc(&adapterDesc)))
    {
        return -1;
    }

    int count = 0;
    if (api.cuDeviceGetCount(&count) != CUDA_SUCCESS)
    {
        return -1;
    }

    for (int i = 0; i < count; ++i)
    {
        CUdevice cudaDevice = 0;
        char luid[sizeof(LUID)] = {};
        unsigned int nodeMask = 0;
        if (api.cuDeviceGet(&cudaDevice, i) == CUDA_SUCCESS &&
            api.cuDeviceGetLuid(luid, &nodeMask, cudaDevice) == CUDA_SUCCESS &&
            std::memcmp(luid, &adapterDesc.AdapterLuid, sizeof(LUID)) == 0)
        {
            return i;
        }
    }

    return -1;
}

static bool PushCudaD3D12Context(
    CudaD3D12InteropContext *interop,
    const char *operation)
{
    if (!interop || !interop->cudaContext ||
        !interop->api.cuCtxPushCurrent || !interop->api.cuCtxPopCurrent)
    {
        LOG::WARN(
            "Cannot {} CUDA/D3D12 interop objects: CUDA context API is unavailable.",
            operation ? operation : "release");
        return false;
    }

    const CUresult result = interop->api.cuCtxPushCurrent(interop->cudaContext);
    if (result != CUDA_SUCCESS)
    {
        LOG::WARN(
            "Cannot {} CUDA/D3D12 interop objects because cuCtxPushCurrent failed ({}); "
            "retaining the handles for a later cleanup attempt.",
            operation ? operation : "release",
            DescribeCudaResult(interop->api, result));
        return false;
    }
    return true;
}

static bool ReleaseCudaD3D12InteropSurfaces(
    CudaD3D12InteropContext *interop)
{
    if (!interop)
    {
        return true;
    }

    std::lock_guard<std::mutex> lock(interop->mutex);

    interop->arrayToSurface.clear();
    interop->texturePointerToSurface.clear();
    ++interop->generation;
    if (interop->surfaces.empty() &&
        interop->textureSurfaces.empty())
    {
        interop->textureResourceBridge = false;
        return true;
    }

    if (!PushCudaD3D12Context(interop, "release"))
    {
        interop->cleanupPending = true;

        return false;
    }

    bool complete = true;
    for (auto &surface : interop->surfaces)
    {
        if (surface.mipmappedArray)
        {
            const CUresult result = interop->api.cuMipmappedArrayDestroy
                ? interop->api.cuMipmappedArrayDestroy(surface.mipmappedArray)
                : CUDA_ERROR_UNKNOWN;
            if (result == CUDA_SUCCESS)
            {
                surface.mipmappedArray = nullptr;
                surface.array = nullptr;
            }
            else
            {
                complete = false;
                LOG::WARN(
                    "cuMipmappedArrayDestroy failed ({}); retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, result));
            }
        }
        if (surface.externalMemory)
        {
            const CUresult result = interop->api.cuDestroyExternalMemory
                ? interop->api.cuDestroyExternalMemory(surface.externalMemory)
                : CUDA_ERROR_UNKNOWN;
            if (result == CUDA_SUCCESS)
            {
                surface.externalMemory = nullptr;
            }
            else
            {
                complete = false;
                LOG::WARN(
                    "cuDestroyExternalMemory failed ({}); retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, result));
            }
        }
    }

    for (auto &frame : interop->textureSurfaces)
    {
        for (uint32_t plane = 0;
            plane < frame.planeCount &&
                plane < CudaD3D12TextureFrame::kMaxResources;
            ++plane)
        {
            auto &surface = frame.planes[plane];
            if (surface.mipmappedArray)
            {
                const CUresult result = interop->api.cuMipmappedArrayDestroy
                    ? interop->api.cuMipmappedArrayDestroy(surface.mipmappedArray)
                    : CUDA_ERROR_UNKNOWN;
                if (result == CUDA_SUCCESS)
                {
                    surface.mipmappedArray = nullptr;
                    surface.array = nullptr;
                }
                else
                {
                    complete = false;
                    LOG::WARN(
                        "cuMipmappedArrayDestroy for the CUDA/D3D12 texture plane "
                        "failed ({}); retaining the CUDA handle.",
                        DescribeCudaResult(interop->api, result));
                }
            }
            if (surface.externalMemory)
            {
                const CUresult result = interop->api.cuDestroyExternalMemory
                    ? interop->api.cuDestroyExternalMemory(surface.externalMemory)
                    : CUDA_ERROR_UNKNOWN;
                if (result == CUDA_SUCCESS)
                {
                    surface.externalMemory = nullptr;
                }
                else
                {
                    complete = false;
                    LOG::WARN(
                        "cuDestroyExternalMemory for the CUDA/D3D12 texture plane "
                        "failed ({}); retaining the CUDA handle.",
                        DescribeCudaResult(interop->api, result));
                }
            }
        }
    }

    CUcontext previous = nullptr;
    const CUresult popResult = interop->api.cuCtxPopCurrent(&previous);
    if (popResult != CUDA_SUCCESS)
    {
        complete = false;
        LOG::WARN(
            "cuCtxPopCurrent failed while releasing CUDA/D3D12 surfaces ({}).",
            DescribeCudaResult(interop->api, popResult));
    }

    if (complete)
    {
        interop->surfaces.clear();
        interop->arrayToSurface.clear();
        interop->textureSurfaces.clear();
        interop->texturePointerToSurface.clear();
        interop->textureResourceBridge = false;
        interop->cleanupPending = false;
    }
    else
    {
        interop->cleanupPending = true;
    }
    return complete;
}

static bool DestroyCudaD3D12InteropState(
    CudaD3D12InteropContext *interop)
{
    if (!interop)
    {
        return true;
    }

    {
        std::lock_guard<std::mutex> lock(interop->mutex);

        interop->arrayToSurface.clear();
        interop->texturePointerToSurface.clear();
        ++interop->generation;
    }

    bool complete = true;
    {
        std::lock_guard<std::mutex> lock(interop->mutex);
        if (interop->semaphore)
        {
            if (!PushCudaD3D12Context(interop, "release"))
            {
                interop->cleanupPending = true;
                return false;
            }

            const CUresult result = interop->api.cuDestroyExternalSemaphore
                ? interop->api.cuDestroyExternalSemaphore(interop->semaphore)
                : CUDA_ERROR_UNKNOWN;
            if (result == CUDA_SUCCESS)
            {
                interop->semaphore = nullptr;
            }
            else
            {
                complete = false;
                interop->cleanupPending = true;
                LOG::WARN(
                    "cuDestroyExternalSemaphore failed ({}); retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, result));
            }

            CUcontext previous = nullptr;
            const CUresult popResult = interop->api.cuCtxPopCurrent(&previous);
            if (popResult != CUDA_SUCCESS)
            {
                complete = false;
                interop->cleanupPending = true;
                LOG::WARN(
                    "cuCtxPopCurrent failed while releasing the CUDA semaphore ({}).",
                    DescribeCudaResult(interop->api, popResult));
            }
        }
    }

    if (!ReleaseCudaD3D12InteropSurfaces(interop))
    {
        complete = false;
    }
    bool hasOutstandingHandles = false;
    {
        std::lock_guard<std::mutex> lock(interop->mutex);
        hasOutstandingHandles = interop->semaphore ||
            !interop->surfaces.empty() || !interop->textureSurfaces.empty();
    }
    if (!complete || hasOutstandingHandles)
    {
        std::lock_guard<std::mutex> lock(interop->mutex);
        interop->cleanupPending = true;
        return false;
    }

    DetachCudaD3D12InteropFrames(interop);
    av_buffer_unref(&interop->cudaDeviceRef);
    interop->fence.Reset();
    interop->d3d12Device.Reset();
    interop->api.Close();
    delete interop;
    return true;
}

static void DetachCudaD3D12InteropFrameRef(AVBufferRef **frames)
{
    if (!frames || !*frames)
    {
        return;
    }

    auto *context = reinterpret_cast<AVHWFramesContext *>((*frames)->data);
    if (context && context->format == AV_PIX_FMT_CUARRAY && context->hwctx)
    {
        auto *cudaFrames = reinterpret_cast<AVCUDAFramesContext *>(context->hwctx);

        av_freep(&cudaFrames->cuarray_surfaces);
        cudaFrames->cuarray_num_surfaces = 0;
    }

    av_buffer_unref(frames);
}

static int CreateCudaD3D12Surface(
    CudaD3D12InteropContext *interop,
    const CudaD3D12InteropFormat &format,
    int width,
    int height,
    CudaD3D12InteropSurface &surface)
{
    if (!interop || !interop->d3d12Device || width <= 0 || height <= 0)
    {
        return AVERROR(EINVAL);
    }

    D3D12_RESOURCE_DESC resourceDesc{};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Width = static_cast<UINT64>(width);
    resourceDesc.Height = static_cast<UINT>(height);
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.Format = format.dxgiFormat;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

    D3D12_HEAP_PROPERTIES heapProperties{
        D3D12_HEAP_TYPE_DEFAULT,
        D3D12_CPU_PAGE_PROPERTY_UNKNOWN,
        D3D12_MEMORY_POOL_UNKNOWN,
        0,
        0,
    };
    HRESULT result = interop->d3d12Device->CreateCommittedResource(
        &heapProperties,
        D3D12_HEAP_FLAG_SHARED,
        &resourceDesc,
        D3D12_RESOURCE_STATE_COMMON,
        nullptr,
        IID_PPV_ARGS(&surface.resource));
    if (FAILED(result))
    {
        LOG::WARN(
            "CreateCommittedResource for CUDA/D3D12 {}x{} ({}) failed (HRESULT {}).",
            width,
            height,
            static_cast<int>(format.dxgiFormat),
            static_cast<long>(result));
        return AVERROR_EXTERNAL;
    }

    HANDLE sharedHandle = nullptr;
    result = interop->d3d12Device->CreateSharedHandle(
        surface.resource.Get(),
        nullptr,
        GENERIC_ALL,
        nullptr,
        &sharedHandle);
    if (FAILED(result) || !sharedHandle)
    {
        if (sharedHandle)
        {
            CloseHandle(sharedHandle);
        }
        LOG::WARN(
            "CreateSharedHandle for CUDA/D3D12 resource failed (HRESULT {}).",
            static_cast<long>(result));
        return AVERROR_EXTERNAL;
    }

    const D3D12_RESOURCE_ALLOCATION_INFO allocationInfo =
        interop->d3d12Device->GetResourceAllocationInfo(0, 1, &resourceDesc);
    CUDA_EXTERNAL_MEMORY_HANDLE_DESC memoryDesc{};
    memoryDesc.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE;
    memoryDesc.handle.win32.handle = sharedHandle;
    memoryDesc.size = allocationInfo.SizeInBytes;
    memoryDesc.flags = CUDA_EXTERNAL_MEMORY_DEDICATED;

    CUresult cudaResult = interop->api.cuImportExternalMemory(
        &surface.externalMemory,
        &memoryDesc);
    CloseHandle(sharedHandle);
    if (cudaResult != CUDA_SUCCESS)
    {
        const std::string cudaError = DescribeCudaResult(
            interop->api,
            cudaResult);
        if (surface.externalMemory)
        {
            const CUresult destroyResult = interop->api.cuDestroyExternalMemory(
                surface.externalMemory);
            if (destroyResult == CUDA_SUCCESS)
            {
                surface.externalMemory = nullptr;
            }
            else
            {
                LOG::WARN(
                    "cuDestroyExternalMemory after import failure failed ({}); "
                    "retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, destroyResult));
            }
        }
        LOG::WARN(
            "cuImportExternalMemory for CUDA/D3D12 resource failed ({}).",
            cudaError);
        return AVERROR_EXTERNAL;
    }

    CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC arrayDesc{};
    arrayDesc.arrayDesc.Width = static_cast<size_t>(width);
    arrayDesc.arrayDesc.Height = static_cast<size_t>(height);
    arrayDesc.arrayDesc.Depth = 0;
    arrayDesc.arrayDesc.Format = format.cudaFormat;
    arrayDesc.arrayDesc.NumChannels = format.cudaChannels;
    arrayDesc.arrayDesc.Flags = format.cudaArrayFlags;
    arrayDesc.numLevels = 1;

    cudaResult = interop->api.cuExternalMemoryGetMappedMipmappedArray(
        &surface.mipmappedArray,
        surface.externalMemory,
        &arrayDesc);
    if (cudaResult != CUDA_SUCCESS)
    {
        const std::string cudaError = DescribeCudaResult(
            interop->api,
            cudaResult);
        if (surface.externalMemory)
        {
            const CUresult destroyResult = interop->api.cuDestroyExternalMemory(
                surface.externalMemory);
            if (destroyResult == CUDA_SUCCESS)
            {
                surface.externalMemory = nullptr;
            }
            else
            {
                LOG::WARN(
                    "cuDestroyExternalMemory after array import failure failed ({}); "
                    "retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, destroyResult));
            }
        }
        LOG::WARN(
            "cuExternalMemoryGetMappedMipmappedArray for CUDA/D3D12 resource failed ({}).",
            cudaError);
        return AVERROR_EXTERNAL;
    }

    cudaResult = interop->api.cuMipmappedArrayGetLevel(
        &surface.array,
        surface.mipmappedArray,
        0);
    if (cudaResult != CUDA_SUCCESS || !surface.array)
    {
        const std::string cudaError = DescribeCudaResult(
            interop->api,
            cudaResult);
        if (surface.mipmappedArray)
        {
            const CUresult destroyResult = interop->api.cuMipmappedArrayDestroy(
                surface.mipmappedArray);
            if (destroyResult == CUDA_SUCCESS)
            {
                surface.mipmappedArray = nullptr;
            }
            else
            {
                LOG::WARN(
                    "cuMipmappedArrayDestroy after level lookup failure failed ({}); "
                    "retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, destroyResult));
            }
        }
        if (surface.externalMemory)
        {
            const CUresult destroyResult = interop->api.cuDestroyExternalMemory(
                surface.externalMemory);
            if (destroyResult == CUDA_SUCCESS)
            {
                surface.externalMemory = nullptr;
            }
            else
            {
                LOG::WARN(
                    "cuDestroyExternalMemory after level lookup failure failed ({}); "
                    "retaining the CUDA handle.",
                    DescribeCudaResult(interop->api, destroyResult));
            }
        }
        surface.array = nullptr;
        LOG::WARN(
            "cuMipmappedArrayGetLevel for CUDA/D3D12 resource failed ({}).",
            cudaError);
        return AVERROR_EXTERNAL;
    }

    return 0;
}

static int SignalCudaD3D12FenceLocked(
    CudaD3D12InteropContext *interop,
    uint64_t &value)
{
    if (!interop || !interop->semaphore || !interop->cudaContext ||
        !interop->api.cuCtxPushCurrent || !interop->api.cuCtxPopCurrent ||
        !interop->api.cuSignalExternalSemaphoresAsync)
    {
        return AVERROR(EINVAL);
    }

    value = ++interop->nextFenceValue;
    if (interop->api.cuCtxPushCurrent(interop->cudaContext) != CUDA_SUCCESS)
    {
        return AVERROR_EXTERNAL;
    }

    CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS params{};
    params.params.fence.value = value;
    const CUresult result = interop->api.cuSignalExternalSemaphoresAsync(
        &interop->semaphore,
        &params,
        1,
        interop->cudaStream);
    CUcontext previous = nullptr;
    const CUresult popResult = interop->api.cuCtxPopCurrent(&previous);
    return result == CUDA_SUCCESS && popResult == CUDA_SUCCESS
        ? 0
        : AVERROR_EXTERNAL;
}

static int ResolveCudaD3D12Frame(
    CudaD3D12InteropContext *interop,
    const AVFrame *source,
    D3D::ComPtr<ID3D12Resource> &resource,
    D3D::ComPtr<ID3D12Fence> &fence,
    uint64_t *fenceValue)
{
    if (!interop || !source || !fenceValue ||
        source->format != AV_PIX_FMT_CUARRAY || !source->data[0])
    {
        return AVERROR(EINVAL);
    }

    std::lock_guard<std::mutex> lock(interop->mutex);
    const auto it = interop->arrayToSurface.find(
        reinterpret_cast<uintptr_t>(source->data[0]));
    if (it == interop->arrayToSurface.end() ||
        it->second.generation != interop->generation ||
        it->second.index >= interop->surfaces.size() ||
        !interop->fence)
    {
        return AVERROR(EINVAL);
    }

    if (source->hw_frames_ctx && interop->frames &&
        source->hw_frames_ctx->data != interop->frames->data)
    {
        return AVERROR(EAGAIN);
    }

    const auto &surface = interop->surfaces[it->second.index];
    if (!surface.resource)
    {
        return AVERROR(EINVAL);
    }

    uint64_t value = 0;
    if (SignalCudaD3D12FenceLocked(interop, value) < 0)
    {
        return AVERROR_EXTERNAL;
    }

    resource = surface.resource;
    fence = interop->fence;
    *fenceValue = value;
    return 0;
}

static void DestroyCudaD3D12SurfaceHandles(
    CudaD3D12InteropContext *interop,
    CudaD3D12InteropSurface &surface)
{
    if (!interop)
    {
        return;
    }
    if (surface.mipmappedArray)
    {
        if (!interop->api.cuMipmappedArrayDestroy ||
            interop->api.cuMipmappedArrayDestroy(surface.mipmappedArray) ==
                CUDA_SUCCESS)
        {
            surface.mipmappedArray = nullptr;
            surface.array = nullptr;
        }
    }
    if (surface.externalMemory)
    {
        if (!interop->api.cuDestroyExternalMemory ||
            interop->api.cuDestroyExternalMemory(surface.externalMemory) ==
                CUDA_SUCCESS)
        {
            surface.externalMemory = nullptr;
        }
    }
    surface.resource.Reset();
}

static bool DescribeCudaD3D12TexturePlane(
    AVPixelFormat format,
    int width,
    int height,
    uint32_t plane,
    CudaD3D12InteropFormat &result,
    uint32_t &planeWidth,
    uint32_t &planeHeight,
    uint32_t &bytesPerSample);

static int ResolveCudaD3D12TextureFrame(
    CudaD3D12InteropContext *interop,
    const AVFrame *source,
    D3D::ComPtr<ID3D12Resource> resources[D3D12FrameInfo::kMaxResources],
    uint32_t *resourceCount,
    uint32_t widths[D3D12FrameInfo::kMaxResources],
    uint32_t heights[D3D12FrameInfo::kMaxResources],
    uint64_t *fenceValue,
    D3D::ComPtr<ID3D12Fence> &fence)
{
    if (!interop || !source || source->format != AV_PIX_FMT_CUDA ||
        !source->data[0] || !resourceCount || !fenceValue ||
        !interop->textureResourceBridge)
    {
        return AVERROR(EINVAL);
    }

    std::lock_guard<std::mutex> lock(interop->mutex);
    if (source->hw_frames_ctx && interop->frames &&
        source->hw_frames_ctx->data != interop->frames->data)
    {
        return AVERROR(EAGAIN);
    }

    const uintptr_t sourcePointer = reinterpret_cast<uintptr_t>(source->data[0]);
    auto lookup = interop->texturePointerToSurface.find(sourcePointer);
    CudaD3D12TextureFrame *textureFrame = nullptr;
    size_t textureIndex = 0;
    if (lookup != interop->texturePointerToSurface.end() &&
        lookup->second.generation == interop->generation &&
        lookup->second.index < interop->textureSurfaces.size())
    {
        textureIndex = lookup->second.index;
        textureFrame = &interop->textureSurfaces[textureIndex];
    }

    const AVPixelFormat swFormat = interop->swFormat;
    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(swFormat);
    const uint32_t planeCount = descriptor && descriptor->nb_components >= 3 &&
        descriptor->comp[1].plane != descriptor->comp[2].plane ? 3u : 2u;
    const int width = source->width > 0 ? source->width : interop->width;
    const int height = source->height > 0 ? source->height : interop->height;
    if (width <= 0 || height <= 0)
    {
        return AVERROR(EINVAL);
    }

    CudaD3D12TextureFrame newFrame{};
    if (!textureFrame)
    {
        if (!interop->api.cuCtxPushCurrent || !interop->api.cuCtxPopCurrent ||
            interop->api.cuCtxPushCurrent(interop->cudaContext) != CUDA_SUCCESS)
        {
            return AVERROR_EXTERNAL;
        }

        bool created = true;
        for (uint32_t plane = 0; plane < planeCount; ++plane)
        {
            CudaD3D12InteropFormat planeFormat{};
            uint32_t planeWidth = 0;
            uint32_t planeHeight = 0;
            uint32_t bytesPerSample = 0;
            if (!DescribeCudaD3D12TexturePlane(
                    swFormat,
                    width,
                    height,
                    plane,
                    planeFormat,
                    planeWidth,
                    planeHeight,
                    bytesPerSample) ||
                !source->data[plane] || source->linesize[plane] <= 0)
            {
                created = false;
                break;
            }

            const size_t widthInBytes = static_cast<size_t>(planeWidth) *
                planeFormat.cudaChannels * bytesPerSample;
            if (static_cast<size_t>(source->linesize[plane]) < widthInBytes)
            {
                created = false;
                break;
            }

            CudaD3D12InteropSurface surface{};
            const int createResult = CreateCudaD3D12Surface(
                    interop,
                    planeFormat,
                    static_cast<int>(planeWidth),
                    static_cast<int>(planeHeight),
                    surface);
            if (createResult < 0)
            {
                if (surface.resource || surface.externalMemory ||
                    surface.mipmappedArray || surface.array)
                {
                    newFrame.planes[plane] = std::move(surface);
                    newFrame.planeCount = plane + 1;
                }
                created = false;
                break;
            }

            CUDA_MEMCPY2D copy{};
            copy.srcMemoryType = CU_MEMORYTYPE_DEVICE;
            copy.srcDevice = reinterpret_cast<CUdeviceptr>(
                source->data[plane]);
            copy.srcPitch = static_cast<size_t>(source->linesize[plane]);
            copy.dstMemoryType = CU_MEMORYTYPE_ARRAY;
            copy.dstArray = surface.array;
            copy.WidthInBytes = widthInBytes;
            copy.Height = planeHeight;
            const CUresult copyResult = interop->api.cuMemcpy2DAsync(
                &copy,
                interop->cudaStream);
            if (copyResult != CUDA_SUCCESS)
            {
                DestroyCudaD3D12SurfaceHandles(interop, surface);
                if (surface.resource || surface.externalMemory ||
                    surface.mipmappedArray || surface.array)
                {
                    newFrame.planes[plane] = std::move(surface);
                    newFrame.planeCount = plane + 1;
                }
                created = false;
                break;
            }

            newFrame.planes[plane] = std::move(surface);
            newFrame.planeCount = plane + 1;
        }

        CUcontext previous = nullptr;
        const CUresult popResult = interop->api.cuCtxPopCurrent(&previous);
        if (!created || popResult != CUDA_SUCCESS || newFrame.planeCount != planeCount)
        {
            if (popResult == CUDA_SUCCESS)
            {
                for (uint32_t plane = 0; plane < newFrame.planeCount; ++plane)
                {
                    DestroyCudaD3D12SurfaceHandles(
                        interop,
                        newFrame.planes[plane]);
                }
            }
            else if (newFrame.planeCount)
            {
                interop->textureSurfaces.emplace_back(std::move(newFrame));
            }
            return AVERROR_EXTERNAL;
        }

        textureIndex = interop->textureSurfaces.size();
        interop->textureSurfaces.emplace_back(std::move(newFrame));
        interop->texturePointerToSurface.emplace(
            sourcePointer,
            CudaD3D12InteropSurfaceRef{textureIndex, interop->generation});
        textureFrame = &interop->textureSurfaces[textureIndex];
    }
    else
    {
        if (!interop->api.cuCtxPushCurrent || !interop->api.cuCtxPopCurrent ||
            interop->api.cuCtxPushCurrent(interop->cudaContext) != CUDA_SUCCESS)
        {
            return AVERROR_EXTERNAL;
        }

        bool copied = true;
        for (uint32_t plane = 0; plane < textureFrame->planeCount; ++plane)
        {
            CudaD3D12InteropFormat planeFormat{};
            uint32_t planeWidth = 0;
            uint32_t planeHeight = 0;
            uint32_t bytesPerSample = 0;
            if (!DescribeCudaD3D12TexturePlane(
                    swFormat,
                    width,
                    height,
                    plane,
                    planeFormat,
                    planeWidth,
                    planeHeight,
                    bytesPerSample) ||
                !source->data[plane] || source->linesize[plane] <= 0)
            {
                copied = false;
                break;
            }
            const size_t widthInBytes = static_cast<size_t>(planeWidth) *
                planeFormat.cudaChannels * bytesPerSample;
            if (static_cast<size_t>(source->linesize[plane]) < widthInBytes)
            {
                copied = false;
                break;
            }

            CUDA_MEMCPY2D copy{};
            copy.srcMemoryType = CU_MEMORYTYPE_DEVICE;
            copy.srcDevice = reinterpret_cast<CUdeviceptr>(
                source->data[plane]);
            copy.srcPitch = static_cast<size_t>(source->linesize[plane]);
            copy.dstMemoryType = CU_MEMORYTYPE_ARRAY;
            copy.dstArray = textureFrame->planes[plane].array;
            copy.WidthInBytes = widthInBytes;
            copy.Height = planeHeight;
            if (interop->api.cuMemcpy2DAsync(
                    &copy,
                    interop->cudaStream) != CUDA_SUCCESS)
            {
                copied = false;
                break;
            }
        }

        CUcontext previous = nullptr;
        const CUresult popResult = interop->api.cuCtxPopCurrent(&previous);
        if (!copied || popResult != CUDA_SUCCESS)
        {
            return AVERROR_EXTERNAL;
        }
    }

    uint64_t value = 0;
    if (SignalCudaD3D12FenceLocked(interop, value) < 0)
    {
        return AVERROR_EXTERNAL;
    }

    *resourceCount = textureFrame->planeCount;
    for (uint32_t plane = 0; plane < textureFrame->planeCount; ++plane)
    {
        resources[plane] = textureFrame->planes[plane].resource;
        uint32_t bytesPerSample = 0;
        CudaD3D12InteropFormat planeFormat{};
        if (!DescribeCudaD3D12TexturePlane(
                swFormat,
                width,
                height,
                plane,
                planeFormat,
                widths[plane],
                heights[plane],
                bytesPerSample))
        {
            return AVERROR_EXTERNAL;
        }
    }
    fence = interop->fence;
    *fenceValue = value;
    return 0;
}
#endif

static void DetachCudaD3D12InteropFrames(CudaD3D12InteropContext *interop)
{
#if IMMORTAL_HAS_CUDA_D3D12_INTEROP
    if (interop)
    {
        AVBufferRef *frames = nullptr;
        {
            std::lock_guard<std::mutex> lock(interop->mutex);

            interop->arrayToSurface.clear();
            interop->texturePointerToSurface.clear();
            ++interop->generation;
            frames = std::exchange(interop->frames, nullptr);
        }
        DetachCudaD3D12InteropFrameRef(&frames);
    }
#else
    (void)interop;
#endif
}

static void DestroyCudaD3D12Interop(CudaD3D12InteropContext **interop)
{
    if (!interop || !*interop)
    {
        return;
    }

#if IMMORTAL_HAS_CUDA_D3D12_INTEROP
    ForgetDeferredCudaD3D12InteropState(*interop);
    DetachCudaD3D12InteropFrames(*interop);
    if (!DestroyCudaD3D12InteropState(*interop))
    {
        DeferCudaD3D12InteropState(*interop);
        return;
    }
#endif
    *interop = nullptr;
}

#if IMMORTAL_HAS_CUDA_D3D12_INTEROP
static CodecError ProbeNvdecSupport(CudaD3D12InteropContext *state, const AVCodecContext *codec)
{
    CUVIDDECODECAPS capabilities{};
    switch (codec->codec_id)
    {
    case AV_CODEC_ID_H264: capabilities.eCodecType = cudaVideoCodec_H264; break;
    case AV_CODEC_ID_HEVC: capabilities.eCodecType = cudaVideoCodec_HEVC; break;
    case AV_CODEC_ID_AV1: capabilities.eCodecType = cudaVideoCodec_AV1; break;
    case AV_CODEC_ID_MJPEG: capabilities.eCodecType = cudaVideoCodec_JPEG; break;
    case AV_CODEC_ID_MPEG1VIDEO: capabilities.eCodecType = cudaVideoCodec_MPEG1; break;
    case AV_CODEC_ID_MPEG2VIDEO: capabilities.eCodecType = cudaVideoCodec_MPEG2; break;
    case AV_CODEC_ID_VC1: capabilities.eCodecType = cudaVideoCodec_VC1; break;
    case AV_CODEC_ID_VP8: capabilities.eCodecType = cudaVideoCodec_VP8; break;
    case AV_CODEC_ID_VP9: capabilities.eCodecType = cudaVideoCodec_VP9; break;
    default: return CodecError::NotImplement;
    }
    const auto format = codec->sw_pix_fmt != AV_PIX_FMT_NONE ? codec->sw_pix_fmt : codec->pix_fmt;
    const AVPixFmtDescriptor *description = av_pix_fmt_desc_get(format);
    if (!description || (description->flags & AV_PIX_FMT_FLAG_HWACCEL))
    {
        return CodecError::Success;
    }
    if ((description->flags & AV_PIX_FMT_FLAG_RGB) || description->comp[0].depth < 8)
    {
        return CodecError::UnsupportFormat;
    }
    capabilities.nBitDepthMinus8 = description->comp[0].depth - 8;
    if (description->nb_components == 1)
    {
        capabilities.eChromaFormat = cudaVideoChromaFormat_Monochrome;
    }
    else if (description->log2_chroma_w == 1 && description->log2_chroma_h == 1)
    {
        capabilities.eChromaFormat = cudaVideoChromaFormat_420;
    }
    else if (description->log2_chroma_w == 1 && description->log2_chroma_h == 0)
    {
        capabilities.eChromaFormat = cudaVideoChromaFormat_422;
    }
    else if (description->log2_chroma_w == 0 && description->log2_chroma_h == 0)
    {
        capabilities.eChromaFormat = cudaVideoChromaFormat_444;
    }
    else
    {
        return CodecError::UnsupportFormat;
    }
    HMODULE module = LoadLibraryW(L"nvcuvid.dll");
    if (!module)
    {
        return CodecError::NotImplement;
    }
    auto *query = reinterpret_cast<tcuvidGetDecoderCaps *>(GetProcAddress(module, "cuvidGetDecoderCaps"));
    if (!query)
    {
        FreeLibrary(module);
        return CodecError::NotImplement;
    }
    CUresult result = state->api.cuCtxPushCurrent(state->cudaContext);
    if (result == CUDA_SUCCESS)
    {
        result = query(&capabilities);
        CUcontext previous = nullptr;
        const CUresult popResult = state->api.cuCtxPopCurrent(&previous);
        if (result == CUDA_SUCCESS)
        {
            result = popResult;
        }
    }
    FreeLibrary(module);
    if (result != CUDA_SUCCESS)
    {
        return result == kCudaErrorOutOfMemory ? CodecError::OutOfMemory : CodecError::ExternalFailed;
    }
    const uint32_t width = std::max(codec->coded_width, codec->width);
    const uint32_t height = std::max(codec->coded_height, codec->height);
    const uint64_t macroblocks = static_cast<uint64_t>((width + 15u) / 16u) * ((height + 15u) / 16u);
    if (!capabilities.bIsSupported ||
        (width && (width < capabilities.nMinWidth || width > capabilities.nMaxWidth)) ||
        (height && (height < capabilities.nMinHeight || height > capabilities.nMaxHeight)) ||
        (capabilities.nMaxMBCount && macroblocks > capabilities.nMaxMBCount))
    {
        LOG::DEBUG("NVDEC does not support {} / {} at {}x{} on the renderer adapter.",
            avcodec_get_name(codec->codec_id), description->name, width, height);
        return CodecError::UnsupportFormat;
    }
    return CodecError::Success;
}
#endif

static CodecError CreateCudaD3D12Interop(
    CudaD3D12InteropContext **interop,
    AVBufferRef **device,
    const AVCodecContext *codec)
{
    if (!interop || !device || !codec)
    {
        return CodecError::InvalidArguments;
    }

    DestroyCudaD3D12Interop(interop);
    if (*interop)
    {
        LOG::WARN(
            "Previous CUDA/D3D12 interop state is still pending cleanup; "
            "deferring creation of a replacement state.");
        return CodecError::ExternalFailed;
    }
#if IMMORTAL_HAS_CUDA_D3D12_INTEROP
    RetryDeferredCudaD3D12InteropStates();
#endif
    av_buffer_unref(device);

#if !IMMORTAL_HAS_CUDA_D3D12_INTEROP
    LOG::DEBUG(
        "FFmpeg nv-codec-headers are not available in this build; "
        "CUDA/D3D12 interop is disabled.");
    return CodecError::NotImplement;
#else
    auto *graphicsDevice = Graphics::GetDevice();
    auto *d3d12Device = graphicsDevice
        ? dynamic_cast<D3D12::Device *>(graphicsDevice)
        : nullptr;
    if (!d3d12Device || !d3d12Device->GetAdapter() || !IsNvidiaAdapter())
    {
        return CodecError::ExternalFailed;
    }

    auto *state = new (std::nothrow) CudaD3D12InteropContext{};
    if (!state)
    {
        return CodecError::OutOfMemory;
    }
    if (!state->api.Open())
    {
        state->api.Close();
        delete state;
        LOG::DEBUG(
            "nvcuda.dll does not expose the CUDA external-memory interop entry points.");
        return CodecError::ExternalFailed;
    }

    const int cudaDeviceIndex = FindCudaDeviceForAdapter(
        state->api,
        d3d12Device->GetAdapter());
    if (cudaDeviceIndex < 0)
    {
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        LOG::WARN(
            "The active D3D12 adapter has no matching CUDA device LUID; "
            "NVDEC interop is unavailable.");
        return CodecError::ExternalFailed;
    }

    if (!state->api.cuDeviceGet ||
        state->api.cuDeviceGet(&state->cudaDeviceId, cudaDeviceIndex) != CUDA_SUCCESS)
    {
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        LOG::WARN(
            "Failed to resolve the CUDA device handle for the active D3D12 adapter; "
            "NVDEC interop is unavailable.");
        return CodecError::ExternalFailed;
    }

    AVBufferRef *cudaDevice = nullptr;
    const std::string cudaDeviceName = std::to_string(cudaDeviceIndex);
    const int deviceResult = av_hwdevice_ctx_create(
            &cudaDevice,
            AV_HWDEVICE_TYPE_CUDA,
            cudaDeviceName.c_str(),
            nullptr,
            0);
    if (deviceResult < 0 || !cudaDevice)
    {
        av_buffer_unref(&cudaDevice);
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        LOG::WARN(
            "Failed to create the CUDA device selected by the D3D12 adapter LUID; "
            "NVDEC interop is unavailable.");
        return deviceResult < 0
            ? FromFFmpegError(deviceResult) : CodecError::ExternalFailed;
    }

    auto *deviceContext = reinterpret_cast<AVHWDeviceContext *>(cudaDevice->data);
    auto *cudaContext = deviceContext
        ? reinterpret_cast<AVCUDADeviceContext *>(deviceContext->hwctx)
        : nullptr;
    if (!cudaContext || !cudaContext->cuda_ctx)
    {
        av_buffer_unref(&cudaDevice);
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        return CodecError::ExternalFailed;
    }

    state->cudaContext = cudaContext->cuda_ctx;
    state->cudaStream = cudaContext->stream;

    state->cudaDeviceRef = av_buffer_ref(cudaDevice);
    if (!state->cudaDeviceRef)
    {
        av_buffer_unref(&cudaDevice);
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        return CodecError::OutOfMemory;
    }
    const CodecError capabilityResult = ProbeNvdecSupport(state, codec);
    if (capabilityResult != CodecError::Success)
    {
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        av_buffer_unref(&cudaDevice);
        return capabilityResult;
    }
    state->d3d12Device = static_cast<ID3D12Device *>(
        graphicsDevice->GetBackendHandle());
    if (!state->d3d12Device || state->d3d12Device->GetNodeCount() != 1)
    {
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        av_buffer_unref(&cudaDevice);
        LOG::WARN(
            "CUDA/D3D12 external memory requires a single-node D3D12 device; "
            "NVDEC interop is unavailable.");
        return CodecError::ExternalFailed;
    }

    const HRESULT fenceResult = state->d3d12Device->CreateFence(
            0,
            D3D12_FENCE_FLAG_SHARED,
            IID_PPV_ARGS(&state->fence));
    if (FAILED(fenceResult))
    {
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        av_buffer_unref(&cudaDevice);
        LOG::WARN(
            "Failed to create the shared D3D12 fence (HRESULT {}); "
            "NVDEC interop is unavailable.",
            static_cast<long>(fenceResult));
        return fenceResult == E_OUTOFMEMORY
            ? CodecError::OutOfMemory : CodecError::ExternalFailed;
    }

    HANDLE sharedFence = nullptr;
    const HRESULT sharedFenceResult = state->d3d12Device->CreateSharedHandle(
            state->fence.Get(),
            nullptr,
            GENERIC_ALL,
            nullptr,
            &sharedFence);
    if (FAILED(sharedFenceResult) || !sharedFence)
    {
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        av_buffer_unref(&cudaDevice);
        LOG::WARN(
            "Failed to export the D3D12 fence handle (HRESULT {}); "
            "NVDEC interop is unavailable.",
            static_cast<long>(sharedFenceResult));
        return sharedFenceResult == E_OUTOFMEMORY
            ? CodecError::OutOfMemory : CodecError::ExternalFailed;
    }

    CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC semaphoreDesc{};
    semaphoreDesc.type = CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE;
    semaphoreDesc.handle.win32.handle = sharedFence;

    CUresult semaphoreResult = state->api.cuCtxPushCurrent(state->cudaContext);
    if (semaphoreResult == CUDA_SUCCESS)
    {
        semaphoreResult = state->api.cuImportExternalSemaphore(
            &state->semaphore,
            &semaphoreDesc);
        CUcontext previous = nullptr;
        const CUresult popResult = state->api.cuCtxPopCurrent(&previous);
        if (semaphoreResult == CUDA_SUCCESS && popResult != CUDA_SUCCESS)
        {
            semaphoreResult = popResult;
        }
    }
    CloseHandle(sharedFence);
    if (semaphoreResult != CUDA_SUCCESS)
    {
        const std::string cudaError = DescribeCudaResult(
            state->api,
            semaphoreResult);
        if (!DestroyCudaD3D12InteropState(state))
        {
            DeferCudaD3D12InteropState(state);
        }
        av_buffer_unref(&cudaDevice);
        LOG::WARN(
            "CUDA could not import the D3D12 fence as an external semaphore "
            "({}); NVDEC interop is unavailable.",
            cudaError);
        return semaphoreResult == kCudaErrorOutOfMemory
            ? CodecError::OutOfMemory : CodecError::ExternalFailed;
    }

    *device = cudaDevice;
    *interop = state;
    LOG::DEBUG(
        "CUDA/D3D12 external-memory adapter initialized on CUDA device {}.",
        cudaDeviceIndex);
    return CodecError::Success;
#endif
}

static CodecError PrepareCudaD3D12InteropFrames(
    CudaD3D12InteropContext *state,
    AVBufferRef *device,
    AVCodecContext *context)
{
    if (!state || !device || !context)
    {
        return CodecError::InvalidArguments;
    }

#if !IMMORTAL_HAS_CUDA_D3D12_INTEROP
    return CodecError::NotImplement;
#else
    const AVPixelFormat swFormat = GetNvdecCuarraySoftwareFormat(context, true);
    CudaD3D12InteropFormat interopFormat{};
    if (swFormat == AV_PIX_FMT_NONE ||
        !DescribeCudaD3D12Format(swFormat, interopFormat))
    {
        LOG::DEBUG(
            "NVDEC software format {} has no native CUDA-array/D3D12 texture description; "
            "trying the lazy CUDA/D3D12 plane-texture path.",
            av_get_pix_fmt_name(swFormat)
                ? av_get_pix_fmt_name(swFormat)
                : "unknown");
        return CodecError::NotImplement;
    }

    int width = context->coded_width > 0
        ? context->coded_width
        : context->width;
    int height = context->coded_height > 0
        ? context->coded_height
        : context->height;
    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(swFormat);
    if (descriptor &&
        (descriptor->log2_chroma_w == 1 ||
         descriptor->log2_chroma_h == 1))
    {
        width = (width + 1) & ~1;
        height = (height + 1) & ~1;
    }
    if (width <= 0 || height <= 0)
    {
        return CodecError::InvalidArguments;
    }

    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->frames && !state->textureResourceBridge &&
            state->swFormat == swFormat && state->width == width &&
            state->height == height)
        {
            av_buffer_unref(&context->hw_frames_ctx);
            context->hw_frames_ctx = av_buffer_ref(state->frames);
            return context->hw_frames_ctx
                ? CodecError::Success
                : CodecError::OutOfMemory;
        }
    }

    bool hasPreviousGeneration = false;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        hasPreviousGeneration = state->frames || !state->surfaces.empty() ||
            !state->textureSurfaces.empty();
    }
    if (hasPreviousGeneration)
    {
        av_buffer_unref(&context->hw_frames_ctx);
        DetachCudaD3D12InteropFrames(state);
        if (!ReleaseCudaD3D12InteropSurfaces(state))
        {
            LOG::WARN(
                "Cannot switch CUDA/D3D12 frame generations while the previous "
                "surface imports are still pending cleanup.");
            return CodecError::ExternalFailed;
        }
    }

    const size_t surfaceCount = kCudaD3D12CuarraySurfaceCount;
    AVBufferRef *frames = av_hwframe_ctx_alloc(device);
    if (!frames)
    {
        return CodecError::OutOfMemory;
    }

    auto *framesContext = reinterpret_cast<AVHWFramesContext *>(frames->data);
    auto *cudaFrames = framesContext
        ? reinterpret_cast<AVCUDAFramesContext *>(framesContext->hwctx)
        : nullptr;
    if (!framesContext || !cudaFrames)
    {
        av_buffer_unref(&frames);
        return CodecError::ExternalFailed;
    }

    framesContext->format = AV_PIX_FMT_CUARRAY;
    framesContext->sw_format = swFormat;
    framesContext->width = width;
    framesContext->height = height;
    framesContext->initial_pool_size = static_cast<int>(surfaceCount);
    framesContext->free = FreeCudaD3D12InteropFrames;
    cudaFrames->cuarray_desc = {};
    cudaFrames->cuarray_desc.Width = static_cast<size_t>(width);
    cudaFrames->cuarray_desc.Height = static_cast<size_t>(height);
    cudaFrames->cuarray_desc.Depth = 0;
    cudaFrames->cuarray_desc.Format = interopFormat.cudaFormat;
    cudaFrames->cuarray_desc.NumChannels = 3;
    cudaFrames->cuarray_desc.Flags =
        kCudaArraySurfaceLdSt | kCudaArrayVideoEncodeDecode;

    cudaFrames->cuarray_num_surfaces = 0;
    cudaFrames->cuarray_surfaces = nullptr;

    int result = 0;
    if (state->api.cuCtxPushCurrent(state->cudaContext) != CUDA_SUCCESS)
    {
        av_buffer_unref(&frames);
        return CodecError::ExternalFailed;
    }

    std::vector<CudaD3D12InteropSurface> surfaces;
    surfaces.reserve(surfaceCount);
    result = 0;
    for (size_t i = 0; i < surfaceCount; ++i)
    {
        CudaD3D12InteropSurface surface{};
        result = CreateCudaD3D12Surface(
            state,
            interopFormat,
            width,
            height,
            surface);
        if (result < 0)
        {
            if (surface.array || surface.mipmappedArray ||
                surface.externalMemory)
            {
                surfaces.emplace_back(std::move(surface));
            }
            break;
        }
        surfaces.emplace_back(std::move(surface));
    }

    CUcontext previous = nullptr;
    const CUresult popResult = state->api.cuCtxPopCurrent(&previous);
    if (popResult != CUDA_SUCCESS && result >= 0)
    {
        result = AVERROR_EXTERNAL;
    }
    if (result < 0 || surfaces.size() != surfaceCount)
    {
        av_buffer_unref(&frames);

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->surfaces = std::move(surfaces);
        }
        LOG::WARN(
            "CUDA could not import the D3D12 {}x{} {} surfaces (error {}); "
            "NVDEC interop is unavailable.",
            width,
            height,
            av_get_pix_fmt_name(swFormat)
                ? av_get_pix_fmt_name(swFormat)
                : "unknown",
            result);
        return result < 0 ? FromFFmpegError(result) : CodecError::ExternalFailed;
    }

    auto *framePool = new (std::nothrow) CudaD3D12InteropFramePool{};
    if (!framePool)
    {
        av_buffer_unref(&frames);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->surfaces = std::move(surfaces);
        }
        return CodecError::OutOfMemory;
    }

    framePool->arrays.reserve(surfaceCount);
    framePool->available.reserve(surfaceCount);
    for (size_t i = 0; i < surfaceCount; ++i)
    {
        framePool->arrays.push_back(surfaces[i].array);
        framePool->available.push_back(i);
    }
    framesContext->pool = av_buffer_pool_init2(
        sizeof(AVCUDAArrayFrameDescriptor),
        framePool,
        AllocateCudaD3D12InteropArrayFrame,
        FreeCudaD3D12InteropFramePool);
    if (!framesContext->pool)
    {
        delete framePool;
        av_buffer_unref(&frames);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->surfaces = std::move(surfaces);
        }
        return CodecError::OutOfMemory;
    }

    result = av_hwframe_ctx_init(frames);
    if (result < 0)
    {
        av_buffer_unref(&frames);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->surfaces = std::move(surfaces);
        }
        LOG::WARN(
            "Failed to initialize the external CUDA CUARRAY frame pool ({}).",
            result);
        return result == AVERROR(ENOMEM)
            ? CodecError::OutOfMemory
            : CodecError::ExternalFailed;
    }

    CUarray *surfacePointers = static_cast<CUarray *>(
        av_malloc_array(surfaceCount, sizeof(*surfacePointers)));
    if (!surfacePointers)
    {
        DetachCudaD3D12InteropFrameRef(&frames);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->surfaces = std::move(surfaces);
        }
        return CodecError::OutOfMemory;
    }

    AVBufferRef *newFramesRef = nullptr;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->surfaces = std::move(surfaces);
        state->arrayToSurface.clear();
        ++state->generation;
        for (size_t i = 0; i < state->surfaces.size(); ++i)
        {
            surfacePointers[i] = state->surfaces[i].array;
            state->arrayToSurface.emplace(
                reinterpret_cast<uintptr_t>(state->surfaces[i].array),
                CudaD3D12InteropSurfaceRef{i, state->generation});
        }

        cudaFrames->cuarray_surfaces = surfacePointers;
        cudaFrames->cuarray_num_surfaces = static_cast<int>(surfaceCount);
        state->swFormat = swFormat;
        state->width = width;
        state->height = height;
        state->textureResourceBridge = false;
        state->frames = frames;
        newFramesRef = av_buffer_ref(state->frames);
    }

    av_buffer_unref(&context->hw_frames_ctx);
    context->hw_frames_ctx = newFramesRef;
    if (!newFramesRef)
    {
        return CodecError::OutOfMemory;
    }

    LOG::DEBUG(
        "Attached {} CUDA CUARRAY surfaces backed by D3D12 resources "
        "({}x{}, {}).",
        surfaceCount,
        width,
        height,
        av_get_pix_fmt_name(swFormat)
            ? av_get_pix_fmt_name(swFormat)
            : "unknown");
    return CodecError::Success;
#endif
}

static CodecError PrepareCudaD3D12TextureFrames(
    CudaD3D12InteropContext *state,
    AVBufferRef *device,
    AVCodecContext *context)
{
    if (!state || !device || !context)
    {
        return CodecError::InvalidArguments;
    }

#if !IMMORTAL_HAS_CUDA_D3D12_INTEROP
    return CodecError::NotImplement;
#else
    const AVPixelFormat swFormat = GetNvdecCuarraySoftwareFormat(context, false);
    const AVPixFmtDescriptor *descriptor = av_pix_fmt_desc_get(swFormat);
    if (!descriptor || swFormat == AV_PIX_FMT_NONE ||
        (descriptor->flags & AV_PIX_FMT_FLAG_RGB) ||
        descriptor->nb_components < 2)
    {
        return CodecError::NotImplement;
    }

    const bool planar = descriptor->log2_chroma_w == 0 &&
        descriptor->log2_chroma_h == 0 &&
        descriptor->nb_components >= 3 &&
        descriptor->comp[1].plane != descriptor->comp[2].plane;
    const uint32_t planeCount = planar ? 3u : 2u;
    CudaD3D12InteropFormat planeFormats[CudaD3D12TextureFrame::kMaxResources]{};
    uint32_t planeWidths[CudaD3D12TextureFrame::kMaxResources]{};
    uint32_t planeHeights[CudaD3D12TextureFrame::kMaxResources]{};
    uint32_t planeBytes[CudaD3D12TextureFrame::kMaxResources]{};
    const int width = context->coded_width > 0
        ? context->coded_width
        : context->width;
    const int height = context->coded_height > 0
        ? context->coded_height
        : context->height;
    int alignedWidth = width;
    int alignedHeight = height;
    if (descriptor->log2_chroma_w == 1)
    {
        alignedWidth = (alignedWidth + 1) & ~1;
    }
    if (descriptor->log2_chroma_h == 1)
    {
        alignedHeight = (alignedHeight + 1) & ~1;
    }
    bool validDescription = alignedWidth > 0 && alignedHeight > 0;
    for (uint32_t plane = 0; validDescription && plane < planeCount; ++plane)
    {
        validDescription = DescribeCudaD3D12TexturePlane(
            swFormat,
            alignedWidth,
            alignedHeight,
            plane,
            planeFormats[plane],
            planeWidths[plane],
            planeHeights[plane],
            planeBytes[plane]) &&
            planeFormats[plane].dxgiFormat != DXGI_FORMAT_UNKNOWN &&
            planeWidths[plane] != 0 && planeHeights[plane] != 0;
    }
    if (!validDescription ||
        planeWidths[0] != static_cast<uint32_t>(alignedWidth) ||
        planeHeights[0] != static_cast<uint32_t>(alignedHeight))
    {
        return CodecError::NotImplement;
    }

    context->sw_pix_fmt = swFormat;

    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->frames && state->swFormat == swFormat &&
            state->width == alignedWidth && state->height == alignedHeight &&
            state->textureResourceBridge)
        {
            av_buffer_unref(&context->hw_frames_ctx);
            context->hw_frames_ctx = av_buffer_ref(state->frames);
            return context->hw_frames_ctx
                ? CodecError::Success
                : CodecError::OutOfMemory;
        }
    }

    bool hasPreviousGeneration = false;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        hasPreviousGeneration = state->frames || !state->surfaces.empty() ||
            !state->textureSurfaces.empty();
    }
    if (hasPreviousGeneration)
    {
        av_buffer_unref(&context->hw_frames_ctx);
        DetachCudaD3D12InteropFrames(state);
        if (!ReleaseCudaD3D12InteropSurfaces(state))
        {
            LOG::WARN(
                "Cannot switch CUDA/D3D12 texture-frame generations while the "
                "previous surface imports are still pending cleanup.");
            return CodecError::ExternalFailed;
        }
    }

    AVBufferRef *parameters = nullptr;
    int initialPoolSize = static_cast<int>(kCudaD3D12CuarraySurfaceCount);
    bool hasDecoderPoolSize = false;
    const int parametersResult = avcodec_get_hw_frames_parameters(
        context,
        device,
        AV_PIX_FMT_CUDA,
        &parameters);
    if (parametersResult >= 0 && parameters)
    {
        const auto *parametersContext = reinterpret_cast<const AVHWFramesContext *>(
            parameters->data);
        if (parametersContext && parametersContext->initial_pool_size > 0)
        {
            initialPoolSize = parametersContext->initial_pool_size;
            hasDecoderPoolSize = true;
        }
    }
    av_buffer_unref(&parameters);
    if (parametersResult == AVERROR(ENOMEM))
    {
        return CodecError::OutOfMemory;
    }
    initialPoolSize = std::max(initialPoolSize, 1);

    if (hasDecoderPoolSize)
    {
        initialPoolSize += 3;
    }

    AVBufferRef *frames = av_hwframe_ctx_alloc(device);
    if (!frames)
    {
        return CodecError::OutOfMemory;
    }
    auto *framesContext = reinterpret_cast<AVHWFramesContext *>(frames->data);
    if (!framesContext)
    {
        av_buffer_unref(&frames);
        return CodecError::ExternalFailed;
    }
    framesContext->format = AV_PIX_FMT_CUDA;
    framesContext->sw_format = swFormat;
    framesContext->width = alignedWidth;
    framesContext->height = alignedHeight;
    framesContext->initial_pool_size = initialPoolSize;

    const int result = av_hwframe_ctx_init(frames);
    if (result < 0)
    {
        av_buffer_unref(&frames);
        LOG::WARN(
            "Failed to initialize the CUDA frame context for the shared "
            "texture bridge ({}).",
            result);
        return result == AVERROR(ENOMEM)
            ? CodecError::OutOfMemory
            : CodecError::ExternalFailed;
    }

    AVBufferRef *newFramesRef = nullptr;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->swFormat = swFormat;
        state->width = alignedWidth;
        state->height = alignedHeight;
        state->frames = frames;
        state->textureResourceBridge = true;
        ++state->generation;
        newFramesRef = av_buffer_ref(state->frames);
    }

    av_buffer_unref(&context->hw_frames_ctx);
    context->hw_frames_ctx = newFramesRef;
    if (!newFramesRef)
    {
        return CodecError::OutOfMemory;
    }

    LOG::DEBUG(
        "Attached lazy CUDA/D3D12 Texture2D bridge for {}x{} {} "
        "({} planes, one CUDA copy per decoded frame).",
        alignedWidth,
        alignedHeight,
        av_get_pix_fmt_name(swFormat) ? av_get_pix_fmt_name(swFormat) : "unknown",
        planeCount);
    return CodecError::Success;
#endif
}

static CodecError MapToD3D12Frame(
    AVFrame *destination,
    const AVFrame *source,
    CudaD3D12InteropContext *interop,
    int flags)
{
    (void)flags;
    if (!destination || !source)
    {
        return CodecError::InvalidArguments;
    }

    av_frame_unref(destination);

    if (source->format == AV_PIX_FMT_D3D12 && source->data[0])
    {
        const int result = av_frame_ref(destination, source);
        return result >= 0
            ? CodecError::Success
            : result == AVERROR(ENOMEM)
                ? CodecError::OutOfMemory
                : CodecError::ExternalFailed;
    }

#if !IMMORTAL_HAS_CUDA_D3D12_INTEROP
    (void)interop;
    return CodecError::NotImplement;
#else
    if ((source->format != AV_PIX_FMT_CUARRAY &&
         source->format != AV_PIX_FMT_CUDA) ||
        !source->data[0] || !interop)
    {
        return CodecError::NotImplement;
    }

    D3D::ComPtr<ID3D12Resource> resource;
    D3D::ComPtr<ID3D12Resource> planeResources[D3D12FrameInfo::kMaxResources]{};
    D3D::ComPtr<ID3D12Fence> fence;
    uint64_t fenceValue = 0;
    uint32_t planeResourceCount = 0;
    uint32_t planeWidths[D3D12FrameInfo::kMaxResources]{};
    uint32_t planeHeights[D3D12FrameInfo::kMaxResources]{};
    bool texturePlanes = false;
    int resolveResult = 0;
    if (source->format == AV_PIX_FMT_CUARRAY)
    {
        resolveResult = ResolveCudaD3D12Frame(
            interop,
            source,
            resource,
            fence,
            &fenceValue);
    }
    else
    {
        bool useTextureBridge = false;
        {
            std::lock_guard<std::mutex> lock(interop->mutex);
            useTextureBridge = interop->textureResourceBridge;
        }
        if (useTextureBridge)
        {
            resolveResult = ResolveCudaD3D12TextureFrame(
                interop,
                source,
                planeResources,
                &planeResourceCount,
                planeWidths,
                planeHeights,
                &fenceValue,
                fence);
            texturePlanes = resolveResult >= 0;
        }
        else
        {
            return CodecError::NotImplement;
        }
    }
    if (resolveResult < 0 || !fence ||
        (!texturePlanes && !resource) ||
        (texturePlanes && (!planeResourceCount || !planeResources[0])))
    {
        return resolveResult == AVERROR(ENOMEM)
            ? CodecError::OutOfMemory
            : CodecError::ExternalFailed;
    }

    auto *mapped = new (std::nothrow) MappedD3D12Frame{};
    if (!mapped)
    {
        return CodecError::OutOfMemory;
    }
    mapped->magic = kMappedD3D12FrameMagic;

    mapped->texturePlanes = texturePlanes;
    if (texturePlanes)
    {
        mapped->resourceCount = planeResourceCount;
        for (uint32_t plane = 0; plane < planeResourceCount; ++plane)
        {
            mapped->resources[plane] = planeResources[plane].Detach();
            mapped->resourceWidths[plane] = planeWidths[plane];
            mapped->resourceHeights[plane] = planeHeights[plane];
        }
    }
    mapped->frame.texture = texturePlanes
        ? mapped->resources[0]
        : resource.Detach();
    mapped->frame.subresource_index = 0;
    mapped->frame.sync_ctx.fence = fence.Detach();
    mapped->frame.sync_ctx.event = nullptr;
    mapped->frame.sync_ctx.fence_value = fenceValue;
    mapped->frame.flags = AV_D3D12VA_FRAME_FLAG_NONE;

    AVBufferRef *frames = nullptr;
    {
        std::lock_guard<std::mutex> lock(interop->mutex);
        frames = interop->frames ? av_buffer_ref(interop->frames) : nullptr;
    }
    return PublishD3D12Frame(destination, source, mapped, frames);
#endif
}
static CodecError InitializeCudaInterop(DecoderContext *context, AVCodecContext *codec)
{
    const CodecError result = CreateCudaD3D12Interop(
        &context->cudaD3D12Interop, &context->device, codec);
    if (result != CodecError::Success)
    {
        return result;
    }
#if IMMORTAL_HAS_CUDA_D3D12_INTEROP
    CudaD3D12InteropFormat format{};
    if (context->pixelFormat == AV_PIX_FMT_CUARRAY && codec->priv_data &&
        DescribeCudaD3D12Format(GetNvdecCuarraySoftwareFormat(codec, true), format) &&
        av_opt_find(codec->priv_data, "output_format", nullptr, 0, 0))
    {
        return FromFFmpegError(av_opt_set(codec->priv_data, "output_format", "cuarray", 0));
    }
#endif
    return CodecError::Success;
}

static CodecError PrepareCudaInterop(DecoderContext *context, AVCodecContext *codec)
{
    codec->hwaccel_flags &= ~AV_HWACCEL_FLAG_UNSAFE_OUTPUT;
    if (context->pixelFormat == AV_PIX_FMT_CUARRAY)
    {
        const CodecError result = PrepareCudaD3D12InteropFrames(
            context->cudaD3D12Interop, context->device, codec);
        if (result == CodecError::Success)
        {
            codec->hwaccel_flags |= AV_HWACCEL_FLAG_UNSAFE_OUTPUT;
            return result;
        }
        if (result == CodecError::OutOfMemory)
        {
            return result;
        }
    }
    const CodecError result = PrepareCudaD3D12TextureFrames(
        context->cudaD3D12Interop, context->device, codec);
    if (result == CodecError::Success)
    {
        context->pixelFormat = AV_PIX_FMT_CUDA;
    }
    return result;
}

static CodecError MapCudaInterop(DecoderContext *context, AVFrame *destination,
    const AVFrame *source, int flags)
{
    return MapToD3D12Frame(destination, source, context->cudaD3D12Interop, flags);
}

static void DetachCudaInterop(DecoderContext *context)
{
    DetachCudaD3D12InteropFrames(context->cudaD3D12Interop);
}

static void DestroyCudaInterop(DecoderContext *context)
{
    DestroyCudaD3D12Interop(&context->cudaD3D12Interop);
    context->cudaD3D12Interop = nullptr;
}

const InteropOperations &GetCudaInteropOperations()
{
    static const InteropOperations operations = {
        "CUDA/D3D12", true, InitializeCudaInterop, PrepareCudaInterop,
        MapCudaInterop, DetachCudaInterop, DestroyCudaInterop
    };
    return operations;
}

}
}
}
#endif
