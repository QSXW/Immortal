/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#pragma once

#include "Filter.h"

namespace Immortal
{

class DisplayOrientationFilter : public FilterNode
{
public:
    Ref<FilterNode> CreateExecutionSnapshot() const override { return CopyExecutionSnapshot(*this); }

    DisplayOrientationFilter(Device *device, int hflip, int vflip, int anticlockwiseRotation);

    bool SupportsTransientOutput() const override { return true; }

    void Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread()) override;

protected:
    Device *device;

    Ref<Pipeline> pipeline;
    
    int hflip;

    int vflip;

    int anticlockwiseRotation;
};

}
