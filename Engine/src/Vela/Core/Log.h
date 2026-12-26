#pragma once

#include "Vela/Core/Base.h"

#include <cstdarg>

namespace Vela
{
    enum class LogLevel : uint8_t
    {
        Trace = 0,
        Info,
        Warn,
        Error,
        Fatal,
        Off
    };

    // Receives every formatted message. Used by the editor console and tests.
    using LogSink = std::function<void(LogLevel, std::string_view)>;

    class Log
    {
    public:
        static void Init(const std::filesystem::path& logFile = {});
        static void Shutdown();

        static void AddSink(LogSink sink);
        static void ClearSinks();

        static void SetLevel(LogLevel level);
        static LogLevel GetLevel();
        static bool IsEnabled(LogLevel level);

        // channel is a short subsystem tag ("CORE", "RENDERER", "SCRIPT", ...).
        static void Print(LogLevel level, const char* channel, const char* file, int line, const char* format, ...)
#if defined(__GNUC__) || defined(__clang__)
            __attribute__((format(printf, 5, 6)))
#endif
            ;
    };

    const char* LogLevelToString(LogLevel level);
}

#define VELA_CORE_TRACE(...) ::Vela::Log::Print(::Vela::LogLevel::Trace, "CORE", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_CORE_INFO(...) ::Vela::Log::Print(::Vela::LogLevel::Info, "CORE", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_CORE_WARN(...) ::Vela::Log::Print(::Vela::LogLevel::Warn, "CORE", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_CORE_ERROR(...) ::Vela::Log::Print(::Vela::LogLevel::Error, "CORE", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_CORE_FATAL(...) ::Vela::Log::Print(::Vela::LogLevel::Fatal, "CORE", __FILE__, __LINE__, __VA_ARGS__)

#define VELA_TRACE(...) ::Vela::Log::Print(::Vela::LogLevel::Trace, "APP", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_INFO(...) ::Vela::Log::Print(::Vela::LogLevel::Info, "APP", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_WARN(...) ::Vela::Log::Print(::Vela::LogLevel::Warn, "APP", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_ERROR(...) ::Vela::Log::Print(::Vela::LogLevel::Error, "APP", __FILE__, __LINE__, __VA_ARGS__)
#define VELA_FATAL(...) ::Vela::Log::Print(::Vela::LogLevel::Fatal, "APP", __FILE__, __LINE__, __VA_ARGS__)
