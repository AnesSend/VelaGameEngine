#include "VelaPch.h"

#include "Vela/Scene/Scene.h"

namespace Vela
{
    Scene::Scene(std::string name)
        : m_Name(std::move(name))
    {
    }

    Scene::~Scene() = default;

    Entity Scene::CreateEntity(std::string_view name)
    {
        return CreateEntityWithUUID(UUID::Generate(), name);
    }

    Entity Scene::CreateEntityWithUUID(UUID uuid, std::string_view name)
    {
        uint32_t index = InvalidIndex;
        if (!m_FreeIndices.empty())
        {
            index = m_FreeIndices.back();
            m_FreeIndices.pop_back();
        }
        else
        {
            index = static_cast<uint32_t>(m_Entities.size());
            m_Entities.emplace_back();
        }

        EntityRecord& record = m_Entities[index];
        record.Id = uuid;
        record.Name = std::string(name);
        record.Alive = true;

        m_EntityCount++;
        m_EntityNames[index] = {record.Id, record.Name};
        m_RootEntities.push_back(uuid);
        BumpChangeVersion();

        Entity entity(this, index, record.Generation);

        AddComponent<TransformComponent>(entity);
        AddComponent<RelationshipComponent>(entity);

        return entity;
    }

    void Scene::DestroyEntity(Entity entity)
    {
        if (!IsValid(entity))
            return;

        const UUID uuid = entity.GetUUID();

        // Destroy children first, from a copy because the child list is mutated.
        std::vector<UUID> children;
        if (const RelationshipComponent* relationship = TryGetComponent<RelationshipComponent>(entity))
            children = relationship->Children;

        for (const UUID& childUUID : children)
        {
            if (Entity child = FindEntityByUUID(childUUID))
                DestroyEntity(child);
        }

        for (const auto& [type, pool] : m_Pools)
        {
            (void)type;
            pool->Remove(entity.m_Index);
        }

        RemoveFromHierarchy(entity);

        EntityRecord& record = m_Entities[entity.m_Index];
        record.Alive = false;
        record.Generation++;
        record.Name.clear();
        record.Id = UUID();

        m_EntityNames.erase(entity.m_Index);
        m_FreeIndices.push_back(entity.m_Index);
        m_EntityCount--;

        m_PendingDestruction.erase(std::remove(m_PendingDestruction.begin(), m_PendingDestruction.end(), uuid),
            m_PendingDestruction.end());

        BumpChangeVersion();
    }

    void Scene::RequestDestroy(Entity entity)
    {
        if (!IsValid(entity))
            return;

        const UUID uuid = entity.GetUUID();
        if (std::find(m_PendingDestruction.begin(), m_PendingDestruction.end(), uuid) == m_PendingDestruction.end())
            m_PendingDestruction.push_back(uuid);
    }

    void Scene::FlushPendingDestruction()
    {
        if (m_PendingDestruction.empty())
            return;

        const std::vector<UUID> pending = std::move(m_PendingDestruction);
        m_PendingDestruction.clear();

        for (const UUID& uuid : pending)
        {
            if (Entity entity = FindEntityByUUID(uuid))
                DestroyEntity(entity);
        }
    }

    bool Scene::IsValid(Entity entity) const
    {
        if (entity.m_Scene != this)
            return false;
        if (entity.m_Index >= m_Entities.size())
            return false;

        const EntityRecord& record = m_Entities[entity.m_Index];
        return record.Alive && record.Generation == entity.m_Generation;
    }

    bool Scene::IsValidIndex(uint32_t index, uint32_t generation) const
    {
        if (index >= m_Entities.size())
            return false;
        const EntityRecord& record = m_Entities[index];
        return record.Alive && record.Generation == generation;
    }

    Entity Scene::GetEntityByIndex(uint32_t index) const
    {
        if (index >= m_Entities.size() || !m_Entities[index].Alive)
            return Entity::Null;
        return Entity(const_cast<Scene*>(this), index, m_Entities[index].Generation);
    }

