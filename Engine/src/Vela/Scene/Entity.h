#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Core/UUID.h"
#include "Vela/Math/Math.h"
#include "Vela/Scene/Components.h"

namespace Vela
{
    class Scene;

    // Lightweight handle to an entity inside a scene. Handles validate themselves
    // through the owning scene, so stale handles are always safe to query.
    class Entity
    {
    public:
        Entity() = default;

        UUID GetUUID() const;
        const std::string& GetName() const;
        void SetName(std::string_view name);

        Scene* GetScene() const { return m_Scene; }
        bool IsValid() const;
        bool IsActiveInHierarchy() const;
        operator bool() const { return IsValid(); }

        Entity GetParent() const;
        void SetParent(Entity parent);
        void DetachFromParent();
        const std::vector<UUID>& GetChildren() const;

        // World-space transform accumulated through the parent chain.
        Matrix4 GetWorldTransform() const;
        Vector3 GetWorldTranslation() const;

        template<typename T, typename... Args>
        T& AddComponent(Args&&... args);

        template<typename T>
        void RemoveComponent();

        template<typename T>
        bool HasComponent() const;

        template<typename T>
        T& GetComponent() const;

        template<typename T>
        T* TryGetComponent() const;

        bool operator==(const Entity& other) const
        {
            return m_Scene == other.m_Scene && m_Index == other.m_Index && m_Generation == other.m_Generation;
        }
        bool operator!=(const Entity& other) const { return !(*this == other); }

        static const Entity Null;

    private:
        Entity(Scene* scene, uint32_t index, uint32_t generation)
            : m_Scene(scene), m_Index(index), m_Generation(generation)
        {
        }

        Scene* m_Scene = nullptr;
        uint32_t m_Index = InvalidIndex;
        uint32_t m_Generation = 0;

        friend class Scene;
    };
}
