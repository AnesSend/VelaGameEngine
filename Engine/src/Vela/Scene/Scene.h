#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Core/Assert.h"
#include "Vela/Core/Time.h"
#include "Vela/Core/UUID.h"
#include "Vela/Scene/Components.h"
#include "Vela/Scene/Entity.h"

#include <map>
#include <typeindex>
#include <unordered_map>

namespace Vela
{
    class Scene
    {
    public:
        explicit Scene(std::string name = "Untitled");
        ~Scene();

        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;

        const std::string& GetName() const { return m_Name; }
        void SetName(std::string name) { m_Name = std::move(name); }

        SceneEnvironment& GetEnvironment() { return m_Environment; }
        const SceneEnvironment& GetEnvironment() const { return m_Environment; }

        Entity CreateEntity(std::string_view name = "Entity");
        Entity CreateEntityWithUUID(UUID uuid, std::string_view name = "Entity");

        // Immediate destruction. Invalidation happens before the call returns.
        void DestroyEntity(Entity entity);

        // Deferred destruction, used by scripts so that iteration stays safe.
        void RequestDestroy(Entity entity);
        void FlushPendingDestruction();
        size_t GetPendingDestructionCount() const { return m_PendingDestruction.size(); }

        bool IsValid(Entity entity) const;
        bool IsValidIndex(uint32_t index, uint32_t generation) const;

        Entity GetEntityByIndex(uint32_t index) const;
        UUID GetEntityUUID(Entity entity) const;
        const std::string& GetEntityName(Entity entity) const;
        void SetEntityName(Entity entity, std::string name);
        Entity FindEntityByUUID(UUID uuid) const;
        Entity FindEntityByName(std::string_view name) const;
        Entity GetPrimaryCamera() const;

        size_t GetEntityCount() const { return m_EntityCount; }
        const std::map<uint32_t, std::pair<UUID, std::string>>& GetEntityList() const { return m_EntityNames; }

        const std::vector<UUID>& GetRootEntities() const { return m_RootEntities; }

        void Clear();

        // Component access.
        template<typename T, typename... Args>
        T& AddComponent(Entity entity, Args&&... args);

        template<typename T>
        void RemoveComponent(Entity entity);

        template<typename T>
        bool HasComponent(Entity entity) const;

        template<typename T>
        T& GetComponent(Entity entity) const;

        template<typename T>
        T* TryGetComponent(Entity entity) const;

        template<typename T>
        size_t GetComponentCount() const;

        template<typename T>
        std::map<uint32_t, T>& GetComponents();

        template<typename T>
        const std::map<uint32_t, T>& GetComponents() const;

        // Iterates every entity that owns all of the given components.
        template<typename... Ts, typename Func>
        void Each(Func&& func);

        template<typename Func>
        void EachEntity(Func&& func);

        Matrix4 GetWorldTransform(Entity entity) const;
        Vector3 GetWorldTranslation(Entity entity) const;
        void SetWorldTransform(Entity entity, const Matrix4& world);

        // Resolves the parent chain, guarding against cycles.
        Entity GetParent(Entity entity) const;
        void SetParent(Entity child, Entity parent);

        // Called after deserialization to rebuild hierarchy bookkeeping.
        void RebuildHierarchy();

        uint64_t GetChangeVersion() const { return m_ChangeVersion; }
        void BumpChangeVersion() { ++m_ChangeVersion; }

    private:
        struct EntityRecord
        {
            UUID Id;
            std::string Name;
            uint32_t Generation = 0;
            bool Alive = false;
        };

        struct IComponentPool
        {
            virtual ~IComponentPool() = default;
            virtual void Remove(uint32_t index) = 0;
            virtual bool Has(uint32_t index) const = 0;
            virtual size_t Count() const = 0;
        };

        template<typename T>
        struct ComponentPool final : IComponentPool
        {
            std::map<uint32_t, T> Components;

            void Remove(uint32_t index) override { Components.erase(index); }
            bool Has(uint32_t index) const override { return Components.find(index) != Components.end(); }
            size_t Count() const override { return Components.size(); }
        };

        template<typename T>
        ComponentPool<T>* TryGetPool() const;

        template<typename T>
        ComponentPool<T>& GetOrCreatePool();

        void RemoveFromHierarchy(Entity entity);
        void AddRootEntity(UUID uuid);
        void RemoveRootEntity(UUID uuid);
        void ValidateEntity(Entity entity) const;

        std::string m_Name;
        SceneEnvironment m_Environment;
        std::vector<EntityRecord> m_Entities;
        std::vector<uint32_t> m_FreeIndices;
        std::vector<UUID> m_PendingDestruction;
        std::vector<UUID> m_RootEntities;
        std::map<uint32_t, std::pair<UUID, std::string>> m_EntityNames;
        std::unordered_map<std::type_index, Scope<IComponentPool>> m_Pools;
        size_t m_EntityCount = 0;
        uint64_t m_ChangeVersion = 1;
    };

    template<typename T>
    constexpr const char* GetComponentTypeName()
    {
        return ComponentName<T>::Value;
    }

    // ---------------------------------------------------------------------
    // Templates
    // ---------------------------------------------------------------------

    template<typename T>
    Scene::ComponentPool<T>* Scene::TryGetPool() const
    {
        const auto it = m_Pools.find(std::type_index(typeid(T)));
        if (it == m_Pools.end())
            return nullptr;
        return static_cast<ComponentPool<T>*>(it->second.get());
    }

