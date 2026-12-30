/**
 * Copyright (C) 2024, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */


#include "Scale.h"
#include "ScaleSimd.h"
#include "Common/SamplingFactor.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>

namespace Immortal
{
namespace Vision
{

constexpr float kBicubicConvolutionKey = -0.5f;
float BicubicConvolutionKernal(float x)
{
	const float absx = std::abs(x);
	if (absx == 0.0f)
	{
		return 1.0f;
	}

	float weight;
	if (absx <= 1.0f)
	{
		weight = (float) ((kBicubicConvolutionKey + 2.0f) * std::pow(absx, 3.0f) - (kBicubicConvolutionKey + 3.0f) * std::pow(absx, 2.0f) + 1.0f);
	}
	else if (absx < 2.0f)
	{
		weight = (float) (kBicubicConvolutionKey * std::pow(absx, 3.0f) - (kBicubicConvolutionKey * 5.0f) * std::pow(absx, 2.0f) + (kBicubicConvolutionKey * 8.0f) * absx - (kBicubicConvolutionKey * 4.0f));
	}
	else
	{
		weight = 0;
	}

	return weight;
}

template <class T, size_t offset = 0, size_t elements = 1>
bool TScalePlaneLayoutIsValid(const T *data, size_t stride, uint32_t width, uint32_t height)
{
	static_assert(elements > 0);
	static_assert(offset < elements);

	if (!data || width == 0 || height == 0)
	{
		return false;
	}
	if ((reinterpret_cast<std::uintptr_t>(data) % alignof(T)) != 0 ||
		(stride % sizeof(T)) != 0)
	{
		return false;
	}

	const size_t strideElements = stride / sizeof(T);
	if (strideElements == 0)
	{
		return false;
	}

	constexpr size_t maximum = std::numeric_limits<size_t>::max();
	if (offset >= maximum || elements > maximum - offset - 1)
	{
		return false;
	}
	const size_t lastPixel = size_t(width) - 1;
	const size_t maximumLastPixel = (maximum - offset - 1) / elements;
	if (lastPixel > maximumLastPixel)
	{
		return false;
	}
	const size_t minimumElements = lastPixel * elements + offset + 1;
	if (strideElements < minimumElements)
	{
		return false;
	}

	const size_t rows = size_t(height) - 1;
	if (rows > (maximum - minimumElements) / strideElements)
	{
		return false;
	}
	const size_t elementCount = rows * strideElements + minimumElements;
	if (elementCount > static_cast<size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(T) ||
		elementCount > maximum / sizeof(T))
	{
		return false;
	}

	const size_t lastByteOffset = elementCount * sizeof(T) - 1;
	const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(data);
	return lastByteOffset <= std::numeric_limits<std::uintptr_t>::max() - address;
}

static bool GetScalePlaneDimensions(
	uint32_t width,
	uint32_t height,
	const SamplingFactor &factor,
	uint32_t &planeWidth,
	uint32_t &planeHeight)
{
	if (factor.x >= 32 || factor.y >= 32)
	{
		return false;
	}

	planeWidth = width >> factor.x;
	planeHeight = height >> factor.y;
	return planeWidth != 0 && planeHeight != 0;
}

static size_t GetScalePlaneCount(Format format)
{
	if (!format.IsType(Format::YUV) || format.IsType(Format::YUYV))
	{
		return 1;
	}
	if (format.IsType(Format::NV))
	{
		return 2;
	}
	return format == Format::YUVA420P ? 4 : 3;
}

template <class T, size_t offset = 0, size_t elements = 1>
bool TBicubicConvolutionInterpolate(T *dst, size_t dstStride, const T *src, size_t srcStride, uint32_t dstWidth, uint32_t dstHeight, uint32_t srcWidth, uint32_t srcHeight)
{
	if (!TScalePlaneLayoutIsValid<T, offset, elements>(dst, dstStride, dstWidth, dstHeight) ||
		!TScalePlaneLayoutIsValid<T, offset, elements>(src, srcStride, srcWidth, srcHeight))
	{
		return false;
	}

	if constexpr (std::is_same_v<T, uint16_t>)
	{
		srcStride >>= 1;
		dstStride >>= 1;
	}

	const double widthRatio  = static_cast<double>(srcWidth) / dstWidth;
	const double heightRatio = static_cast<double>(srcHeight) / dstHeight;
	const auto clampX = [srcWidth](int64_t value) {
		return std::clamp<int64_t>(value, 0, static_cast<int64_t>(srcWidth) - 1);
	};
	const auto clampY = [srcHeight](int64_t value) {
		return std::clamp<int64_t>(value, 0, static_cast<int64_t>(srcHeight) - 1);
	};

	for (uint32_t iy = 0; iy < dstHeight; iy++)
	{
		T *data = dst + size_t(iy) * dstStride;
		for (uint32_t ix = 0; ix < dstWidth; ix++)
		{
			const double x = static_cast<double>(ix) * widthRatio;
			const double y = static_cast<double>(iy) * heightRatio;
			const int64_t x1 = static_cast<int64_t>(x);
			const int64_t x0 = x1 - 1;
			const int64_t x2 = x1 + 1;
			const int64_t x3 = x2 + 1;
			const int64_t y1 = static_cast<int64_t>(y);
			const int64_t y0 = y1 - 1;
			const int64_t y2 = y1 + 1;
			const int64_t y3 = y2 + 1;

			const float cx0 = BicubicConvolutionKernal(static_cast<float>(x - x0));
			const float cx1 = BicubicConvolutionKernal(static_cast<float>(x - x1));
			const float cx2 = BicubicConvolutionKernal(static_cast<float>(x - x2));
			const float cx3 = BicubicConvolutionKernal(static_cast<float>(x - x3));
			const float cy0 = BicubicConvolutionKernal(static_cast<float>(y - y0));
			const float cy1 = BicubicConvolutionKernal(static_cast<float>(y - y1));
			const float cy2 = BicubicConvolutionKernal(static_cast<float>(y - y2));
			const float cy3 = BicubicConvolutionKernal(static_cast<float>(y - y3));

			const auto sample = [&](int64_t sx, int64_t sy) -> float {
				const size_t xIndex = static_cast<size_t>(clampX(sx));
				const size_t yIndex = static_cast<size_t>(clampY(sy));
				return static_cast<float>(src[yIndex * srcStride + xIndex * elements + offset]);
			};
			const float value = sample(x0, y0) * cx0 * cy0
				+ sample(x0, y1) * cx0 * cy1
				+ sample(x0, y2) * cx0 * cy2
				+ sample(x0, y3) * cx0 * cy3
				+ sample(x1, y0) * cx1 * cy0
				+ sample(x1, y1) * cx1 * cy1
				+ sample(x1, y2) * cx1 * cy2
				+ sample(x1, y3) * cx1 * cy3
				+ sample(x2, y0) * cx2 * cy0
				+ sample(x2, y1) * cx2 * cy1
				+ sample(x2, y2) * cx2 * cy2
				+ sample(x2, y3) * cx2 * cy3
				+ sample(x3, y0) * cx3 * cy0
				+ sample(x3, y1) * cx3 * cy1
				+ sample(x3, y2) * cx3 * cy2
				+ sample(x3, y3) * cx3 * cy3;

			data[size_t(ix) * elements + offset] = static_cast<T>(std::clamp(value, 0.0f, static_cast<float>(std::numeric_limits<T>::max())));
		}
	}

	return true;
}

template <class T>
void RGBAMaskAlphaChannel(Picture &picture)
{
	auto &width  = picture.GetWidth();
	auto &height = picture.GetHeight();

	for (int y = 0; y < height; y++)
	{
		for (int x = 0; x < width; x++)
		{
			T &alpha = (T &)picture.GetData(0)[y * picture.GetStride(0) + (x * 4 + 3) * sizeof(T)];
			alpha = std::numeric_limits<T>::max();
		}
	}
}

bool BicubicConvolutionInterpolate(Picture &dst, const Picture &src)
{
	if (!dst || !src ||
		dst.GetWidth() == 0 || dst.GetHeight() == 0 ||
		src.GetWidth() == 0 || src.GetHeight() == 0 ||
		dst.GetFormat() != src.GetFormat() ||
		dst.GetMemoryType() != PictureMemoryType::System ||
		src.GetMemoryType() != PictureMemoryType::System)
	{
		return false;
	}
	SamplingFactor factors[SamplingFactor::kMaxSublayer] = {};
	GetSamplingFactor(src.GetFormat(), factors);

	const Format format = src.GetFormat();
	if (format == Format::Y210 || format == Format::Y216)
	{
		const uint32_t dstPackedWidth = dst.GetWidth() / 2 + dst.GetWidth() % 2;
		const uint32_t srcPackedWidth = src.GetWidth() / 2 + src.GetWidth() % 2;
		if (!TScalePlaneLayoutIsValid<uint16_t, 3, 4>((const uint16_t *)dst.GetData(0), dst.GetStride(0), dstPackedWidth, dst.GetHeight()) ||
			!TScalePlaneLayoutIsValid<uint16_t, 3, 4>((const uint16_t *)src.GetData(0), src.GetStride(0), srcPackedWidth, src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TBicubicConvolutionInterpolate<uint16_t, 0, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dstPackedWidth, dst.GetHeight(), srcPackedWidth, src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint16_t, 1, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dstPackedWidth, dst.GetHeight(), srcPackedWidth, src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint16_t, 2, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dstPackedWidth, dst.GetHeight(), srcPackedWidth, src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint16_t, 3, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dstPackedWidth, dst.GetHeight(), srcPackedWidth, src.GetHeight());
	}
	if (format.IsType(Format::YUYV))
	{
		// Packed YUV needs component-wise unpacking; treating it as one scalar
		// would interpolate the packed bit pattern instead of its pixels.
		return false;
	}

	if (format.IsType(Format::YUV))
	{
		const size_t planeCount = GetScalePlaneCount(format);
		for (size_t i = 0; i < planeCount; ++i)
		{
			uint32_t dstWidth = 0;
			uint32_t dstHeight = 0;
			uint32_t srcWidth = 0;
			uint32_t srcHeight = 0;
			if (!GetScalePlaneDimensions(dst.GetWidth(), dst.GetHeight(), factors[i], dstWidth, dstHeight) ||
				!GetScalePlaneDimensions(src.GetWidth(), src.GetHeight(), factors[i], srcWidth, srcHeight))
			{
				return false;
			}

			const bool interleavedChroma = format.IsType(Format::NV) && i == 1;
			const bool valid = format.IsType(Format::HightBitDepth)
				? (interleavedChroma
					? TScalePlaneLayoutIsValid<uint16_t, 1, 2>((const uint16_t *)dst.GetData(i), dst.GetStride(i), dstWidth, dstHeight) &&
					  TScalePlaneLayoutIsValid<uint16_t, 1, 2>((const uint16_t *)src.GetData(i), src.GetStride(i), srcWidth, srcHeight)
					: TScalePlaneLayoutIsValid<uint16_t>((const uint16_t *)dst.GetData(i), dst.GetStride(i), dstWidth, dstHeight) &&
					  TScalePlaneLayoutIsValid<uint16_t>((const uint16_t *)src.GetData(i), src.GetStride(i), srcWidth, srcHeight))
				: (interleavedChroma
					? TScalePlaneLayoutIsValid<uint8_t, 1, 2>(dst.GetData(i), dst.GetStride(i), dstWidth, dstHeight) &&
					  TScalePlaneLayoutIsValid<uint8_t, 1, 2>(src.GetData(i), src.GetStride(i), srcWidth, srcHeight)
					: TScalePlaneLayoutIsValid<uint8_t>(dst.GetData(i), dst.GetStride(i), dstWidth, dstHeight) &&
					  TScalePlaneLayoutIsValid<uint8_t>(src.GetData(i), src.GetStride(i), srcWidth, srcHeight));
			if (!valid)
			{
				return false;
			}
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}

		if (format.IsType(Format::HightBitDepth))
		{
			for (size_t i = 0; i < planeCount; ++i)
			{
				uint32_t dstWidth = 0;
				uint32_t dstHeight = 0;
				uint32_t srcWidth = 0;
				uint32_t srcHeight = 0;
				GetScalePlaneDimensions(dst.GetWidth(), dst.GetHeight(), factors[i], dstWidth, dstHeight);
				GetScalePlaneDimensions(src.GetWidth(), src.GetHeight(), factors[i], srcWidth, srcHeight);
				if (format.IsType(Format::NV) && i == 1)
				{
					if (!TBicubicConvolutionInterpolate<uint16_t, 0, 2>((uint16_t *)dst.GetData(i), dst.GetStride(i), (const uint16_t *)src.GetData(i), src.GetStride(i), dstWidth, dstHeight, srcWidth, srcHeight) ||
						!TBicubicConvolutionInterpolate<uint16_t, 1, 2>((uint16_t *)dst.GetData(i), dst.GetStride(i), (const uint16_t *)src.GetData(i), src.GetStride(i), dstWidth, dstHeight, srcWidth, srcHeight))
					{
						return false;
					}
				}
				else if (!TBicubicConvolutionInterpolate<uint16_t>((uint16_t *)dst.GetData(i), dst.GetStride(i), (const uint16_t *)src.GetData(i), src.GetStride(i), dstWidth, dstHeight, srcWidth, srcHeight))
				{
					return false;
				}
			}
		}
		else
		{
			for (size_t i = 0; i < planeCount; ++i)
			{
				uint32_t dstWidth = 0;
				uint32_t dstHeight = 0;
				uint32_t srcWidth = 0;
				uint32_t srcHeight = 0;
				GetScalePlaneDimensions(dst.GetWidth(), dst.GetHeight(), factors[i], dstWidth, dstHeight);
				GetScalePlaneDimensions(src.GetWidth(), src.GetHeight(), factors[i], srcWidth, srcHeight);
				if (format.IsType(Format::NV) && i == 1)
				{
					if (!TBicubicConvolutionInterpolate<uint8_t, 0, 2>(dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i), dstWidth, dstHeight, srcWidth, srcHeight) ||
						!TBicubicConvolutionInterpolate<uint8_t, 1, 2>(dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i), dstWidth, dstHeight, srcWidth, srcHeight))
					{
						return false;
					}
				}
				else if (!TBicubicConvolutionInterpolate<uint8_t>(dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i), dstWidth, dstHeight, srcWidth, srcHeight))
				{
					return false;
				}
			}
		}
		return true;
	}
	else if (format == Format::RGBA8 || format == Format::BGRA8)
	{
		if (!TScalePlaneLayoutIsValid<uint8_t, 3, 4>(dst.GetData(0), dst.GetStride(0), dst.GetWidth(), dst.GetHeight()) ||
			!TScalePlaneLayoutIsValid<uint8_t, 3, 4>(src.GetData(0), src.GetStride(0), src.GetWidth(), src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TBicubicConvolutionInterpolate<uint8_t, 0, 4>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint8_t, 1, 4>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint8_t, 2, 4>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint8_t, 3, 4>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight());
	}
	else if (format == Format::RGBA16 || format == Format::R16G16B16A16_UINT)
	{
		if (!TScalePlaneLayoutIsValid<uint16_t, 3, 4>((const uint16_t *)dst.GetData(0), dst.GetStride(0), dst.GetWidth(), dst.GetHeight()) ||
			!TScalePlaneLayoutIsValid<uint16_t, 3, 4>((const uint16_t *)src.GetData(0), src.GetStride(0), src.GetWidth(), src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TBicubicConvolutionInterpolate<uint16_t, 0, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint16_t, 1, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint16_t, 2, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint16_t, 3, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight());
	}
	else if (format == Format::R8G8B8_UNORM || format == Format::B8G8R8_UNORM)
	{
		if (!TScalePlaneLayoutIsValid<uint8_t, 2, 3>(dst.GetData(0), dst.GetStride(0), dst.GetWidth(), dst.GetHeight()) ||
			!TScalePlaneLayoutIsValid<uint8_t, 2, 3>(src.GetData(0), src.GetStride(0), src.GetWidth(), src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TBicubicConvolutionInterpolate<uint8_t, 0, 3>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint8_t, 1, 3>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()) &&
			TBicubicConvolutionInterpolate<uint8_t, 2, 3>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight());
	}

	return false;
}

template <class T, size_t offset = 0, size_t elements = 1>
bool TNearestInterpolateLayoutIsValid(const T *dst, size_t dstStride, const T *src, size_t srcStride, uint32_t dstWidth, uint32_t dstHeight, uint32_t srcWidth, uint32_t srcHeight)
{
	return TScalePlaneLayoutIsValid<T, offset, elements>(dst, dstStride, dstWidth, dstHeight) &&
		TScalePlaneLayoutIsValid<T, offset, elements>(src, srcStride, srcWidth, srcHeight);
}

template <class T, size_t elements = 1>
bool TNearestInterpolate(T *dst, size_t dstStride, const T *src, size_t srcStride, uint32_t dstWidth, uint32_t dstHeight, uint32_t srcWidth, uint32_t srcHeight)
{
	if (!TNearestInterpolateLayoutIsValid<T, elements - 1, elements>(dst, dstStride, src, srcStride, dstWidth, dstHeight, srcWidth, srcHeight))
	{
		return false;
	}

	constexpr size_t pixelBytes = sizeof(T) * elements;
	const size_t rowBytes = size_t(dstWidth) * pixelBytes;
	const auto dstBegin = reinterpret_cast<std::uintptr_t>(dst);
	const auto srcBegin = reinterpret_cast<std::uintptr_t>(src);
	const size_t dstSpan = (dstHeight - 1) * dstStride + rowBytes;
	const size_t srcSpan = (srcHeight - 1) * srcStride + size_t(srcWidth) * pixelBytes;
	const bool overlaps = dstBegin < srcBegin ? srcBegin - dstBegin < dstSpan : dstBegin - srcBegin < srcSpan;
	auto *dstBytes = reinterpret_cast<uint8_t *>(dst);
	const auto *srcBytes = reinterpret_cast<const uint8_t *>(src);

	if (!overlaps && dstWidth == srcWidth)
	{
		for (uint32_t y = 0; y < dstHeight; ++y)
		{
			const size_t srcY = uint64_t(y) * srcHeight / dstHeight;
			std::memcpy(dstBytes + y * dstStride, srcBytes + srcY * srcStride, rowBytes);
		}
		return true;
	}

	uint32_t localIndices[512];
	std::unique_ptr<uint32_t[]> storage;
	uint32_t *indices = nullptr;
	if (!overlaps && dstWidth <= 65536)
	{
		if (dstWidth > sizeof(localIndices) / sizeof(localIndices[0]))
		{
			storage.reset(new (std::nothrow) uint32_t[dstWidth]);
			indices = storage.get();
		}
		else
		{
			indices = localIndices;
		}
	}
	if (!indices)
	{
		for (size_t channel = 0; channel < elements; ++channel)
		{
			for (uint32_t y = 0; y < dstHeight; ++y)
			{
				const size_t srcY = uint64_t(y) * srcHeight / dstHeight;
				T *dstRow = dst + y * (dstStride / sizeof(T));
				const T *srcRow = src + srcY * (srcStride / sizeof(T));
				for (uint32_t x = 0; x < dstWidth; ++x)
				{
					const size_t srcX = uint64_t(x) * srcWidth / dstWidth;
					dstRow[size_t(x) * elements + channel] = srcRow[srcX * elements + channel];
				}
			}
		}
		return true;
	}

	for (uint32_t x = 0; x < dstWidth; ++x)
	{
		indices[x] = static_cast<uint32_t>(uint64_t(x) * srcWidth / dstWidth);
	}
	if constexpr (pixelBytes == 4 || pixelBytes == 8)
	{
		if (ScaleSimd::GatherRows(dstBytes, dstStride, srcBytes, srcStride, dstWidth, dstHeight, srcWidth, srcHeight, pixelBytes, indices))
		{
			return true;
		}
	}

	for (uint32_t y = 0; y < dstHeight; ++y)
	{
		const size_t srcY = uint64_t(y) * srcHeight / dstHeight;
		auto *dstRow = dstBytes + y * dstStride;
		const auto *srcRow = srcBytes + srcY * srcStride;
		for (uint32_t x = 0; x < dstWidth; ++x)
		{
			std::memcpy(dstRow + size_t(x) * pixelBytes, srcRow + size_t(indices[x]) * pixelBytes, pixelBytes);
		}
	}
	return true;
}

bool NearestInterpolate(Picture &dst, const Picture &src)
{
	if (!dst || !src ||
		dst.GetWidth() == 0 || dst.GetHeight() == 0 ||
		src.GetWidth() == 0 || src.GetHeight() == 0 ||
		dst.GetFormat() != src.GetFormat() ||
		dst.GetMemoryType() != PictureMemoryType::System ||
		src.GetMemoryType() != PictureMemoryType::System)
	{
		return false;
	}
	SamplingFactor factors[SamplingFactor::kMaxSublayer] = {};
	GetSamplingFactor(src.GetFormat(), factors);

	const Format format = src.GetFormat();

	if (format == Format::Y210 || format == Format::Y216)
	{
		const uint32_t dstPackedWidth = dst.GetWidth() / 2 + dst.GetWidth() % 2;
		const uint32_t srcPackedWidth = src.GetWidth() / 2 + src.GetWidth() % 2;
		if (!TNearestInterpolateLayoutIsValid<uint64_t>(
			(const uint64_t *)dst.GetData(0), dst.GetStride(0),
			(const uint64_t *)src.GetData(0), src.GetStride(0),
			dstPackedWidth, dst.GetHeight(), srcPackedWidth, src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TNearestInterpolate<uint64_t>(
			(uint64_t *)dst.GetData(0), dst.GetStride(0),
			(const uint64_t *)src.GetData(0), src.GetStride(0),
			dstPackedWidth, dst.GetHeight(), srcPackedWidth, src.GetHeight());
	}
	else if (format.IsType(Format::YUV))
	{
		if (format.IsType(Format::YUYV))
		{
			return false;
		}

		const size_t planeCount = GetScalePlaneCount(format);
		uint32_t dstPlaneWidths[SamplingFactor::kMaxSublayer] = {};
		uint32_t dstPlaneHeights[SamplingFactor::kMaxSublayer] = {};
		uint32_t srcPlaneWidths[SamplingFactor::kMaxSublayer] = {};
		uint32_t srcPlaneHeights[SamplingFactor::kMaxSublayer] = {};
		for (size_t i = 0; i < planeCount; ++i)
		{
			if (!GetScalePlaneDimensions(dst.GetWidth(), dst.GetHeight(), factors[i], dstPlaneWidths[i], dstPlaneHeights[i]) ||
				!GetScalePlaneDimensions(src.GetWidth(), src.GetHeight(), factors[i], srcPlaneWidths[i], srcPlaneHeights[i]))
			{
				return false;
			}

			const bool interleavedChroma = format.IsType(Format::NV) && i == 1;
			const bool valid = format.IsType(Format::HightBitDepth)
				? (interleavedChroma
					? TNearestInterpolateLayoutIsValid<uint16_t, 1, 2>(
						(const uint16_t *)dst.GetData(i), dst.GetStride(i),
						(const uint16_t *)src.GetData(i), src.GetStride(i),
						dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i])
					: TNearestInterpolateLayoutIsValid<uint16_t>(
						(const uint16_t *)dst.GetData(i), dst.GetStride(i),
						(const uint16_t *)src.GetData(i), src.GetStride(i),
						dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i]))
				: (interleavedChroma
					? TNearestInterpolateLayoutIsValid<uint8_t, 1, 2>(
						dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i),
						dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i])
					: TNearestInterpolateLayoutIsValid<uint8_t>(
						dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i),
						dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i]));
			if (!valid)
			{
				return false;
			}
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}

		if (format.IsType(Format::HightBitDepth))
		{
			for (size_t i = 0; i < planeCount; ++i)
			{
				uint16_t *pDst = (uint16_t *)dst.GetData(i);
				const uint16_t *pSrc = (const uint16_t *) src.GetData(i);
				if (format.IsType(Format::NV) && i == 1)
				{
					if (!TNearestInterpolate<uint16_t, 2>(pDst, dst.GetStride(i), pSrc, src.GetStride(i), dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i]))
					{
						return false;
					}
				}
				else if (!TNearestInterpolate<uint16_t>(pDst, dst.GetStride(i), pSrc, src.GetStride(i), dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i]))
				{
					return false;
				}
			}
		}
		else
		{
			for (size_t i = 0; i < planeCount; ++i)
			{
				if (format.IsType(Format::NV) && i == 1)
				{
					if (!TNearestInterpolate<uint8_t, 2>(dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i), dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i]))
					{
						return false;
					}
				}
				else if (!TNearestInterpolate<uint8_t>(dst.GetData(i), dst.GetStride(i), src.GetData(i), src.GetStride(i), dstPlaneWidths[i], dstPlaneHeights[i], srcPlaneWidths[i], srcPlaneHeights[i]))
				{
					return false;
				}
			}
		}
		return true;
	}
	else if (format == Format::RGBA8 || format == Format::BGRA8)
	{
		if (!TNearestInterpolateLayoutIsValid<uint8_t, 3, 4>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TNearestInterpolate<uint8_t, 4>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight());
	}
	else if (format == Format::RGBA16 || format == Format::R16G16B16A16_UINT)
	{
		if (!TNearestInterpolateLayoutIsValid<uint16_t, 3, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TNearestInterpolate<uint16_t, 4>((uint16_t *)dst.GetData(0), dst.GetStride(0), (const uint16_t *)src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight());
	}
	else if (format == Format::R8G8B8_UNORM || format == Format::B8G8R8_UNORM)
	{
		if (!TNearestInterpolateLayoutIsValid<uint8_t, 2, 3>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight()))
		{
			return false;
		}
		if (dst.GetIObject() == src.GetIObject())
		{
			return true;
		}
		return TNearestInterpolate<uint8_t, 3>(dst.GetData(0), dst.GetStride(0), src.GetData(0), src.GetStride(0), dst.GetWidth(), dst.GetHeight(), src.GetWidth(), src.GetHeight());
	}

	return false;
}

