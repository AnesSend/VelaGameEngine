#include "VelaTest.h"

#include "Vela/Asset/AssetManager.h"
#include "Vela/Core/FileSystem.h"

using namespace Vela;

namespace
{
    struct AssetCacheReset
    {
        AssetCacheReset() { AssetManager::ClearCache(); }
        ~AssetCacheReset() { AssetManager::ClearCache(); }
    };
}

VELA_TEST(Asset, ImportCubeGltf)
{
    AssetCacheReset reset;

    Ref<Mesh> mesh = AssetManager::LoadMesh("Models/Cube.gltf");
    VELA_REQUIRE(mesh != nullptr);
    VELA_REQUIRE_EQ(mesh->Primitives.size(), 1u);
    VELA_REQUIRE_EQ(mesh->Vertices.size(), 24u);
    VELA_REQUIRE_EQ(mesh->Indices.size(), 36u);

    const MeshPrimitive& primitive = mesh->Primitives[0];
    VELA_EXPECT_EQ(primitive.FirstIndex, 0u);
    VELA_EXPECT_EQ(primitive.IndexCount, 36u);

    VELA_EXPECT_NEAR(mesh->LocalBounds.Min.x, -1.0f, 1e-5f);
    VELA_EXPECT_NEAR(mesh->LocalBounds.Min.y, -1.0f, 1e-5f);
    VELA_EXPECT_NEAR(mesh->LocalBounds.Min.z, -1.0f, 1e-5f);
    VELA_EXPECT_NEAR(mesh->LocalBounds.Max.x, 1.0f, 1e-5f);
    VELA_EXPECT_NEAR(mesh->LocalBounds.Max.y, 1.0f, 1e-5f);
    VELA_EXPECT_NEAR(mesh->LocalBounds.Max.z, 1.0f, 1e-5f);

    // Tangents are generated because the source has none.
    for (const Vertex& vertex : mesh->Vertices)
    {
        VELA_EXPECT_NEAR(glm::length(Vector3(vertex.Tangent)), 1.0f, 1e-3f);
        VELA_EXPECT_NEAR(glm::length(vertex.Normal), 1.0f, 1e-3f);
    }

    const std::vector<Ref<Material>> materials = AssetManager::GetMaterialsForMesh("Models/Cube.gltf");
    VELA_REQUIRE_EQ(materials.size(), 2u); // default + glTF material
    VELA_EXPECT_STREQ(materials[1]->Name, "Checker");
    VELA_EXPECT_TRUE(materials[1]->AlbedoMap != nullptr);

    // Cached on the second load.
    const size_t cacheCount = AssetManager::GetCachedAssetCount();
    Ref<Mesh> again = AssetManager::LoadMesh("Models/Cube.gltf");
    VELA_EXPECT_TRUE(again == mesh);
    VELA_EXPECT_EQ(AssetManager::GetCachedAssetCount(), cacheCount);
}

VELA_TEST(Asset, ImportSphereAndPlane)
{
    AssetCacheReset reset;

    Ref<Mesh> sphere = AssetManager::LoadMesh("Models/Sphere.gltf");
    VELA_REQUIRE(sphere != nullptr);
    VELA_EXPECT_TRUE(sphere->Vertices.size() > 500u);

    Ref<Mesh> plane = AssetManager::LoadMesh("Models/Plane.gltf");
    VELA_REQUIRE(plane != nullptr);
    VELA_EXPECT_NEAR(plane->LocalBounds.Min.y, 0.0f, 1e-5f);
    VELA_EXPECT_NEAR(plane->LocalBounds.Max.y, 0.0f, 1e-5f);

    Ref<Mesh> cylinder = AssetManager::LoadMesh("Models/Cylinder.gltf");
    VELA_REQUIRE(cylinder != nullptr);
    VELA_EXPECT_TRUE(cylinder->Primitives.size() >= 1u);
}

VELA_TEST(Asset, MissingMeshFailsGracefully)
{
    AssetCacheReset reset;
    VELA_EXPECT_TRUE(AssetManager::LoadMesh("Models/DoesNotExist.gltf") == nullptr);
    VELA_EXPECT_TRUE(AssetManager::LoadTexture("Textures/DoesNotExist.png") == nullptr);
}

VELA_TEST(Asset, LoadTextures)
{
    AssetCacheReset reset;

    Ref<Texture2D> checker = AssetManager::LoadTexture("Textures/Checker.png");
    VELA_REQUIRE(checker != nullptr);
    VELA_EXPECT_EQ(checker->Width, 256u);
    VELA_EXPECT_EQ(checker->Height, 256u);
    VELA_EXPECT_FALSE(checker->IsHDR);
    VELA_EXPECT_EQ(checker->Pixels8.size(), 256u * 256u * 4u);

    const Vector4 light = checker->SampleTexel(16, 16);
    const Vector4 dark = checker->SampleTexel(48, 16);
    VELA_EXPECT_TRUE(light.x > 0.8f);
    VELA_EXPECT_TRUE(dark.x < 0.3f);

    Ref<Texture2D> hdr = AssetManager::LoadTexture("HDRI/Sky.hdr", false);
    VELA_REQUIRE(hdr != nullptr);
    VELA_EXPECT_TRUE(hdr->IsHDR);
    VELA_EXPECT_EQ(hdr->Width, 512u);
    VELA_EXPECT_EQ(hdr->Height, 256u);
    VELA_EXPECT_EQ(hdr->Pixels32F.size(), 512u * 256u * 4u);

    float maximum = 0.0f;
    for (const float value : hdr->Pixels32F)
        maximum = std::max(maximum, value);
    VELA_EXPECT_TRUE(maximum > 10.0f); // the sun is a bright spot
}

VELA_TEST(Asset, LoadMaterials)
{
    AssetCacheReset reset;

    Ref<Material> gold = AssetManager::LoadMaterial("Materials/Gold.velamat");
    VELA_REQUIRE(gold != nullptr);
    VELA_EXPECT_STREQ(gold->Name, "Gold");
    VELA_EXPECT_NEAR(gold->Metallic, 1.0f, 1e-5f);
    VELA_EXPECT_NEAR(gold->Roughness, 0.2f, 1e-5f);
    VELA_EXPECT_NEAR(gold->Albedo.y, 0.76f, 1e-5f);
    VELA_EXPECT_NEAR(gold->Tiling.x, 2.0f, 1e-5f);

    Ref<Material> checker = AssetManager::LoadMaterial("Materials/Checker.velamat");
    VELA_REQUIRE(checker != nullptr);
    VELA_EXPECT_TRUE(checker->AlbedoMap != nullptr);
    VELA_EXPECT_TRUE(checker->NormalMap != nullptr);
    VELA_EXPECT_TRUE(checker->MetallicRoughnessMap != nullptr);

    Ref<Material> missing = AssetManager::LoadMaterial("Materials/DoesNotExist.velamat");
    VELA_REQUIRE(missing != nullptr);
    VELA_EXPECT_STREQ(missing->Name, "Default");
}

VELA_TEST(Asset, DefaultMaterialIsShared)
{
    AssetCacheReset reset;
    Ref<Material> first = AssetManager::CreateDefaultMaterial();
    Ref<Material> second = AssetManager::CreateDefaultMaterial();
    VELA_EXPECT_TRUE(first == second);
}
