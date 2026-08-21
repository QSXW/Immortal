#include "TextureView.h"

#include "Device.h"
#include "Texture.h"

namespace Immortal
{
namespace D3D12
{

static DXGI_FORMAT GetShaderResourceFormat(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_D32_FLOAT:
        return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_D16_UNORM:
        return DXGI_FORMAT_R16_UNORM;
    default:
        return format;
    }
}

TextureView::TextureView(
    Device *device,
    Texture *texture,
    uint32_t baseMipLevel,
    uint32_t baseArrayLayer,
    uint32_t mipLevelCount,
    uint32_t arrayLayerCount) :
    SuperTextureView{ texture, baseMipLevel, baseArrayLayer, mipLevelCount, arrayLayerCount },
    NonDispatchableHandle{ device },
    descriptor{},
    descriptorHeap{}
{
    SLASSERT(texture && "A texture view requires a valid texture");
    if (!texture)
    {
        return;
    }
	SLASSERT(GetMipLevelCount() && GetArrayLayerCount() && "A texture view requires a non-empty subresource range");
	if (!GetMipLevelCount() || !GetArrayLayerCount())
	{
		return;
	}

    descriptor = device->AllocateDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, &descriptorHeap, 2);

    const D3D12_RESOURCE_DESC resourceDesc = texture->Handle()->GetDesc();
    const uint32_t mip = GetBaseMipLevel();
    const uint32_t mipCount = GetMipLevelCount();
    const uint32_t firstLayer = GetBaseArrayLayer();
    const uint32_t layerCount = GetArrayLayerCount();

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{
        .Format = GetShaderResourceFormat(texture->GetFormat()),
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {
            .MostDetailedMip = mip,
            .MipLevels = mipCount,
            .PlaneSlice = 0,
            .ResourceMinLODClamp = 0,
        },
    };

    const bool arrayTexture = resourceDesc.DepthOrArraySize > 1;
    if (resourceDesc.SampleDesc.Count > 1)
    {
        if (arrayTexture)
        {
            srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY;
            srvDesc.Texture2DMSArray = {
                .FirstArraySlice = firstLayer,
                .ArraySize = layerCount,
            };
        }
        else
        {
            srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
            srvDesc.Texture2DMS = {};
        }
    }
    else if (layerCount == 6 && firstLayer == 0 && texture->GetArrayLayers() == 6)
    {
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        srvDesc.TextureCube = {
            .MostDetailedMip = mip,
            .MipLevels = mipCount,
            .ResourceMinLODClamp = 0,
        };
    }
    else if (arrayTexture)
    {
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        srvDesc.Texture2DArray = {
            .MostDetailedMip = mip,
            .MipLevels = mipCount,
            .FirstArraySlice = firstLayer,
            .ArraySize = layerCount,
            .PlaneSlice = 0,
            .ResourceMinLODClamp = 0,
        };
    }

    device->CreateShaderResourceView(*texture, &srvDesc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_SRV]);

    if (resourceDesc.SampleDesc.Count == 1 && (resourceDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{
            .Format = texture->GetFormat(),
            .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D,
            .Texture2D = {
                .MipSlice = mip,
                .PlaneSlice = 0,
            },
        };
        if (arrayTexture)
        {
            uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            uavDesc.Texture2DArray = {
                .MipSlice = mip,
                .FirstArraySlice = firstLayer,
                .ArraySize = layerCount,
                .PlaneSlice = 0,
            };
        }
        device->CreateUnorderedAccessView(*texture, nullptr, &uavDesc, descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_UAV]);
    }
}

TextureView::~TextureView()
{
    if (device && descriptorHeap)
    {
        device->FreeDescriptor(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, descriptorHeap, descriptor, 2);
    }
}

}
}
