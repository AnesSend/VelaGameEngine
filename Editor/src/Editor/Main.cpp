#include "EditorApp.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/Core/Version.h"
#include "Vela/Editor/EditorState.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{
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
    Vela::Log::Init();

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
    }

    Vela::Log::Shutdown();
    return exitCode;
}
