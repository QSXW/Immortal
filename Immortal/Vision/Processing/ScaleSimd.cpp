#include "ScaleSimd.h"
#include <cstring>

#if IMMORTAL_SCALE_X86
extern "C" {
#include <libavutil/cpu.h>
}
#endif

namespace Immortal::Vision::ScaleSimd
{
#if IMMORTAL_SCALE_X86
void GatherAVX2(uint8_t *, size_t, const uint8_t *, size_t, uint32_t, uint32_t,
                uint32_t, unsigned, const uint32_t *) noexcept;
void ExpandRgbSSSE3(uint8_t *, const uint8_t *, size_t, unsigned, bool) noexcept;
void ReduceDepthAVX2(uint8_t *, size_t, const uint16_t *, size_t, size_t, uint32_t, int) noexcept;

static bool FastShuffle() noexcept
{
    constexpr int required = AV_CPU_FLAG_SSE2 | AV_CPU_FLAG_SSSE3;
    const int flags = av_get_cpu_flags();
    return flags >= 0 && (flags & required) == required &&
           !(flags & (AV_CPU_FLAG_SSE2SLOW | AV_CPU_FLAG_SSSE3SLOW));
}

static bool FastAVX2(int flags) noexcept
{
    constexpr int required = AV_CPU_FLAG_SSE2 | AV_CPU_FLAG_AVX | AV_CPU_FLAG_AVX2
#if defined(_MSC_VER)
        | AV_CPU_FLAG_FMA3 | AV_CPU_FLAG_BMI1 | AV_CPU_FLAG_BMI2
#endif
        ;
    constexpr int slow = AV_CPU_FLAG_SSE2SLOW | AV_CPU_FLAG_AVXSLOW;
    return flags >= 0 && (flags & required) == required && !(flags & slow);
}

static bool FastGather() noexcept
{
    const int flags = av_get_cpu_flags();
#ifdef AV_CPU_FLAG_SLOW_GATHER
    if (flags & AV_CPU_FLAG_SLOW_GATHER) return false;
#endif
    return FastAVX2(flags);
}
#endif

bool GatherRows(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
                uint32_t dstWidth, uint32_t dstHeight, uint32_t srcWidth, uint32_t srcHeight,
                unsigned pixelBytes, const uint32_t *indices) noexcept
{
#if IMMORTAL_SCALE_X86
    static const bool enabled = FastGather();
    if (enabled && dstWidth >= 32 && srcWidth <= INT32_MAX && (pixelBytes == 4 || pixelBytes == 8))
    {
        GatherAVX2(dst, dstStride, src, srcStride, dstWidth, dstHeight, srcHeight, pixelBytes, indices);
        return true;
    }
#endif
    return false;
}

bool ReduceDepth(uint8_t *dst, size_t dstStride, const uint16_t *src, size_t srcStride,
                 size_t samples, uint32_t height, int shift) noexcept
{
#if IMMORTAL_SCALE_X86
    static const bool enabled = FastAVX2(av_get_cpu_flags());
    if (!enabled || samples < 32 || !height) return false;
    const auto out = reinterpret_cast<uintptr_t>(dst);
    const auto in = reinterpret_cast<uintptr_t>(src);
    if (out < in ? in - out < (height - 1) * dstStride + samples
                 : out - in < (height - 1) * srcStride + samples * sizeof(uint16_t))
        return false;
    ReduceDepthAVX2(dst, dstStride, src, srcStride, samples, height, shift);
    return true;
#else
    return false;
#endif
}

template<unsigned Bytes, bool Bgr>
static bool ExpandRgbRows(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
                          uint32_t width, uint32_t height) noexcept
{
    if (width > PTRDIFF_MAX / (4 * Bytes) ||
        srcStride < size_t(width) * 3 * Bytes || dstStride < size_t(width) * 4 * Bytes ||
        height - 1 > (PTRDIFF_MAX - size_t(width) * 3 * Bytes) / srcStride ||
        height - 1 > (PTRDIFF_MAX - size_t(width) * 4 * Bytes) / dstStride)
    {
        return false;
    }

#if IMMORTAL_SCALE_X86
    static const bool enabled = FastShuffle();
    constexpr size_t pixelsPerGroup = 16 / Bytes;
    const size_t groups = enabled ? width / pixelsPerGroup : 0;
    const size_t firstScalar = groups * pixelsPerGroup;
#else
    constexpr size_t firstScalar = 0;
#endif
    for (uint32_t y = 0; y < height; ++y)
    {
        const auto *input = src + y * srcStride;
        auto *output = dst + y * dstStride;
#if IMMORTAL_SCALE_X86
        if (groups)
            ExpandRgbSSSE3(output, input, groups, Bytes, Bgr);
#endif
        for (size_t x = firstScalar; x < width; ++x)
        {
            const auto *pixel = input + x * 3 * Bytes;
            auto *rgba = output + x * 4 * Bytes;
            std::memcpy(rgba, pixel + (Bgr ? 2 : 0) * Bytes, Bytes);
            std::memcpy(rgba + Bytes, pixel + Bytes, Bytes);
            std::memcpy(rgba + 2 * Bytes, pixel + (Bgr ? 0 : 2) * Bytes, Bytes);
            std::memset(rgba + 3 * Bytes, 255, Bytes);
        }
    }
    return true;
}

bool ExpandRgb(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
               uint32_t width, uint32_t height, unsigned componentBytes, bool bgr) noexcept
{
    if (!dst || !src || !width || !height)
        return false;
    if (componentBytes == 1)
        return bgr ? ExpandRgbRows<1, true>(dst, dstStride, src, srcStride, width, height)
                   : ExpandRgbRows<1, false>(dst, dstStride, src, srcStride, width, height);
    if (componentBytes == 2)
        return bgr ? ExpandRgbRows<2, true>(dst, dstStride, src, srcStride, width, height)
                   : ExpandRgbRows<2, false>(dst, dstStride, src, srcStride, width, height);
    return false;
}
}
