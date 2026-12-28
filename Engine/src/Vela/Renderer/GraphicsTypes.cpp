#include "VelaPch.h"

#include "Vela/Renderer/GraphicsTypes.h"

namespace Vela
{
    const char* ToString(BackendKind kind)
    {
        switch (kind)
        {
            case BackendKind::Vulkan:
                return "Vulkan";
            case BackendKind::OpenGL:
                return "OpenGL";
            case BackendKind::Auto:
                break;
        }

        return "Auto";
    }

    std::string DescribeCapabilities(const GraphicsCapabilities& capabilities)
    {
        std::string description = std::string(ToString(capabilities.Backend)) + " backend: " +
            capabilities.DeviceName + " (" + capabilities.ApiVersion + ")";

        description += capabilities.CascadedShadows ? ", cascaded shadows" : ", single shadow map";
        description += ", shadow map " + std::to_string(capabilities.ShadowMapResolution) + "px";

        if (capabilities.ScreenSpaceAmbientOcclusion)
            description += ", SSAO";
        else
            description += ", no SSAO";

        if (capabilities.Bloom)
            description += ", bloom";
        else
            description += ", no bloom";

        if (capabilities.ComputeShaders)
            description += ", compute";
        if (capabilities.AnisotropicFiltering)
            description += ", anisotropic filtering";
        if (capabilities.MultiSampling && capabilities.MaxSamples > 1)
            description += ", MSAA " + std::to_string(capabilities.MaxSamples) + "x";

        return description;
    }
}
