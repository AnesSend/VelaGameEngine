#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/Core/Version.h"
#include "Vela/Game/GameConfig.h"
#include "Vela/Game/GameExporter.h"
#include "Vela/Game/PlaySession.h"
#include "Vela/Renderer/Renderer.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scene/SceneSerializer.h"

#include <GLFW/glfw3.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{
    struct Options
    {
        std::string ScenePath;
        std::string AssetsPath;
        std::string ConfigPath;
        std::string ScreenshotPath;
        uint32_t Frames = 0;
        float TimeStep = 1.0f / 60.0f;
        uint32_t Width = 1280;
        uint32_t Height = 720;
        bool Headless = false;
        Vela::BackendKind Backend = Vela::BackendKind::Auto;
        bool WidthGiven = false;
        bool HeightGiven = false;
        bool ShowHelp = false;
        bool ShowVersion = false;
    };

    void PrintUsage()
    {
        std::printf("%s %s runtime\n\n", Vela::EngineName, Vela::EngineVersionString);
        std::printf("Usage: VelaPlayer [scene.velascene] [options]\n");
        std::printf("Without a scene the player reads game.velaconfig from its own folder.\n");
        std::printf("  --frames <count>      Run a fixed number of frames and exit\n");
        std::printf("  --time-step <sec>     Simulated seconds per frame (default 1/60)\n");
        std::printf("  --headless            Render offscreen, no window\n");
        std::printf("  --backend <name>      vulkan, opengl or auto (default: auto)\n");
        std::printf("  --screenshot <path>   Write the final frame to a PNG\n");
        std::printf("  --width <pixels>      Window and render width (default 1280)\n");
        std::printf("  --height <pixels>     Window and render height (default 720)\n");
        std::printf("  --assets <path>       Asset root override\n");
        std::printf("  --config <path>       Read game.velaconfig instead of the one next to the executable\n");
        std::printf("  --version             Print the engine version\n");
        std::printf("  --help                Print this help\n\n");
        std::printf("Prints a JSON summary of the run so tooling can verify that a scene plays.\n");
    }

    bool ParseOptions(int argc, char** argv, Options& options)
    {
        for (int index = 1; index < argc; ++index)
        {
            const char* argument = argv[index];
            const bool hasValue = index + 1 < argc;

            if (std::strcmp(argument, "--help") == 0 || std::strcmp(argument, "-h") == 0)
                options.ShowHelp = true;
            else if (std::strcmp(argument, "--version") == 0)
                options.ShowVersion = true;
            else if (std::strcmp(argument, "--headless") == 0)
                options.Headless = true;
            else if (std::strcmp(argument, "--backend") == 0 && hasValue)
            {
                const char* name = argv[++index];
                if (std::strcmp(name, "vulkan") == 0)
                    options.Backend = Vela::BackendKind::Vulkan;
                else if (std::strcmp(name, "opengl") == 0 || std::strcmp(name, "gl") == 0)
                    options.Backend = Vela::BackendKind::OpenGL;
            }
            else if (std::strcmp(argument, "--frames") == 0 && hasValue)
                options.Frames = static_cast<uint32_t>(std::strtoul(argv[++index], nullptr, 10));
            else if (std::strcmp(argument, "--time-step") == 0 && hasValue)
                options.TimeStep = std::strtof(argv[++index], nullptr);
            else if (std::strcmp(argument, "--width") == 0 && hasValue)
            {
                options.Width = static_cast<uint32_t>(std::strtoul(argv[++index], nullptr, 10));
                options.WidthGiven = true;
            }
            else if (std::strcmp(argument, "--height") == 0 && hasValue)
            {
                options.Height = static_cast<uint32_t>(std::strtoul(argv[++index], nullptr, 10));
                options.HeightGiven = true;
            }
            else if (std::strcmp(argument, "--screenshot") == 0 && hasValue)
                options.ScreenshotPath = argv[++index];
            else if (std::strcmp(argument, "--assets") == 0 && hasValue)
                options.AssetsPath = argv[++index];
            else if (std::strcmp(argument, "--config") == 0 && hasValue)
                options.ConfigPath = argv[++index];
            else if (argument[0] == '-')
            {
                std::fprintf(stderr, "error: unknown option '%s'\n", argument);
                return false;
            }
            else if (options.ScenePath.empty())
            {
                options.ScenePath = argument;
            }
            else
            {
                std::fprintf(stderr, "error: unexpected argument '%s'\n", argument);
                return false;
            }
        }

        if (options.Width == 0 || options.Height == 0 || options.TimeStep <= 0.0f)
        {
            std::fprintf(stderr, "error: width, height and time step must be positive\n");
            return false;
        }

        return true;
    }
}

