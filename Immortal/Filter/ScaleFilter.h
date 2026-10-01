/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#pragma once

#include "Filter.h"
#include "Math/Vector.h"

namespace Immortal
{

class ScaleFilter : public FilterNode
{
public:
    Ref<FilterNode> CreateExecutionSnapshot() const override { return CopyExecutionSnapshot(*this); }

	ScaleFilter(
        Device *device,
        Format srcFormat,
        Format dstFormat,
        uint32_t width,
        uint32_t height,
        ColorSpace colorSpace = ColorSpace::BT709,
        bool fullRange = false,
        uint32_t outputMipLevels = 0,
        bool preserveYuv = false);

    virtual ~ScaleFilter() override;

    bool SupportsTransientOutput() const override
    {
        return true;
    }

    virtual void Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread()) override;

protected:
	void CreateOutputs(uint32_t width, uint32_t height);

protected:
	Device *device;

	Ref<Pipeline> pipeline;
    Ref<Sampler> sampler;

    Format srcFormat;

    Format dstFormat;

    ColorSpace colorSpace;

    Matrix4 transform;

    int transformIndex;

    uint32_t outputMipLevels;

    // Non-zero constructor dimensions describe a requested resize.  They
    // must survive a graph detaching this node's previous output for reuse.
    uint32_t requestedWidth = 0;
    uint32_t requestedHeight = 0;

    // Dolby Vision's RPU supplies the Y'CbCr/IPT-PQ -> RGB matrix. Keep the
    // decoded code values untouched so DolbyVisionFilter can apply it after
    // reshaping, matching libplacebo's decode order.
    bool preserveYuv;
};

}
