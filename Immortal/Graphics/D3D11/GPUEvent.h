#pragma once

#include "Common.h"
#include "Graphics/GPUEvent.h"

#include <atomic>

namespace Immortal
{
namespace D3D11
{

class Device;
class IMMORTAL_API GPUEvent : public SuperGPUEvent
{
public:
	GPUEvent(Device *device = nullptr);

	virtual ~GPUEvent() override;

	virtual void Signal(uint64_t value) override;

	virtual void Wait(uint64_t value, uint64_t timeout) override;

	virtual void Wait(uint64_t timeout) override;

	virtual uint64_t GetCompletionValue() override;

	virtual uint64_t GetSyncPoint() override;

	ID3D11Fence *GetFence() const
	{
		return fence.Get();
	}

	uint64_t GetValue() const
	{
		return value.load(std::memory_order_acquire);
	}

	uint64_t GetIncrement()
	{
		return value.fetch_add(1, std::memory_order_acq_rel) + 1;
	}

	bool IsValid() const
	{
		return fence && event;
	}

protected:
	Device *device;
	std::atomic_uint64_t value;
	ComPtr<ID3D11Fence> fence;
	HANDLE event;
	std::mutex waitMutex;
};

}
}
