#pragma once

#include "Vela/Math/Math.h"
#include "Vela/Scene/Scene.h"

namespace Vela::Picking
{
    struct Hit
    {
        // Qualified because an unqualified name would shadow the type inside Hit.
        Vela::Entity Entity;
        float Distance = 0.0f;
        Vector3 Position{0.0f};
    };

    // Nearest visible mesh under the ray, tested against each mesh's local bounds
    // transformed by the entity's world matrix. Bounds are enough for editor
    // selection and need no physics world, so picking works in edit mode and in a
    // scene that never ran a simulation.
    std::optional<Hit> RaycastScene(const Scene& scene, const Ray& ray);
}
