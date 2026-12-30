#pragma once

#include <cstdint>
#include <functional>
#include <spng.h>

namespace Immortal::Vision::PngBlocks
{
enum class Result { Success, Invalid, Cancelled };
using Output = std::function<bool(uint32_t, const uint8_t *)>;

Result Read(spng_ctx *ctx, const spng_ihdr &header, const Output &output,
            const std::function<bool()> &cancelled);
}
