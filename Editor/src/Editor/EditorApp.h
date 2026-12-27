#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Renderer/GraphicsTypes.h"

#include <filesystem>
#include <string>

namespace Vela
{
    struct EditorOptions
    {
        std::filesystem::path ScenePath;
        std::filesystem::path ScreenshotPath;
        std::string AssetsPath;
        uint32_t Width = 1600;
        uint32_t Height = 900;
        uint32_t Frames = 0; // 0 keeps running until the window closes
        // Renders the UI into an offscreen target instead of a window, which is how
        // CI and agents verify the editor without a display.
        bool Headless = false;
        // Entity to select and frame once the scene is loaded, useful for screenshots.
        std::string SelectEntity;
        // Enter play mode right after loading, useful for gameplay screenshots.
        bool PlayOnStart = false;
        // Cooks the loaded scene into this folder and exits, so an agent can ship a
        // game through the editor binary without a display.
        std::filesystem::path ExportPath;
        bool VSync = true;
        bool EnableValidation = false;
        // Graphics API to render with; Auto prefers Vulkan and falls back to OpenGL.
        BackendKind Backend = BackendKind::Auto;
    };

    // The Vela editor: a GLFW window, the engine renderer and an ImGui front end
    // over EditorState. All scene editing goes through EditorState, which uses the
    // same command surface as VelaCli, so anything an agent can do from the command
    // line can also be done from the UI and vice versa.
    class EditorApp
    {
    public:
        explicit EditorApp(EditorOptions options);
        ~EditorApp();

        EditorApp(const EditorApp&) = delete;
        EditorApp& operator=(const EditorApp&) = delete;

        int Run();

    private:
        struct Impl;
        Scope<Impl> m_Impl;
    };
}
