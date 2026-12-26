#pragma once

namespace Vela
{
    constexpr const char* EngineName = "Vela";
    constexpr const char* EngineVersionString = "0.1.0";
    constexpr int EngineVersionMajor = 0;
    constexpr int EngineVersionMinor = 1;
    constexpr int EngineVersionPatch = 0;

    // File extensions used by Vela projects.
    constexpr const char* SceneExtension = ".velascene";
    constexpr const char* PrefabExtension = ".velaprefab";
    constexpr const char* ProjectExtension = ".velaproject";
}

#define VELA_VERSION_STRING Vela::EngineVersionString
