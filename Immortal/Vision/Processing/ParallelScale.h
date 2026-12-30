#pragma once

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>

namespace Immortal::Vision::ParallelScale
{
#if LIBSWSCALE_VERSION_MAJOR >= 9
struct Layout
{
    int srcW, srcH, srcFormat;
    int dstW, dstH, dstFormat;
    unsigned flags;
    bool operator==(const Layout &) const = default;
};

struct Conversion
{
    const int *input, *output;
    int srcRange, dstRange;
    int brightness = 0, contrast = 1 << 16, saturation = 1 << 16;
};

class FrameView
{
public:
    AVFrame *frame = av_frame_alloc();
    FrameView() = default;
    FrameView(const FrameView &) = delete;
    FrameView &operator=(const FrameView &) = delete;
    ~FrameView() { av_frame_free(&frame); }

    bool Bind(int w, int h, int format, const uint8_t *const planes[], const int strides[], int flags)
    {
        const auto pixel = static_cast<AVPixelFormat>(format);
        const auto *desc = av_pix_fmt_desc_get(pixel);
        int bytes[4]{};
        if (!frame || !desc || (desc->flags & (AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM)) ||
            av_image_fill_linesizes(bytes, pixel, w) < 0)
            return false;

        frame->format = format;
        frame->width = w;
        frame->height = h;
        for (int i = 0; i < 4 && bytes[i]; ++i)
        {
            if (!planes[i] || strides[i] < bytes[i]) return false;
            const int shift = i == 1 || i == 2 ? desc->log2_chroma_h : 0;
            const uint64_t span = uint64_t((h - 1) >> shift) * strides[i] + bytes[i];
            if (span > SIZE_MAX) return false;
            auto *data = const_cast<uint8_t *>(planes[i]);
            frame->buf[i] = av_buffer_create(data, size_t(span), [](void *, uint8_t *) {}, nullptr, flags);
            if (!frame->buf[i]) return false;
            frame->data[i] = data;
            frame->linesize[i] = strides[i];
        }
        return frame->buf[0] != nullptr;
    }
};

class Slot
{
    SwsContext *handle = nullptr;
    Layout layout{};

public:
    std::mutex mutex;
    ~Slot() { sws_freeContext(handle); }
    bool Matches(const Layout &key) const { return handle && layout == key; }
    bool Empty() const { return !handle; }

    bool Run(const Layout &key, const Conversion &color, int threads, AVFrame *src, AVFrame *dst)
    {
        if (!Matches(key))
        {
            sws_freeContext(handle);
            handle = sws_alloc_context();
            if (!handle) return false;
            handle->src_w = key.srcW;
            handle->src_h = key.srcH;
            handle->src_format = key.srcFormat;
            handle->dst_w = key.dstW;
            handle->dst_h = key.dstH;
            handle->dst_format = key.dstFormat;
            handle->flags = key.flags;
            handle->threads = threads;
            if (sws_init_context(handle, nullptr, nullptr) < 0)
                return Reset();
            layout = key;
        }
        if (sws_setColorspaceDetails(handle, color.input, color.srcRange, color.output,
                color.dstRange, color.brightness, color.contrast, color.saturation) < 0 ||
            sws_scale_frame(handle, dst, src) < 0)
            return Reset();
        return true;
    }

private:
    bool Reset()
    {
        sws_freeContext(handle);
        handle = nullptr;
        return false;
    }
};

inline bool Try(const Layout &key, const Conversion &color, const uint8_t *const src[],
                const int srcStride[], uint8_t *const dst[], const int dstStride[])
{
    static const unsigned threads = std::min(4u, std::thread::hardware_concurrency() / 4);
    if (threads < 2 || key.srcW < 1 || key.srcH < 1 || key.dstW < 1 || key.dstH < 32 ||
        key.srcW > 16384 || key.srcH > 16384 || key.dstW > 16384 || key.dstH > 16384 ||
        key.srcW * key.srcH < 3840 * 1080 || !color.input || !color.output)
        return false;

    FrameView input, output;
    if (!input.Bind(key.srcW, key.srcH, key.srcFormat, src, srcStride, AV_BUFFER_FLAG_READONLY) ||
        !output.Bind(key.dstW, key.dstH, key.dstFormat, dst, dstStride, 0))
        return false;

    static Slot pool[2];
    std::unique_lock<std::mutex> available;
    Slot *spare = nullptr;
    for (auto &slot : pool)
    {
        std::unique_lock guard{slot.mutex, std::try_to_lock};
        if (!guard) continue;
        if (slot.Matches(key))
        {
            if (available) available.unlock();
            return slot.Run(key, color, int(threads), input.frame, output.frame);
        }
        if (!spare || slot.Empty())
        {
            spare = &slot;
            available = std::move(guard);
        }
    }
    return spare && spare->Run(key, color, int(threads), input.frame, output.frame);
}
#endif

inline bool TryFrame(SwsContext *reference, const uint8_t *const src[], const int srcStride[],
                     int height, uint8_t *const dst[], const int dstStride[])
{
#if LIBSWSCALE_VERSION_MAJOR >= 9
    if (!reference || height != reference->src_h) return false;
    const unsigned filter = reference->flags & ~(SWS_FULL_CHR_H_INT | SWS_FULL_CHR_H_INP);
    if (filter != SWS_BILINEAR && filter != SWS_FAST_BILINEAR &&
        filter != SWS_AREA && filter != SWS_POINT)
        return false;
    int *input = nullptr, *output = nullptr;
    Conversion color{};
    if (sws_getColorspaceDetails(reference, &input, &color.srcRange, &output, &color.dstRange,
        &color.brightness, &color.contrast, &color.saturation) < 0)
        return false;
    color.input = input;
    color.output = output;
    return Try({reference->src_w, height, reference->src_format, reference->dst_w,
                reference->dst_h, reference->dst_format, reference->flags},
               color, src, srcStride, dst, dstStride);
#else
    return false;
#endif
}
}