int main(int argc, char** argv)
{
    Vela::Log::Init();

    Options options;
    if (!ParseOptions(argc, argv, options))
    {
        Vela::Log::Shutdown();
        return 1;
    }

    if (options.ShowHelp)
    {
        PrintUsage();
        Vela::Log::Shutdown();
        return 0;
    }

    if (options.ShowVersion)
    {
        std::printf("%s %s\n", Vela::EngineName, Vela::EngineVersionString);
        Vela::Log::Shutdown();
        return 0;
    }

    Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory());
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

    // An exported game starts bare: the folder that holds the executable carries a
    // game.velaconfig, so double clicking the player runs the game.
    std::filesystem::path configPath;
    if (!options.ConfigPath.empty())
    {
        configPath = Vela::FileSystem::GetCurrentWorkingDirectory() / options.ConfigPath;
    }
    else if (options.ScenePath.empty())
    {
        const std::filesystem::path nextToExecutable =
            Vela::FileSystem::GetExecutableDirectory() / Vela::GameExporter::ConfigFileName;
        if (Vela::FileSystem::Exists(nextToExecutable))
            configPath = nextToExecutable;
    }

    Vela::GameConfig gameConfig;
    if (!configPath.empty())
    {
        std::string configError;
        if (!Vela::GameConfig::Load(configPath, gameConfig, &configError))
        {
            std::fprintf(stderr, "error: %s\n", configError.c_str());
            Vela::Log::Shutdown();
            return 1;
        }

        if (options.ScenePath.empty())
            options.ScenePath = gameConfig.ScenePath;
        if (!options.WidthGiven)
            options.Width = gameConfig.WindowWidth;
        if (!options.HeightGiven)
            options.Height = gameConfig.WindowHeight;
    }

    if (options.ScenePath.empty())
    {
        std::fprintf(stderr, "error: no scene given and no %s next to the executable\n\n",
            Vela::GameExporter::ConfigFileName);
        PrintUsage();
        Vela::Log::Shutdown();
        return 1;
    }

    const std::filesystem::path scenePath = Vela::VFS::Resolve(options.ScenePath);
    if (!Vela::FileSystem::Exists(scenePath))
    {
        std::fprintf(stderr, "error: scene not found: %s\n", scenePath.string().c_str());
        Vela::Log::Shutdown();
        return 1;
    }

    Vela::Scene scene("Runtime");
    Vela::SceneSerializer serializer(scene);
    if (!serializer.Deserialize(scenePath))
    {
        std::fprintf(stderr, "error: failed to load scene: %s\n", scenePath.string().c_str());
        Vela::Log::Shutdown();
        return 1;
    }

    // A window is optional: without a display the player still runs the
    // simulation, which keeps automated gameplay runs usable in CI. The renderer
    // creates the window because Vulkan and OpenGL need different hints.
    bool windowed = false;

    Vela::PlaySession session(scene);
    if (!session.Start())
    {
        std::fprintf(stderr, "error: failed to start the play session\n");
        Vela::Log::Shutdown();
        return 1;
    }

    Vela::Renderer renderer;
    Vela::RendererSpec spec;
    spec.Backend = options.Backend;
    spec.Title = gameConfig.Name.empty() ? Vela::EngineName : gameConfig.Name;
    spec.Headless = options.Headless;
    spec.Width = options.Width;
    spec.Height = options.Height;

    bool rendering = scene.GetPrimaryCamera().IsValid() && renderer.Init(spec);
    if (rendering)
    {
        windowed = renderer.GetWindow() != nullptr;
    }
    else if (!options.Headless)
    {
        VELA_WARN("Could not open a window or a graphics device, falling back to headless rendering");
        spec.Headless = true;
        rendering = scene.GetPrimaryCamera().IsValid() && renderer.Init(spec);
    }

    GLFWwindow* window = renderer.GetWindow();
    if (!rendering)
        VELA_WARN("Rendering is disabled for this run (no primary camera or no GPU)");

    const uint64_t frameBudget = options.Frames > 0 ? options.Frames : UINT64_MAX;
    uint64_t frame = 0;

    while (frame < frameBudget)
    {
        if (windowed && glfwWindowShouldClose(window) == GLFW_TRUE)
            break;

        session.Update(options.TimeStep);

        if (rendering && renderer.BeginFrame())
        {
            renderer.RenderScene(scene);
            renderer.Composite();
            renderer.EndFrame();
        }

        if (windowed)
            glfwPollEvents();

        ++frame;
    }

    bool savedScreenshot = false;
    if (!options.ScreenshotPath.empty())
    {
        const std::filesystem::path output = std::filesystem::absolute(options.ScreenshotPath);
        Vela::FileSystem::CreateDirectories(Vela::FileSystem::GetParent(output));

        if (!rendering)
        {
            std::fprintf(stderr, "error: cannot take a screenshot without rendering\n");
        }
        else
        {
            const Vela::TextureHandle display = renderer.GetDisplayTexture();
            savedScreenshot = display && renderer.SaveTextureToPNG(display, output);
        }

        if (!savedScreenshot && rendering)
            std::fprintf(stderr, "error: failed to write %s\n", output.string().c_str());
    }

    size_t failedScripts = 0;
    for (const Vela::ScriptInstanceInfo& instance : session.GetScripts().GetInstances())
        failedScripts += instance.Failed ? 1 : 0;

    std::printf("{\n");
    std::printf("  \"scene\": \"%s\",\n", scene.GetName().c_str());
    std::printf("  \"windowed\": %s,\n", windowed ? "true" : "false");
    std::printf("  \"rendered\": %s,\n", rendering ? "true" : "false");
    std::printf("  \"frames\": %llu,\n", static_cast<unsigned long long>(frame));
    std::printf("  \"ticks\": %u,\n", session.GetTickCount());
    const double simulatedSeconds =
        static_cast<double>(session.GetTickCount()) * static_cast<double>(Vela::PlaySession::FixedTimeStep);
    std::printf("  \"seconds\": %.4f,\n", simulatedSeconds);
    std::printf("  \"entities\": %zu,\n", scene.GetEntityCount());
    std::printf("  \"bodies\": %u,\n", session.GetPhysics().GetBodyCount());
    std::printf("  \"scripts\": %zu,\n", session.GetScripts().GetInstanceCount());
    std::printf("  \"failedScripts\": %zu,\n", failedScripts);
    std::printf("  \"config\": \"%s\",\n", configPath.empty() ? "" : configPath.string().c_str());
    std::printf("  \"screenshot\": \"%s\"\n", savedScreenshot ? options.ScreenshotPath.c_str() : "");
    std::printf("}\n");

    if (rendering || renderer.HasBackend())
        renderer.Shutdown();

    session.Stop();

    Vela::Log::Shutdown();

    const bool failed = failedScripts > 0 || (!options.ScreenshotPath.empty() && !savedScreenshot);
    return failed ? 1 : 0;
}
