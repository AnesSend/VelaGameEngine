#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Core/UUID.h"
#include "Vela/Scene/Scene.h"

namespace Vela
{
    class PhysicsWorld;

    struct ScriptInstanceInfo
    {
        UUID Entity;
        std::string Path;
        bool Failed = false;
    };

    // Hosts the Lua runtime and drives entity behaviour.
    //
    // Every entity with an enabled ScriptComponent owns one script instance.
    // A script file returns a table of lifecycle functions; the engine builds a
    // per-entity table whose metatable is the script table, so `self` holds the
    // owning entity and each instance gets its own fields:
    //
    //     local Spinner = {}
    //
    //     function Spinner:OnCreate()
    //         self.speed = 90
    //     end
    //
    //     function Spinner:OnUpdate(dt)
    //         local x, y, z = 0, self.speed * dt, 0
    //         local rotation = self.entity:GetRotation()
    //         self.entity:SetRotation(rotation.x + x, rotation.y + y, rotation.z + z)
    //     end
    //
    //     return Spinner
    //
    // The global `Vela` table exposes entity creation, prefabs, raycasts and
    // logging; see AGENTS.md for the full script API.
    class ScriptEngine
    {
    public:
        static constexpr const char* ScriptExtension = ".lua";

        explicit ScriptEngine(Scene& scene, PhysicsWorld* physics = nullptr);
        ~ScriptEngine();

        ScriptEngine(const ScriptEngine&) = delete;
        ScriptEngine& operator=(const ScriptEngine&) = delete;

        // Starts every enabled script in the scene and calls OnCreate.
        bool Initialize();
        // Calls OnDestroy on every live instance and releases the Lua state.
        void Shutdown();
        bool IsRunning() const;

        // One frame: OnUpdate(dt) on each instance, then starts scripts that were
        // attached during the frame and drops instances whose entity is gone.
        void Update(float deltaTime);

        // Attaches to a single entity and calls OnCreate.
        bool StartEntity(Entity entity, std::string& outError);
        void StopEntity(Entity entity);

        // Runs a source file or string once without lifecycle callbacks.
        bool RunFile(std::string_view path, std::string& outError);
        bool RunString(std::string_view source, std::string_view chunkName, std::string& outError);

        // Calls a zero argument global function and reports Lua errors.
        bool CallFunction(std::string_view functionName, std::string& outError);

        bool TryGetGlobalNumber(std::string_view name, double& outValue) const;

        size_t GetInstanceCount() const;
        const std::vector<ScriptInstanceInfo>& GetInstances() const;
        bool IsEntityScriptRunning(Entity entity) const;

        Scene& GetScene() { return m_Scene; }
        PhysicsWorld* GetPhysics() const { return m_Physics; }
        float GetDeltaTime() const;

    private:
        struct Impl;

        Scene& m_Scene;
        PhysicsWorld* m_Physics = nullptr;
        Scope<Impl> m_Impl;
        mutable std::vector<ScriptInstanceInfo> m_InstanceCache;
    };
}