    Entity Scene::FindEntityByUUID(UUID uuid) const
    {
        if (!uuid.IsValid())
            return Entity::Null;

        for (uint32_t index = 0; index < m_Entities.size(); ++index)
        {
            const EntityRecord& record = m_Entities[index];
            if (record.Alive && record.Id == uuid)
                return Entity(const_cast<Scene*>(this), index, record.Generation);
        }

        return Entity::Null;
    }

    Entity Scene::FindEntityByName(std::string_view name) const
    {
        for (uint32_t index = 0; index < m_Entities.size(); ++index)
        {
            const EntityRecord& record = m_Entities[index];
            if (record.Alive && record.Name == name)
                return Entity(const_cast<Scene*>(this), index, record.Generation);
        }

        return Entity::Null;
    }

    UUID Scene::GetEntityUUID(Entity entity) const
    {
        VELA_CORE_ASSERT(IsValid(entity), "Invalid entity handle");
        return m_Entities[entity.m_Index].Id;
    }

    const std::string& Scene::GetEntityName(Entity entity) const
    {
        static const std::string empty;
        if (!IsValid(entity))
            return empty;
        return m_Entities[entity.m_Index].Name;
    }

    void Scene::SetEntityName(Entity entity, std::string name)
    {
        if (!IsValid(entity))
            return;
        m_Entities[entity.m_Index].Name = std::move(name);
        m_EntityNames[entity.m_Index] = {m_Entities[entity.m_Index].Id, m_Entities[entity.m_Index].Name};
        BumpChangeVersion();
    }

    Entity Scene::GetPrimaryCamera() const
    {
        Entity fallback = Entity::Null;
        for (uint32_t index = 0; index < m_Entities.size(); ++index)
        {
            if (!m_Entities[index].Alive)
                continue;

            const auto it = m_Pools.find(std::type_index(typeid(CameraComponent)));
            if (it == m_Pools.end())
                break;

            auto* pool = static_cast<ComponentPool<CameraComponent>*>(it->second.get());
            const auto componentIt = pool->Components.find(index);
            if (componentIt == pool->Components.end())
                continue;

            Entity entity(const_cast<Scene*>(this), index, m_Entities[index].Generation);
            if (componentIt->second.Primary)
                return entity;
            if (!fallback)
                fallback = entity;
        }

        return fallback;
    }

    void Scene::Clear()
    {
        m_Entities.clear();
        m_FreeIndices.clear();
        m_PendingDestruction.clear();
        m_RootEntities.clear();
        m_EntityNames.clear();
        m_Pools.clear();
        m_EntityCount = 0;
        m_Environment = SceneEnvironment();
        BumpChangeVersion();
    }

    Entity Scene::GetParent(Entity entity) const
    {
        if (!IsValid(entity))
            return Entity::Null;

        const RelationshipComponent* relationship = TryGetComponent<RelationshipComponent>(entity);
        if (!relationship || !relationship->Parent.IsValid())
            return Entity::Null;

        return FindEntityByUUID(relationship->Parent);
    }

    void Scene::SetParent(Entity child, Entity parent)
    {
        if (!IsValid(child))
            return;
        if (child == parent)
        {
            VELA_CORE_WARN("An entity cannot be parented to itself");
            return;
        }

        if (parent && !IsValid(parent))
            return;

        // Reject cycles: the new parent may not be a descendant of the child.
        if (parent)
        {
            Entity ancestor = parent;
            int guard = 0;
            while (ancestor && guard++ < 256)
            {
                if (ancestor == child)
                {
                    VELA_CORE_WARN("Rejected parenting: it would create a cycle");
                    return;
                }
                ancestor = GetParent(ancestor);
            }
        }

        RemoveFromHierarchy(child);

        RelationshipComponent& childRelationship = GetOrCreatePool<RelationshipComponent>()
            .Components[child.m_Index];

        if (parent)
        {
            childRelationship.Parent = parent.GetUUID();
            RelationshipComponent& parentRelationship = GetOrCreatePool<RelationshipComponent>()
                .Components[parent.m_Index];
            if (std::find(parentRelationship.Children.begin(), parentRelationship.Children.end(), child.GetUUID()) ==
                parentRelationship.Children.end())
            {
                parentRelationship.Children.push_back(child.GetUUID());
            }
        }
        else
        {
            childRelationship.Parent = UUID();
            AddRootEntity(child.GetUUID());
        }

        BumpChangeVersion();
    }

