#include "Texture.h"

#include "Device.h"
#include "Buffer.h"

namespace Immortal
{
namespace D3D11
{

static DXGI_FORMAT GetResourceFormat(DXGI_FORMAT format)
{
	switch (format)
	{
	case DXGI_FORMAT_D32_FLOAT:
		return DXGI_FORMAT_R32_TYPELESS;
	case DXGI_FORMAT_D24_UNORM_S8_UINT:
		return DXGI_FORMAT_R24G8_TYPELESS;
	case DXGI_FORMAT_D16_UNORM:
		return DXGI_FORMAT_R16_TYPELESS;
	default:
		return format;
	}
}

static DXGI_FORMAT GetShaderResourceFormat(DXGI_FORMAT format)
{
	switch (format)
	{
	case DXGI_FORMAT_R32_TYPELESS:
		return DXGI_FORMAT_R32_FLOAT;
	case DXGI_FORMAT_R24G8_TYPELESS:
		return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	case DXGI_FORMAT_R16_TYPELESS:
		return DXGI_FORMAT_R16_UNORM;
	default:
		return format;
	}
}

static DXGI_FORMAT GetDepthStencilFormat(DXGI_FORMAT format)
{
	switch (format)
	{
	case DXGI_FORMAT_R32_TYPELESS:
		return DXGI_FORMAT_D32_FLOAT;
	case DXGI_FORMAT_R24G8_TYPELESS:
		return DXGI_FORMAT_D24_UNORM_S8_UINT;
	case DXGI_FORMAT_R16_TYPELESS:
		return DXGI_FORMAT_D16_UNORM;
	default:
		return format;
	}
}

static inline uint32_t GetUsage(TextureType type)
{
	uint32_t usage = D3D11_BIND_SHADER_RESOURCE;
	if (type & TextureType::DepthStencilAttachment)
	{
		usage |= D3D11_BIND_DEPTH_STENCIL;
	}
	if (type & TextureType::ColorAttachment)
	{
		usage |= D3D11_BIND_RENDER_TARGET;
	}
	if (type & TextureType::Storage)
	{
		usage |= D3D11_BIND_UNORDERED_ACCESS;
	}

	return usage;
}

Texture::Texture(Device *device) :
    NonDispatchableHandle{ device }
{

}

Texture::Texture(Device *device, Format format, uint32_t width, uint32_t height, uint16_t mipLevels, uint16_t arrayLayers, TextureType type, uint32_t sampleCount) :
    NonDispatchableHandle{ device }
{
	sampleCount = std::max(sampleCount, 1u);
	if (sampleCount > 1)
	{
		mipLevels = 1;
	}
	SetMeta(format, width, height, mipLevels, arrayLayers);
	D3D11_TEXTURE2D_DESC desc = {
		.Width          = width,
		.Height         = height,
		.MipLevels      = mipLevels,
		.ArraySize      = arrayLayers,
		.Format         = GetResourceFormat(format),
		.SampleDesc     = { .Count = sampleCount, .Quality = 0, },
		.Usage          = D3D11_USAGE_DEFAULT,
		.BindFlags      = GetUsage(type),
		.CPUAccessFlags = 0,
		.MiscFlags      = (mipLevels > 1 ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0U) |
		                  (arrayLayers == 6 ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0U),
    };

	if (mipLevels > 1)
	{
		desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
	}

    Check(device->CreateTexture2D(&desc, nullptr, &handle));

	ConstructResourceView();
}

Texture::Texture(Device *device, ComPtr<ID3D11Texture2D> pTexture) :
    NonDispatchableHandle{ device },
    handle{ pTexture }
{
	D3D11_TEXTURE2D_DESC desc{};
	handle->GetDesc(&desc);
	SetMeta(Format::None, desc.Width, desc.Height, desc.MipLevels, desc.ArraySize);
	ConstructResourceView();
}

Texture::~Texture()
{
	handle.Reset();
}

void Texture::ConstructResourceView()
{
	D3D11_TEXTURE2D_DESC desc{};
	handle->GetDesc(&desc);

	if (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE)
	{
		D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {
			.Format        = GetShaderResourceFormat(desc.Format),
			.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
			.Texture2D     = { .MostDetailedMip = 0, .MipLevels = desc.MipLevels, }
		};
		if (desc.SampleDesc.Count > 1)
		{
			if (desc.ArraySize > 1)
			{
				viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY;
				viewDesc.Texture2DMSArray = { .FirstArraySlice = 0, .ArraySize = desc.ArraySize };
			}
			else
			{
				viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
				viewDesc.Texture2DMS = {};
			}
		}
		else if (desc.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE)
		{
			viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
			viewDesc.TextureCube = { .MostDetailedMip = 0, .MipLevels = desc.MipLevels };
		}
		else if (desc.ArraySize > 1)
		{
			viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
			viewDesc.Texture2DArray = {
				.MostDetailedMip = 0,
				.MipLevels = desc.MipLevels,
				.FirstArraySlice = 0,
				.ArraySize = desc.ArraySize,
			};
		}

		Check(device->CreateShaderResourceView(handle.Get(), &viewDesc, descriptor.AddressOf()));
	}
	if (desc.BindFlags & D3D11_BIND_RENDER_TARGET)
	{
		D3D11_RENDER_TARGET_VIEW_DESC viewDesc = {
			.Format        = desc.Format,
			.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
			.Texture2D     = { .MipSlice = 0 }
		};
		if (desc.SampleDesc.Count > 1)
		{
			if (desc.ArraySize > 1)
			{
				viewDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY;
				viewDesc.Texture2DMSArray = { .FirstArraySlice = 0, .ArraySize = desc.ArraySize };
			}
			else
			{
				viewDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DMS;
				viewDesc.Texture2DMS = {};
			}
		}
		else if (desc.ArraySize > 1)
		{
			viewDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
			viewDesc.Texture2DArray = { .MipSlice = 0, .FirstArraySlice = 0, .ArraySize = desc.ArraySize };
		}

		Check(device->CreateRenderTargetView(handle.Get(), &viewDesc, rtv.AddressOf()));
	}
	if (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL)
	{
		D3D11_DEPTH_STENCIL_VIEW_DESC viewDesc = {
		    .Format        = GetDepthStencilFormat(desc.Format),
		    .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
		    .Texture2D     = { .MipSlice = 0 }
		};
		if (desc.SampleDesc.Count > 1)
		{
			if (desc.ArraySize > 1)
			{
				viewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY;
				viewDesc.Texture2DMSArray = { .FirstArraySlice = 0, .ArraySize = desc.ArraySize };
			}
			else
			{
				viewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
				viewDesc.Texture2DMS = {};
			}
		}
		else if (desc.ArraySize > 1)
		{
			viewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
			viewDesc.Texture2DArray = { .MipSlice = 0, .FirstArraySlice = 0, .ArraySize = desc.ArraySize };
		}

		Check(device->CreateDepthStencilView(handle.Get(), &viewDesc, dsv.AddressOf()));
	}
	if (desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS)
	{
		D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc = {
			.Format        = desc.Format,
			.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D,
			.Texture2D = { .MipSlice = 0 },
		};
		if (desc.ArraySize > 1)
		{
			uavDesc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
			uavDesc.Texture2DArray = { .MipSlice = 0, .FirstArraySlice = 0, .ArraySize = desc.ArraySize };
		}

		Check(device->CreateUnorderedAccessView(handle.Get(), &uavDesc, uav.AddressOf()));
	}
}

}
}
