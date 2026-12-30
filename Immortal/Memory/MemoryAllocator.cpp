/**
 * Copyright (C) 2022, by Wu Jianhua (toqsxw@outlook.com)
 *
 * This library is distributed under the Apache-2.0 license.
 */

#include "MemoryAllocator.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <vector>

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
#ifdef _WIN32
#include <DbgHelp.h>
#include <Windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "Dbghelp.lib")
#pragma comment(lib, "Psapi.lib")
#endif
#include <Psapi.h>
#elif defined(__GNUC__) || defined(__clang__)
#include <execinfo.h>
#endif
#endif

namespace Immortal
{

namespace
{

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE

thread_local bool memoryProfilerInternal = false;
bool memoryProfileCpuEnabled = true;

using MemoryProfileJson = nlohmann::ordered_json;
constexpr size_t MemoryProfileMaximumGroups = 256;

struct ExternalMemoryStats
{
    uint64_t allocationCount = 0;
    uint64_t releaseCount = 0;
    uint64_t currentSize = 0;
    uint64_t peakSize = 0;
    uint64_t totalSize = 0;
};

std::mutex externalMemoryMutex;
std::unordered_map<std::string, ExternalMemoryStats> externalMemoryStats;

struct ExternalResourceKey
{
    std::string category;
    std::string description;
    StackTrace stack;

    bool operator==(const ExternalResourceKey &other) const noexcept
    {
        return category == other.category && description == other.description && stack == other.stack;
    }
};

struct ExternalResourceHash
{
    size_t operator()(const ExternalResourceKey &key) const noexcept
    {
        return StackTraceHash{}(key.stack) ^ std::hash<std::string>{}(key.category) ^
            (std::hash<std::string>{}(key.description) << 1);
    }
};

struct ExternalAllocation
{
    uint64_t size;
    uint64_t allocatedAt;
    const ExternalResourceKey *key;
    StackTraceStats *stats;
    std::string name;
};

std::unordered_map<ExternalResourceKey, StackTraceStats, ExternalResourceHash> externalResourceGroups;
std::unordered_map<uint64_t, ExternalAllocation> externalAllocations;
uint64_t externalNextToken = 0;
uint64_t externalCurrentBytes = 0;
uint64_t externalPeakBytes = 0;

std::filesystem::path MemoryProfileReportPath()
{
#ifdef _WIN32
    char modulePath[MAX_PATH]{};
    const DWORD length = GetModuleFileNameA(nullptr, modulePath, static_cast<DWORD>(sizeof(modulePath)));
    if (length > 0 && length < sizeof(modulePath))
    {
        return std::filesystem::path{ modulePath }.parent_path() / "memory_profile.json";
    }
#endif
    return std::filesystem::path{ "memory_profile.json" };
}

uint64_t MemoryProfileTimestamp() noexcept
{
    const auto timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    return timestamp > 0 ? static_cast<uint64_t>(timestamp) : 0;
}

uint64_t MemoryProfileHoldTime(uint64_t allocatedAt, uint64_t releasedAt) noexcept
{
    return releasedAt >= allocatedAt ? releasedAt - allocatedAt : 0;
}

class MemoryProfilerInternalScope
{
public:
    MemoryProfilerInternalScope() :
        previous{ memoryProfilerInternal }
    {
        memoryProfilerInternal = true;
    }

