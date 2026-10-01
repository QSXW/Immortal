#include "GPUEvent.h"
#include "Device.h"

#include <algorithm>

namespace Immortal
{
namespace D3D11
{

GPUEvent::GPUEvent(Device *_device) :
    device{ _device },
    value{ 0 },
    fence{},
    event{ nullptr }
{
	if (!device ||
		FAILED(device->CreateFence(fence.GetAddressOf(), 0, D3D11_FENCE_FLAG_NONE)))
	{
		static std::atomic_bool warned{ false };
		bool expected = false;
		if (warned.compare_exchange_strong(expected, true))
		{
			LOG::WARN("D3D11 fence support is unavailable; GPU completion tracking is disabled.");
		}
		fence.Reset();
		return;
	}

	event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	if (!event)
	{
		LOG::ERR("D3D11 failed to allocate a GPU fence completion event.");
		fence.Reset();
	}

}

GPUEvent::~GPUEvent()
{
	if (event)
	{
		CloseHandle(event);
		event = nullptr;
	}
	fence.Reset();
}

void GPUEvent::Signal(uint64_t signalValue)
{
	uint64_t current = value.load(std::memory_order_acquire);
	while (current < signalValue &&
		!value.compare_exchange_weak(
			current, signalValue,
			std::memory_order_acq_rel, std::memory_order_acquire))
	{
	}

	if (!device || !IsValid())
	{
		return;
	}
	std::lock_guard<std::recursive_mutex> lock{ GetImmediateContextMutex() };
	device->GetContext<ID3D11DeviceContext4>()->Signal(fence.Get(), signalValue);
}

void GPUEvent::Wait(uint64_t waitValue, uint64_t timeout)
{
	if (!IsValid() || fence->GetCompletedValue() >= waitValue)
	{
		return;
	}

	std::lock_guard lock{ waitMutex };
	if (fence->GetCompletedValue() >= waitValue)
	{
		return;
	}
	if (FAILED(fence->SetEventOnCompletion(waitValue, event)))
	{
		LOG::ERR("D3D11 failed to set a GPU fence completion event.");
		return;
	}
	const DWORD waitMilliseconds = timeout >= uint64_t(INFINITE)
		? INFINITE
		: static_cast<DWORD>(std::min<uint64_t>(timeout, MAXDWORD - 1ull));
	WaitForSingleObjectEx(event, waitMilliseconds, FALSE);
}

void GPUEvent::Wait(uint64_t timeout)
{
	Wait(GetSyncPoint(), timeout);
}

uint64_t GPUEvent::GetCompletionValue()
{
	return fence ? fence->GetCompletedValue() : GetSyncPoint();
}

uint64_t GPUEvent::GetSyncPoint()
{
	return value.load(std::memory_order_acquire);
}

}
}
