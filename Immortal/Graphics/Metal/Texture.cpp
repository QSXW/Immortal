#include "Texture.h"
#include "Device.h"

namespace Immortal
{
namespace Metal
{

Texture::Texture() :
    Super{},
    Handle<MTL::Texture>{}
{

}

Texture::Texture(Device *device, Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type) :
    Super{},
    Handle<MTL::Texture>{}
{
	SetMeta(format, width, height, mipLevels, arrayLayers);

    MTL::TextureDescriptor *descriptor = MTL::TextureDescriptor::alloc()->init();
    descriptor->setPixelFormat(format);
    descriptor->setWidth(width);
    descriptor->setHeight(height);
    descriptor->setMipmapLevelCount(mipLevels);
    descriptor->setArrayLength(arrayLayers > 1 && arrayLayers != 6 ? arrayLayers : 1);
    descriptor->setSampleCount(1);
    descriptor->setTextureType(arrayLayers == 6 ? MTL::TextureTypeCube : (arrayLayers > 1 ? MTL::TextureType2DArray : MTL::TextureType2D));
    descriptor->setAllowGPUOptimizedContents(true);

    MTL::ResourceOptions resourceOptions = MTL::ResourceStorageModePrivate;

    MTL::TextureUsage usage = MTL::TextureUsageShaderRead;
    if (type & TextureType::Storage)
    {
        usage |= MTL::TextureUsageShaderWrite;
    }
    if (type & TextureType::ColorAttachment || type & TextureType::DepthStencilAttachment)
    {
        usage |= MTL::TextureUsageRenderTarget;
    }
    descriptor->setUsage(usage);

    descriptor->setResourceOptions(resourceOptions);

    handle = device->GetHandle()->newTexture(descriptor);
    descriptor->release();
}

Texture::Texture(MTL::Texture *texture) :
    Super{},
    Handle<MTL::Texture>{ texture->retain() }
{
    uint32_t arrayLayers = uint32_t(handle->arrayLength());
    if (handle->textureType() == MTL::TextureTypeCube)
    {
        arrayLayers = 6;
    }
    else if (handle->textureType() == MTL::TextureTypeCubeArray)
    {
        arrayLayers *= 6;
    }
    SetMeta(Format::None, handle->width(), handle->height(), handle->mipmapLevelCount(), arrayLayers);
}

Texture::~Texture()
{

}

}
}
