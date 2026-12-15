#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace kailux
{
    struct ProcessStats
    {
        std::optional<float>    cpuPercent;
        std::optional<uint64_t> residentBytes;
        std::optional<uint64_t> vramBytes;
    };

    class Context;

    class ProcessMonitor
    {
    public:
        const ProcessStats& Update(const Context& context, bool active);

    private:
        using Clock = std::chrono::steady_clock;
        static constexpr std::chrono::milliseconds kInterval{500};

        ProcessStats                     mStats;
        std::optional<Clock::time_point> mLastSample;
        std::optional<float>            mLastCpuSeconds;
    };
}