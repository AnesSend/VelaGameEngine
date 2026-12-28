#include "VelaPch.h"

#include "Vela/Core/Log.h"

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>

#if defined(_WIN32)
    #include <io.h>
    #define VELA_ISATTY _isatty
    #define VELA_FILENO _fileno
#else
    #include <unistd.h>
    #define VELA_ISATTY isatty
    #define VELA_FILENO fileno
#endif

namespace Vela
{
    namespace
    {
        struct LogState
        {
            std::mutex Mutex;
            std::vector<LogSink> Sinks;
            std::ofstream File;
            LogLevel Level = LogLevel::Trace;
            bool Colorize = false;
            bool Initialized = false;
        };

        LogState& GetState()
        {
            static LogState state;
            return state;
        }

        const char* LevelColor(LogLevel level)
        {
            switch (level)
            {
                case LogLevel::Trace: return "\x1b[90m";
                case LogLevel::Info: return "\x1b[32m";
                case LogLevel::Warn: return "\x1b[33m";
                case LogLevel::Error: return "\x1b[31m";
                case LogLevel::Fatal: return "\x1b[1;31m";
                default: return "";
            }
        }

        const char* BaseName(const char* path)
        {
            const char* slash = std::strrchr(path, '/');
            const char* backslash = std::strrchr(path, '\\');
            const char* last = slash;
            if (backslash && (!last || backslash > last))
                last = backslash;
            return last ? last + 1 : path;
        }

        LogLevel LevelFromEnvironment(LogLevel fallback)
        {
            const char* env = std::getenv("VELA_LOG_LEVEL");
            if (!env)
                return fallback;

            std::string_view value(env);
            if (value == "trace")
                return LogLevel::Trace;
            if (value == "info")
                return LogLevel::Info;
            if (value == "warn")
                return LogLevel::Warn;
            if (value == "error")
                return LogLevel::Error;
            if (value == "off")
                return LogLevel::Off;
            return fallback;
        }
    }

    const char* LogLevelToString(LogLevel level)
    {
        switch (level)
        {
            case LogLevel::Trace: return "TRACE";
            case LogLevel::Info: return "INFO";
            case LogLevel::Warn: return "WARN";
            case LogLevel::Error: return "ERROR";
            case LogLevel::Fatal: return "FATAL";
            case LogLevel::Off: return "OFF";
        }
        return "UNKNOWN";
    }

    void Log::Init(const std::filesystem::path& logFile)
    {
        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);

        if (state.Initialized)
            return;

#if defined(NDEBUG)
        constexpr LogLevel defaultLevel = LogLevel::Info;
#else
        constexpr LogLevel defaultLevel = LogLevel::Trace;
#endif

        state.Level = LevelFromEnvironment(defaultLevel);
        state.Colorize = VELA_ISATTY(VELA_FILENO(stdout)) != 0;
        if (std::getenv("NO_COLOR"))
            state.Colorize = false;

        if (!logFile.empty())
        {
            std::error_code ec;
            if (logFile.has_parent_path())
                std::filesystem::create_directories(logFile.parent_path(), ec);

            state.File.open(logFile, std::ios::out | std::ios::trunc);
            if (!state.File.is_open())
                std::fprintf(stderr, "Vela: failed to open log file '%s'\n", logFile.string().c_str());
            else
                state.File << "Vela engine log - " << logFile.string() << "\n";
        }

        state.Initialized = true;
    }

    void Log::Shutdown()
    {
        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);

        if (state.File.is_open())
        {
            state.File.flush();
            state.File.close();
        }
        state.Sinks.clear();
        state.Initialized = false;
    }

    void Log::AddSink(LogSink sink)
    {
        if (!sink)
            return;

        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);
        state.Sinks.push_back(std::move(sink));
    }

    void Log::ClearSinks()
    {
        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);
        state.Sinks.clear();
    }

    void Log::SetLevel(LogLevel level)
    {
        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);
        state.Level = level;
    }

    LogLevel Log::GetLevel()
    {
        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);
        return state.Level;
    }

    bool Log::IsEnabled(LogLevel level)
    {
        LogState& state = GetState();
        std::lock_guard lock(state.Mutex);
        return level >= state.Level && level != LogLevel::Off;
    }

    void Log::Print(LogLevel level, const char* channel, const char* file, int line, const char* format, ...)
    {
        if (level == LogLevel::Off)
            return;

        LogState& state = GetState();
        {
            std::lock_guard lock(state.Mutex);
            if (level < state.Level)
                return;
        }

        char stackBuffer[2048];
        va_list args;
        va_start(args, format);
        va_list argsCopy;
        va_copy(argsCopy, args);
        const int length = std::vsnprintf(stackBuffer, sizeof(stackBuffer), format, args);
        va_end(args);

        std::string message;
        if (length < 0)
        {
            va_end(argsCopy);
            return;
        }

        if (static_cast<size_t>(length) < sizeof(stackBuffer))
        {
            message.assign(stackBuffer, static_cast<size_t>(length));
        }
        else
        {
            message.resize(static_cast<size_t>(length) + 1);
            std::vsnprintf(message.data(), message.size(), format, argsCopy);
            message.resize(static_cast<size_t>(length));
        }
        va_end(argsCopy);

        const std::time_t now = std::time(nullptr);
        std::tm localTime{};
#if defined(_WIN32)
        localtime_s(&localTime, &now);
#else
        localtime_r(&now, &localTime);
#endif

        char timestamp[32];
        std::strftime(timestamp, sizeof(timestamp), "%H:%M:%S", &localTime);

        char prefix[256];
        if (level >= LogLevel::Warn)
            std::snprintf(prefix, sizeof(prefix), "[%s] [%s] [%s] %s:%d: ", timestamp, LogLevelToString(level), channel,
                BaseName(file), line);
        else
            std::snprintf(prefix, sizeof(prefix), "[%s] [%s] [%s] ", timestamp, LogLevelToString(level), channel);

        const std::string plain = std::string(prefix) + message;

        std::vector<LogSink> sinks;
        bool colorize = false;
        {
            std::lock_guard lock(state.Mutex);
            colorize = state.Colorize;
            if (state.File.is_open())
            {
                state.File << plain << '\n';
                // Errors must survive a crash, so the diagnostics reach the log file.
                if (level >= LogLevel::Warn)
                    state.File.flush();
            }
            sinks = state.Sinks;
        }

        if (colorize)
            std::fprintf(stdout, "%s%s\x1b[0m\n", LevelColor(level), plain.c_str());
        else
            std::fprintf(stdout, "%s\n", plain.c_str());

        if (level >= LogLevel::Warn)
            std::fflush(stdout);

        for (const LogSink& sink : sinks)
            sink(level, plain);
    }
}

namespace Vela::Detail
{
    void ReportAssertion(const char* expression, const char* message, const char* file, int line, bool fatal)
    {
        VELA_CORE_FATAL("Assertion failed: %s%s%s (%s:%d)", expression, message && message[0] ? " - " : "",
            message && message[0] ? message : "", file, line);

        if (fatal)
        {
            Log::Shutdown();
            std::abort();
        }
    }
}
