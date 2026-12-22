#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "VramStats.h"

namespace kailux
{
    struct ProcessStats
    {
        std::optional<float>     cpuPercent;
        std::optional<uint64_t>  residentBytes;
        std::optional<uint64_t>  vramBytes;
        uint64_t                 peakVramBytes{};
        std::optional<VramStats> vram;
    };

    class Engine;

    class ProcessMonitor
    {
    public:
        const ProcessStats& Update(const Engine& engine, bool active);

    private:
        using Clock = std::chrono::steady_clock;
        static constexpr std::chrono::milliseconds kInterval{500};

        ProcessStats                     mStats;
        std::optional<Clock::time_point> mLastSample;
        std::optional<float>            mLastCpuSeconds;
    };
}