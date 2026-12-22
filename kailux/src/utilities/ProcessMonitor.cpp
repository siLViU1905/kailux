#include "ProcessMonitor.h"

#include <algorithm>
#include <uv.h>

#include "Engine.h"

namespace kailux
{
    namespace details
    {
        static float cpu_seconds(const uv_timeval_t& time)
        {
            return static_cast<float>(time.tv_sec) + time.tv_usec / 1'000'000.f;
        }
    }

    const ProcessStats & ProcessMonitor::Update(const Engine &engine, bool active)
    {
        if (!active)
        {
            mLastSample.reset();
            mLastCpuSeconds.reset();
            mStats = {};
            return mStats;
        }

        const auto now{Clock::now()};
        if (mLastSample && now - *mLastSample < kInterval)
            return mStats;

        mStats.cpuPercent.reset();
        mStats.residentBytes.reset();
        uv_rusage_t usage{};
        if (uv_getrusage(&usage) == 0)
        {
            const float seconds{details::cpu_seconds(usage.ru_utime) + details::cpu_seconds(usage.ru_stime)};
            if (mLastSample && mLastCpuSeconds && seconds >= *mLastCpuSeconds)
            {
                const float elapsed{std::chrono::duration<float>(now - *mLastSample).count()};
                mStats.cpuPercent = 100.0 * (seconds - *mLastCpuSeconds) / (elapsed * uv_available_parallelism());
            }
            mLastCpuSeconds = seconds;
        }
        else
            mLastCpuSeconds.reset();

        size_t bytes{};
        if (uv_resident_set_memory(&bytes) == 0)
            mStats.residentBytes = bytes;

        mStats.vramBytes = engine.GetContext().GetProcessVramBytes();
        if (mStats.vramBytes)
            mStats.peakVramBytes = std::max(mStats.peakVramBytes, *mStats.vramBytes);
        mStats.vram = engine.GetVramStats();
        mLastSample = now;

        return mStats;
    }
}
