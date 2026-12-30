#pragma once

#include "Vision/Codec.h"
#include <functional>

namespace Immortal
{
class Stream;

namespace Vision
{
class PngReader final : public Interface::Codec
{
public:
    static bool Available() noexcept;

    CodecError Decode(const CodedFrame &input) override;
    CodecError Read(Stream &stream, uint32_t thumbnailWidth = 0,
                    const std::function<bool()> &cancelled = {});
    CodecError ReadForUpload(Stream &stream, const std::function<bool()> &cancelled = {});

    uint32_t width = 0, height = 0;
    std::vector<uint8_t> profile;

private:
    CodecError ReadStream(Stream &stream, uint32_t thumbnailWidth,
                          const std::function<bool()> &cancelled, bool keepIndices);
};
}
}
