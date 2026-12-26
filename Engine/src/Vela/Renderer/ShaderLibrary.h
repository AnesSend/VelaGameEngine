#pragma once

#include "Vela/Core/Base.h"

#include <nvrhi/nvrhi.h>

namespace Vela
{
    // Loads SPIR-V shader modules that the build staged under Assets/Shaders and
    // keeps them alive for the renderer's lifetime. Modules are cached by name
    // and stage so every pipeline shares the same objects.
    class ShaderLibrary
    {
    public:
        explicit ShaderLibrary(nvrhi::IDevice* device);

        nvrhi::ShaderHandle Get(std::string_view name, nvrhi::ShaderType type);

        // Drops every cached module. Callers must release pipelines first.
        void Clear();

    private:
        nvrhi::ShaderHandle Load(std::string_view name, nvrhi::ShaderType type);

        nvrhi::IDevice* m_Device = nullptr;
        std::unordered_map<std::string, nvrhi::ShaderHandle> m_Cache;
    };
}
