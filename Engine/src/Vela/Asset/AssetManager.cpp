#include "VelaPch.h"

#include "Vela/Asset/AssetManager.h"

#include "Vela/Asset/GltfImporter.h"
#include "Vela/Core/FileSystem.h"
#include "Vela/Core/JsonMath.h"

#include <stb_image.h>

namespace Vela
{
    namespace
    {
        std::unordered_map<std::string, Ref<Asset>> g_Cache;
        std::mutex g_CacheMutex;

        Ref<Material> g_DefaultMaterial;

        std::string NormalizeKey(std::string_view key)
        {
            return std::string(key);
        }
    }

    namespace AssetManager
    {
        std::string MakeMeshKey(std::string_view path) { return "mesh:" + NormalizeKey(path); }
        std::string MakeTextureKey(std::string_view path) { return "tex:" + NormalizeKey(path); }
        std::string MakeMaterialKey(std::string_view path) { return "mat:" + NormalizeKey(path); }

        Ref<Asset> Find(std::string_view cacheKey)
        {
            std::lock_guard lock(g_CacheMutex);
            const auto it = g_Cache.find(NormalizeKey(cacheKey));
            return it == g_Cache.end() ? nullptr : it->second;
        }

        void Register(std::string_view cacheKey, Ref<Asset> asset)
        {
            std::lock_guard lock(g_CacheMutex);
            g_Cache[NormalizeKey(cacheKey)] = std::move(asset);
        }

        Ref<Material> CreateDefaultMaterial()
        {
            if (g_DefaultMaterial)
                return g_DefaultMaterial;

            Ref<Material> material = CreateRef<Material>();
            material->Name = "Default";
            material->Albedo = Vector4(0.8f, 0.8f, 0.8f, 1.0f);
            material->Metallic = 0.0f;
            material->Roughness = 0.5f;
            material->SetPath("Materials/Default");
            g_DefaultMaterial = material;
            return material;
        }

        Ref<Mesh> LoadMesh(std::string_view logicalPath)
        {
            const std::string key = MakeMeshKey(logicalPath);
            if (Ref<Asset> cached = Find(key))
                return std::static_pointer_cast<Mesh>(cached);

            const std::filesystem::path resolved = VFS::Resolve(logicalPath);
            if (!FileSystem::Exists(resolved))
            {
                VELA_CORE_ERROR("Mesh '%s' does not exist", resolved.string().c_str());
                return nullptr;
            }

            GltfImportResult importResult = GltfImporter::Import(resolved);
            if (!importResult.Success)
                return nullptr;

            importResult.ImportedMesh->SetPath(NormalizeKey(logicalPath));

            // Register imported materials so serialized overrides can look them up.
            for (size_t i = 1; i < importResult.Materials.size(); ++i)
            {
                const std::string materialKey =
                    std::string("mat:") + NormalizeKey(logicalPath) + "#" + std::to_string(i);
                importResult.Materials[i]->SetPath(materialKey);
                Register(materialKey, importResult.Materials[i]);
            }

            const std::string meshKey = key;
            Register(meshKey, importResult.ImportedMesh);
            Register(std::string("materials:") + NormalizeKey(logicalPath),
                CreateRef<MaterialListAsset>(importResult.Materials));

            return importResult.ImportedMesh;
        }

        Ref<Texture2D> LoadTexture(std::string_view logicalPath, bool isSRGB)
        {
            if (logicalPath.empty())
                return nullptr;

            const std::string key = MakeTextureKey(logicalPath);
            if (Ref<Asset> cached = Find(key))
                return std::static_pointer_cast<Texture2D>(cached);

            const std::filesystem::path resolved = VFS::Resolve(logicalPath);
            if (!FileSystem::Exists(resolved))
            {
                VELA_CORE_ERROR("Texture '%s' does not exist", resolved.string().c_str());
                return nullptr;
            }

            int width = 0;
            int height = 0;
            int channels = 0;

            Ref<Texture2D> texture = CreateRef<Texture2D>();

            if (stbi_is_hdr(resolved.string().c_str()))
            {
                float* pixels = stbi_loadf(resolved.string().c_str(), &width, &height, &channels, 4);
                if (!pixels)
                {
                    VELA_CORE_ERROR("Failed to load HDR texture '%s': %s", resolved.string().c_str(),
                        stbi_failure_reason());
                    return nullptr;
                }

                texture->IsHDR = true;
                texture->IsSRGB = false;
                texture->Width = static_cast<uint32_t>(width);
                texture->Height = static_cast<uint32_t>(height);
                texture->Channels = 4;
                texture->Pixels32F.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
                stbi_image_free(pixels);
            }
            else
            {
                unsigned char* pixels = stbi_load(resolved.string().c_str(), &width, &height, &channels, 4);
                if (!pixels)
                {
                    VELA_CORE_ERROR("Failed to load texture '%s': %s", resolved.string().c_str(),
                        stbi_failure_reason());
                    return nullptr;
                }

                texture->IsHDR = false;
                texture->IsSRGB = isSRGB;
                texture->Width = static_cast<uint32_t>(width);
                texture->Height = static_cast<uint32_t>(height);
                texture->Channels = 4;
                texture->Pixels8.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
                stbi_image_free(pixels);
            }

            texture->SetPath(NormalizeKey(logicalPath));
            Register(key, texture);
            return texture;
        }

