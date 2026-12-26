#include "VelaPch.h"

#include "Vela/Scene/Entity.h"

#include "Vela/Scene/Scene.h"

namespace Vela
{
    const Entity Entity::Null;

    UUID Entity::GetUUID() const
    {
        return IsValid() ? m_Scene->GetEntityUUID(*this) : UUID();
    }

    const std::string& Entity::GetName() const
    {
        static const std::string empty;
        return IsValid() ? m_Scene->GetEntityName(*this) : empty;
    }

    void Entity::SetName(std::string_view name)
    {
        if (IsValid())
            m_Scene->SetEntityName(*this, std::string(name));
    }

    bool Entity::IsValid() const
    {
        return m_Scene != nullptr && m_Scene->IsValid(*this);
    }

    bool Entity::IsActiveInHierarchy() const
    {
        if (!IsValid())
            return false;

        Entity current = *this;
        int guard = 0;
        while (guard++ < 256)
        {
            Entity parent = current.GetParent();
            if (!parent)
                return true;
            current = parent;
        }
        return true;
    }

    Entity Entity::GetParent() const
    {
        return IsValid() ? m_Scene->GetParent(*this) : Entity::Null;
    }

    void Entity::SetParent(Entity parent)
    {
        if (IsValid())
            m_Scene->SetParent(*this, parent);
    }

    void Entity::DetachFromParent()
    {
        if (IsValid())
            m_Scene->SetParent(*this, Entity::Null);
    }

    const std::vector<UUID>& Entity::GetChildren() const
    {
        static const std::vector<UUID> empty;
        if (!IsValid())
            return empty;
        const RelationshipComponent* relationship = TryGetComponent<RelationshipComponent>();
        return relationship ? relationship->Children : empty;
    }

    Matrix4 Entity::GetWorldTransform() const
    {
        return IsValid() ? m_Scene->GetWorldTransform(*this) : Matrix4(1.0f);
    }

    Vector3 Entity::GetWorldTranslation() const
    {
        return IsValid() ? m_Scene->GetWorldTranslation(*this) : Vector3(0.0f);
    }
}
