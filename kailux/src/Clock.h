#pragma once
#include <chrono>

namespace kailux
{
    enum class TimeType
    {
        Microseconds,
        Milliseconds,
        Seconds
    };
}

namespace kailux::clock
{
    inline auto now()
    {
        return std::chrono::steady_clock::now();
    }

    template<typename Ty, TimeType timeType>
    Ty get_elapsed(std::chrono::steady_clock::time_point timePoint)
    {
        const std::chrono::duration<float> duration{now() - timePoint};
        if constexpr (timeType == TimeType::Milliseconds)
            return std::chrono::duration_cast<std::chrono::duration<Ty, std::milli>>(duration).count();
        else if constexpr (timeType == TimeType::Seconds)
            return std::chrono::duration_cast<std::chrono::duration<Ty>>(duration).count();
        else if constexpr (timeType == TimeType::Microseconds)
            return std::chrono::duration_cast<std::chrono::duration<Ty, std::micro>>(duration).count();
        else
            static_assert(timeType == TimeType::Microseconds, "Unhandled TimeType");
    }
}
