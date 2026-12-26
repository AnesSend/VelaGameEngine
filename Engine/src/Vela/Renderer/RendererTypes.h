#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"

namespace Vela
{
    // Keep these in sync with the std140 layouts declared in Assets/Shaders.
    inline constexpr uint32_t MaxPointLights = 64;
    inline constexpr uint32_t ShadowCascadeCount = 3;
    inline constexpr uint32_t ShadowMapResolution = 2048;
    inline constexpr uint32_t BloomMipCount = 4;
    inline constexpr uint32_t IrradianceCubeSize = 32;
    inline constexpr uint32_t PrefilteredCubeSize = 128;
    inline constexpr uint32_t PrefilteredMipCount = 5;
    inline constexpr uint32_t BRDFLutSize = 256;
    inline constexpr uint32_t EnvironmentCubeSize = 512;

    struct alignas(16) PointLightData
    {
        Vector4 PositionRadius{0.0f};
        Vector4 ColorIntensity{0.0f};
    };

    struct FrameConstants
    {
        Matrix4 View{1.0f};
        Matrix4 Projection{1.0f};
        Matrix4 ViewProjection{1.0f};
        Matrix4 InverseViewProjection{1.0f};
        Matrix4 ShadowMatrices[ShadowCascadeCount]{};
        Vector4 CameraPosition{0.0f};
        Vector4 DirectionalDirection{0.0f, -1.0f, 0.0f, 0.0f};
        Vector4 DirectionalColor{0.0f};
        Vector4 CascadeSplits{0.0f};
        Vector4 ShadowParams{0.0f};
        Vector4 SSAOParams{0.5f, 0.02f, 1.5f, 0.0f};
        Vector4 FogParams{0.0f};
        Vector4 SkyParams{1.0f, 0.0f, 0.0f, 0.0f};
        Vector4 ScreenParams{1.0f, 1.0f, 1.0f, 1.0f};
        PointLightData PointLights[MaxPointLights]{};
    };

    struct alignas(16) MaterialConstants
    {
        Vector4 Albedo{1.0f};
        Vector4 Emissive{0.0f};
        Vector4 Params{0.0f, 0.5f, 1.0f, 1.0f}; // metallic, roughness, normal strength, opacity
        Vector4 Tiling{1.0f, 1.0f, 0.0f, 0.0f}; // tiling x, tiling y, texture flag mask, unused
    };

    struct alignas(16) ObjectConstants
    {
        Matrix4 Model{1.0f};
    };

    struct alignas(16) ShadowConstants
    {
        Matrix4 Model{1.0f};
        Matrix4 LightViewProjection{1.0f};
    };

    struct alignas(16) PrepassConstants
    {
        Matrix4 View{1.0f};
        Matrix4 ViewProjection{1.0f};
    };

    struct alignas(16) SSAOConstants
    {
        Matrix4 Projection{1.0f};
        Matrix4 InverseProjection{1.0f};
        Matrix4 View{1.0f};
        Vector4 Params{0.5f, 0.02f, 1.5f, 0.0f};
        Vector4 ScreenSize{1.0f, 1.0f, 1.0f, 1.0f};
    };

    // Small push constant block used by post-processing passes.
    struct alignas(16) PostConstants
    {
        Vector4 Params{0.0f};
    };

    enum MaterialFlag : uint32_t
    {
        MaterialFlagAlbedoMap = 1 << 0,
        MaterialFlagNormalMap = 1 << 1,
        MaterialFlagMetallicRoughnessMap = 1 << 2,
        MaterialFlagOcclusionMap = 1 << 3,
        MaterialFlagEmissiveMap = 1 << 4,
    };
}
