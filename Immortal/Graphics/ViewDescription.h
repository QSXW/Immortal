#pragma once

#include "Core.h"
#include "Format.h"

namespace Immortal
{

enum class ViewUsage
{
	None = 0,
	ShaderRead = BIT(0),
	ShaderWrite = BIT(1),
	Default = BIT(0) | BIT(1),
};
SL_ENABLE_BITWISE_OPERATOR(ViewUsage)

constexpr bool HasViewUsage(ViewUsage usage, ViewUsage required)
{
	return (uint32_t(usage) & uint32_t(required)) != 0;
}

constexpr bool SupportsViewUsage(ViewUsage available, ViewUsage required)
{
	return required != ViewUsage::None &&
	       (uint32_t(available) & uint32_t(required)) == uint32_t(required);
}

struct BufferViewDescription
{
	Format format{};

	uint64_t offset{};

	// A zero size selects all bytes after offset.
	uint64_t size{};

	uint32_t byteStride{};

	ViewUsage usage{ ViewUsage::Default };
};

struct TextureViewDescription
{
	// Format::None inherits the source texture format.
	Format format{};

	uint32_t baseMipLevel{};

	// A zero count selects all remaining mip levels.
	uint32_t mipLevelCount{};

	uint32_t baseArrayLayer{};

	// A zero count selects all remaining array layers.
	uint32_t arrayLayerCount{};

	ViewUsage usage{ ViewUsage::ShaderRead };
};

}
