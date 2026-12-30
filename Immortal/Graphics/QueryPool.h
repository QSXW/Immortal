#pragma once

#include "Core.h"
#include "Types.h"
#include "Shared/IObject.h"

#include <utility>

namespace Immortal
{

class IMMORTAL_API QueryPool : public IObject
{
public:
    using Type = QueryType;

public:
    virtual ~QueryPool() = default;

    /**
     * @brief Get the backend query-pool handle.
     */
    virtual Anonymous GetBackendHandle() const = 0;

    Type GetType() const
    {
        return type;
    }

    uint32_t GetCount() const
    {
        return count;
    }

    uint32_t GetQueryCount() const
    {
        return count;
    }

protected:
    QueryPool(Type type, uint32_t count) :
        type{ type },
        count{ count }
    {
    }

    void Swap(QueryPool &other)
    {
        std::swap(type, other.type);
        std::swap(count, other.count);
    }

    Type type;
    uint32_t count;
};

using SuperQueryPool = QueryPool;

}
