#include "Async.h"

namespace Immortal
{

std::unique_ptr<ThreadPool> Async::threadPool{ nullptr };

ThreadPool::ThreadPool(uint32_t numThreads) :
    taskRef{0}
{
    threads.reserve(numThreads);
    for (int i = 0; i < numThreads; i++)
    {
        threads.emplace_back([=, this]() -> void {
            while (true)
            {
                Task task;
                {
                    std::unique_lock<std::mutex> lock{ mutex };
                    condition.wait(lock, [=, this] { 
                            return stopping || !tasks.empty();
                        });

                    if (stopping)
                    {
                        break;
                    }

                    task = std::move(tasks.front());
					tasks.pop();
                }
                task();
				{
					std::lock_guard<std::mutex> lock{ mutex };
					if (--taskRef == 0)
					{
						tasked.store(false, std::memory_order_release);
						taskCondition.notify_all();
					}
				}
				if (notify)
				{
					notify();
				}
            }
            });
		threads[i].SetDebugDescription("ThreadPool#" + std::to_string(i));
    }
}

ThreadPool::~ThreadPool()
{
    {
        std::unique_lock<std::mutex> lock{ mutex };
        stopping = true;
    }
    condition.notify_all();

    for (auto &thread : threads)
    {
        thread.Join();
    }
}

void ThreadPool::Join()
{
	std::unique_lock<std::mutex> lock{ mutex };
	taskCondition.wait(lock, [this] {
		return taskRef.load(std::memory_order_acquire) == 0;
	});
}

void ThreadPool::RemoveTasks()
{
    {
		std::unique_lock<std::mutex> lock{mutex};
		while (!tasks.empty())
		{
			tasks.pop();
			taskRef--;
		}
		if (taskRef.load(std::memory_order_acquire) == 0)
		{
			tasked.store(false, std::memory_order_release);
			taskCondition.notify_all();
		}
    }
}

void ThreadPool::StopAccepting()
{
	std::lock_guard<std::mutex> lock{ mutex };
	accepting = false;
}

const std::atomic<uint32_t> &ThreadPool::TaskSize() const
{
	return taskRef;
}

}
