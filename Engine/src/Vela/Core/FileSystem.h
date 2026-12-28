#pragma once

#include "Vela/Core/Base.h"

namespace Vela
{
    // Thin, platform-neutral file helpers. All functions report failure through
    // their return value instead of throwing.
    namespace FileSystem
    {
        bool Exists(const std::filesystem::path& path);
        bool IsDirectory(const std::filesystem::path& path);

        bool ReadTextFile(const std::filesystem::path& path, std::string& outContents);
        std::optional<std::string> ReadTextFile(const std::filesystem::path& path);

        bool WriteTextFile(const std::filesystem::path& path, std::string_view contents);

        bool ReadBinaryFile(const std::filesystem::path& path, std::vector<uint8_t>& outData);
        std::vector<uint8_t> ReadBinaryFile(const std::filesystem::path& path);

        bool WriteBinaryFile(const std::filesystem::path& path, std::span<const uint8_t> data);

        bool CreateDirectories(const std::filesystem::path& path);
        // Not CopyFile: Win32 defines that as a macro, which renames the identifier in
        // every translation unit that includes <Windows.h> and breaks the link.
        bool CopyFileTo(const std::filesystem::path& source, const std::filesystem::path& destination);
        bool CopyDirectory(const std::filesystem::path& source, const std::filesystem::path& destination);
        bool Remove(const std::filesystem::path& path);

        std::vector<std::filesystem::path> ListDirectory(const std::filesystem::path& path, bool recursive = false);
        std::filesystem::path GetExecutableDirectory();
        std::filesystem::path GetCurrentWorkingDirectory();

        std::string GetExtension(const std::filesystem::path& path);
        std::string GetFileName(const std::filesystem::path& path);
        std::string GetFileNameWithoutExtension(const std::filesystem::path& path);
        std::filesystem::path GetParent(const std::filesystem::path& path);

        // Normalizes to forward slashes so serialized paths are stable across platforms.
        std::string ToGenericString(const std::filesystem::path& path);
    }

    // Virtual file system used to resolve asset paths (e.g. "Scenes/Demo.velascene").
    namespace VFS
    {
        // Sets the directory that contains the game's asset folders.
        void SetAssetRoot(const std::filesystem::path& root);
        const std::filesystem::path& GetAssetRoot();

        // Resolves a logical asset path against the asset root. Absolute paths are returned unchanged.
        std::filesystem::path Resolve(std::string_view logicalPath);

        bool Exists(std::string_view logicalPath);

        // Probes common locations (executable dir, working dir, repository checkout)
        // and picks the first one containing a scene asset directory.
        bool DetectAssetRoot(const std::filesystem::path& executableDirectory = {});
    }
}
