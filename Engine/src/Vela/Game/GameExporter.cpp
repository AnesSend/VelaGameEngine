#include "VelaPch.h"

#include "Vela/Game/GameExporter.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"
#include "Vela/Core/Log.h"
#include "Vela/Game/GameConfig.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scene/SceneSerializer.h"

#include <cctype>

namespace Vela
{
    namespace
    {
#if defined(_WIN32)
        constexpr const char* ExecutableSuffix = ".exe";
#else
        constexpr const char* ExecutableSuffix = "";
#endif

        // Files whose text can name other assets. Anything else (textures, audio,
        // shader bytecode) is copied but never opened.
        constexpr std::string_view ScannableExtensions[] = {".velascene", ".velaprefab", ".velamat", ".lua"};

        std::string ToLower(std::string_view text)
        {
            std::string result(text);
            std::transform(result.begin(), result.end(), result.begin(),
                [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return result;
        }

        // The package executable carries the game's name, so anything that is not
        // safe in a file name becomes an underscore.
        std::string SanitizeFileName(std::string_view name)
        {
            std::string result;
            for (const char character : name)
            {
                const bool allowed = std::isalnum(static_cast<unsigned char>(character)) != 0 ||
                    character == '.' || character == '_' || character == '-';
                result.push_back(allowed ? character : '_');
            }

            while (!result.empty() && (result.front() == '.' || result.front() == '_'))
                result.erase(result.begin());
            while (!result.empty() && (result.back() == '.' || result.back() == '_'))
                result.pop_back();
            return result;
        }

        std::string NormalizeLogicalPath(std::string_view path)
        {
            std::string result(path);
            std::replace(result.begin(), result.end(), '\\', '/');
            while (result.starts_with("./"))
                result.erase(0, 2);
            while (!result.empty() && result.front() == '/')
                result.erase(result.begin());
            return result;
        }

        bool IsScannable(std::string_view logicalPath)
        {
            const std::string extension = ToLower(FileSystem::GetExtension(std::filesystem::path(logicalPath)));
            for (const std::string_view candidate : ScannableExtensions)
            {
                if (extension == candidate)
                    return true;
            }
            return false;
        }

        bool IsModel(std::string_view logicalPath)
        {
            const std::string extension = ToLower(FileSystem::GetExtension(std::filesystem::path(logicalPath)));
            return extension == ".gltf" || extension == ".glb";
        }

        // Collects the quoted strings of a document. Scenes, materials, prefabs and
        // scripts all name their dependencies that way, so one pass covers the file
        // formats without teaching the exporter each schema.
        std::vector<std::string> ExtractQuotedStrings(std::string_view text)
        {
            std::vector<std::string> result;
            std::string current;
            char quote = '\0';

            for (size_t index = 0; index < text.size(); ++index)
            {
                const char character = text[index];
                if (quote == '\0')
                {
                    if (character == '"' || character == '\'')
                    {
                        quote = character;
                        current.clear();
                    }
                    continue;
                }

                if (character == '\\' && index + 1 < text.size())
                {
                    current.push_back(text[++index]);
                    continue;
                }

                if (character == quote)
                {
                    quote = '\0';
                    if (!current.empty())
                        result.push_back(current);
                    continue;
                }

                current.push_back(character);
            }

            return result;
        }

        // Walks asset references until nothing new turns up. Assets are only kept when
        // they exist, so a script that mentions a path that is not on disk stays out
        // of the package instead of failing the export.
        class DependencyWalker
        {
        public:
            void Add(std::string_view logicalPath)
            {
                const std::string normalized = NormalizeLogicalPath(logicalPath);
                // A reference that climbs out of the asset root would write outside
                // the package, so it never becomes a dependency.
                if (normalized.empty() || normalized.find("..") != std::string::npos ||
                    m_Found.contains(normalized))
                    return;

                if (!VFS::Exists(normalized))
                    return;

                m_Found.insert(normalized);
                m_Pending.push_back(normalized);
            }

            std::vector<std::string> Resolve()
            {
                while (!m_Pending.empty())
                {
                    const std::string logicalPath = m_Pending.back();
                    m_Pending.pop_back();
                    Inspect(logicalPath);
                }

                return std::vector<std::string>(m_Found.begin(), m_Found.end());
            }

        private:
            void Inspect(const std::string& logicalPath)
            {
                const std::filesystem::path physical = VFS::Resolve(logicalPath);

                if (IsModel(logicalPath))
                    InspectModel(physical);
                else if (IsScannable(logicalPath))
                    InspectText(physical);
            }

            void InspectText(const std::filesystem::path& physical)
            {
                const std::optional<std::string> text = FileSystem::ReadTextFile(physical);
                if (!text)
                    return;

                for (const std::string& candidate : ExtractQuotedStrings(*text))
                    Add(candidate);
            }

            void InspectModel(const std::filesystem::path& physical)
            {
                const std::optional<std::string> text = FileSystem::ReadTextFile(physical);
                json document;
                if (!text || !Json::Parse(*text, document))
                {
                    // A binary .glb cannot be read as JSON and a broken .gltf cannot
                    // be trusted, so both fall back to keeping the model's folder.
                    AddSiblings(physical.parent_path());
                    return;
                }

                AddModelUris(document, physical.parent_path());
            }

            void AddModelUris(const json& node, const std::filesystem::path& directory)
            {
                if (node.is_object())
                {
                    for (const auto& [key, value] : node.items())
                    {
                        if (key == "uri" && value.is_string())
                        {
                            const std::string uri = value.get<std::string>();
                            if (!uri.starts_with("data:"))
                                Add(GameExporter::ToLogicalPath(directory / uri));
                        }
                        else
                        {
                            AddModelUris(value, directory);
                        }
                    }
                }
                else if (node.is_array())
                {
                    for (const json& element : node)
                        AddModelUris(element, directory);
                }
            }

            void AddSiblings(const std::filesystem::path& directory)
            {
                for (const std::filesystem::path& sibling : FileSystem::ListDirectory(directory))
                {
                    if (!FileSystem::IsDirectory(sibling))
                        Add(GameExporter::ToLogicalPath(sibling));
                }
            }

            std::set<std::string> m_Found;
            std::vector<std::string> m_Pending;
        };

        void AddEngineShaders(DependencyWalker& walker)
        {
            // Shader bytecode is generated at build time but still loaded through the
            // asset root at runtime, so every shader travels with the game.
            const std::filesystem::path shaderDirectory = VFS::Resolve("Shaders");
            for (const std::filesystem::path& file : FileSystem::ListDirectory(shaderDirectory))
            {
                if (FileSystem::IsDirectory(file))
                    continue;

                if (ToLower(FileSystem::GetExtension(file)) == ".spv")
                    walker.Add(GameExporter::ToLogicalPath(file));
            }
        }
    }

    std::string GameExporter::ToLogicalPath(const std::filesystem::path& absolutePath)
    {
        std::error_code error;
        const std::filesystem::path relative = std::filesystem::relative(absolutePath, VFS::GetAssetRoot(), error);
        if (error || relative.empty() || *relative.begin() == "..")
            return {};

        return NormalizeLogicalPath(FileSystem::ToGenericString(relative));
    }

    std::vector<std::string> GameExporter::CollectDependencies(const std::filesystem::path& scenePath)
    {
        DependencyWalker walker;

        const std::string sceneLogicalPath = ToLogicalPath(scenePath);
        if (sceneLogicalPath.empty())
        {
            VELA_CORE_ERROR("Cannot export '%s': the scene must live under the asset root", scenePath.string().c_str());
            return {};
        }

        walker.Add(sceneLogicalPath);
        AddEngineShaders(walker);
        return walker.Resolve();
    }

    GameExportResult GameExporter::Export(const GameExportOptions& options) const
    {
        GameExportResult result;

        if (options.ScenePath.empty())
        {
            result.Message = "no scene given";
            return result;
        }

        const std::filesystem::path scenePath = VFS::Resolve(FileSystem::ToGenericString(options.ScenePath));
        if (!FileSystem::Exists(scenePath))
        {
            result.Message = "scene not found: " + scenePath.string();
            return result;
        }

        const std::string sceneLogicalPath = ToLogicalPath(scenePath);
        if (sceneLogicalPath.empty())
        {
            result.Message = "the scene must live under the asset root: " + VFS::GetAssetRoot().string();
            return result;
        }

        // Load the scene first: a scene that cannot be read must not produce a folder
        // that looks like a finished build.
        Scene scene("Export");
        SceneSerializer serializer(scene);
        if (!serializer.Deserialize(scenePath))
        {
            result.Message = "failed to load scene: " + scenePath.string();
            return result;
        }

        std::string gameName = options.GameName.empty() ? scene.GetName() : options.GameName;
        gameName = SanitizeFileName(gameName);
        if (gameName.empty())
            gameName = "Game";

        std::filesystem::path runtime = options.RuntimeExecutable;
        if (runtime.empty())
            runtime = FileSystem::GetExecutableDirectory() / (std::string("VelaPlayer") + ExecutableSuffix);
        if (!FileSystem::Exists(runtime))
        {
            result.Message = "runtime executable not found: " + runtime.string();
            return result;
        }

        const std::filesystem::path output = std::filesystem::absolute(options.OutputDirectory);
        const std::filesystem::path assetsDirectory = output / AssetsDirectory;
        if (!FileSystem::CreateDirectories(output))
        {
            result.Message = "cannot create " + output.string();
            return result;
        }

        // Re-exporting into the same folder must not leave assets of a previous build
        // behind, so the asset tree starts empty.
        if (FileSystem::Exists(assetsDirectory) && !FileSystem::Remove(assetsDirectory))
        {
            result.Message = "cannot clear " + assetsDirectory.string();
            return result;
        }
        if (!FileSystem::CreateDirectories(assetsDirectory))
        {
            result.Message = "cannot create " + assetsDirectory.string();
            return result;
        }

        result.Assets = CollectDependencies(scenePath);
        if (result.Assets.empty())
        {
            result.Message = "no assets to export for " + scenePath.string();
            return result;
        }

        for (const std::string& logicalPath : result.Assets)
        {
            const std::filesystem::path destination = assetsDirectory / logicalPath;
            if (!FileSystem::CopyFileTo(VFS::Resolve(logicalPath), destination))
            {
                result.Message = "cannot copy asset " + logicalPath;
                return result;
            }
        }

        // Ship the runtime under the game's name so a package reads as the game, not
        // as the engine; the extension stays whatever the runtime binary uses.
        result.ExecutablePath = output / (gameName + runtime.extension().string());
        if (!FileSystem::CopyFileTo(runtime, result.ExecutablePath))
        {
            result.Message = "cannot copy the runtime executable to " + result.ExecutablePath.string();
            return result;
        }

        GameConfig config;
        config.Name = gameName;
        config.ScenePath = sceneLogicalPath;
        config.WindowWidth = options.WindowWidth;
        config.WindowHeight = options.WindowHeight;

        result.ConfigPath = output / ConfigFileName;
        if (!FileSystem::WriteTextFile(result.ConfigPath, config.ToJson() + "\n"))
        {
            result.Message = "cannot write " + result.ConfigPath.string();
            return result;
        }

        result.Success = true;
        result.Message = "exported '" + gameName + "' to " + FileSystem::ToGenericString(output) + " (" +
            std::to_string(result.Assets.size()) + " assets)";
        return result;
    }
}
