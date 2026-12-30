#pragma once

#include <cstddef>
#include <cstdint>

namespace Immortal::Vision::ScaleSimd
{
bool GatherRows(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
                uint32_t dstWidth, uint32_t dstHeight, uint32_t srcWidth, uint32_t srcHeight,
                unsigned pixelBytes, const uint32_t *indices) noexcept;

bool ReduceDepth(uint8_t *dst, size_t dstStride, const uint16_t *src, size_t srcStride,
                 size_t samples, uint32_t height, int shift) noexcept;

bool ExpandRgb(uint8_t *dst, size_t dstStride, const uint8_t *src, size_t srcStride,
               uint32_t width, uint32_t height, unsigned componentBytes, bool bgr = false) noexcept;
}
