#pragma once

#include "Vision/Picture.h"
#include <algorithm>
#include <cstdint>
#include <memory>

namespace Immortal::Vision
{
inline bool ValidIndexDepth(uint32_t depth)
{
    return depth == 1 || depth == 2 || depth == 4 || depth == 8;
}

inline Picture CreateIndexedPicture(uint32_t width, uint32_t height, uint32_t bitDepth, uint32_t count)
{
    if (!width || !height || !ValidIndexDepth(bitDepth) || !count || count > (1u << bitDepth))
        return {};
    const uint64_t rowBytes = (uint64_t(width) * bitDepth + 7) / 8;
    if (rowBytes > UINT32_MAX / height) return {};

    Picture result{width, height, Format::R8_UINT};
    auto *palette = result.AllocateProperty<PaletteProperty>();
    if (!palette) return {};
    palette->bitDepth = bitDepth;
    palette->count = count;
    std::fill_n(palette->rgba, 256, 0xff000000u);
    auto bytes = std::make_unique_for_overwrite<uint8_t[]>(size_t(rowBytes * height));
    result.SetStride(0, uint32_t(rowBytes));
    result.SetRelease([](void *p) { delete[] static_cast<uint8_t *>(p); });
    result.SetData(bytes.release());
    return result;
}

inline Picture ExpandIndexedPicture(const Picture &picture, uint32_t thumbnailWidth = 0)
{
    if (!picture || picture.GetFormat() != Format::R8_UINT || !picture.GetData()) return {};
    const auto *palette = picture.GetProperty<PaletteProperty>();
    const uint32_t w = picture.GetWidth(), h = picture.GetHeight();
    if (!palette || !w || !h || !ValidIndexDepth(palette->bitDepth)) return {};
    const uint32_t bits = palette->bitDepth, mask = (1u << bits) - 1;
    if (!palette->count || palette->count > mask + 1 ||
        picture.GetStride() < (uint64_t(w) * bits + 7) / 8) return {};
    const bool reduce = thumbnailWidth && w > thumbnailWidth && h > thumbnailWidth;
    const uint32_t width = reduce ? thumbnailWidth : w;
    const uint32_t height = reduce ? std::max(2u, (uint32_t(uint64_t(h) * width / w) + 1) & ~1u) : h;
    if (((uint64_t(width) * 4 + 255) & ~uint64_t(255)) > UINT32_MAX / height) return {};
    Picture result{width, height, Format::RGBA8, true};
    if (!result || !result.GetData()) return {};
    for (uint32_t y = 0; y < height; ++y)
    {
        const auto sy = reduce ? uint64_t(y) * h / height : y;
        auto *src = picture.GetData() + size_t(sy) * picture.GetStride();
        auto *dst = result.GetData() + size_t(y) * result.GetStride();
        for (uint32_t x = 0; x < width; ++x)
        {
            const auto offset = (reduce ? uint64_t(x) * w / width : x) * bits;
            const unsigned shift = 8 - bits - unsigned(offset & 7);
            const uint32_t rgba = palette->rgba[(src[offset / 8] >> shift) & mask];
            for (unsigned c = 0; c < 4; ++c)
                dst[4 * x + c] = uint8_t(rgba >> (8 * c));
        }
    }
    return result;
}
}
