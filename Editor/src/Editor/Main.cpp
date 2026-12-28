#include "EditorApp.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/Core/Version.h"
#include "Vela/Editor/EditorState.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

#if defined(_WIN32)
    #include <windows.h>
#endif

namespace
{
    // A launched-from-Finder/Explorer editor has no visible console, so every run
    // also writes a log file and failures are surfaced in a dialog.
    std::filesystem::path g_LogFile;
    std::string g_LastError;

    bool CanWriteLogFile(const std::filesystem::path& path)
    {
        std::ofstream file(path, std::ios::app);
        return file.good();
    }

    std::filesystem::path ResolveLogFile(const std::filesystem::path& executableDirectory)
    {
        std::error_code ec;
        if (!executableDirectory.empty())
        {
            const std::filesystem::path besideExecutable = executableDirectory / "VelaEditor.log";
            if (CanWriteLogFile(besideExecutable))
                return besideExecutable;
        }

        const std::filesystem::path fallback = std::filesystem::temp_directory_path(ec) / "VelaEditor.log";
        if (!ec && CanWriteLogFile(fallback))
            return fallback;

        return {};
    }

    void AppendToLogFile(const char* text)
    {
        if (g_LogFile.empty())
            return;

        std::ofstream file(g_LogFile, std::ios::app);
        if (file.good())
        {
            file << text << '\n';
            file.flush();
        }
    }

    std::string LogNote()
    {
        return g_LogFile.empty() ? std::string() : "\n\nLog file: " + g_LogFile.string();
    }

    // Console output is invisible for a double-clicked application, so the reason
    // for a failure is also shown in a dialog where the platform offers one.
    void ShowErrorDialog(const std::string& message)
    {
#if defined(_WIN32)
        const std::string text = message + LogNote() +
            "\n\nRe-run VelaEditor from a console for the full output.";
        MessageBoxA(nullptr, text.c_str(), "Vela Editor", MB_OK | MB_ICONERROR);
#else
        std::fprintf(stderr, "error: %s%s\n", message.c_str(), LogNote().c_str());
#endif
    }

#if defined(_WIN32)
    LONG WINAPI HandleUnhandledException(EXCEPTION_POINTERS* info)
    {
        char buffer[512];
        const DWORD code = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0;
        std::snprintf(buffer, sizeof(buffer), "fatal: unhandled exception 0x%08lx", static_cast<unsigned long>(code));
        AppendToLogFile(buffer);
        std::fprintf(stderr, "%s\n", buffer);
        ShowErrorDialog("The editor crashed. See the log file for the last messages.");
        return EXCEPTION_EXECUTE_HANDLER;
    }
#endif

    void HandleTerminate()
    {
        std::string reason = "fatal: editor terminated unexpectedly";
        if (const std::exception_ptr current = std::current_exception())
        {
            try
            {
                std::rethrow_exception(current);
            }
            catch (const std::exception& exception)
            {
                reason = exception.what();
            }
            catch (...)
            {
            }
        }

        AppendToLogFile(reason.c_str());
        std::fprintf(stderr, "%s\n", reason.c_str());
        std::abort();
    }

    void InstallCrashHandlers()
    {
        std::set_terminate(HandleTerminate);
#if defined(_WIN32)
        SetUnhandledExceptionFilter(HandleUnhandledException);
#endif
    }

    Vela::BackendKind ParseBackend(const char* name)
    {
        if (std::strcmp(name, "vulkan") == 0)
            return Vela::BackendKind::Vulkan;
        if (std::strcmp(name, "opengl") == 0 || std::strcmp(name, "gl") == 0)
            return Vela::BackendKind::OpenGL;
        if (std::strcmp(name, "auto") == 0)
            return Vela::BackendKind::Auto;

        std::fprintf(stderr, "warning: unknown backend '%s', using auto\n", name);
        return Vela::BackendKind::Auto;
    }

    void PrintUsage()
    {
        std::printf("%s editor %s\n\n", Vela::EngineName, Vela::EngineVersionString);
        std::printf("Usage: VelaEditor [options]\n\n");
        std::printf("  --scene <path>        Scene to open on startup\n");
        std::printf("  --assets <path>       Use this asset root instead of the staged Assets/\n");
        std::printf("  --frames <count>      Render this many frames and exit (for CI screenshots)\n");
        std::printf("  --screenshot <path>   Write the final frame, including the UI, to a PNG\n");
        std::printf("  --width <pixels>      Window width (default 1600)\n");
        std::printf("  --height <pixels>     Window height (default 900)\n");
        std::printf("  --no-vsync            Disable vertical sync\n");
        std::printf("  --validation          Enable Vulkan validation layers\n");
        std::printf("  --headless            Render the editor UI offscreen (no window, needs no display)\n");
        std::printf("  --select <name>       Select and frame the named entity on startup\n");
        std::printf("  --play                Enter play mode on startup\n");
        std::printf("  --export <dir>        Export the scene to a runnable folder and exit\n");
        std::printf("  --backend <name>      vulkan, opengl or auto (default: auto)\n");
        std::printf("  --log <path>          Write the log to this file (default: VelaEditor.log)\n");
        std::printf("  --help                Print this help\n\n");
        std::printf("Everything the editor can do is also a VelaCli command, so the same scene can be\n");
        std::printf("authored, played and verified without a display.\n");
    }