    template<typename T>
    Scene::ComponentPool<T>& Scene::GetOrCreatePool()
    {
        const auto it = m_Pools.find(std::type_index(typeid(T)));
        if (it != m_Pools.end())
            return *static_cast<ComponentPool<T>*>(it->second.get());

        auto pool = CreateScope<ComponentPool<T>>();
        ComponentPool<T>* rawPool = pool.get();
        m_Pools.emplace(std::type_index(typeid(T)), std::move(pool));
        return *rawPool;
    }

    template<typename T, typename... Args>
    T& Scene::AddComponent(Entity entity, Args&&... args)
    {
        ValidateEntity(entity);
        ComponentPool<T>& pool = GetOrCreatePool<T>();
        T& component = pool.Components[entity.m_Index];
        component = T{std::forward<Args>(args)...};
        BumpChangeVersion();
        return component;
    }

    template<typename T>
    void Scene::RemoveComponent(Entity entity)
    {
        ValidateEntity(entity);
        if (ComponentPool<T>* pool = TryGetPool<T>())
        {
            pool->Remove(entity.m_Index);
            BumpChangeVersion();
        }
    }

    template<typename T>
    bool Scene::HasComponent(Entity entity) const
    {
        if (!IsValid(entity))
            return false;
        const ComponentPool<T>* pool = TryGetPool<T>();
        return pool != nullptr && pool->Has(entity.m_Index);
    }

    template<typename T>
    T& Scene::GetComponent(Entity entity) const
    {
        T* component = TryGetComponent<T>(entity);
        VELA_CORE_ASSERT(component != nullptr, "Entity does not have the requested component");
        return *component;
    }

    template<typename T>
    T* Scene::TryGetComponent(Entity entity) const
    {
        if (!IsValid(entity))
            return nullptr;
        ComponentPool<T>* pool = TryGetPool<T>();
        if (!pool)
            return nullptr;

        const auto it = pool->Components.find(entity.m_Index);
        return it == pool->Components.end() ? nullptr : &it->second;
    }

    template<typename T>
    size_t Scene::GetComponentCount() const
    {
        const ComponentPool<T>* pool = TryGetPool<T>();
        return pool ? pool->Count() : 0;
    }

    template<typename T>
    std::map<uint32_t, T>& Scene::GetComponents()
    {
        return GetOrCreatePool<T>().Components;
    }

    template<typename T>
    const std::map<uint32_t, T>& Scene::GetComponents() const
    {
        const ComponentPool<T>* pool = TryGetPool<T>();
        static const std::map<uint32_t, T> empty;
        return pool ? pool->Components : empty;
    }

    template<typename... Ts, typename Func>
    void Scene::Each(Func&& func)
    {
        if constexpr (sizeof...(Ts) == 0)
        {
            EachEntity(std::forward<Func>(func));
            return;
        }
        else
        {
            using First = std::tuple_element_t<0, std::tuple<Ts...>>;
            ComponentPool<First>* pool = TryGetPool<First>();
            if (!pool)
                return;

            std::vector<uint32_t> indices;
            indices.reserve(pool->Components.size());
            for (const auto& [index, component] : pool->Components)
                indices.push_back(index);

            for (const uint32_t index : indices)
            {
                if (index >= m_Entities.size() || !m_Entities[index].Alive)
                    continue;

                Entity entity(this, index, m_Entities[index].Generation);

                if ((HasComponent<Ts>(entity) && ...))
                    func(entity, GetComponent<Ts>(entity)...);
            }
        }
    }

    template<typename Func>
    void Scene::EachEntity(Func&& func)
    {
        std::vector<uint32_t> indices;
        indices.reserve(m_EntityCount);
        for (uint32_t index = 0; index < m_Entities.size(); ++index)
        {
            if (m_Entities[index].Alive)
                indices.push_back(index);
        }

        for (const uint32_t index : indices)
        {
            if (index >= m_Entities.size() || !m_Entities[index].Alive)
                continue;
            func(Entity(this, index, m_Entities[index].Generation));
        }
    }

    // ---------------------------------------------------------------------
    // Entity templates
    // ---------------------------------------------------------------------

    template<typename T, typename... Args>
    T& Entity::AddComponent(Args&&... args)
    {
        VELA_CORE_ASSERT(m_Scene != nullptr, "Cannot add a component to a detached entity");
        return m_Scene->AddComponent<T>(*this, std::forward<Args>(args)...);
    }

    template<typename T>
    void Entity::RemoveComponent()
    {
        VELA_CORE_ASSERT(m_Scene != nullptr, "Cannot remove a component from a detached entity");
        m_Scene->RemoveComponent<T>(*this);
    }

    template<typename T>
    bool Entity::HasComponent() const
    {
        return m_Scene != nullptr && m_Scene->HasComponent<T>(*this);
    }

    template<typename T>
    T& Entity::GetComponent() const
    {
        VELA_CORE_ASSERT(m_Scene != nullptr, "Cannot get a component from a detached entity");
        return m_Scene->GetComponent<T>(*this);
    }

    template<typename T>
    T* Entity::TryGetComponent() const
    {
        return m_Scene != nullptr ? m_Scene->TryGetComponent<T>(*this) : nullptr;
    }
}
