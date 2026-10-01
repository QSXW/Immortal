/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#pragma once

#include "Filter.h"

#include <memory>
#include <mutex>

namespace Immortal
{

class Lut3DFilter : public FilterNode
{
public:
    Ref<FilterNode> CreateExecutionSnapshot() const override { return CopyExecutionSnapshot(*this); }

	enum class Type
	{
		Nearest,
		Trilinear,
		Tetrahedral,
		Tricubic
	};

public:
	Lut3DFilter(Device *device, const String &filepath, Type type);

	virtual ~Lut3DFilter() override;

	bool SupportsTransientOutput() const override { return true; }

	void Run(const std::vector<Ref<Texture>> &input, AsyncComputeThread *asyncComputeThread = Graphics::GetAsyncComputeThread()) override;

	bool LoadLutFile(const String &filepath);

	bool SetType(Type type);

	bool Ready() const;

protected:
	Device *device;

	Ref<Pipeline> pipeline;

    Ref<Buffer> lut;

    Ref<Buffer> stagingLut;

    // Parameter snapshots share the completed upload of this LUT version.
    // Selecting a different file creates a new version; old submissions keep
    // their original buffers until completion.
    struct UploadedLut
    {
        std::mutex mutex;
        Ref<Buffer> buffer;
    };
    std::shared_ptr<UploadedLut> uploadedLut = std::make_shared<UploadedLut>();

    Type type;

    int lutSize;
};

}
