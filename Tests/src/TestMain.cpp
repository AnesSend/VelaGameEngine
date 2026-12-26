#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"

#include <cstring>

namespace
{
    void PrintUsage()
    {
        std::printf("Usage: VelaTests [options] [filter...]\n");
        std::printf("  --list            List tests without running them\n");
        std::printf("  --verbose         Print every test result\n");
        std::printf("  --xml <path>      Write a JUnit XML report\n");
        std::printf("  --filter <name>   Only run tests whose suite.name contains <name>\n");
        std::printf("  --log-level <l>   trace|info|warn|error|off\n");
    }
}

int main(int argc, char** argv)
{
    Vela::Test::RunOptions options;

    for (int i = 1; i < argc; ++i)
    {
        const char* argument = argv[i];
        if (std::strcmp(argument, "--help") == 0 || std::strcmp(argument, "-h") == 0)
        {
            PrintUsage();
            return 0;
        }
        if (std::strcmp(argument, "--list") == 0)
        {
            options.ListOnly = true;
        }
        else if (std::strcmp(argument, "--verbose") == 0 || std::strcmp(argument, "-v") == 0)
        {
            options.Verbose = true;
        }
        else if (std::strcmp(argument, "--xml") == 0 && i + 1 < argc)
        {
            options.XmlOutputPath = argv[++i];
        }
        else if (std::strcmp(argument, "--filter") == 0 && i + 1 < argc)
        {
            options.Filters.emplace_back(argv[++i]);
        }
        else if (std::strcmp(argument, "--log-level") == 0 && i + 1 < argc)
        {
            const std::string_view level(argv[++i]);
            if (level == "trace")
                Vela::Log::SetLevel(Vela::LogLevel::Trace);
            else if (level == "info")
                Vela::Log::SetLevel(Vela::LogLevel::Info);
            else if (level == "warn")
                Vela::Log::SetLevel(Vela::LogLevel::Warn);
            else if (level == "error")
                Vela::Log::SetLevel(Vela::LogLevel::Error);
            else if (level == "off")
                Vela::Log::SetLevel(Vela::LogLevel::Off);
        }
        else if (argument[0] != '-')
        {
            options.Filters.emplace_back(argument);
        }
    }

    Vela::Log::Init();
    Vela::Log::SetLevel(Vela::LogLevel::Warn);

    if (!Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory()))
        std::fprintf(stderr, "Warning: could not locate the Assets directory.\n");

    const int result = Vela::Test::Detail::RunAll(options);
    Vela::Log::Shutdown();
    return result;
}
