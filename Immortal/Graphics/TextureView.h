#pragma once

#include "Core.h"
#include "Shared/IObject.h"
#include "Texture.h"

namespace Immortal
{

class IMMORTAL_API TextureView : public IObject
{
public:
    virtual ~TextureView() = default;

    Texture *GetTexture() const
    {
        return texture.Get();
    }

    uint32_t GetBaseMipLevel() const
    {
        return baseMipLevel;
    }

    uint32_t GetMipLevelCount() const
    {
        return mipLevelCount;
    }

    uint32_t GetBaseArrayLayer() const
    {
        return baseArrayLayer;
    }

    uint32_t GetArrayLayerCount() const
    {
        return arrayLayerCount;
    }

protected:
    TextureView(
        Texture *texture,
        uint32_t baseMipLevel,
        uint32_t baseArrayLayer,
        uint32_t mipLevelCount,
        uint32_t arrayLayerCount) :
        texture{ texture },
        baseMipLevel{ baseMipLevel },
        mipLevelCount{ NormalizeCount(this->baseMipLevel, mipLevelCount, texture ? texture->GetMipLevels() : 0) },
        baseArrayLayer{ baseArrayLayer },
        arrayLayerCount{ NormalizeCount(this->baseArrayLayer, arrayLayerCount, texture ? texture->GetArrayLayers() : 0) }
    {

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

    uint32_t baseMipLevel;

    uint32_t mipLevelCount;

    uint32_t baseArrayLayer;

    uint32_t arrayLayerCount;
};

using SuperTextureView = TextureView;

namespace Interface
{
    using TextureView = SuperTextureView;
}

}
