#include "ScaleSimd.h"
#include <cstring>
#include <immintrin.h>

namespace Immortal::Vision::ScaleSimd
{
void ReduceDepthAVX2(uint8_t *dst, size_t dstStride, const uint16_t *src, size_t srcStride,
                      size_t samples, uint32_t height, int shift) noexcept
{
    const auto count = _mm_cvtsi32_si128(shift);
    const auto mask = _mm256_set1_epi16(255);
    for (uint32_t y = 0; y < height; ++y)
    {
        const auto *row = src + size_t(y) * (srcStride / sizeof(uint16_t));
        auto *out = dst + size_t(y) * dstStride;
        size_t x = 0;
        for (; x + 32 <= samples; x += 32)
        {
            const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(row + x));
            const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(row + x + 16));
            const auto packed = _mm256_packus_epi16(_mm256_and_si256(_mm256_srl_epi16(a, count), mask),
                                                     _mm256_and_si256(_mm256_srl_epi16(b, count), mask));
            _mm256_storeu_si256(reinterpret_cast<__m256i *>(out + x), _mm256_permute4x64_epi64(packed, 0xd8));
        }
        for (; x < samples; ++x) out[x] = static_cast<uint8_t>(row[x] >> shift);
    }
}

template<unsigned Bytes>
static void Gather(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
                   uint32_t width, uint32_t height, uint32_t srcHeight, const uint32_t *indices) noexcept
{
    constexpr uint32_t lanes = 32 / Bytes;
    const uint32_t end = width - width % lanes;
    for (uint32_t y = 0; y < height; ++y)
    {
        const auto *row = src + (uint64_t(y) * srcHeight / height) * srcStride;
        auto *out = dst + size_t(y) * dstStride;
        uint32_t x = 0;
        for (; x < end; x += lanes)
        {
            __m256i pixels;
            if constexpr (Bytes == 4)
            {
                const auto offsets = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(indices + x));
                pixels = _mm256_i32gather_epi32(reinterpret_cast<const int *>(row), offsets, 4);
            }
            else
            {
                const auto offsets = _mm_loadu_si128(reinterpret_cast<const __m128i *>(indices + x));
                pixels = _mm256_i32gather_epi64(reinterpret_cast<const long long *>(row), offsets, 8);
            }
            _mm256_storeu_si256(reinterpret_cast<__m256i *>(out + size_t(x) * Bytes), pixels);
        }
        for (; x < width; ++x)
            std::memcpy(out + size_t(x) * Bytes, row + size_t(indices[x]) * Bytes, Bytes);
    }
}

void GatherAVX2(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
                uint32_t width, uint32_t height, uint32_t srcHeight, unsigned bytes, const uint32_t *indices) noexcept
{
    if (bytes == 4)
        Gather<4>(dst, dstStride, src, srcStride, width, height, srcHeight, indices);
    else
        Gather<8>(dst, dstStride, src, srcStride, width, height, srcHeight, indices);
}
}
