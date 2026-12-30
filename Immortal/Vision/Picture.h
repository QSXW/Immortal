#pragma once

#include "Core.h"
#include "Graphics/Format.h"
#include "Graphics/Texture.h"
#include "Shared/IObject.h"
#include "Memory/MemoryResource.h"
#include "Math/Math.h"
#include "Types.h"
#include <cstddef>
#include <functional>
#include <vector>

namespace Immortal
{

namespace Vision
{

enum class PictureMemoryType
{
    System,
    Device
};

class Picture;
class IMMORTAL_API SharedPictureData : public IObject
{
public:
    friend class Picture;
    SL_SWAPPABLE(SharedPictureData)

    static constexpr size_t kInlineDataPointers = 8;

public:
	SharedPictureData(Format format = Format::None, uint32_t width = 0, uint32_t height = 0, uint32_t stride = 0, bool allocate = false, MemoryResource *memoryResource = nullptr, std::initializer_list<PropertyType> &&types = {});

    SharedPictureData(Texture *texture);

    ~SharedPictureData();

    void SetRelease(std::function<void(void *)> &&func);

    void Swap(SharedPictureData &other);

    BaseProperty *AllocateProperty(PropertyType type);

    BaseProperty *GetProperty(PropertyType type) const;

protected:
    void SetDataCount(size_t count);

    uint8_t                     *data[kInlineDataPointers];
    uint32_t                    stride[kInlineDataPointers];
    std::vector<uint8_t *>      extendedData;
    std::vector<uint32_t>       extendedStride;
    size_t                      dataCount;
    uint8_t                     *nullData;
    Format                       format;
    uint32_t                     width;
    uint32_t                     height;
    uint32_t                     sampleRate;
	PictureFlags                 flags;
    int64_t                      timestamp;
	Rational                     timebase;
    Rational                     sampleAspectRatio;
    PictureMemoryType            memoryType;
	ColorSpace                   colorSpace;
	ColorTransferCharacteristic  trc;
    std::function<void(void *)>  release;
    MemoryResource              *memoryResource;
    AAllocator<uint8_t>          allocator;
	std::vector<BaseProperty *>  properties;
};

class IMMORTAL_API Picture
{
public:
    Picture();

    Picture(uint32_t width, uint32_t height, Format format, bool allocated = false, std::initializer_list<PropertyType> &&types = {});

    Picture(Texture *texture);

    template <class T>
    Picture(T width, T height, Format format, bool allocated = false) :
        Picture{ (uint32_t)width, (uint32_t)height, format, allocated }
    {

    }

    operator bool() const
    {
        return !!shared;
    }

    bool operator!=(const Picture &other)
    {
		return shared != other.shared;
    }

    void SetRelease(std::function<void(void*)> &&func)
    {
        shared->SetRelease(std::move(func));
    }

    auto &GetData(size_t index = 0) const
    {
        if (!shared->extendedData.empty())
        {
            return index < shared->extendedData.size()
                ? shared->extendedData[index]
                : shared->nullData;
        }

        return index < SharedPictureData::kInlineDataPointers
            ? shared->data[index]
            : shared->nullData;
    }

    // Returns a contiguous plane/channel pointer array, like
    // AVFrame::extended_data. The pointers are borrowed from the owning
    // Picture/AVFrame lifetime and must not be freed by the caller.
    uint8_t **GetDataArray() const
    {
        return shared->extendedData.empty()
            ? shared->data
            : shared->extendedData.data();
    }

    uint8_t **GetExtendedData() const
    {
        return GetDataArray();
    }

    const uint8_t *const *GetConstDataArray() const
    {
        return reinterpret_cast<const uint8_t *const *>(GetDataArray());
    }

    const uint8_t *const *GetConstExtendedData() const
    {
        return GetConstDataArray();
    }

    size_t GetDataCount() const
    {
        if (!shared->extendedData.empty())
        {
            return shared->extendedData.size();
        }

        size_t count = shared->dataCount;
        for (size_t i = 0; i < SharedPictureData::kInlineDataPointers; ++i)
        {
            if (shared->data[i])
            {
                count = std::max(count, i + 1);
            }
        }
        return count;
    }

    void SetDataCount(size_t count) const
    {
        shared->SetDataCount(count);
    }

    auto &GetStride() const
    {
		return shared->stride[0];
    }

    auto &operator[](size_t index) const
    {
        return GetData(index);
    }