    ~MemoryProfilerInternalScope()
    {
        memoryProfilerInternal = previous;
    }

private:
    bool previous;
};

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
StackTrace CaptureAllocationStack() noexcept
{
    StackTrace stackTrace{};

#ifdef _WIN32
    stackTrace.depth = static_cast<uint16_t>(CaptureStackBackTrace(
        4,
        static_cast<DWORD>(stackTrace.frames.size()),
        reinterpret_cast<void **>(stackTrace.frames.data()),
        nullptr));
#elif defined(__GNUC__) || defined(__clang__)
    std::array<void *, MemoryProfileStackDepth + 4> frames{};
    const int captured = backtrace(frames.data(), static_cast<int>(frames.size()));
    if (captured > 4)
    {
        stackTrace.depth = static_cast<uint16_t>(std::min<int>(captured - 4, static_cast<int>(MemoryProfileStackDepth)));
        for (uint16_t i = 0; i < stackTrace.depth; ++i)
        {
            stackTrace.frames[i] = reinterpret_cast<uintptr_t>(frames[i + 4]);
        }
    }
#endif

    return stackTrace;
}

MemoryProfileJson SerializeStackTrace(
#ifdef _WIN32
    HANDLE process,
#endif
    const StackTrace &stackTrace)
{
    MemoryProfileJson result = MemoryProfileJson::array();
    for (uint16_t i = 0; i < stackTrace.depth; ++i)
    {
        const uintptr_t frameAddress = stackTrace.frames[i];
        char addressText[2 + sizeof(uintptr_t) * 2 + 1]{};
#ifdef _WIN32
        std::snprintf(addressText, sizeof(addressText), "0x%llX", static_cast<unsigned long long>(frameAddress));
#else
        std::snprintf(addressText, sizeof(addressText), "0x%zx", static_cast<size_t>(frameAddress));
#endif

        MemoryProfileJson frame = MemoryProfileJson::object();
        frame["address"] = addressText;

#ifdef _WIN32
        const DWORD64 address = static_cast<DWORD64>(frameAddress);
        alignas(SYMBOL_INFO) char symbolStorage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
        SYMBOL_INFO *symbol = reinterpret_cast<SYMBOL_INFO *>(symbolStorage);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = MAX_SYM_NAME;

        DWORD64 symbolDisplacement = 0;
        const bool hasSymbol = SymFromAddr(process, address, &symbolDisplacement, symbol) == TRUE;

        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
        DWORD lineDisplacement = 0;
        const bool hasLine = SymGetLineFromAddr64(process, address, &lineDisplacement, &line) == TRUE;

        if (hasSymbol)
        {
            frame["symbol"] = symbol->Name;
            frame["symbol_offset"] = symbolDisplacement;
        }

        if (hasLine)
        {
            frame["file"] = line.FileName;
            frame["line"] = line.LineNumber;
        }
#endif

        result.push_back(std::move(frame));
    }
    return result;
}

void RecordAllocationRelease(StackTraceStats &stats, const AllocationInfo &allocationInfo, uint64_t releasedAt) noexcept
{
    if (stats.liveAllocationCount > 0)
    {
        --stats.liveAllocationCount;
    }
    stats.liveSize = stats.liveSize >= allocationInfo.size
        ? stats.liveSize - allocationInfo.size
        : 0;
    ++stats.freedAllocationCount;
    stats.freedSize += allocationInfo.size;

    const uint64_t holdTime = MemoryProfileHoldTime(allocationInfo.allocatedAt, releasedAt);
    stats.totalHoldTime += holdTime;
    stats.maximumHoldTime = std::max(stats.maximumHoldTime, holdTime);
    stats.byteHoldTime += static_cast<double>(allocationInfo.size) * holdTime;
}
#endif

#endif
}

#ifndef IMMORTRAL_ENABLE_MEMORY_PROFILE
bool memoryProfileCpuEnabled = true;
#endif

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
uint64_t MemoryProfileRecordExternalAllocation(const char *category, uint64_t size, const char *description) noexcept
{
    if (!category || size == 0 || size == UINT64_MAX)
    {
        return 0;
    }

    try
    {
        MemoryProfilerInternalScope scope;
        ExternalResourceKey key{ category, description ? description : "", CaptureAllocationStack() };
        const uint64_t timestamp = MemoryProfileTimestamp();
        std::lock_guard lock{ externalMemoryMutex };
        ExternalMemoryStats &stats = externalMemoryStats[category];
        auto [entry, inserted] = externalResourceGroups.try_emplace(std::move(key), StackTraceStats{});
        const uint64_t token = ++externalNextToken;
        externalAllocations.emplace(token, ExternalAllocation{ size, timestamp, &entry->first, &entry->second, {} });
        auto &group = entry->second;
        ++group.allocationCount;
        ++group.liveAllocationCount;
        group.peakLiveAllocationCount = std::max(group.peakLiveAllocationCount, group.liveAllocationCount);
        group.liveSize += size;
        group.peakLiveSize = std::max(group.peakLiveSize, group.liveSize);
        group.totalSize += size;
        group.minimumAllocationSize = std::min<size_t>(group.minimumAllocationSize, size);
        group.maximumAllocationSize = std::max<size_t>(group.maximumAllocationSize, size);
        ++stats.allocationCount;
        stats.currentSize += size;
        stats.peakSize = std::max(stats.peakSize, stats.currentSize);
        stats.totalSize += size;
        externalCurrentBytes += size;
        externalPeakBytes = std::max(externalPeakBytes, externalCurrentBytes);
        return token;
    }
    catch (...)
    {
    }
    return 0;
}

void MemoryProfileRecordExternalRelease(uint64_t token) noexcept
{
    if (!token)
    {
        return;
    }

    try
    {
        MemoryProfilerInternalScope scope;
        std::lock_guard lock{ externalMemoryMutex };
        auto entry = externalAllocations.find(token);
        if (entry == externalAllocations.end())
        {
            return;
        }

        auto &allocation = entry->second;
        auto &stats = externalMemoryStats.at(allocation.key->category);
        ++stats.releaseCount;
        stats.currentSize -= allocation.size;
        externalCurrentBytes -= allocation.size;
        RecordAllocationRelease(*allocation.stats,
            AllocationInfo{ static_cast<size_t>(allocation.size), allocation.allocatedAt, allocation.stats },
            MemoryProfileTimestamp());
        externalAllocations.erase(entry);
    }
    catch (...)
    {
    }
}

void MemoryProfileSetExternalName(uint64_t token, const char *name) noexcept
{
    if (!token || !name)
    {
        return;
    }
    try
    {
        MemoryProfilerInternalScope scope;
        std::lock_guard lock{ externalMemoryMutex };
        const auto entry = externalAllocations.find(token);
        if (entry != externalAllocations.end())
        {
            entry->second.name = name;
        }
    }
    catch (...)
    {
    }
}
#endif

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4073)
#pragma init_seg(lib)
#pragma warning(pop)
#endif
MemoryAllocator MemoryAllocator::Instance;

