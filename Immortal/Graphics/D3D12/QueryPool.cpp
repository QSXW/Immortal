#include "QueryPool.h"

#include "Device.h"

namespace Immortal
{
namespace D3D12
{

QueryPool::QueryPool(Device *device, Type type, uint32_t count) :
    SuperQueryPool{ type, count },
    handle{}
{
    if (!device || type != Type::Timestamp || count == 0)
    {
        return;
    }

    const D3D12_QUERY_HEAP_DESC description = {
        .Type     = D3D12_QUERY_HEAP_TYPE_TIMESTAMP,
        .Count    = count,
        .NodeMask = 0,
    };
    DX_CHECK(device->CreateQueryHeap(&description, handle.GetAddressOf()));
}

QueryPool::~QueryPool()
{
    handle.Reset();
}

}
}
