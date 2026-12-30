#pragma once

#include "Common.h"
#include "Graphics/BufferView.h"
#include "Format.h"
#include "Descriptor.h"
#include "Handle.h"

namespace Immortal
{
namespace D3D12
{

class Device;
class Buffer;
class DescriptorHeap;
class IMMORTAL_API BufferView : public SuperBufferView, public NonDispatchableHandle
{
public:
    BufferView(Device *device, Buffer *buffer, Format format);

    BufferView(Device *device, Buffer *buffer, uint32_t byteStride);

	BufferView(Device *device, Buffer *buffer, const BufferViewDescription &description);

    virtual ~BufferView() override;

	virtual Anonymous GetBackendHandle(ViewUsage usage = ViewUsage::ShaderRead) const override
	{
		D3D12_CPU_DESCRIPTOR_HANDLE nativeHandle{};
		if (usage == ViewUsage::ShaderRead)
		{
			nativeHandle = GetShaderResourceView();
		}
		else if (usage == ViewUsage::ShaderWrite)
		{
			nativeHandle = GetUnorderedAccessView();
		}
		return reinterpret_cast<Anonymous>(nativeHandle.ptr);
	}

public:
	void Create(Buffer *buffer, Format format, uint32_t byteStride);

public:
    D3D12_CPU_DESCRIPTOR_HANDLE GetDescriptor(D3D12_DESCRIPTOR_RANGE_TYPE type) const
    {
		if (type == D3D12_DESCRIPTOR_RANGE_TYPE_SRV)
        {
			return GetShaderResourceView();
        }
		if (type == D3D12_DESCRIPTOR_RANGE_TYPE_UAV)
		{
			return GetUnorderedAccessView();
		}
        return {};
    }

	D3D12_CPU_DESCRIPTOR_HANDLE GetShaderResourceView() const
	{
		if (Supports(ViewUsage::ShaderRead))
		{
			return descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_SRV];
		}
		return {};
	}

	D3D12_CPU_DESCRIPTOR_HANDLE GetUnorderedAccessView() const
	{
		if (Supports(ViewUsage::ShaderWrite))
		{
			return descriptor[D3D12_DESCRIPTOR_RANGE_TYPE_UAV];
		}
		return {};
	}

public:
    Descriptor descriptor;

    DescriptorHeap *descriptorHeap;
};

}
}