MemoryAllocator::MemoryAllocator()
{
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    MemoryProfilerInternalScope scope;
    profileStartedAt = MemoryProfileTimestamp();
    const char *cpuProfileOption = std::getenv("IMMORTAL_MEMORY_PROFILE_CPU");
    memoryProfileCpuEnabled = !cpuProfileOption || std::strcmp(cpuProfileOption, "0") != 0;
#endif
    allocation = new Allocation;
    if (memoryProfileCpuEnabled)
    {
        allocation->reserve(65536);
    }

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    stackTraces = new StackTraceRecords;
    if (!memoryProfileCpuEnabled)
    {
        return;
    }
    stackTraces->reserve(4096);
    workerRunning.store(true, std::memory_order_release);
    worker = std::thread{ [this] {
        memoryProfilerInternal = true;
        WorkerLoop();
    } };
#endif
}

MemoryAllocator::~MemoryAllocator()
{
    Release();
}

void *MemoryAllocator::Allocate(size_t size)
{
    Anonymous address = malloc(size);
    if (!address)
    {
        return nullptr;
    }

    if (!allocation || !memoryProfileCpuEnabled
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
        || memoryProfilerInternal
#endif
    )
    {
        return address;
    }

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    {
        MemoryProfilerInternalScope scope;
        AllocationEvent event{};
        event.type = AllocationEventType::Allocate;
        event.address = reinterpret_cast<uintptr_t>(address);
        event.size = size;
        event.timestamp = MemoryProfileTimestamp();
        event.stackTrace = CaptureAllocationStack();
        Enqueue(event);
    }
#else
    {
        std::lock_guard lock{ mutex };
        allocation->insert({ reinterpret_cast<uintptr_t>(address), AllocationInfo{ size, 0 } });
    }
    allocatedSize.fetch_add(size, std::memory_order_relaxed);
#endif

    return address;
}

void MemoryAllocator::Free(Anonymous _ptr)
{
    if (!_ptr)
    {
        return;
    }

    if (!allocation || !memoryProfileCpuEnabled
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
        || memoryProfilerInternal
#endif
    )
    {
        free(_ptr);
        return;
    }

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    {
        MemoryProfilerInternalScope scope;
        AllocationEvent event{};
        event.type = AllocationEventType::Free;
        event.address = reinterpret_cast<uintptr_t>(_ptr);
        event.timestamp = MemoryProfileTimestamp();
        Enqueue(event);
    }
#else
    {
        const uintptr_t ptr = reinterpret_cast<uintptr_t>(_ptr);
        std::lock_guard lock{ mutex };
        if (allocation->find(ptr) != allocation->end())
        {
            allocation->erase(ptr);
        }
    }
#endif
    free(_ptr);
}

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
void MemoryAllocator::Enqueue(const AllocationEvent &event) noexcept
{
    events.Write(event);
    queueVersion.fetch_add(1, std::memory_order_release);
    queueVersion.notify_one();
}

