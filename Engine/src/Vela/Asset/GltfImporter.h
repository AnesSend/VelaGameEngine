#pragma once

#include "Vela/Asset/Asset.h"

namespace Vela
{
    struct GltfImportResult
    {
        Ref<Mesh> ImportedMesh;
        std::vector<Ref<Material>> Materials;
        bool Success = false;
    };

    namespace GltfImporter
    {
        // Imports every triangle primitive in the file, baking node transforms
        // into the vertex positions. Materials are returned in file order and
        // primitives index into that vector.
        GltfImportResult Import(const std::filesystem::path& filepath);
    }
}
