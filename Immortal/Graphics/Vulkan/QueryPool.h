#pragma once

#include "Common.h"
#include "Graphics/QueryPool.h"
#include "Handle.h"

namespace Immortal
{
namespace Vulkan
{

class Device;
class IMMORTAL_API QueryPool : public SuperQueryPool, public Handle<VkQueryPool>
{
public:
    VKCPP_SWAPPABLE(QueryPool)

public:
    QueryPool(Device *device = nullptr, Type type = Type::Timestamp, uint32_t count = 0);

    virtual ~QueryPool() override;

    virtual Anonymous GetBackendHandle() const override
    {
        return ToAnonymousHandle(handle);
    }

    void Swap(QueryPool &other);

private:
    Device *device;
};

}
}
