#include "VelaPch.h"

#include "Vela/Renderer/ShaderLibrary.h"

#include "Vela/Core/FileSystem.h"

namespace Vela
{
    namespace
    {
        std::string MakeCacheKey(std::string_view name, nvrhi::ShaderType type)
        {
            const char* stage = "vert";
            switch (type)
            {
                case nvrhi::ShaderType::Vertex: stage = "vert"; break;
                case nvrhi::ShaderType::Pixel: stage = "px"; break;
                case nvrhi::ShaderType::Compute: stage = "cs"; break;
                default: stage = "shader"; break;
            }
            return std::string(name) + ":" + stage;
        }
    }

    ShaderLibrary::ShaderLibrary(nvrhi::IDevice* device)
        : m_Device(device)
    {
    }

    nvrhi::ShaderHandle ShaderLibrary::Get(std::string_view name, nvrhi::ShaderType type)
    {
        const std::string key = MakeCacheKey(name, type);
        const auto it = m_Cache.find(key);
        if (it != m_Cache.end())
            return it->second;

        nvrhi::ShaderHandle shader = Load(name, type);
        if (shader)
            m_Cache[key] = shader;
        return shader;
    }

    nvrhi::ShaderHandle ShaderLibrary::Load(std::string_view name, nvrhi::ShaderType type)
    {
        if (!m_Device)
            return nullptr;

        const char* extension = "vert";
        switch (type)
        {
            case nvrhi::ShaderType::Vertex: extension = "vert"; break;
            case nvrhi::ShaderType::Pixel: extension = "frag"; break;
            case nvrhi::ShaderType::Compute: extension = "comp"; break;
            default: extension = "spv"; break;
        }

        const std::filesystem::path path =
            VFS::Resolve(std::string("Shaders/") + std::string(name) + "." + extension + ".spv");
        std::vector<uint8_t> bytecode;
        if (!FileSystem::ReadBinaryFile(path, bytecode) || bytecode.empty())
        {
            VELA_CORE_ERROR("Shader '%s' is missing (expected at '%s')", std::string(name).c_str(),
                path.string().c_str());
            return nullptr;
        }

        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.entryName = "main";
        desc.debugName = std::string(name);

        nvrhi::ShaderHandle shader = m_Device->createShader(desc, bytecode.data(), bytecode.size());
        if (!shader)
        {
            VELA_CORE_ERROR("Failed to create shader '%s'", std::string(name).c_str());
            return nullptr;
        }

        return shader;
    }

    void ShaderLibrary::Clear()
    {
        m_Cache.clear();
    }
}