template <size_t elements = 1>
bool TScaleTo8Bits(uint8_t *dst, size_t dstStride, const uint16_t *src, size_t srcStride, uint32_t width, uint32_t height, int shift)
{
	static_assert(elements > 0);
	if (!TScalePlaneLayoutIsValid<uint8_t, elements - 1, elements>(dst, dstStride, width, height) ||
		!TScalePlaneLayoutIsValid<uint16_t, elements - 1, elements>(src, srcStride, width, height))
	{
		return false;
	}

	if (ScaleSimd::ReduceDepth(dst, dstStride, src, srcStride, size_t(width) * elements, height, shift))
		return true;

	const size_t sourceStride = srcStride / sizeof(uint16_t);
	for (uint32_t y = 0; y < height; ++y)
	{
		uint8_t *dstRow = dst + size_t(y) * dstStride;
		const uint16_t *srcRow = src + size_t(y) * sourceStride;
		for (uint32_t x = 0; x < width; ++x)
		{
			for (size_t component = 0; component < elements; ++component)
			{
				dstRow[size_t(x) * elements + component] = static_cast<uint8_t>(srcRow[size_t(x) * elements + component] >> shift);
			}
		}
	}

	return true;
}

static bool Get8BitScaleFormat(Format source, Format &destination, int &shift)
{
	shift = 8;
	if (source == Format::R16G16B16A16_UNORM || source == Format::R16G16B16A16_UINT)
	{
		destination = Format::RGBA8;
		return true;
	}

	if (source.IsType(Format::YUV) && !source.IsType(Format::YUYV))
	{
		if (source.IsType(Format::_10Bits))
		{
			shift = 2;
		}
		else if (source.IsType(Format::_12Bits))
		{
			shift = 4;
		}

		if (source == Format::YUV420P10 || source == Format::YUV420P12 || source == Format::YUV420P16)
		{
			destination = Format::YUV420P;
			return true;
		}
		if (source == Format::YUV422P10 || source == Format::YUV422P12 || source == Format::YUV422P16)
		{
			destination = Format::YUV422P;
			return true;
		}
		if (source == Format::YUV444P10 || source == Format::YUV444P12 || source == Format::YUV444P16)
		{
			destination = Format::YUV444P;
			return true;
		}
		if (source == Format::P010 || source == Format::P012 || source == Format::P016)
		{
			destination = Format::NV12;
			return true;
		}
	}

	return false;
}

