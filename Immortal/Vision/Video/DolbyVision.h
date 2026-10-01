#pragma once

#include "Vision/Types.h"

struct AVFrame;
struct AVDOVIDecoderConfigurationRecord;

namespace Immortal::Vision
{

/// Converts FFmpeg's per-frame Dolby Vision side data into the normalized
/// metadata consumed by the DX12/HLSL Dolby Vision reshape pass.
class IMMORTAL_API DolbyVisionPipeline
{
public:
    static bool Populate(
        const AVFrame *frame,
        const AVDOVIDecoderConfigurationRecord *configuration,
        DolbyVisionMetadataProperty &metadata);
};

}