        Ref<Texture2D> LoadTextureFromMemory(std::string_view cacheKey, const void* data, size_t size, bool isSRGB,
            bool flipVertically)
        {
            if (Ref<Asset> cached = Find(cacheKey))
                return std::static_pointer_cast<Texture2D>(cached);

            int width = 0;
            int height = 0;
            int channels = 0;

            stbi_set_flip_vertically_on_load(flipVertically ? 1 : 0);
            unsigned char* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(data), static_cast<int>(size),
                &width, &height, &channels, 4);
            stbi_set_flip_vertically_on_load(0);

            if (!pixels)
            {
                VELA_CORE_ERROR("Failed to decode embedded texture: %s", stbi_failure_reason());
                return nullptr;
            }

            Ref<Texture2D> texture = CreateRef<Texture2D>();
            texture->Width = static_cast<uint32_t>(width);
            texture->Height = static_cast<uint32_t>(height);
            texture->Channels = 4;
            texture->IsSRGB = isSRGB;
            texture->Pixels8.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
            stbi_image_free(pixels);

            texture->SetPath(NormalizeKey(cacheKey));
            Register(cacheKey, texture);
            return texture;
        }

        Ref<Material> LoadMaterial(std::string_view logicalPath)
        {
            if (logicalPath.empty())
                return CreateDefaultMaterial();

            const std::string key = MakeMaterialKey(logicalPath);
            if (Ref<Asset> cached = Find(key))
                return std::static_pointer_cast<Material>(cached);

            const std::filesystem::path resolved = VFS::Resolve(logicalPath);
            const std::optional<std::string> contents = FileSystem::ReadTextFile(resolved);
            if (!contents)
            {
                VELA_CORE_ERROR("Material '%s' does not exist", resolved.string().c_str());
                return CreateDefaultMaterial();
            }

            json document;
            try
            {
                document = json::parse(*contents);
            }
            catch (const json::exception& exception)
            {
                VELA_CORE_ERROR("Failed to parse material '%s': %s", resolved.string().c_str(), exception.what());
                return CreateDefaultMaterial();
            }

            Ref<Material> material = CreateRef<Material>();
            material->SetPath(NormalizeKey(logicalPath));
            material->Name = document.value("Name", std::string(FileSystem::GetFileNameWithoutExtension(resolved)));

            if (document.contains("Albedo"))
                material->Albedo = Vector4FromJson(document["Albedo"], material->Albedo);
            material->Metallic = document.value("Metallic", material->Metallic);
            material->Roughness = document.value("Roughness", material->Roughness);
            if (document.contains("Emissive"))
                material->Emissive = Vector3FromJson(document["Emissive"], material->Emissive);
            if (document.contains("Tiling"))
                material->Tiling = Vector2FromJson(document["Tiling"], material->Tiling);
            material->NormalStrength = document.value("NormalStrength", material->NormalStrength);
            material->Opacity = document.value("Opacity", material->Opacity);

            material->AlbedoMapPath = document.value("AlbedoMap", std::string());
            material->NormalMapPath = document.value("NormalMap", std::string());
            material->MetallicRoughnessMapPath = document.value("MetallicRoughnessMap", std::string());
            material->OcclusionMapPath = document.value("OcclusionMap", std::string());
            material->EmissiveMapPath = document.value("EmissiveMap", std::string());

            if (!material->AlbedoMapPath.empty())
                material->AlbedoMap = LoadTexture(material->AlbedoMapPath, true);
            if (!material->NormalMapPath.empty())
                material->NormalMap = LoadTexture(material->NormalMapPath, false);
            if (!material->MetallicRoughnessMapPath.empty())
                material->MetallicRoughnessMap = LoadTexture(material->MetallicRoughnessMapPath, false);
            if (!material->OcclusionMapPath.empty())
                material->OcclusionMap = LoadTexture(material->OcclusionMapPath, false);
            if (!material->EmissiveMapPath.empty())
                material->EmissiveMap = LoadTexture(material->EmissiveMapPath, true);

            Register(key, material);
            return material;
        }

        std::vector<Ref<Material>> GetMaterialsForMesh(std::string_view logicalPath)
        {
            if (!LoadMesh(logicalPath))
                return {};

            const auto cached = Find(std::string("materials:") + NormalizeKey(logicalPath));
            if (cached)
                return std::static_pointer_cast<MaterialListAsset>(cached)->Materials;
            return {};
        }

        void ClearCache()
        {
            std::lock_guard lock(g_CacheMutex);
            g_Cache.clear();
            g_DefaultMaterial = nullptr;
        }

        size_t GetCachedAssetCount()
        {
            std::lock_guard lock(g_CacheMutex);
            return g_Cache.size();
        }
    }
}