void MemoryAllocator::Process(const AllocationEvent &event)
{
    if (event.type == AllocationEventType::Allocate)
    {
        allocatedSize.fetch_add(event.size, std::memory_order_relaxed);
        auto [trace, inserted] = stackTraces->try_emplace(event.stackTrace, StackTraceStats{});
        (void)inserted;
        StackTraceStats &stats = trace->second;
        ++stats.allocationCount;
        ++stats.liveAllocationCount;
        stats.peakLiveAllocationCount = std::max(stats.peakLiveAllocationCount, stats.liveAllocationCount);
        stats.liveSize += event.size;
        stats.peakLiveSize = std::max(stats.peakLiveSize, stats.liveSize);
        stats.totalSize += event.size;
        stats.minimumAllocationSize = std::min(stats.minimumAllocationSize, event.size);
        stats.maximumAllocationSize = std::max(stats.maximumAllocationSize, event.size);

        const auto existing = allocation->find(event.address);
        if (existing != allocation->end())
        {
            StackTraceStats *oldStats = existing->second.stackTrace;
            RecordAllocationRelease(*oldStats, existing->second, event.timestamp);
            allocation->erase(existing);
        }

        allocation->insert({ event.address, AllocationInfo{ event.size, event.timestamp, &stats } });
        return;
    }

    const auto allocationEntry = allocation->find(event.address);
    if (allocationEntry == allocation->end())
    {
        return;
    }

    StackTraceStats *stats = allocationEntry->second.stackTrace;
    RecordAllocationRelease(*stats, allocationEntry->second, event.timestamp);
    allocation->erase(allocationEntry);
}

void MemoryAllocator::WorkerLoop()
{
    for (;;)
    {
        AllocationEvent event{};
        while (events.Read(event))
        {
            Process(event);
        }

        if (!workerRunning.load(std::memory_order_acquire))
        {
            while (events.Read(event))
            {
                Process(event);
            }
            break;
        }

        const uint64_t version = queueVersion.load(std::memory_order_acquire);
        if (events.Read(event))
        {
            Process(event);
            continue;
        }
        queueVersion.wait(version, std::memory_order_acquire);
    }
}

void MemoryAllocator::StopWorker()
{
    workerRunning.store(false, std::memory_order_release);
    queueVersion.fetch_add(1, std::memory_order_release);
    queueVersion.notify_all();

    if (worker.joinable())
    {
        MemoryProfilerInternalScope scope;
        worker.join();
    }
}
#endif

void MemoryAllocator::Release()
{
    if (!allocation)
    {
        return;
    }

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    StopWorker();
#endif

#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    MemoryProfilerInternalScope scope;
    const uint64_t reportTimestamp = MemoryProfileTimestamp();

#ifdef _WIN32
    // Capture before building JSON or loading PDBs, which can add substantial memory.
    PROCESS_MEMORY_COUNTERS_EX processMemory{};
    const bool hasProcessMemory = GetProcessMemoryInfo(GetCurrentProcess(),
        reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&processMemory), sizeof(processMemory)) == TRUE;