    void Scene::RemoveFromHierarchy(Entity entity)
    {
        const UUID uuid = entity.GetUUID();
        const RelationshipComponent* relationship = TryGetComponent<RelationshipComponent>(entity);

        if (relationship && relationship->Parent.IsValid())
        {
            if (Entity parent = FindEntityByUUID(relationship->Parent))
            {
                if (RelationshipComponent* parentRelationship = TryGetComponent<RelationshipComponent>(parent))
                {
                    parentRelationship->Children.erase(std::remove(parentRelationship->Children.begin(),
                        parentRelationship->Children.end(), uuid), parentRelationship->Children.end());
                }
            }
            if (RelationshipComponent* mutableRelationship = TryGetComponent<RelationshipComponent>(entity))
                mutableRelationship->Parent = UUID();
        }
        else
        {
            RemoveRootEntity(uuid);
        }

        BumpChangeVersion();
    }

    void Scene::SetWorldTransform(Entity entity, const Matrix4& world)
    {
        if (!IsValid(entity))
            return;

        Matrix4 parentWorld(1.0f);
        if (Entity parent = GetParent(entity))
            parentWorld = GetWorldTransform(parent);

        const Matrix4 local = glm::inverse(parentWorld) * world;
        Vector3 translation(0.0f);
        Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
        Vector3 scale(1.0f);
        Math::DecomposeTransform(local, translation, rotation, scale);

        Transform& transform = entity.GetComponent<TransformComponent>().Local;
        transform.Translation = translation;
        transform.Rotation = Degrees(glm::eulerAngles(rotation));
        transform.Scale = scale;
        BumpChangeVersion();
    }

    Matrix4 Scene::GetWorldTransform(Entity entity) const
    {
        if (!IsValid(entity))
            return Matrix4(1.0f);

        Matrix4 world = entity.GetComponent<TransformComponent>().Local.GetMatrix();

        Entity current = entity;
        int guard = 0;
        while (guard++ < 256)
        {
            Entity parent = GetParent(current);
            if (!parent)
                break;
            world = parent.GetComponent<TransformComponent>().Local.GetMatrix() * world;
            current = parent;
        }

        return world;
    }

    Vector3 Scene::GetWorldTranslation(Entity entity) const
    {
        return Vector3(GetWorldTransform(entity)[3]);
    }

    void Scene::RebuildHierarchy()
    {
        m_RootEntities.clear();

        for (uint32_t index = 0; index < m_Entities.size(); ++index)
        {
            if (!m_Entities[index].Alive)
                continue;

            Entity entity(const_cast<Scene*>(this), index, m_Entities[index].Generation);
            RelationshipComponent& relationship = GetOrCreatePool<RelationshipComponent>()
                .Components[index];

            if (relationship.Parent.IsValid() && !FindEntityByUUID(relationship.Parent))
                relationship.Parent = UUID();

            relationship.Children.erase(std::remove_if(relationship.Children.begin(), relationship.Children.end(),
                [this](const UUID& child) { return !FindEntityByUUID(child); }), relationship.Children.end());

            if (!relationship.Parent.IsValid())
                AddRootEntity(entity.GetUUID());
        }
    }

    void Scene::AddRootEntity(UUID uuid)
    {
        if (std::find(m_RootEntities.begin(), m_RootEntities.end(), uuid) == m_RootEntities.end())
            m_RootEntities.push_back(uuid);
    }

    void Scene::RemoveRootEntity(UUID uuid)
    {
        m_RootEntities.erase(std::remove(m_RootEntities.begin(), m_RootEntities.end(), uuid),
            m_RootEntities.end());
    }

    void Scene::ValidateEntity(Entity entity) const
    {
        (void)entity;
        VELA_CORE_ASSERT(IsValid(entity), "Invalid entity handle");
    }
}
