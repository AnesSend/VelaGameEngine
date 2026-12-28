#pragma once

#include "Vela/Core/Base.h"

namespace Vela
{
    // The manifest an exported game ships with. The runtime reads it when it starts
    // without arguments, so a packaged build is a double click away from playing.
    struct GameConfig
    {
        std::string Name = "Game";
        // Logical path, resolved against the asset root.
        std::string ScenePath;
        uint32_t WindowWidth = 1280;
        uint32_t WindowHeight = 720;

        std::string ToJson() const;

        static bool Parse(std::string_view text, GameConfig& outConfig, std::string* outError = nullptr);
        static bool Load(const std::filesystem::path& filepath, GameConfig& outConfig, std::string* outError = nullptr);
    };
}
