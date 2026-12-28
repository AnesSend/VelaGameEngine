#include "VelaPch.h"

#include "Vela/Core/FileSystem.h"

#include <fstream>

#if defined(_WIN32)
    #include <windows.h>
#elif defined(__APPLE__)
    #include <mach-o/dyld.h>
#else
    #include <unistd.h>
#endif

namespace Vela::FileSystem
{
    bool Exists(const std::filesystem::path& path)
    {
        std::error_code ec;
        return std::filesystem::exists(path, ec);
    }

    bool IsDirectory(const std::filesystem::path& path)
    {
        std::error_code ec;
        return std::filesystem::is_directory(path, ec);
    }

    bool ReadTextFile(const std::filesystem::path& path, std::string& outContents)
    {
        std::ifstream stream(path, std::ios::in | std::ios::binary);
        if (!stream.is_open())
            return false;

        stream.seekg(0, std::ios::end);
        const std::streamoff size = stream.tellg();
        if (size < 0)
            return false;

        outContents.resize(static_cast<size_t>(size));
        stream.seekg(0, std::ios::beg);
        if (size > 0)
            stream.read(outContents.data(), size);

        return stream.good() || stream.eof();
    }

    std::optional<std::string> ReadTextFile(const std::filesystem::path& path)
    {
        std::string contents;
        if (!ReadTextFile(path, contents))
            return std::nullopt;
        return contents;
    }

    bool WriteTextFile(const std::filesystem::path& path, std::string_view contents)
    {
        if (path.has_parent_path())
            CreateDirectories(path.parent_path());

        std::ofstream stream(path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!stream.is_open())
            return false;

        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        return stream.good();
    }

    bool ReadBinaryFile(const std::filesystem::path& path, std::vector<uint8_t>& outData)
    {
        std::ifstream stream(path, std::ios::in | std::ios::binary);
        if (!stream.is_open())
            return false;

        stream.seekg(0, std::ios::end);
        const std::streamoff size = stream.tellg();
        if (size < 0)
            return false;

        outData.resize(static_cast<size_t>(size));
        stream.seekg(0, std::ios::beg);
        if (size > 0)
            stream.read(reinterpret_cast<char*>(outData.data()), size);

        return stream.good() || stream.eof();
    }

    std::vector<uint8_t> ReadBinaryFile(const std::filesystem::path& path)
    {
        std::vector<uint8_t> data;
        ReadBinaryFile(path, data);
        return data;
    }

    bool WriteBinaryFile(const std::filesystem::path& path, std::span<const uint8_t> data)
    {
        if (path.has_parent_path())
            CreateDirectories(path.parent_path());

        std::ofstream stream(path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!stream.is_open())
            return false;

        if (!data.empty())
            stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return stream.good();
    }

    bool CreateDirectories(const std::filesystem::path& path)
    {
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
        return !ec || std::filesystem::is_directory(path);
    }

