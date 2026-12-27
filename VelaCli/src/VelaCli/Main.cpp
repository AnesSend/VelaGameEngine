#include "Vela/Cli/CommandProcessor.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/Core/Version.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>

namespace
{
    void PrintUsage()
    {
        std::printf("%s %s command line tool\n\n", Vela::EngineName, Vela::EngineVersionString);
        std::printf("Usage: VelaCli [options] [command ...]\n");
        std::printf("  --command \"<command>\"   Run one command\n");
        std::printf("  --script <path>         Run a file of commands\n");
        std::printf("  --scene <path>          Load a scene before running commands\n");
        std::printf("  --assets <path>         Use this asset root instead of the staged Assets/\n");
        std::printf("  --version               Print the engine version\n");
        std::printf("  --help                  Print this help\n\n");
        std::printf("%s\n", Vela::Cli::CommandProcessor::GetHelpText());
    }
}

int main(int argc, char** argv)
{
    Vela::Log::Init();
    // Command output is machine readable, so engine chatter only surfaces as warnings.
    Vela::Log::SetLevel(Vela::LogLevel::Warn);
    Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory());

    Vela::Cli::CommandProcessor processor;

    std::string command;
    std::string scriptPath;
    std::string scenePath;
    std::string assetsPath;
    bool printVersion = false;
    bool printHelp = false;

    for (int index = 1; index < argc; ++index)
    {
        const char* argument = argv[index];
        if (std::strcmp(argument, "--version") == 0)
        {
            printVersion = true;
        }
        else if (std::strcmp(argument, "--help") == 0 || std::strcmp(argument, "-h") == 0)
        {
            printHelp = true;
        }
        else if (std::strcmp(argument, "--command") == 0 && index + 1 < argc)
        {
            command = argv[++index];
        }
        else if (std::strcmp(argument, "--script") == 0 && index + 1 < argc)
        {
            scriptPath = argv[++index];
        }
        else if (std::strcmp(argument, "--scene") == 0 && index + 1 < argc)
        {
            scenePath = argv[++index];
        }
        else if (std::strcmp(argument, "--assets") == 0 && index + 1 < argc)
        {
            assetsPath = argv[++index];
        }
        else
        {
            // Anything else is part of the command, so `VelaCli scene info` works
            // without the --command flag.
            command = command.empty() ? std::string(argument) : command + " " + argument;
        }
    }

    if (!assetsPath.empty())
    {
        const std::filesystem::path root = std::filesystem::weakly_canonical(std::filesystem::absolute(assetsPath));
        if (!Vela::FileSystem::IsDirectory(root))
        {
            std::fprintf(stderr, "error: asset root '%s' is not a directory\n", assetsPath.c_str());
            Vela::Log::Shutdown();
            return 1;
        }
        Vela::VFS::SetAssetRoot(root);
    }

    if (printVersion)
    {
        std::printf("%s %s\n", Vela::EngineName, Vela::EngineVersionString);
        Vela::Log::Shutdown();
        return 0;
    }

    if (printHelp)
    {
        PrintUsage();
        Vela::Log::Shutdown();
        return 0;
    }

    if (!scenePath.empty())
    {
        const Vela::Cli::CommandResult result = processor.Execute("scene open \"" + scenePath + "\"");
        if (!result.Success)
        {
            std::fprintf(stderr, "error: %s\n", result.Output.c_str());
            Vela::Log::Shutdown();
            return 1;
        }
        std::printf("%s\n", result.Output.c_str());
    }

    int exitCode = 0;

    if (!scriptPath.empty())
    {
        const std::string script = Vela::FileSystem::ReadTextFile(scriptPath).value_or(std::string());
        if (script.empty())
        {
            std::fprintf(stderr, "error: cannot read script '%s'\n", scriptPath.c_str());
            Vela::Log::Shutdown();
            return 1;
        }

        const Vela::Cli::CommandResult result = processor.ExecuteScript(script);
        if (result.Success)
        {
            if (!result.Output.empty())
                std::printf("%s\n", result.Output.c_str());
        }
        else
        {
            std::fprintf(stderr, "error: %s\n", result.Output.c_str());
            exitCode = 1;
        }
    }
    else if (!command.empty())
    {
        const Vela::Cli::CommandResult result = processor.Execute(command);
        if (result.Success)
            std::printf("%s\n", result.Output.c_str());
        else
        {
            std::fprintf(stderr, "error: %s\n", result.Output.c_str());
            exitCode = 1;
        }
    }
    else
    {
        // Interactive mode: commands arrive on stdin, so an agent can pipe a whole
        // authoring session into the tool.
        std::string line;
        while (std::getline(std::cin, line))
        {
            if (line == "quit" || line == "exit")
                break;

            const Vela::Cli::CommandResult result = processor.Execute(line);
            if (!result.Output.empty())
                std::printf("%s\n", result.Output.c_str());
            if (!result.Success)
                exitCode = 1;
        }
    }

    Vela::Log::Shutdown();
    return exitCode;
}
