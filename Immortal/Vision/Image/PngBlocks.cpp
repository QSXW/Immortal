#include "PngBlocks.h"
#include <isal/igzip_lib.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <semaphore>
#include <system_error>
#include <thread>

extern "C"
{
int spng_montage_idat(spng_ctx *, const unsigned char **, uint32_t *);
int spng_montage_finish(spng_ctx *);
int spng_montage_unfilter(const unsigned char *, unsigned char *, size_t, unsigned);
}

namespace Immortal::Vision::PngBlocks
{
namespace
{
class Inflater
{
public:
    explicit Inflater(spng_ctx *ctx) : ctx{ctx}
    {
        isal_inflate_init(state.get());
        state->crc_flag = ISAL_ZLIB;
    }

    bool Read(uint8_t *dst, uint32_t bytes, bool last)
    {
        auto &s = *state;
        s.next_out = dst;
        s.avail_out = bytes + unsigned(last);
        while (s.avail_out && s.block_state != ISAL_BLOCK_FINISH)
        {
            const auto in = s.avail_in, out = s.avail_out;
            if (isal_inflate(&s) != ISAL_DECOMP_OK) return false;
            if (s.block_state == ISAL_BLOCK_FINISH) break;
            if (s.avail_out == out && s.avail_in == in)
            {
                const unsigned char *data = nullptr;
                if (in || spng_montage_idat(ctx, &data, &s.avail_in)) return false;
                s.next_in = const_cast<uint8_t *>(data);
            }
        }
        return s.avail_out == unsigned(last) && (s.block_state == ISAL_BLOCK_FINISH) == last;
    }

private:
    spng_ctx *ctx;
    std::unique_ptr<inflate_state> state = std::make_unique<inflate_state>();
};

struct Block
{
    std::unique_ptr<uint8_t[]> data;
    std::binary_semaphore empty{1}, ready{0};
    uint32_t count = 0;
};
}

Result Read(spng_ctx *ctx, const spng_ihdr &header, const Output &output,
            const std::function<bool()> &cancelled)
{
    if (spng_decode_chunks(ctx)) return Result::Invalid;
    const unsigned bpp = header.color_type == SPNG_COLOR_TYPE_TRUECOLOR ? 3 : 4;
    const uint32_t stride = header.width * bpp + 1;
    const uint32_t rows = std::clamp((1u << 20) / stride, 1u, 32u);
    Inflater inflater{ctx};
    Block blocks[2];
    for (auto &b : blocks)
        b.data = std::make_unique_for_overwrite<uint8_t[]>(size_t(rows) * stride + 16);
    auto previous = std::make_unique<uint8_t[]>(stride + 16);
    auto unfilter = [&](Block &b, uint32_t y) {
        const uint8_t *prev = previous.get();
        auto *line = b.data.get();
        for (uint32_t i = 0; i < b.count; ++i, line += stride)
        {
            if (spng_montage_unfilter(prev, line, stride, bpp) || !output(y + i, line + 1))
                return false;
            prev = line + 1;
        }
        std::memcpy(previous.get(), prev, stride - 1);
        return true;
    };

    std::atomic<bool> failed{false};
    std::thread worker;
    if (std::thread::hardware_concurrency() >= 4)
    {
        try
        {
            worker = std::thread([&] {
                for (uint32_t y = 0; y < header.height; y += rows)
                {
                    auto &b = blocks[(y / rows) & 1];
                    b.ready.acquire();
                    if (!b.count) break;
                    try { if (!failed && !unfilter(b, y)) failed = true; }
                    catch (...) { failed = true; }
                    b.empty.release();
                }
            });
        }
        catch (const std::system_error &) {}
    }

    Result result = Result::Success;
    for (uint32_t y = 0; y < header.height; y += rows)
    {
        auto &b = blocks[(y / rows) & 1];
        if (worker.joinable()) b.empty.acquire();
        b.count = std::min(rows, header.height - y);
        try
        {
            if (cancelled && cancelled()) result = Result::Cancelled;
            else if (failed || !inflater.Read(b.data.get(), stride * b.count, y + b.count == header.height))
                result = Result::Invalid;
        }
        catch (...)
        {
            b.count = 0;
            if (worker.joinable())
            {
                b.ready.release();
                worker.join();
            }
            throw;
        }
        if (result != Result::Success) b.count = 0;
        if (worker.joinable()) b.ready.release();
        else if (b.count && !unfilter(b, y)) result = Result::Invalid;
        if (result != Result::Success) break;
    }
    if (worker.joinable()) worker.join();
    if (result != Result::Success) return result;
    return failed || spng_montage_finish(ctx) ? Result::Invalid : Result::Success;
}
}
