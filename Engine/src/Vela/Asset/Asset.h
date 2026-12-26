#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"

namespace Vela
{
    class Asset
    {
    public:
        virtual ~Asset() = default;

        const std::string& GetPath() const { return m_Path; }
        void SetPath(std::string path) { m_Path = std::move(path); }

    protected:
        std::string m_Path;
    };

    struct Vertex
    {
        Vector3 Position{0.0f};
        Vector3 Normal{0.0f, 1.0f, 0.0f};
        Vector2 TexCoord{0.0f};
        Vector4 Tangent{1.0f, 0.0f, 0.0f, 1.0f};
    };

    struct MeshPrimitive
    {
        uint32_t FirstIndex = 0;
        uint32_t IndexCount = 0;
        uint32_t MaterialIndex = 0;
        Bounds LocalBounds;
    };

    class Mesh final : public Asset
    {
    public:
        std::vector<Vertex> Vertices;
        std::vector<uint32_t> Indices;
        std::vector<MeshPrimitive> Primitives;
        Bounds LocalBounds;

        // Fills in tangent frames when the source file omitted them, which is
        // required for normal mapping.
        void GenerateTangents();
        void RecalculateBounds();
    };

    class Texture2D final : public Asset
    {
    public:
        uint32_t Width = 0;
        uint32_t Height = 0;
        uint32_t Channels = 4;
        bool IsHDR = false;
        bool IsSRGB = true;

        std::vector<uint8_t> Pixels8;  // RGBA8, used when IsHDR is false
        std::vector<float> Pixels32F;  // RGBA32F, used when IsHDR is true

        size_t GetPixelCount() const { return static_cast<size_t>(Width) * Height; }
        Vector4 SampleTexel(uint32_t x, uint32_t y) const;
    };

    class Material final : public Asset
    {
    public:
        std::string Name = "Material";
        Vector4 Albedo{1.0f, 1.0f, 1.0f, 1.0f};
        float Metallic = 0.0f;
        float Roughness = 0.5f;
        Vector3 Emissive{0.0f};
        Vector2 Tiling{1.0f, 1.0f};
        float NormalStrength = 1.0f;
        float Opacity = 1.0f;

        std::string AlbedoMapPath;
        std::string NormalMapPath;
        std::string MetallicRoughnessMapPath;
        std::string OcclusionMapPath;
        std::string EmissiveMapPath;

        Ref<Texture2D> AlbedoMap;
        Ref<Texture2D> NormalMap;
        Ref<Texture2D> MetallicRoughnessMap;
        Ref<Texture2D> OcclusionMap;
        Ref<Texture2D> EmissiveMap;
    };

    // Wraps the materials imported alongside a mesh file.
    class MaterialListAsset final : public Asset
    {
    public:
        explicit MaterialListAsset(std::vector<Ref<Material>> materials)
            : Materials(std::move(materials))
        {
        }

        std::vector<Ref<Material>> Materials;
    };
}
