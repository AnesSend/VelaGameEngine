#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Scene/Scene.h"

namespace Vela
{
    // Reads and writes scenes in the human readable .velascene JSON format.
    class SceneSerializer
    {
    public:
        explicit SceneSerializer(Scene& scene);

        bool Serialize(const std::filesystem::path& filepath) const;
        bool Deserialize(const std::filesystem::path& filepath);

        std::string SerializeToString() const;
        bool DeserializeFromString(std::string_view jsonText);

        static constexpr uint32_t FormatVersion = 1;

    private:
        Scene& m_Scene;
    };

    // Prefabs are entity subtrees stored with the same encoding as scenes.
    namespace Prefab
    {
        bool Save(Entity root, const std::filesystem::path& filepath);
        bool Save(const Scene& scene, UUID rootUUID, const std::filesystem::path& filepath);
        Entity Instantiate(Scene& targetScene, const std::filesystem::path& filepath, const Vector3& position = Vector3(0.0f));
    }
}
