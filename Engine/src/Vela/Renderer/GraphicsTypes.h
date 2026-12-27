#pragma once

#include "Vela/Core/Base.h"

#include <cstdint>
#include <string>

struct GLFWwindow;

namespace Vela
{
    // Which graphics API draws the frames. Auto picks the best one the machine
    // supports, preferring Vulkan and falling back to OpenGL.
    enum class BackendKind
    {
        Auto = 0,
        Vulkan,
        OpenGL,
    };

    const char* ToString(BackendKind kind);

    // Opaque handle to a texture owned by a backend: Vulkan stores the nvrhi
    // texture, OpenGL the GL name. Callers only ever hand it back to the renderer.
    struct TextureHandle
    {
        void* Native = nullptr;

        explicit operator bool() const { return Native != nullptr; }
        bool operator==(const TextureHandle& other) const { return Native == other.Native; }
        bool operator!=(const TextureHandle& other) const { return Native != other.Native; }
    };

    struct RendererSpec
    {
        // Optional: when null the renderer creates the window with the hints the
        // chosen backend needs, because Vulkan and OpenGL cannot share one.
        GLFWwindow* Window = nullptr;
        BackendKind Backend = BackendKind::Auto;
        std::string Title;
        bool Headless = false;
        bool EnableValidation = false;
        bool VSync = true;
        uint32_t Width = 1280;
        uint32_t Height = 720;
    };

    // Per-frame statistics surfaced in the editor and the tests.
    struct RendererStats
    {
        uint32_t DrawCalls = 0;
        uint32_t VisibleObjects = 0;
        uint32_t CulledObjects = 0;
        uint32_t ShadowCasters = 0;
        uint32_t Triangles = 0;
        uint32_t PointLights = 0;
    };

    // What the selected backend and device can do. Logged at startup and used to
    // disable advanced effects instead of failing on them.
    struct GraphicsCapabilities
    {
        BackendKind Backend = BackendKind::Vulkan;
        std::string DeviceName;
        std::string ApiVersion;
        bool ComputeShaders = false;
        bool ScreenSpaceAmbientOcclusion = false;
        bool Bloom = false;
        bool CascadedShadows = false;
        bool MultiSampling = false;
        bool AnisotropicFiltering = false;
        uint32_t ShadowMapResolution = 0;
        uint32_t MaxSamples = 1;
    };

    // Human readable summary used in the startup log and by VelaCli --caps.
    std::string DescribeCapabilities(const GraphicsCapabilities& capabilities);
}
