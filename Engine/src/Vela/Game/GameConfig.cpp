#include "VelaPch.h"

#include "Vela/Game/GameConfig.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"

namespace Vela
{
    std::string GameConfig::ToJson() const
    {
        const json document{
            {"name", Name},
            {"scene", ScenePath},
            {"window", {{"width", WindowWidth}, {"height", WindowHeight}, {"title", Name}}},
        };
        return Json::Serialize(document);
    }

    bool GameConfig::Parse(std::string_view text, GameConfig& outConfig, std::string* outError)
    {
        json document;
        if (!Json::Parse(text, document, outError))
            return false;

        if (!document.is_object())
        {
            if (outError)
                *outError = "game config must be a JSON object";
            return false;
        }

        GameConfig config;
        config.Name = document.value("name", config.Name);
        config.ScenePath = document.value("scene", std::string());
        if (config.ScenePath.empty())
        {
            if (outError)
                *outError = "game config has no scene";
            return false;
        }

        if (const auto window = document.find("window"); window != document.end() && window->is_object())
        {
            config.WindowWidth = window->value("width", config.WindowWidth);
            config.WindowHeight = window->value("height", config.WindowHeight);
            // A hand written config may only carry the title, so it fills in for a
            // missing name instead of replacing one.
            if (config.Name.empty())
                config.Name = window->value("title", std::string());
        }

        if (config.WindowWidth == 0 || config.WindowHeight == 0)
        {
            if (outError)
                *outError = "game config window size must be positive";
            return false;
        }

        outConfig = std::move(config);
        return true;
    }

    bool GameConfig::Load(const std::filesystem::path& filepath, GameConfig& outConfig, std::string* outError)
    {
        std::string text;
        if (!FileSystem::ReadTextFile(filepath, text))
        {
            if (outError)
                *outError = "cannot read " + filepath.string();
            return false;
        }

        return Parse(text, outConfig, outError);
    }
}
