#pragma once

#include "Core.h"
#include "Shared/IObject.h"
#include "Texture.h"
#include "ViewDescription.h"

namespace Immortal
{

class IMMORTAL_API TextureView : public IObject
{
public:
    virtual ~TextureView() = default;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const = 0;

    Texture *GetTexture() const
    {
        return texture.Get();
    }

	const Format &GetFormat() const
	{
		return description.format;
	}

    uint32_t GetBaseMipLevel() const
    {
        return description.baseMipLevel;
    }

    uint32_t GetMipLevelCount() const
    {
        return description.mipLevelCount;
    }

    uint32_t GetBaseArrayLayer() const
    {
        return description.baseArrayLayer;
    }

    uint32_t GetArrayLayerCount() const
    {
        return description.arrayLayerCount;
	}

	ViewUsage GetUsage() const
	{
		return description.usage;
	}

	ViewUsage GetSupportedUsage() const
	{
		return supportedUsage;
	}

	bool Supports(ViewUsage usage) const
	{
		return SupportsViewUsage(supportedUsage, usage);
	}

	bool IsValid() const
	{
		return supportedUsage != ViewUsage::None;
	}

	const TextureViewDescription &GetDescription() const
	{
		return description;
    }

protected:
    TextureView(
        Texture *texture,
        uint32_t baseMipLevel,
        uint32_t baseArrayLayer,
        uint32_t mipLevelCount,
        uint32_t arrayLayerCount) :
		TextureView{ texture, TextureViewDescription{
			.baseMipLevel = baseMipLevel,
			.mipLevelCount = mipLevelCount,
			.baseArrayLayer = baseArrayLayer,
			.arrayLayerCount = arrayLayerCount,
		} }
	{

	}

	TextureView(Texture *texture, const TextureViewDescription &description) :
        texture{ texture },
		description{ description },
		supportedUsage{}
    {
		if (texture && this->description.format == Format::None)
		{
			this->description.format = texture->GetFormat();
		}
		this->description.mipLevelCount = NormalizeCount(
			this->description.baseMipLevel,
			this->description.mipLevelCount,
			texture ? texture->GetMipLevels() : 0);
		this->description.arrayLayerCount = NormalizeCount(
			this->description.baseArrayLayer,
			this->description.arrayLayerCount,
			texture ? texture->GetArrayLayers() : 0);
    }

	void AddSupportedUsage(ViewUsage usage)
	{
		supportedUsage |= usage;
	}

private:
    static uint32_t NormalizeCount(uint32_t base, uint32_t count, uint32_t total)
    {
        if (total == 0 || base >= total)
        {
            return 0;
        }

        const uint32_t remaining = total - base;
        return count == 0 || count > remaining ? remaining : count;
    }

protected:
    Ref<Texture> texture;

	TextureViewDescription description;

	ViewUsage supportedUsage;
};

using SuperTextureView = TextureView;

namespace Interface
{
    using TextureView = SuperTextureView;
}

}
