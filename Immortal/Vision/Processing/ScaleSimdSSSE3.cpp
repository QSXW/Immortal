#include "ScaleSimd.h"
#include <tmmintrin.h>

namespace Immortal::Vision::ScaleSimd
{
void ExpandRgbSSSE3(uint8_t *dst, const uint8_t *src, size_t groups, unsigned bytes, bool bgr) noexcept
{
    const __m128i mask = bytes == 1
        ? (bgr ? _mm_setr_epi8(2,1,0,-1, 5,4,3,-1, 8,7,6,-1, 11,10,9,-1)
               : _mm_setr_epi8(0,1,2,-1, 3,4,5,-1, 6,7,8,-1, 9,10,11,-1))
        : (bgr ? _mm_setr_epi8(4,5,2,3,0,1,-1,-1, 10,11,8,9,6,7,-1,-1)
               : _mm_setr_epi8(0,1,2,3,4,5,-1,-1, 6,7,8,9,10,11,-1,-1));
    const __m128i alpha = _mm_cmpeq_epi8(mask, _mm_set1_epi8(-1));
    auto expand = [=](__m128i rgb) { return _mm_or_si128(_mm_shuffle_epi8(rgb, mask), alpha); };
    for (size_t i = 0; i < groups; ++i, src += 48, dst += 64)
    {
        const auto a = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src));
        const auto b = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src + 16));
        const auto c = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src + 32));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(dst),      expand(a));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(dst + 16), expand(_mm_alignr_epi8(b, a, 12)));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(dst + 32), expand(_mm_alignr_epi8(c, b, 8)));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(dst + 48), expand(_mm_srli_si128(c, 4)));
    }
}
}