#endif

    decltype(externalResourceGroups) detailedExternalRecords;
    std::vector<std::pair<std::string, ExternalMemoryStats>> externalRecords;
    MemoryProfileJson liveExternalResources = MemoryProfileJson::array();
    uint64_t simultaneousExternalPeak = 0;
    {
        std::lock_guard lock{ externalMemoryMutex };
        detailedExternalRecords = externalResourceGroups;
        externalRecords.assign(externalMemoryStats.begin(), externalMemoryStats.end());
        simultaneousExternalPeak = externalPeakBytes;
        for (const auto &[token, info] : externalAllocations)
        {
            const auto holdTime = MemoryProfileHoldTime(info.allocatedAt, reportTimestamp);
            auto &stats = detailedExternalRecords.at(*info.key);
            stats.liveHoldTime += holdTime;
            stats.totalHoldTime += holdTime;
            stats.maximumHoldTime = std::max(stats.maximumHoldTime, holdTime);
            stats.byteHoldTime += static_cast<double>(info.size) * holdTime;
            liveExternalResources.push_back({
                { "token", token }, { "category", info.key->category },
                { "description", info.key->description }, { "name", info.name },
                { "size", info.size }, { "hold_time_us", holdTime }
            });
        }
    }
    std::sort(liveExternalResources.begin(), liveExternalResources.end(), [](const auto &a, const auto &b) {
        return a.at("size").template get<uint64_t>() > b.at("size").template get<uint64_t>();
    });

    // Finalize the hold time for allocations that are still live when the
    // process exits.  Freed allocations are finalized in Process().
    for (auto &[address, info] : *allocation)
    {
        (void)address;
        StackTraceStats &stats = *info.stackTrace;
        const uint64_t holdTime = MemoryProfileHoldTime(info.allocatedAt, reportTimestamp);
        stats.liveHoldTime += holdTime;
        stats.totalHoldTime += holdTime;
        stats.maximumHoldTime = std::max(stats.maximumHoldTime, holdTime);
        stats.byteHoldTime += static_cast<double>(info.size) * holdTime;
    }

    std::vector<const StackTraceRecords::value_type *> records;
    records.reserve(stackTraces->size());
    for (const auto &record : *stackTraces)
    {
        records.push_back(&record);
    }
    std::sort(records.begin(), records.end(), [](const auto *left, const auto *right) {
        const StackTraceStats &a = left->second;
        const StackTraceStats &b = right->second;
        if (a.totalSize != b.totalSize)
        {
            return a.totalSize > b.totalSize;
        }
        if (a.totalHoldTime != b.totalHoldTime)
        {
            return a.totalHoldTime > b.totalHoldTime;
        }
        if (a.allocationCount != b.allocationCount)
        {
            return a.allocationCount > b.allocationCount;
        }
        return a.liveSize > b.liveSize;
    });

    // Keep the large/long-lived groups even when allocation churn pushes them
    // outside the cumulative-allocation top list.
    std::unordered_set<const StackTraceRecords::value_type *> selectedRecords;
    for (size_t i = 0; i < std::min(records.size(), MemoryProfileMaximumGroups); ++i)
    {
        selectedRecords.insert(records[i]);
    }
    auto retentionRecords = records;
    std::sort(retentionRecords.begin(), retentionRecords.end(), [](const auto *a, const auto *b) {
        return a->second.byteHoldTime > b->second.byteHoldTime;
    });
    auto liveRecords = records;
    std::sort(liveRecords.begin(), liveRecords.end(), [](const auto *a, const auto *b) {
        return a->second.liveSize > b->second.liveSize;
    });
    for (size_t i = 0; i < std::min<size_t>(records.size(), 64); ++i)
    {
        selectedRecords.insert(retentionRecords[i]);
        selectedRecords.insert(liveRecords[i]);
    }

    size_t totalAllocationCount = 0;
    size_t totalLiveAllocationCount = 0;
    size_t totalFreedAllocationCount = 0;
    size_t totalLiveSize = 0;
    size_t totalFreedSize = 0;
    size_t totalSize = 0;
    uint64_t totalHoldTime = 0;

    MemoryProfileJson report = MemoryProfileJson::object();
    report["version"] = 3;
    report["scope"] = "allocator_lifetime";
    report["cpu_profiling_enabled"] = memoryProfileCpuEnabled;
    report["timestamp_unit"] = "microseconds";
    report["timestamp_source"] = "steady_clock";
    report["profile_started_at_us"] = profileStartedAt;
    report["generated_at_us"] = reportTimestamp;
    report["profile_duration_us"] = MemoryProfileHoldTime(profileStartedAt, reportTimestamp);
    report["sort_order"] = MemoryProfileJson::array({
        "total_size_desc",
        "total_hold_time_us_desc",
        "allocation_count_desc",
        "live_size_desc" });
    report["groups"] = MemoryProfileJson::array();
    report["total_group_count"] = records.size();
    report["reported_group_count"] = selectedRecords.size();
    report["group_selection"] = "union of top 256 total_size, top 64 byte_hold_time_us, top 64 live_size";
    report["metric_notes"] = {
        { "total_size", "Cumulative allocation traffic, not simultaneous memory usage" },
        { "byte_hold_time_us", "Sum of allocation bytes multiplied by lifetime in microseconds, including freed allocations" },
        { "external_resources", "D3D12 resource allocation sizes; not additive to or subtractable from process working set/private usage" },
        { "external_release", "Tracks wrapper lifetime, not confirmed GPU completion or driver residency" },
        { "process_memory", "Sampled at report entry before symbol resolution; shutdown may already have started" },
        { "descriptor_heap", "Size is descriptor count times handle increment, an estimate excluding driver overhead" }
    };
    report["profiler_storage"] = {
        { "event_queue_bytes", sizeof(events) },
        { "live_allocation_records", allocation->size() },
        { "stack_group_records", stackTraces->size() },
        { "record_payload_bytes", allocation->size() * sizeof(Allocation::value_type) + stackTraces->size() * sizeof(StackTraceRecords::value_type) },
        { "note", "Payload and queue only; excludes hash nodes, buckets, CRT overhead and external-resource records" }
    };

