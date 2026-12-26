#include "Vela/Core/Version.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"

#include <cstdio>

int main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    Vela::Log::Init();
    Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory());
    VELA_INFO("%s runtime placeholder - version %s", Vela::EngineName, Vela::EngineVersionString);
    Vela::Log::Shutdown();
    return 0;
}
