#pragma once

#include "Vela/Asset/Asset.h"

namespace Vela
{
    // Process-wide asset cache. Paths are logical (relative to the asset root)
    // and every asset type gets its own namespace inside the cache.
    namespace AssetManager
    {
        Ref<Mesh> LoadMesh(std::string_view logicalPath);
        Ref<Texture2D> LoadTexture(std::string_view logicalPath, bool isSRGB = true);
        Ref<Texture2D> LoadTextureFromMemory(std::string_view cacheKey, const void* data, size_t size, bool isSRGB,
            bool flipVertically = false);
        Ref<Material> LoadMaterial(std::string_view logicalPath);
        std::vector<Ref<Material>> GetMaterialsForMesh(std::string_view logicalPath);
        Ref<Material> CreateDefaultMaterial();

        Ref<Asset> Find(std::string_view cacheKey);
        void Register(std::string_view cacheKey, Ref<Asset> asset);
        void ClearCache();
        size_t GetCachedAssetCount();

        std::string MakeMeshKey(std::string_view path);
        std::string MakeTextureKey(std::string_view path);
        std::string MakeMaterialKey(std::string_view path);
    }
}
