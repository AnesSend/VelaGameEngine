#pragma once

#include "Vela/Core/Base.h"

namespace Vela
{
    struct GameExportOptions
    {
        // Scene to cook. Relative paths resolve against the asset root.
        std::filesystem::path ScenePath;
        std::filesystem::path OutputDirectory;
        // Defaults to the name stored in the scene.
        std::string GameName;
        uint32_t WindowWidth = 1280;
        uint32_t WindowHeight = 720;
        // Defaults to VelaPlayer next to the tool running the export. The package
        // copies it under the game's name, keeping the binary's extension.
        std::filesystem::path RuntimeExecutable;
    };

    struct GameExportResult
    {
        bool Success = false;
        std::string Message;
        // Logical paths of the assets that were copied, sorted.
        std::vector<std::string> Assets;
        std::filesystem::path ConfigPath;
        std::filesystem::path ExecutablePath;
    };

    // Cooks a scene into a folder that runs on its own: the runtime executable, every
    // asset the scene reaches (directly, through prefabs and materials, or through the
    // paths named in scripts), the engine shaders and a game.velaconfig that the
    // runtime picks up when it starts without arguments.
    //
    // The editor never ships: the runtime does not link it, and nothing here copies
    // editor state. Scene files are the authoring format, so an exported game carries
    // the scene as-is and only the referenced assets.
    class GameExporter
    {
    public:
        static constexpr const char* ConfigFileName = "game.velaconfig";
        static constexpr const char* AssetsDirectory = "Assets";

        GameExportResult Export(const GameExportOptions& options) const;

        // Logical paths the scene reaches, including the engine shaders. Exposed so
        // tests can pin the dependency walk without writing a folder.
        static std::vector<std::string> CollectDependencies(const std::filesystem::path& scenePath);

        // Converts an absolute path under the asset root to its logical form, or
        // returns an empty string when the path lives outside the root.
        static std::string ToLogicalPath(const std::filesystem::path& absolutePath);
    };
}
