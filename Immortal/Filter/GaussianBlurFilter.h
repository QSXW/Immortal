/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#pragma once

#include "Filter.h"

namespace Immortal
{

class GaussianBlurFilter : public FilterNode
{
public:
    Ref<FilterNode> CreateExecutionSnapshot() const override { return CopyExecutionSnapshot(*this); }

    GaussianBlurFilter(Device *device, float sigma, int kernalSize, float verticalSigma = 0, int verticalKernalSize = 0);

    bool SupportsTransientOutput() const override { return true; }

    void Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread()) override;

protected:
    void CalculateGaussianKernal(Device *device, Ref<Buffer> &buffer, float sigma, int size);

protected:
    Device *device;

    Ref<Pipeline> pipelines[2];

    Ref<Buffer> kernal[2];

    Ref<Buffer> stagingKernalBuffer[2];

    Ref<Sampler> sampler;

    int kernalSizes[2];
};

}
