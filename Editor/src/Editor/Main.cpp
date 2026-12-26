#include "Vela/Core/Version.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"

int main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    Vela::Log::Init();
    Vela::VFS::DetectAssetRoot(Vela::FileSystem::GetExecutableDirectory());
    VELA_INFO("Vela Editor placeholder - version %s", Vela::EngineVersionString);
    Vela::Log::Shutdown();
    return 0;
}