#ifdef _WIN32
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SymGetOptions() | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    SymInitialize(process, nullptr, TRUE);
#endif

    size_t rank = 0;
    for (const auto *record : records)
    {
        const StackTrace &stackTrace = record->first;
        const StackTraceStats &stats = record->second;
        totalAllocationCount += stats.allocationCount;
        totalLiveAllocationCount += stats.liveAllocationCount;
        totalFreedAllocationCount += stats.freedAllocationCount;
        totalLiveSize += stats.liveSize;
        totalFreedSize += stats.freedSize;
        totalSize += stats.totalSize;
        totalHoldTime += stats.totalHoldTime;

        const size_t currentRank = ++rank;
        if (!selectedRecords.contains(record))
        {
            continue;
        }

        MemoryProfileJson group = MemoryProfileJson::object();
        group["rank"] = currentRank;
        group["allocation_count"] = stats.allocationCount;
        group["live_allocation_count"] = stats.liveAllocationCount;
        group["freed_allocation_count"] = stats.freedAllocationCount;
        group["peak_live_allocation_count"] = stats.peakLiveAllocationCount;
        group["live_size"] = stats.liveSize;
        group["peak_live_size"] = stats.peakLiveSize;
        group["total_size"] = stats.totalSize;
        group["freed_size"] = stats.freedSize;
        group["minimum_allocation_size"] = stats.allocationCount > 0 ? stats.minimumAllocationSize : 0;
        group["maximum_allocation_size"] = stats.maximumAllocationSize;
        group["average_allocation_size"] = stats.allocationCount > 0
            ? stats.totalSize / stats.allocationCount
            : 0;
        group["total_hold_time_us"] = stats.totalHoldTime;
        group["live_hold_time_us"] = stats.liveHoldTime;
        group["maximum_hold_time_us"] = stats.maximumHoldTime;
        group["average_hold_time_us"] = stats.allocationCount > 0
            ? stats.totalHoldTime / stats.allocationCount
            : 0;
        group["byte_hold_time_us"] = stats.byteHoldTime;
        group["average_retained_size"] = stats.byteHoldTime / std::max<uint64_t>(1, reportTimestamp - profileStartedAt);
#ifdef _WIN32
        group["stack"] = SerializeStackTrace(process, stackTrace);
#else
        group["stack"] = SerializeStackTrace(stackTrace);
#endif
        report["groups"].push_back(std::move(group));
    }

    report["total_allocation_count"] = totalAllocationCount;
    report["total_live_allocation_count"] = totalLiveAllocationCount;
    report["total_freed_allocation_count"] = totalFreedAllocationCount;
    report["total_live_size"] = totalLiveSize;
    report["total_freed_size"] = totalFreedSize;
    report["total_size"] = totalSize;
    report["total_hold_time_us"] = totalHoldTime;
    report["total_allocated_size"] = allocatedSize.load(std::memory_order_relaxed);

    std::vector<const decltype(externalResourceGroups)::value_type *> detailedSorted;
    for (const auto &record : detailedExternalRecords)
    {
        detailedSorted.push_back(&record);
    }
    std::sort(detailedSorted.begin(), detailedSorted.end(), [](const auto *a, const auto *b) {
        return a->second.byteHoldTime > b->second.byteHoldTime;
    });
    report["external_group_sort_order"] = "byte_hold_time_us_desc";
    report["external_groups"] = MemoryProfileJson::array();
    for (const auto *record : detailedSorted)
    {
        const auto &[key, stats] = *record;
        MemoryProfileJson group = {
            { "category", key.category }, { "description", key.description },
            { "allocation_count", stats.allocationCount },
            { "live_allocation_count", stats.liveAllocationCount },
            { "freed_allocation_count", stats.freedAllocationCount },
            { "live_size", stats.liveSize }, { "peak_live_size", stats.peakLiveSize },
            { "total_size", stats.totalSize }, { "freed_size", stats.freedSize },
            { "minimum_allocation_size", stats.allocationCount ? stats.minimumAllocationSize : 0 },
            { "maximum_allocation_size", stats.maximumAllocationSize },
            { "average_allocation_size", stats.allocationCount ? stats.totalSize / stats.allocationCount : 0 },
            { "total_hold_time_us", stats.totalHoldTime }, { "live_hold_time_us", stats.liveHoldTime },
            { "maximum_hold_time_us", stats.maximumHoldTime },
            { "average_hold_time_us", stats.allocationCount ? stats.totalHoldTime / stats.allocationCount : 0 },
            { "byte_hold_time_us", stats.byteHoldTime },
            { "average_retained_size", stats.byteHoldTime / std::max<uint64_t>(1, reportTimestamp - profileStartedAt) }
        };
#ifdef _WIN32
        group["stack"] = SerializeStackTrace(process, key.stack);
#else
        group["stack"] = SerializeStackTrace(key.stack);
#endif
        report["external_groups"].push_back(std::move(group));
    }
    report["external_live_resources"] = std::move(liveExternalResources);