    bool ParseUint(const char* text, uint32_t& outValue)
    {
        char* end = nullptr;
        const unsigned long value = std::strtoul(text, &end, 10);
        if (end == text || *end != '\0')
            return false;

        outValue = static_cast<uint32_t>(value);
        return true;
    }
}

int main(int argc, char** argv)
{
    const std::filesystem::path executableDirectory = Vela::FileSystem::GetExecutableDirectory();

    // The log path is needed before logging starts, so --log is resolved first.
    for (int index = 1; index + 1 < argc; ++index)
    {
        if (std::strcmp(argv[index], "--log") == 0)
            g_LogFile = std::filesystem::absolute(argv[index + 1]);
    }
    if (g_LogFile.empty())
        g_LogFile = ResolveLogFile(executableDirectory);

    Vela::Log::Init(g_LogFile);
    InstallCrashHandlers();

    VELA_CORE_INFO("%s editor %s starting", Vela::EngineName, Vela::EngineVersionString);
    VELA_CORE_INFO("Executable: %s", executableDirectory.string().c_str());
    VELA_CORE_INFO("Log file: %s", g_LogFile.empty() ? "<none>" : g_LogFile.string().c_str());
    Vela::Log::AddSink([](Vela::LogLevel level, std::string_view message)
    {
        if (level >= Vela::LogLevel::Error)
            g_LastError = std::string(message);
    });

    Vela::EditorOptions options;
    for (int index = 1; index < argc; ++index)
    {
        const char* argument = argv[index];
        const bool hasValue = index + 1 < argc;

        if (std::strcmp(argument, "--help") == 0 || std::strcmp(argument, "-h") == 0)
        {
            PrintUsage();
            Vela::Log::Shutdown();
            return 0;
        }
        if (std::strcmp(argument, "--scene") == 0 && hasValue)
            options.ScenePath = argv[++index];
        else if (std::strcmp(argument, "--assets") == 0 && hasValue)
            options.AssetsPath = argv[++index];
        else if (std::strcmp(argument, "--screenshot") == 0 && hasValue)
            options.ScreenshotPath = argv[++index];
        else if (std::strcmp(argument, "--frames") == 0 && hasValue)
            ParseUint(argv[++index], options.Frames);
        else if (std::strcmp(argument, "--width") == 0 && hasValue)
            ParseUint(argv[++index], options.Width);
        else if (std::strcmp(argument, "--height") == 0 && hasValue)
            ParseUint(argv[++index], options.Height);
        else if (std::strcmp(argument, "--no-vsync") == 0)
            options.VSync = false;
        else if (std::strcmp(argument, "--validation") == 0)
            options.EnableValidation = true;
        else if (std::strcmp(argument, "--headless") == 0)
            options.Headless = true;
        else if (std::strcmp(argument, "--select") == 0 && index + 1 < argc)
            options.SelectEntity = argv[++index];
        else if (std::strcmp(argument, "--play") == 0)
            options.PlayOnStart = true;
        else if (std::strcmp(argument, "--export") == 0 && hasValue)
            options.ExportPath = argv[++index];
        else if (std::strcmp(argument, "--backend") == 0 && hasValue)
            options.Backend = ParseBackend(argv[++index]);
        else if (std::strcmp(argument, "--log") == 0 && hasValue)
            ++index;
        else
        {
            std::fprintf(stderr, "error: unknown option '%s'\n", argument);
            PrintUsage();
            Vela::Log::Shutdown();
            return 1;
        }
    }

    if (!options.AssetsPath.empty())
    {
        const std::filesystem::path root =
            std::filesystem::weakly_canonical(std::filesystem::absolute(options.AssetsPath));
        if (!Vela::FileSystem::IsDirectory(root))
        {
            std::fprintf(stderr, "error: asset root '%s' is not a directory\n", options.AssetsPath.c_str());
            Vela::Log::Shutdown();
            return 1;
        }

        Vela::VFS::SetAssetRoot(root);
    }
    else
    {
        Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory());
    }

    int exitCode = 0;
    if (!options.ExportPath.empty())
    {
        // Exporting needs no window: the editor model loads the scene and the
        // exporter writes the package, which is the same path the menu item takes.
        Vela::EditorState editor;
        if (options.ScenePath.empty() || !editor.OpenScene(options.ScenePath))
        {
            std::fprintf(stderr, "error: --export needs a scene that loads\n");
            Vela::Log::Shutdown();
            return 1;
        }

        exitCode = editor.ExportGame(options.ExportPath) ? 0 : 1;
        for (const Vela::EditorState::ConsoleEntry& entry : editor.GetConsole())
            std::fprintf(entry.IsError ? stderr : stdout, "%s\n", entry.Text.c_str());
    }
    else
    {
        Vela::EditorApp app(std::move(options));
        exitCode = app.Run();
        if (exitCode != 0)
        {
            const std::string message = g_LastError.empty() ? "The editor stopped because of an error."
                                                           : g_LastError;
            // The failure is already in the log; this surfaces it where a user can see it.
            ShowErrorDialog(message);
        }
    }

    VELA_CORE_INFO("%s editor exiting with code %d", Vela::EngineName, exitCode);
    Vela::Log::Shutdown();
    return exitCode;
}