    template <class T>
    void SetDataAt(size_t index, const T *data)
    {
        if (index >= SharedPictureData::kInlineDataPointers &&
            shared->extendedData.size() <= index)
        {
            shared->SetDataCount(index + 1);
        }

        if (!shared->extendedData.empty())
        {
            shared->extendedData[index] = (uint8_t *)data;
        }
        if (index < SharedPictureData::kInlineDataPointers)
        {
            shared->data[index] = (uint8_t *)data;
        }
        shared->dataCount = std::max(shared->dataCount, index + 1);
    }

    template <class T>
    void SetData(const T *data)
    {
        SetDataAt(0, data);
    }

    PictureMemoryType GetMemoryType() const
    {
        return shared->memoryType;
    }

    void SetMemoryType(PictureMemoryType type) const
    {
        shared->memoryType = type;
    }

    const ColorSpace &GetColorSpace() const
	{
		return shared->colorSpace;
	}

	void SetColorSpace(ColorSpace colorSpace) const
	{
		shared->colorSpace = colorSpace;
	}

    const ColorTransferCharacteristic &GetColorTransferCharacteristic() const
    {
		return shared->trc;
	}

    void SetColorTransferCharacteristic(ColorTransferCharacteristic colorTransferCharacteristic) const
    {
		shared->trc = colorTransferCharacteristic;
	}

    void SetStride(size_t index, uint32_t stride) const
    {
        if (index >= SharedPictureData::kInlineDataPointers &&
            shared->extendedStride.size() <= index)
        {
            shared->SetDataCount(index + 1);
        }

        if (!shared->extendedStride.empty())
        {
            shared->extendedStride[index] = stride;
        }
        if (index < SharedPictureData::kInlineDataPointers)
        {
            shared->stride[index] = stride;
        }
    }

    uint32_t GetStride(size_t index) const
    {
        if (!shared->extendedStride.empty())
        {
            return index < shared->extendedStride.size()
                ? shared->extendedStride[index]
                : 0;
        }

        return index < SharedPictureData::kInlineDataPointers
            ? shared->stride[index]
            : 0;
    }

    uint32_t *GetStrideArray() const
    {
        return shared->extendedStride.empty()
            ? shared->stride
            : shared->extendedStride.data();
    }

    const Format &GetFormat() const
    {
        return shared->format;
    }

    void SetFormat(const Format &format)
    {
        shared->format = format;
    }

    const uint32_t &GetWidth() const
    {
        return shared->width;
    }

    void SetWidth(uint32_t width)
    {
        shared->width = width;
    }

    const uint32_t &GetHeight() const
    {
        return shared->height;
    }

    void SetHeight(uint32_t height)
    {
        shared->height = height;
    }

    const int64_t &GetTimestamp() const
    {
        return shared->timestamp;
    }

    void SetTimestamp(int64_t timestamp) const
    {
        shared->timestamp = timestamp;
    }

    uint32_t GetSampleRate() const
    {
        return shared->sampleRate;
    }

    void SetSampleRate(uint32_t value)
    {
        shared->sampleRate = value;
    }

    const Rational &GetTimebase() const
    {
        return shared->timebase;
    }

    void SetTimebase(Rational value)
    {
        shared->timebase = value;
    }

    const Rational &GetSampleAspectRatio() const
    {
        return shared->sampleAspectRatio;
    }

    void SetSampleAspectRatio(Rational value)
    {
        shared->sampleAspectRatio = value;
    }

    float GetPixelAspectRatio() const
    {
        const Rational &sar = GetSampleAspectRatio();
        if (sar.numerator <= 0 || sar.denominator <= 0)
        {
            return 1.0f;
        }
        return (float)sar.Normalize();
    }

    float GetDisplayAspectRatio() const
    {
        if (GetHeight() == 0)
        {
            return 1.0f;
        }
        return (float)((double)GetWidth() * (double)GetPixelAspectRatio() / (double)GetHeight());
    }

    IObject *GetIObject() const
    {
        return shared.Get();
    }
    
    void SetFlags(PictureFlags flags)
    {
		shared->flags |= flags;
    }

    PictureFlags GetFlags() const
    {
		return shared->flags;
    }

	template <class T>
    T *AllocateProperty()
    {
		return (T *)shared->AllocateProperty(PropertyeTypeGetter<T>::type);
    }

    template <class T>
    T *GetProperty() const
    {
		return (T *) shared->GetProperty(PropertyeTypeGetter<T>::type);
    }

protected:
    Ref<SharedPictureData> shared;
};

}

using Picture = Vision::Picture;

}