    bool CopyFileTo(const std::filesystem::path& source, const std::filesystem::path& destination)
    {
        if (destination.has_parent_path())
            CreateDirectories(destination.parent_path());

        std::error_code ec;
        std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, ec);
        return !ec;
    }

    bool CopyDirectory(const std::filesystem::path& source, const std::filesystem::path& destination)
    {
        if (!IsDirectory(source))
            return false;

        CreateDirectories(destination);

        std::error_code ec;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(source, ec))
        {
            if (ec)
                return false;

            const std::filesystem::path relative = std::filesystem::relative(entry.path(), source, ec);
            if (ec)
                return false;

            const std::filesystem::path target = destination / relative;
            if (entry.is_directory())
            {
                CreateDirectories(target);
            }
            else if (entry.is_regular_file())
            {
                if (!CopyFileTo(entry.path(), target))
                    return false;
            }
        }

        return true;
    }

    bool Remove(const std::filesystem::path& path)
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        return !ec;
    }

    std::vector<std::filesystem::path> ListDirectory(const std::filesystem::path& path, bool recursive)
    {
        std::vector<std::filesystem::path> entries;
        std::error_code ec;

        if (recursive)
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(path, ec))
                entries.push_back(entry.path());
        }
        else
        {
            for (const auto& entry : std::filesystem::directory_iterator(path, ec))
                entries.push_back(entry.path());
        }

        if (ec)
            entries.clear();

        std::sort(entries.begin(), entries.end());
        return entries;
    }

    std::filesystem::path GetExecutableDirectory()
    {
        static const std::filesystem::path directory = []
        {
#if defined(_WIN32)
            wchar_t buffer[MAX_PATH];
            const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
            if (length > 0)
                return std::filesystem::path(buffer).parent_path();
#elif defined(__APPLE__)
            char buffer[4096];
            uint32_t size = sizeof(buffer);
            if (_NSGetExecutablePath(buffer, &size) == 0)
                return std::filesystem::weakly_canonical(buffer).parent_path();
#else
            char buffer[4096];
            const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
            if (length > 0)
            {
                buffer[length] = '\0';
                return std::filesystem::path(buffer).parent_path();
            }
#endif
            return std::filesystem::current_path();
        }();

        return directory;
    }

    std::filesystem::path GetCurrentWorkingDirectory()
    {
        std::error_code ec;
        const auto path = std::filesystem::current_path(ec);
        return ec ? std::filesystem::path(".") : path;
    }

    std::string GetExtension(const std::filesystem::path& path)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return extension;
    }

    std::string GetFileName(const std::filesystem::path& path)
    {
        return path.filename().string();
    }

    std::string GetFileNameWithoutExtension(const std::filesystem::path& path)
    {
        return path.stem().string();
    }

    std::filesystem::path GetParent(const std::filesystem::path& path)
    {
        return path.parent_path();
    }

    std::string ToGenericString(const std::filesystem::path& path)
    {
        return path.generic_string();
    }
}

namespace Vela::VFS
{
    namespace
    {
        std::filesystem::path& AssetRoot()
        {
            static std::filesystem::path root;
            return root;
        }
    }

    void SetAssetRoot(const std::filesystem::path& root)
    {
        AssetRoot() = root;
        VELA_CORE_INFO("Asset root set to '%s'", root.string().c_str());
    }

    const std::filesystem::path& GetAssetRoot()
    {
        return AssetRoot();
    }

    std::filesystem::path Resolve(std::string_view logicalPath)
    {
        std::filesystem::path path(logicalPath);
        if (path.is_absolute())
            return path;

        if (AssetRoot().empty())
            return path;

        return AssetRoot() / path;
    }

    bool Exists(std::string_view logicalPath)
    {
        return FileSystem::Exists(Resolve(logicalPath));
    }

    bool DetectAssetRoot(const std::filesystem::path& executableDirectory)
    {
        std::vector<std::filesystem::path> candidates;

        if (!executableDirectory.empty())
        {
            candidates.push_back(executableDirectory / "Assets");
            candidates.push_back(executableDirectory.parent_path() / "Assets");
            candidates.push_back(executableDirectory.parent_path().parent_path() / "Assets");
        }

        const std::filesystem::path workingDirectory = FileSystem::GetCurrentWorkingDirectory();
        candidates.push_back(workingDirectory / "Assets");
        candidates.push_back(workingDirectory.parent_path() / "Assets");

#ifdef VELA_SOURCE_ASSET_DIR
        candidates.emplace_back(VELA_SOURCE_ASSET_DIR);
#endif

        for (const std::filesystem::path& candidate : candidates)
        {
            if (FileSystem::IsDirectory(candidate))
            {
                const std::filesystem::path normalized = std::filesystem::weakly_canonical(candidate);
                SetAssetRoot(normalized);
                return true;
            }
        }

        return false;
    }
}
