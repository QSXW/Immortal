#include "PngReader.h"
#include "FileSystem/Stream.h"
#include "Vision/Processing/ScaleSimd.h"
#include <ImmortalConfig.h>

#if IMMORTAL_USE_SPNG
#include "Vision/Image/IndexedPicture.h"
#include <spng.h>
#ifdef SPNG_MONTAGE_BLOCKS
#include "PngBlocks.h"
#endif
#include <algorithm>
#include <cstring>
#include <memory>

namespace Immortal::Vision
{
namespace
{
struct Input
{
    Stream &stream;
    size_t remaining;
    static constexpr size_t Capacity = 256 * 1024;
    std::unique_ptr<uint8_t[]> buffer = std::make_unique_for_overwrite<uint8_t[]>(Capacity);
    size_t pos = 0, end = 0;

    static int Read(spng_ctx *, void *user, void *dst, size_t count)
    {
        auto &input = *static_cast<Input *>(user);
        auto *out = static_cast<uint8_t *>(dst);
        while (count)
        {
            if (input.pos == input.end)
            {
                const size_t size = std::min(input.remaining, Capacity);
                if (!size) return SPNG_IO_EOF;
#ifdef _WIN32
                if (input.stream.Read(input.buffer.get(), size) != size) return SPNG_IO_ERROR;
#else
                if (input.stream.Read(input.buffer.get(), 1, size) != size) return SPNG_IO_ERROR;
#endif
                input.remaining -= size;
                input.end = size;
                input.pos = 0;
            }
            const size_t n = std::min(input.end - input.pos, count);
            std::memcpy(out, input.buffer.get() + input.pos, n);
            input.pos += n;
            out += n;
            count -= n;
        }
        return SPNG_OK;
    }
};

using Context = std::unique_ptr<spng_ctx, decltype(&spng_ctx_free)>;
constexpr size_t maxProfile = 64u * 1024 * 1024;

void CopyProfile(spng_ctx *ctx, std::vector<uint8_t> &profile)
{
    spng_iccp icc{};
    if (spng_get_iccp(ctx, &icc) || icc.profile_len < 128 || icc.profile_len > maxProfile) return;
    const auto *p = reinterpret_cast<const uint8_t *>(icc.profile);
    if (!p || std::memcmp(p + 36, "acsp", 4)) return;
    const uint32_t size = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    if (size >= 128 && size <= icc.profile_len) profile.assign(p, p + size);
}

void SampleRow(Picture &out, const spng_ihdr &header, const spng_row_info &row,
               const uint8_t *src, const std::vector<uint32_t> &columns, bool rgb)
{
    const uint32_t y = uint32_t((uint64_t(row.row_num) * out.GetHeight() + header.height - 1) / header.height);
    if (y >= out.GetHeight() || uint64_t(y) * header.height / out.GetHeight() != row.row_num) return;
    constexpr unsigned first[] = {0,4,0,2,0,1,0};
    constexpr unsigned step[]  = {8,8,4,4,2,2,1};
    const unsigned pass = header.interlace_method ? row.pass : 6;
    auto *target = out.GetData() + size_t(y) * out.GetStride();
    for (size_t x = 0; x < columns.size(); ++x)
    {
        const uint32_t sx = columns[x];
        if (sx % step[pass] != first[pass]) continue;
        if (rgb)
        {
            std::memcpy(target + x * 4, src + size_t(sx) * 3, 3);
            target[x * 4 + 3] = 255;
        }
        else std::memcpy(target + x * 4, src + size_t(sx) * 4, 4);
    }
}

CodecError AllocateIndexed(spng_ctx *ctx, const spng_ihdr &header, Picture &picture)
{
    spng_plte colors{};
    if (spng_get_plte(ctx, &colors) || !colors.n_entries || colors.n_entries > (1u << header.bit_depth))
        return CodecError::CorruptedBitstream;
    spng_trns transparency{};
    const int status = spng_get_trns(ctx, &transparency);
    if ((status && status != SPNG_ECHUNKAVAIL) || transparency.n_type3_entries > colors.n_entries)
        return CodecError::CorruptedBitstream;

    picture = CreateIndexedPicture(header.width, header.height, header.bit_depth, colors.n_entries);
    if (!picture || !picture.GetData()) return CodecError::OutOfMemory;
    auto *palette = picture.GetProperty<PaletteProperty>();
    if (!palette) return CodecError::OutOfMemory;
    for (uint32_t i = 0; i < colors.n_entries; ++i)
    {
        const auto &color = colors.entries[i];
        const uint32_t a = i < transparency.n_type3_entries ? transparency.type3_alpha[i] : 255u;
        palette->rgba[i] = uint32_t(color.red) | (uint32_t(color.green) << 8) |
                           (uint32_t(color.blue) << 16) | (a << 24);
    }
    return CodecError::Success;
}

CodecError ReadRows(spng_ctx *ctx, Picture &picture, PngReader &reader, uint32_t thumbnailWidth,
                    const std::function<bool()> &cancelled, bool readProfile, bool keepIndices = false)
{
    if (spng_set_image_limits(ctx, 1u << 24, 1u << 24) ||
        spng_set_chunk_limits(ctx, maxProfile, maxProfile)) return CodecError::ExternalFailed;
    spng_ihdr header{};
    if (spng_get_ihdr(ctx, &header)) return CodecError::CorruptedBitstream;
    const auto w = header.width, h = header.height;
    if (!w || !h || uint64_t(w) * h > INT32_MAX / 4) return CodecError::CorruptedBitstream;
    const bool reduce = thumbnailWidth && w > thumbnailWidth && h > thumbnailWidth;
    const uint32_t outW = reduce ? thumbnailWidth : w;
    const uint32_t outH = reduce ? (uint32_t(uint64_t(h) * outW / w) + 1u) & ~1u : h;
    const uint32_t rows = std::max(reduce ? 2u : 1u, outH);
    const bool wide = HAVE_PNG && !reduce && header.bit_depth == 16;
    const bool indexed = keepIndices && !reduce && header.color_type == SPNG_COLOR_TYPE_INDEXED;
    const size_t stride = (size_t(outW) * (wide ? 8 : 4) + 255) & ~size_t(255);
    if (!indexed && stride > UINT32_MAX / rows) return CodecError::OutOfMemory;

    spng_trns transparency{};
    const bool rgb = !header.interlace_method && header.color_type == SPNG_COLOR_TYPE_TRUECOLOR &&
        header.bit_depth == 8 && spng_get_trns(ctx, &transparency) == SPNG_ECHUNKAVAIL;
    const bool strip16 = !header.interlace_method && !wide && !reduce &&
        header.color_type == SPNG_COLOR_TYPE_TRUECOLOR_ALPHA && header.bit_depth == 16;
    const int format = indexed || rgb || strip16 ? SPNG_FMT_PNG : wide ? SPNG_FMT_RGBA16 : SPNG_FMT_RGBA8;
    const size_t rowBytes = indexed ? (size_t(w) * header.bit_depth + 7) / 8 :
                                     size_t(w) * (rgb ? 3 : wide || strip16 ? 8 : 4);
#ifdef SPNG_MONTAGE_BLOCKS
    const bool blocks = !header.interlace_method && header.bit_depth == 8 &&
        (rgb || header.color_type == SPNG_COLOR_TYPE_TRUECOLOR_ALPHA) &&
        uint64_t(w) * h >= 2u * 1024 * 1024 && w <= 65536 && h >= 64;
#else
    constexpr bool blocks = false;
#endif
    const int flags = indexed ? SPNG_DECODE_PROGRESSIVE : SPNG_DECODE_PROGRESSIVE | SPNG_DECODE_TRNS;
    if (!blocks && spng_decode_image(ctx, nullptr, 0, format, flags))
        return CodecError::CorruptedBitstream;

    Picture result;
    if (indexed)
    {
        const auto status = AllocateIndexed(ctx, header, result);
        if (status != CodecError::Success) return status;
        if (result.GetStride() < rowBytes) return CodecError::OutOfMemory;
    }
    else
    {
        result = Picture{outW, rows, wide ? Format::RGBA16 : Format::RGBA8, true};
        if (!result || !result.GetData()) return CodecError::OutOfMemory;
    }
    std::unique_ptr<uint8_t[]> scratch;
    std::vector<uint32_t> columns;
    if (!blocks && (reduce || rgb || strip16))
        scratch = std::make_unique_for_overwrite<uint8_t[]>(rowBytes);
    if (reduce)
    {
        columns.resize(outW);
        for (uint32_t x = 0; x < outW; ++x) columns[x] = uint32_t(uint64_t(x) * w / outW);
    }
    auto emit = [&](const spng_row_info &row, const uint8_t *line) {
        auto *target = reduce ? nullptr : result.GetData() + size_t(row.row_num) * result.GetStride();
        if (reduce) SampleRow(result, header, row, line, columns, rgb);
        else if (rgb)
            return ScaleSimd::ExpandRgb(target, result.GetStride(), line, rowBytes, w, 1, 1);
        else if (strip16)
        {
            const auto *samples = reinterpret_cast<const uint16_t *>(line);
            if (!ScaleSimd::ReduceDepth(target, result.GetStride(), samples, rowBytes, size_t(w) * 4, 1, 8))
                for (size_t i = 0; i < size_t(w) * 4; ++i) target[i] = uint8_t(samples[i] >> 8);
        }
        else if (line != target) std::memcpy(target, line, rowBytes);
        return true;
    };
#ifdef SPNG_MONTAGE_BLOCKS
    if (blocks)
    {
        const auto status = PngBlocks::Read(ctx, header, [&](uint32_t y, const uint8_t *line) {
            spng_row_info row{};
            row.row_num = y;
            return emit(row, line);
        }, cancelled);
        if (status == PngBlocks::Result::Cancelled) return CodecError::Again;
        if (status != PngBlocks::Result::Success) return CodecError::CorruptedBitstream;
    }
    else
#endif
    for (;;)
    {
        spng_row_info row{};
        int status = spng_get_row_info(ctx, &row);
        if (status == SPNG_EOI) break;
        if (status || row.row_num >= h || unsigned(row.pass) >= 7) return CodecError::CorruptedBitstream;
        if ((row.scanline_idx & 31) == 0 && cancelled && cancelled()) return CodecError::Again;
        auto *target = reduce ? nullptr : result.GetData() + size_t(row.row_num) * result.GetStride();
        auto *line = scratch ? scratch.get() : target;
        if (indexed && header.interlace_method && header.bit_depth < 8 &&
            (row.pass == 0 || row.pass == 2 || row.pass == 4))
            std::memset(line, 0, rowBytes);
        status = spng_decode_row(ctx, line, rowBytes);
        if (status && status != SPNG_EOI) return CodecError::CorruptedBitstream;

        if (!emit(row, line)) return CodecError::ExternalFailed;
        if (status == SPNG_EOI) break;
    }
    if (!blocks && spng_decode_chunks(ctx)) return CodecError::CorruptedBitstream;
    if (readProfile) CopyProfile(ctx, reader.profile);
    reader.width = w;
    reader.height = h;
    picture = std::move(result);
    return CodecError::Success;
}
}

bool PngReader::Available() noexcept { return true; }

CodecError PngReader::Decode(const CodedFrame &frame)
{
    picture = {};
    width = height = 0;
    profile.clear();
    if (!frame || !frame.GetData() || !frame.GetSize()) return CodecError::CorruptedBitstream;
    Context ctx{spng_ctx_new(0), spng_ctx_free};
    if (!ctx) return CodecError::OutOfMemory;
    if (spng_set_png_buffer(ctx.get(), frame.GetData(), frame.GetSize())) return CodecError::CorruptedBitstream;
    try { return ReadRows(ctx.get(), picture, *this, 0, {}, false); }
    catch (const std::bad_alloc &) { return CodecError::OutOfMemory; }
}

CodecError PngReader::ReadStream(Stream &stream, uint32_t thumbnailWidth,
                                 const std::function<bool()> &cancelled, bool keepIndices)
{
    picture = {};
    width = height = 0;
    profile.clear();
    if (!stream.Readable()) return CodecError::FailedToOpenFile;
    if (cancelled && cancelled()) return CodecError::Again;
    try
    {
        Input input{stream, stream.GetSize()};
        Context ctx{spng_ctx_new(0), spng_ctx_free};
        if (!ctx) return CodecError::OutOfMemory;
        if (spng_set_png_stream(ctx.get(), Input::Read, &input)) return CodecError::ExternalFailed;
        return ReadRows(ctx.get(), picture, *this, thumbnailWidth, cancelled, true, keepIndices);
    }
    catch (const std::bad_alloc &) { return CodecError::OutOfMemory; }
}
}
#else
namespace Immortal::Vision
{
bool PngReader::Available() noexcept { return false; }
CodecError PngReader::Decode(const CodedFrame &) { return CodecError::UnsupportFormat; }
CodecError PngReader::ReadStream(Stream &, uint32_t, const std::function<bool()> &, bool) { return CodecError::UnsupportFormat; }
}
#endif

namespace Immortal::Vision
{
CodecError PngReader::Read(Stream &stream, uint32_t thumbnailWidth, const std::function<bool()> &cancelled)
{
    return ReadStream(stream, thumbnailWidth, cancelled, false);
}

CodecError PngReader::ReadForUpload(Stream &stream, const std::function<bool()> &cancelled)
{
    return ReadStream(stream, 0, cancelled, true);
}
}
