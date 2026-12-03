#pragma once

#include <magic_enum/magic_enum.hpp>

namespace kailux
{
    enum class LogSeverity : uint8_t
    {
        Info,
        Warning,
        Error
    };

    class Console
    {
    public:
        template<LogSeverity severity>
        void Log(std::string_view message)
        {
            std::string formatedMessage;
            if constexpr (severity == LogSeverity::Info)
                formatedMessage = std::format("[{}]: {}", magic_enum::enum_name(severity), message);
            else if constexpr (severity == LogSeverity::Warning)
                formatedMessage = std::format("[{}]: {}", magic_enum::enum_name(severity), message);
            else if constexpr (severity == LogSeverity::Error)
                formatedMessage = std::format("[{}]: {}", magic_enum::enum_name(severity), message);

            mLogs.emplace_back(std::move(formatedMessage), severity);
        }

        void Render();

    private:
        static constexpr std::array s_SeverityColors = {
            ImVec4(0.55f, 0.78f, 0.96f, 1.f), // info
            ImVec4(0.96f, 0.76f, 0.45f, 1.f), // warning
            ImVec4(0.98f, 0.54f, 0.57f, 1.f), // error
        };

        static std::string_view get_non_formated_message(std::string_view message);

        struct LogMessage
        {
            std::string message;
            LogSeverity severity;
        };

        std::vector<LogMessage> mLogs;
    };
}
