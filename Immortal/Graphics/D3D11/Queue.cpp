#include "Queue.h"
#include "Device.h"
#include "Swapchain.h"
#include "CommandBuffer.h"
#include "GPUEvent.h"

namespace Immortal
{
namespace D3D11
{

Queue::Queue(Device *_device, QueueType _type) :
	device{ _device },
	type{ _type },
	idleEvent{ _device ? new GPUEvent{ _device } : nullptr }
{

}

Queue::~Queue()
{

}

QueueType Queue::GetType() const
{
	return type;
}

void Queue::WaitIdle(uint32_t timeout)
{
	if (!idleEvent || !idleEvent->IsValid())
	{
		return;
	}
	Signal(idleEvent);
	idleEvent->Wait(timeout);
}

void Queue::Wait(SuperGPUEvent *_pEvent)
{
	GPUEvent *pEvent = InterpretAs<GPUEvent>(_pEvent);
	if (!device || !pEvent || !pEvent->IsValid())
	{
		return;
	}

	std::lock_guard<std::recursive_mutex> lock{ GetImmediateContextMutex() };
	device->GetContext<ID3D11DeviceContext4>()->Wait(
		pEvent->GetFence(), pEvent->GetValue());
}

void Queue::Signal(SuperGPUEvent *_pEvent)
{
	GPUEvent *pEvent = InterpretAs<GPUEvent>(_pEvent);
	if (!device || !pEvent || !pEvent->IsValid())
	{
		return;
	}

	std::lock_guard<std::recursive_mutex> lock{ GetImmediateContextMutex() };
	device->GetContext<ID3D11DeviceContext4>()->Signal(
		pEvent->GetFence(), pEvent->GetIncrement());
}

void Queue::Submit(SuperCommandBuffer **_ppCommandBuffer, size_t count, SuperGPUEvent **_ppSignalEvents, uint32_t eventCount, SuperSwapchain * /*swapchain*/)
{
	if (!device)
	{
		return;
	}

	std::lock_guard<std::recursive_mutex> lock{ GetImmediateContextMutex() };
	ID3D11DeviceContext4 *context = device->GetContext<ID3D11DeviceContext4>();
	for (size_t i = 0; i < count; ++i)
	{
		CommandBuffer *commandBuffer = InterpretAs<CommandBuffer>(_ppCommandBuffer[i]);
		if (!commandBuffer || !commandBuffer->IsDeferred())
		{
			continue;
		}
		if (ID3D11CommandList *commandList = commandBuffer->GetRecordedCommandList())
		{
			// Keep background command lists isolated from the UI command state.
			context->ExecuteCommandList(commandList, TRUE);
		}
	}

	for (size_t i = 0; i < eventCount; ++i)
	{
		GPUEvent *event = InterpretAs<GPUEvent>(_ppSignalEvents[i]);
		if (event && event->IsValid())
		{
			context->Signal(event->GetFence(), event->GetIncrement());
		}
	}
}

void Queue::Present(SuperSwapchain *_swapchain, SuperGPUEvent **ppSignalEvents, uint32_t eventCount)
{
	if (!device)
	{
		return;
	}

	std::lock_guard<std::recursive_mutex> lock{ GetImmediateContextMutex() };
	Swapchain *swapchain = InterpretAs<Swapchain>(_swapchain);
	if (swapchain)
	{
		swapchain->Present();
	}

	ID3D11DeviceContext4 *context = device->GetContext<ID3D11DeviceContext4>();
	for (size_t i = 0; i < eventCount; ++i)
	{
		GPUEvent *event = InterpretAs<GPUEvent>(ppSignalEvents[i]);
		if (event && event->IsValid())
		{
			context->Signal(event->GetFence(), event->GetIncrement());
		}
	}
}

}
}
