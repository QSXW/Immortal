#pragma once

#include "Common.h"
#include <type_traits>

namespace Immortal
{
namespace Vulkan
{

template <class T>
Anonymous ToAnonymousHandle(T nativeHandle)
{
	if constexpr (std::is_pointer_v<T>)
	{
		return static_cast<Anonymous>(nativeHandle);
	}
	else
	{
		return reinterpret_cast<Anonymous>(static_cast<uintptr_t>(nativeHandle));
	}
}

template <class T>
class Handle
{
public:
    VKCPP_SWAPPABLE(Handle)

public:
    Handle(T handle = VK_NULL_HANDLE) :
        handle{handle}
    {
    }

    operator T() const
    {
        return handle;
    }

    bool operator!() const
	{
		return handle == VK_NULL_HANDLE;
	}

    void Swap(Handle &other)
    {
        std::swap(handle, other.handle);
    }

protected:
    T handle;
};

}
}
