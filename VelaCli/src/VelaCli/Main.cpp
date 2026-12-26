#include "Vela/Core/Version.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"

#include <cstdio>
#include <cstring>

int main(int argc, char** argv)
{
    Vela::Log::Init();
    Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory());

    if (argc > 1 && std::strcmp(argv[1], "--version") == 0)
    {
        std::printf("%s %s\n", Vela::EngineName, Vela::EngineVersionString);
        return 0;
    }

    std::printf("Vela CLI %s (commands are added by the editor tooling milestone)\n", Vela::EngineVersionString);
    Vela::Log::Shutdown();
    return 0;
}