#ifdef _WIN32
    SymCleanup(process);
#endif

    MemoryProfileJson externalResources = MemoryProfileJson::array();
    uint64_t externalCurrentSize = 0;
    uint64_t externalPeakSize = 0;
    uint64_t externalTotalSize = 0;
    {
        std::sort(externalRecords.begin(), externalRecords.end(), [](const auto &left, const auto &right) {
            if (left.second.currentSize != right.second.currentSize)
            {
                return left.second.currentSize > right.second.currentSize;
            }
            return left.second.totalSize > right.second.totalSize;
        });

        for (const auto &[category, stats] : externalRecords)
        {
            externalCurrentSize += stats.currentSize;
            externalPeakSize += stats.peakSize;
            externalTotalSize += stats.totalSize;
            MemoryProfileJson resource = MemoryProfileJson::object();
            resource["category"] = category;
            resource["allocation_count"] = stats.allocationCount;
            resource["release_count"] = stats.releaseCount;
            resource["current_size"] = stats.currentSize;
            resource["peak_size"] = stats.peakSize;
            resource["total_size"] = stats.totalSize;
            externalResources.push_back(std::move(resource));
        }
    }
    report["external_resources"] = std::move(externalResources);
    report["external_current_size"] = externalCurrentSize;
    report["external_peak_size"] = simultaneousExternalPeak;
    report["external_category_peak_size_sum"] = externalPeakSize;
    report["external_total_size"] = externalTotalSize;

#ifdef _WIN32
    if (hasProcessMemory)
    {
        report["process_memory"] = {
            { "working_set_size", processMemory.WorkingSetSize },
            { "peak_working_set_size", processMemory.PeakWorkingSetSize },
            { "private_usage", processMemory.PrivateUsage },
            { "pagefile_usage", processMemory.PagefileUsage }
        };
    }
#endif

    const std::string reportText = report.dump(2);
    std::ofstream reportFile{ MemoryProfileReportPath(), std::ios::binary | std::ios::trunc };
    if (reportFile)
    {
        reportFile << reportText << '\n';
    }
    printf("%s\n", reportText.c_str());
#endif

    allocation = nullptr;
#ifdef IMMORTRAL_ENABLE_MEMORY_PROFILE
    stackTraces = nullptr;
#endif
}

}

extern "C"
{

void *iml_allocate(size_t size)
{
    auto &allocator = Immortal::MemoryAllocator::Instance;
    return allocator.Allocate(size);
}

void iml_release(void *ptr) noexcept
{
    auto &allocator = Immortal::MemoryAllocator::Instance;
    allocator.Free(ptr);
}

}
