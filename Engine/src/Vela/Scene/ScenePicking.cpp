#include "VelaPch.h"

#include "Vela/Scene/ScenePicking.h"

#include "Vela/Asset/AssetManager.h"

namespace Vela::Picking
{
    std::optional<Hit> RaycastScene(const Scene& scene, const Ray& ray)
    {
        std::optional<Hit> closest;

        for (const auto& [index, renderer] : scene.GetComponents<MeshRendererComponent>())
        {
            if (!renderer.Visible || renderer.MeshPath.empty())
                continue;

            const Ref<Mesh> mesh = AssetManager::LoadMesh(renderer.MeshPath);
            if (!mesh || !mesh->LocalBounds.IsValid())
                continue;

            const Entity entity = scene.GetEntityByIndex(index);
            if (!entity.IsValid())
                continue;

            const Bounds worldBounds = mesh->LocalBounds.Transformed(scene.GetWorldTransform(entity));
            float distance = 0.0f;
            if (!worldBounds.Intersects(ray, distance))
                continue;

            if (closest && distance >= closest->Distance)
                continue;

            closest = Hit{entity, distance, ray.At(distance)};
        }

        return closest;
    }
}