bool ScaleTo8Bits(Picture &dst, const Picture &src)
{
	if (!dst || !src ||
		dst.GetWidth() == 0 || dst.GetHeight() == 0 ||
		src.GetWidth() == 0 || src.GetHeight() == 0 ||
		dst.GetWidth() != src.GetWidth() || dst.GetHeight() != src.GetHeight() ||
		dst.GetMemoryType() != PictureMemoryType::System ||
		src.GetMemoryType() != PictureMemoryType::System)
	{
		return false;
	}

	const Format format = src.GetFormat();
	Format destination;
	int shift = 0;
	if (!Get8BitScaleFormat(format, destination, shift) || dst.GetFormat() != destination)
	{
		return false;
	}

	SamplingFactor factors[SamplingFactor::kMaxSublayer] = {};
	GetSamplingFactor(format, factors);
	const size_t planeCount = format.IsType(Format::NV) ? 2 : (format.IsType(Format::YUV) ? 3 : 1);
	uint32_t planeWidths[SamplingFactor::kMaxSublayer] = {};
	uint32_t planeHeights[SamplingFactor::kMaxSublayer] = {};

	for (size_t i = 0; i < planeCount; ++i)
	{
		if (!GetScalePlaneDimensions(src.GetWidth(), src.GetHeight(), factors[i], planeWidths[i], planeHeights[i]))
		{
			return false;
		}

		const bool rgba = !format.IsType(Format::YUV);
		const bool interleavedChroma = format.IsType(Format::NV) && i == 1;
		const bool valid = rgba
			? (TScalePlaneLayoutIsValid<uint8_t, 3, 4>(dst.GetData(i), dst.GetStride(i), planeWidths[i], planeHeights[i]) &&
			   TScalePlaneLayoutIsValid<uint16_t, 3, 4>((const uint16_t *)src.GetData(i), src.GetStride(i), planeWidths[i], planeHeights[i]))
			: (interleavedChroma
				? (TScalePlaneLayoutIsValid<uint8_t, 1, 2>(dst.GetData(i), dst.GetStride(i), planeWidths[i], planeHeights[i]) &&
				   TScalePlaneLayoutIsValid<uint16_t, 1, 2>((const uint16_t *)src.GetData(i), src.GetStride(i), planeWidths[i], planeHeights[i]))
				: (TScalePlaneLayoutIsValid<uint8_t>(dst.GetData(i), dst.GetStride(i), planeWidths[i], planeHeights[i]) &&
				   TScalePlaneLayoutIsValid<uint16_t>((const uint16_t *)src.GetData(i), src.GetStride(i), planeWidths[i], planeHeights[i])));
		if (!valid)
		{
			return false;
		}
	}

	for (size_t i = 0; i < planeCount; ++i)
	{
		const bool rgba = !format.IsType(Format::YUV);
		const bool interleavedChroma = format.IsType(Format::NV) && i == 1;
		bool converted = false;
		if (rgba)
		{
			converted = TScaleTo8Bits<4>(dst.GetData(i), dst.GetStride(i), (const uint16_t *)src.GetData(i), src.GetStride(i), planeWidths[i], planeHeights[i], shift);
		}
		else if (interleavedChroma)
		{
			converted = TScaleTo8Bits<2>(dst.GetData(i), dst.GetStride(i), (const uint16_t *)src.GetData(i), src.GetStride(i), planeWidths[i], planeHeights[i], shift);
		}
		else
		{
			converted = TScaleTo8Bits<1>(dst.GetData(i), dst.GetStride(i), (const uint16_t *)src.GetData(i), src.GetStride(i), planeWidths[i], planeHeights[i], shift);
		}
		if (!converted)
		{
			return false;
		}
	}

	return true;
}

