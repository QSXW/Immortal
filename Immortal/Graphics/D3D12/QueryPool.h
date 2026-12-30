#pragma once

#include "Common.h"
#include "Graphics/QueryPool.h"

namespace Immortal
{
namespace D3D12
{

class Device;
class IMMORTAL_API QueryPool : public SuperQueryPool
{
public:
    using Primitive = ID3D12QueryHeap;
    D3D12_OPERATOR_HANDLE()

public:
    QueryPool(Device *device, Type type, uint32_t count);

    virtual ~QueryPool() override;

    virtual Anonymous GetBackendHandle() const override
    {
        return (Anonymous)handle.Get();
    }
};

}
}