Picture RGBA8ToYUV420P(const Picture &picture)
{
	if (!picture || picture.GetFormat() != Format::RGBA8 ||
		picture.GetWidth() == 0 || picture.GetHeight() == 0 ||
		picture.GetMemoryType() != PictureMemoryType::System ||
		(picture.GetWidth() & 1) != 0 || (picture.GetHeight() & 1) != 0)
	{
		return {};
	}

	const uint32_t width = picture.GetWidth();
	const uint32_t height = picture.GetHeight();
	if (!TScalePlaneLayoutIsValid<uint8_t, 3, 4>(picture.GetData(0), picture.GetStride(0), width, height))
	{
		return {};
	}

	Picture dst{width, height, Format::YUV420P, true};
	if (!dst ||
		!TScalePlaneLayoutIsValid<uint8_t>(dst.GetData(0), dst.GetStride(0), width, height) ||
		!TScalePlaneLayoutIsValid<uint8_t>(dst.GetData(1), dst.GetStride(1), width / 2, height / 2) ||
		!TScalePlaneLayoutIsValid<uint8_t>(dst.GetData(2), dst.GetStride(2), width / 2, height / 2))
	{
		return {};
	}

	const uint8_t *src = picture.GetData();
	const size_t texelSize = picture.GetFormat().GetTexelSize();
	const uint32_t chromaWidth = width / 2;
	const uint32_t chromaHeight = height / 2;
	for (uint32_t y = 0; y < chromaHeight; ++y)
	{
		for (uint32_t x = 0; x < chromaWidth; ++x)
		{
			const uint8_t *rgba00 = &src[(size_t(y) * 2    ) * picture.GetStride(0) + (size_t(x) * 2    ) * texelSize];
			const uint8_t *rgba01 = &src[(size_t(y) * 2    ) * picture.GetStride(0) + (size_t(x) * 2 + 1) * texelSize];
			const uint8_t *rgba10 = &src[(size_t(y) * 2 + 1) * picture.GetStride(0) + (size_t(x) * 2    ) * texelSize];
			const uint8_t *rgba11 = &src[(size_t(y) * 2 + 1) * picture.GetStride(0) + (size_t(x) * 2 + 1) * texelSize];
			uint8_t &Y00    = dst.GetData(0)[(y * 2    ) * dst.GetStride(0) + x * 2];
			uint8_t &Y01    = dst.GetData(0)[(y * 2    ) * dst.GetStride(0) + x * 2 + 1];
			uint8_t &Y10    = dst.GetData(0)[(y * 2 + 1) * dst.GetStride(0) + x * 2];
			uint8_t &Y11    = dst.GetData(0)[(y * 2 + 1) * dst.GetStride(0) + x * 2 + 1];
			uint8_t &U      = dst.GetData(1)[y * dst.GetStride(1) + x];
			uint8_t &V      = dst.GetData(2)[y * dst.GetStride(2) + x];

			const int y00 = static_cast<int>((0.299f * rgba00[0]) + (0.587f * rgba00[1]) + (0.114f * rgba00[2]));
			const int y01 = static_cast<int>((0.299f * rgba01[0]) + (0.587f * rgba01[1]) + (0.114f * rgba01[2]));
			const int y10 = static_cast<int>((0.299f * rgba10[0]) + (0.587f * rgba10[1]) + (0.114f * rgba10[2]));
			const int y11 = static_cast<int>((0.299f * rgba11[0]) + (0.587f * rgba11[1]) + (0.114f * rgba11[2]));

			Y00 = static_cast<uint8_t>(std::clamp(y00, 0, 255));
			Y01 = static_cast<uint8_t>(std::clamp(y01, 0, 255));
			Y10 = static_cast<uint8_t>(std::clamp(y10, 0, 255));
			Y11 = static_cast<uint8_t>(std::clamp(y11, 0, 255));

			const int r = (rgba00[0] + rgba01[0] + rgba10[0] + rgba11[0]) >> 2;
			const int b = (rgba00[2] + rgba01[2] + rgba10[2] + rgba11[2]) >> 2;
			const int yValue = (y00 + y01 + y10 + y11) >> 2;
			U = static_cast<uint8_t>(std::clamp(static_cast<int>(0.492f * (b - yValue) + 128), 0, 255));
			V = static_cast<uint8_t>(std::clamp(static_cast<int>(0.877f * (r - yValue) + 128), 0, 255));
		}
	}

	return dst;
}

}
}
