#include "VelaPch.h"

#include "Vela/Scripting/ScriptEngine.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/Physics/PhysicsWorld.h"
#include "Vela/Scene/ComponentProperties.h"
#include "Vela/Scene/SceneSerializer.h"

extern "C"
{
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

namespace Vela
{
    namespace
    {
        constexpr const char* EntityMetatable = "Vela.Entity";

        // Entity userdata never stores a pointer to the entity record: it stores the
        // UUID and resolves through the scene, so a handle to a destroyed entity is
        // detectable instead of dangling.
        struct EntityHandle
        {
            Scene* Owner = nullptr;
            UUID Id;
        };

        EntityHandle* PushEntity(lua_State* state, Entity entity)
        {
            if (!entity || entity.GetScene() == nullptr)
            {
                lua_pushnil(state);
                return nullptr;
            }

            auto* handle = static_cast<EntityHandle*>(lua_newuserdatauv(state, sizeof(EntityHandle), 0));
            handle->Owner = entity.GetScene();
            handle->Id = entity.GetUUID();
            luaL_setmetatable(state, EntityMetatable);
            return handle;
        }

        Entity ResolveEntity(const EntityHandle* handle)
        {
            if (handle == nullptr || handle->Owner == nullptr)
                return Entity::Null;
            return handle->Owner->FindEntityByUUID(handle->Id);
        }

        EntityHandle* CheckEntityHandle(lua_State* state, int index)
        {
            auto* handle = static_cast<EntityHandle*>(luaL_testudata(state, index, EntityMetatable));
            if (handle == nullptr)
                luaL_argerror(state, index, "Vela.Entity expected");
            return handle;
        }

        // Argument form: either three numbers or a single { x = , y = , z = } table.
        Vector3 ToVector(lua_State* state, int index)
        {
            if (lua_istable(state, index))
            {
                index = lua_absindex(state, index);
                Vector3 value(0.0f);
                lua_getfield(state, index, "x");
                value.x = static_cast<float>(luaL_optnumber(state, -1, 0.0));
                lua_pop(state, 1);
                lua_getfield(state, index, "y");
                value.y = static_cast<float>(luaL_optnumber(state, -1, 0.0));
                lua_pop(state, 1);
                lua_getfield(state, index, "z");
                value.z = static_cast<float>(luaL_optnumber(state, -1, 0.0));
                lua_pop(state, 1);
                return value;
            }

            Vector3 value(0.0f);
            value.x = static_cast<float>(luaL_optnumber(state, index, 0.0));
            value.y = static_cast<float>(luaL_optnumber(state, index + 1, 0.0));
            value.z = static_cast<float>(luaL_optnumber(state, index + 2, 0.0));
            return value;
        }

        void PushVector(lua_State* state, const Vector3& value)
        {
            lua_createtable(state, 3, 3);
            lua_pushnumber(state, value.x);
            lua_setfield(state, -2, "x");
            lua_pushnumber(state, value.y);
            lua_setfield(state, -2, "y");
            lua_pushnumber(state, value.z);
            lua_setfield(state, -2, "z");
        }

        void PushPropertyValue(lua_State* state, const PropertyValue& value)
        {
            switch (value.GetKind())
            {
                case PropertyValue::Kind::Bool: lua_pushboolean(state, value.AsBool()); break;
                case PropertyValue::Kind::Number: lua_pushnumber(state, value.AsNumber()); break;
                case PropertyValue::Kind::Vector: PushVector(state, value.AsVector()); break;
                case PropertyValue::Kind::Text: lua_pushstring(state, value.AsText().c_str()); break;
                case PropertyValue::Kind::None:
                default: lua_pushnil(state); break;
            }
        }

        PropertyValue ToPropertyValue(lua_State* state, int index)
        {
            switch (lua_type(state, index))
            {
                case LUA_TBOOLEAN: return PropertyValue::FromBool(lua_toboolean(state, index) != 0);
                case LUA_TNUMBER: return PropertyValue::FromNumber(lua_tonumber(state, index));
                case LUA_TSTRING: return PropertyValue::FromText(lua_tostring(state, index));
                case LUA_TTABLE: return PropertyValue::FromVector(ToVector(state, index));
                default: return PropertyValue{};
            }
        }

        int Traceback(lua_State* state)
        {
            const char* message = lua_tostring(state, 1);
            luaL_traceback(state, state, message, 1);
            return 1;
        }

    }

    struct ScriptEngine::Impl
    {
        struct Instance
        {
            UUID Entity;
            std::string Path;
            int TableRef = LUA_NOREF;
            bool Failed = false;
        };

        lua_State* State = nullptr;
        std::vector<Instance> Instances;
        double DeltaTime = 0.0;

        Scene& SceneRef;
        PhysicsWorld* PhysicsRef = nullptr;

        Impl(Scene& scene, PhysicsWorld* physics)
            : SceneRef(scene), PhysicsRef(physics)
        {
        }

        ~Impl()
        {
            Close();
        }

        // --- stack helpers ---------------------------------------------------

        bool ProtectedCall(int argumentCount, int resultCount, std::string& outError)
        {
            const int functionIndex = lua_gettop(State) - argumentCount;
            lua_pushcfunction(State, Traceback);
            lua_insert(State, functionIndex);
            const int status = lua_pcall(State, argumentCount, resultCount, functionIndex);
            lua_remove(State, functionIndex);

            if (status != LUA_OK)
            {
                const char* message = lua_tostring(State, -1);
                outError = message != nullptr ? message : "unknown Lua error";
                lua_pop(State, 1);
                return false;
            }

            return true;
        }

        void Close()
        {
            if (State == nullptr)
                return;

            DestroyInstances();
            lua_close(State);
            State = nullptr;
        }

        void DestroyInstances()
        {
            // OnDestroy is best effort: a script that throws must not stop the rest
            // of the shutdown path.
            for (auto instance = Instances.rbegin(); instance != Instances.rend(); ++instance)
            {
                if (instance->Failed || instance->TableRef == LUA_NOREF)
                    continue;

                const Entity entity = SceneRef.FindEntityByUUID(instance->Entity);
                if (!entity)
                    continue;

                std::string error;
                CallInstanceMethod(*instance, "OnDestroy", 0, error);
                if (!error.empty())
                    VELA_CORE_ERROR("Script '%s' OnDestroy failed: %s", instance->Path.c_str(), error.c_str());
            }

            for (Instance& instance : Instances)
            {
                if (instance.TableRef != LUA_NOREF)
                    luaL_unref(State, LUA_REGISTRYINDEX, instance.TableRef);
                instance.TableRef = LUA_NOREF;
            }
            Instances.clear();
        }

        bool PushInstanceTable(const Instance& instance)
        {
            if (instance.TableRef == LUA_NOREF)
                return false;
            lua_rawgeti(State, LUA_REGISTRYINDEX, instance.TableRef);
            return true;
        }

        // Calls a lifecycle method on the instance table. The method is looked up
        // through the metatable, so a script without the hook is simply skipped.
        // `pushArguments` pushes exactly `argumentCount` values onto the stack.
        bool CallInstanceMethod(const Instance& instance, const char* method, int argumentCount,
            std::string& outError, const std::function<void()>& pushArguments = {})
        {
            const int base = lua_gettop(State);

            if (!PushInstanceTable(instance))
            {
                outError = "script instance is not loaded";
                return false;
            }

            lua_getfield(State, -1, method);
            if (!lua_isfunction(State, -1))
            {
                lua_settop(State, base);
                return true;
            }

            lua_pushvalue(State, -2);
            if (argumentCount > 0)
            {
                if (!pushArguments)
                {
                    lua_settop(State, base);
                    outError = "internal error: missing script arguments";
                    return false;
                }
                pushArguments();
            }

            const bool called = ProtectedCall(argumentCount + 1, 0, outError);
            lua_settop(State, base);
            return called;
        }

        // --- instances -------------------------------------------------------

        // Leaves the compiled chunk on the stack.
        bool LoadChunk(std::string_view path, std::string& outError)
        {
            const std::filesystem::path resolved = VFS::Resolve(path);
            std::string source;
            if (!FileSystem::ReadTextFile(resolved, source))
            {
                outError = "script file not found: " + resolved.string();
                return false;
            }

            const std::string chunkName = "@" + FileSystem::ToGenericString(resolved);
            if (luaL_loadbufferx(State, source.data(), source.size(), chunkName.c_str(), "t") != LUA_OK)
            {
                const char* message = lua_tostring(State, -1);
                outError = message != nullptr ? message : "failed to compile script";
                lua_pop(State, 1);
                return false;
            }

            return true;
        }

        // Leaves the script table on the stack.
        bool PushScriptTable(std::string_view path, std::string& outError)
        {
            if (!LoadChunk(path, outError))
                return false;

            if (!ProtectedCall(0, 1, outError))
                return false;

            if (!lua_istable(State, -1))
            {
                lua_pop(State, 1);
                outError = "script '" + std::string(path) + "' must return a table";
                return false;
            }

            return true;
        }

        bool StartInstance(Entity entity, const std::string& path, std::string& outError)
        {
            const int base = lua_gettop(State);

            // A script that cannot load is still tracked as a failed instance:
            // that keeps `script list` honest and stops the engine retrying it
            // every frame.
            Instance instance;
            instance.Entity = entity.GetUUID();
            instance.Path = path;

            if (!PushScriptTable(path, outError))
            {
                lua_settop(State, base);
                instance.Failed = true;
                Instances.push_back(instance);
                return false;
            }

            // The instance table inherits the script table through __index, so
            // methods and shared defaults resolve while per-entity fields stay
            // local to the instance.
            lua_newtable(State);
            lua_newtable(State);
            lua_pushvalue(State, -3);
            lua_setfield(State, -2, "__index");
            lua_setmetatable(State, -2);

            lua_pushliteral(State, "entity");
            PushEntity(State, entity);
            lua_settable(State, -3);

            lua_pushliteral(State, "name");
            lua_pushstring(State, entity.GetName().c_str());
            lua_settable(State, -3);

            lua_pushliteral(State, "enabled");
            lua_pushboolean(State, 1);
            lua_settable(State, -3);

            instance.TableRef = luaL_ref(State, LUA_REGISTRYINDEX);
            lua_settop(State, base);

            std::string createError;
            if (!CallInstanceMethod(instance, "OnCreate", 0, createError))
            {
                VELA_CORE_ERROR("Script '%s' OnCreate failed: %s", path.c_str(), createError.c_str());
                instance.Failed = true;
                outError = createError;
            }

            Instances.push_back(instance);
            return !instance.Failed;
        }

        void StopInstance(size_t index)
        {
            Instance& instance = Instances[index];
            if (!instance.Failed)
            {
                std::string error;
                CallInstanceMethod(instance, "OnDestroy", 0, error);
                if (!error.empty())
                    VELA_CORE_ERROR("Script '%s' OnDestroy failed: %s", instance.Path.c_str(), error.c_str());
            }

            if (instance.TableRef != LUA_NOREF)
                luaL_unref(State, LUA_REGISTRYINDEX, instance.TableRef);

            Instances.erase(Instances.begin() + static_cast<std::ptrdiff_t>(index));
        }

        const Instance* FindInstance(UUID entity) const
        {
            for (const Instance& instance : Instances)
            {
                if (instance.Entity == entity)
                    return &instance;
            }
            return nullptr;
        }

        // Removes instances that lost their entity or their ScriptComponent and
        // starts instances for scripts attached since the last frame.
        void RefreshInstances()
        {
            for (size_t index = 0; index < Instances.size();)
            {
                const Entity entity = SceneRef.FindEntityByUUID(Instances[index].Entity);
                const ScriptComponent* script = entity ? entity.TryGetComponent<ScriptComponent>() : nullptr;
                const bool stale = !entity || script == nullptr || !script->Enabled ||
                    script->ScriptPath != Instances[index].Path;

                if (stale)
                    StopInstance(index);
                else
                    ++index;
            }

            // Cheap guard for the common case: same number of scripts in the scene
            // as instances tracked, so nothing can be missing.
            if (SceneRef.GetComponentCount<ScriptComponent>() == Instances.size())
                return;

            std::vector<std::pair<Entity, std::string>> pending;
            SceneRef.Each<ScriptComponent>([this, &pending](Entity entity, ScriptComponent& script)
            {
                if (!script.Enabled || script.ScriptPath.empty())
                    return;
                if (FindInstance(entity.GetUUID()) != nullptr)
                    return;
                pending.emplace_back(entity, script.ScriptPath);
            });

            for (const auto& [entity, path] : pending)
            {
                std::string error;
                if (!StartInstance(entity, path, error))
                {
                    VELA_CORE_ERROR("Entity '%s' script '%s' did not start: %s", entity.GetName().c_str(),
                        path.c_str(), error.c_str());
                }
            }

            // OnCreate may destroy entities; those have to disappear before the
            // rest of the frame sees them.
            SceneRef.FlushPendingDestruction();
        }

        void UpdateInstances(float deltaTime)
        {
            const int base = lua_gettop(State);

            // Safe to walk the vector in place: scripts cannot add or remove
            // instances here (destruction is deferred and new scripts start in
            // RefreshInstances below), so the vector never reallocates mid-loop.
            for (size_t index = 0; index < Instances.size(); ++index)
            {
                Instance& instance = Instances[index];
                if (instance.Failed)
                    continue;

                if (!SceneRef.FindEntityByUUID(instance.Entity))
                    continue;

                std::string error;
                if (!CallInstanceMethod(instance, "OnUpdate", 1, error,
                        [this, deltaTime]() { lua_pushnumber(State, deltaTime); }))
                {
                    VELA_CORE_ERROR("Script '%s' OnUpdate failed: %s", instance.Path.c_str(), error.c_str());
                    instance.Failed = true;
                }

                lua_settop(State, base);
            }

            SceneRef.FlushPendingDestruction();
            RefreshInstances();
        }
    };

    // -------------------------------------------------------------------------
    // Entity bindings
    // -------------------------------------------------------------------------
    namespace
    {
        Entity CheckAliveEntity(lua_State* state, int index)
        {
            const EntityHandle* handle = CheckEntityHandle(state, index);
            const Entity entity = ResolveEntity(handle);
            if (!entity)
                luaL_error(state, "entity has been destroyed");
            return entity;
        }

        int EntityIsValid(lua_State* state)
        {
            const EntityHandle* handle = CheckEntityHandle(state, 1);
            lua_pushboolean(state, ResolveEntity(handle).IsValid() ? 1 : 0);
            return 1;
        }

        int EntityGetUUID(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            lua_pushstring(state, entity.GetUUID().ToString().c_str());
            return 1;
        }

        int EntityGetName(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            lua_pushstring(state, entity.GetName().c_str());
            return 1;
        }

        int EntitySetName(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            entity.SetName(luaL_checkstring(state, 2));
            return 0;
        }

        int EntityDestroy(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            entity.GetScene()->RequestDestroy(entity);
            return 0;
        }

        int EntityGetParent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            PushEntity(state, entity.GetParent());
            return 1;
        }

        int EntitySetParent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);

            if (lua_isnil(state, 2))
            {
                entity.DetachFromParent();
                return 0;
            }

            const Entity parent = CheckAliveEntity(state, 2);
            if (parent == entity)
                luaL_error(state, "an entity cannot be parented to itself");
            entity.SetParent(parent);
            return 0;
        }

        int EntityGetChildCount(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            lua_pushinteger(state, static_cast<lua_Integer>(entity.GetChildren().size()));
            return 1;
        }

        int EntityGetChild(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const lua_Integer index = luaL_checkinteger(state, 2);
            const std::vector<UUID>& children = entity.GetChildren();

            if (index < 1 || static_cast<size_t>(index) > children.size())
                luaL_error(state, "child index %d is out of range (1..%d)", static_cast<int>(index),
                    static_cast<int>(children.size()));

            PushEntity(state, entity.GetScene()->FindEntityByUUID(children[static_cast<size_t>(index - 1)]));
            return 1;
        }

        // Reads the decomposition of the world matrix so callers can rebuild a
        // world transform without mixing local rotation with world position.
        void DecomposeWorld(Entity entity, Vector3& translation, Quaternion& rotation, Vector3& scale)
        {
            Math::DecomposeTransform(entity.GetWorldTransform(), translation, rotation, scale);
        }

        int EntityGetPosition(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            PushVector(state, entity.GetWorldTranslation());
            return 1;
        }

        int EntitySetPosition(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const Vector3 position = ToVector(state, 2);

            Vector3 translation(0.0f);
            Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
            Vector3 scale(1.0f);
            DecomposeWorld(entity, translation, rotation, scale);

            entity.GetScene()->SetWorldTransform(entity, Math::ComposeTransform(position, rotation, scale));
            return 0;
        }

        int EntityGetLocalPosition(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            PushVector(state, entity.GetComponent<TransformComponent>().Local.Translation);
            return 1;
        }

        int EntitySetLocalPosition(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            entity.GetComponent<TransformComponent>().Local.Translation = ToVector(state, 2);
            entity.GetScene()->BumpChangeVersion();
            return 0;
        }

        int EntityGetRotation(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            Vector3 translation(0.0f);
            Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
            Vector3 scale(1.0f);
            DecomposeWorld(entity, translation, rotation, scale);
            PushVector(state, Degrees(glm::eulerAngles(rotation)));
            return 1;
        }

        int EntitySetRotation(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const Vector3 euler = ToVector(state, 2);

            Vector3 translation(0.0f);
            Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
            Vector3 scale(1.0f);
            DecomposeWorld(entity, translation, rotation, scale);

            entity.GetScene()->SetWorldTransform(entity,
                Math::ComposeTransform(translation, glm::quat(Radians(euler)), scale));
            return 0;
        }

        int EntityGetScale(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            PushVector(state, entity.GetComponent<TransformComponent>().Local.Scale);
            return 1;
        }

        int EntitySetScale(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);

            // Uniform shorthand: SetScale(2) scales every axis.
            Vector3 scale(0.0f);
            if (lua_gettop(state) == 2 && lua_isnumber(state, 2))
                scale = Vector3(static_cast<float>(lua_tonumber(state, 2)));
            else
                scale = ToVector(state, 2);

            entity.GetComponent<TransformComponent>().Local.Scale = scale;
            entity.GetScene()->BumpChangeVersion();
            return 0;
        }

        int EntityHasComponent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const char* type = luaL_checkstring(state, 2);
            lua_pushboolean(state, Properties::HasComponent(*entity.GetScene(), entity, type) ? 1 : 0);
            return 1;
        }

        int EntityAddComponent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const char* type = luaL_checkstring(state, 2);
            std::string error;
            if (!Properties::AddComponent(*entity.GetScene(), entity, type, error))
                luaL_error(state, "%s", error.c_str());
            return 0;
        }

        int EntityRemoveComponent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const char* type = luaL_checkstring(state, 2);
            std::string error;
            if (!Properties::RemoveComponent(*entity.GetScene(), entity, type, error))
                luaL_error(state, "%s", error.c_str());
            return 0;
        }

        int EntityGetComponent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const std::string type = luaL_checkstring(state, 2);

            if (!Properties::HasComponent(*entity.GetScene(), entity, type))
            {
                lua_pushnil(state);
                return 1;
            }

            lua_createtable(state, 0, 8);
            for (const std::string& name : Properties::GetPropertyNames(type))
            {
                PropertyValue value;
                if (!Properties::GetProperty(*entity.GetScene(), entity, type, name, value))
                    continue;
                PushPropertyValue(state, value);
                lua_setfield(state, -2, name.c_str());
            }
            return 1;
        }

        int EntitySetComponent(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const std::string type = luaL_checkstring(state, 2);
            luaL_checktype(state, 3, LUA_TTABLE);

            const int table = lua_absindex(state, 3);
            lua_pushnil(state);
            while (lua_next(state, table) != 0)
            {
                const char* key = lua_tostring(state, -2);
                if (key == nullptr)
                {
                    lua_pop(state, 1);
                    luaL_error(state, "component tables need string keys");
                }

                const PropertyValue value = ToPropertyValue(state, -1);
                std::string error;
                if (!Properties::SetProperty(*entity.GetScene(), entity, type, key, value, error))
                    luaL_error(state, "%s", error.c_str());

                lua_pop(state, 1);
            }

            return 0;
        }

        int EntityGetComponentProperty(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const char* type = luaL_checkstring(state, 2);
            const char* property = luaL_checkstring(state, 3);

            PropertyValue value;
            if (!Properties::GetProperty(*entity.GetScene(), entity, type, property, value))
            {
                lua_pushnil(state);
                return 1;
            }

            PushPropertyValue(state, value);
            return 1;
        }

        int EntitySetComponentProperty(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const char* type = luaL_checkstring(state, 2);
            const char* property = luaL_checkstring(state, 3);
            const PropertyValue value = ToPropertyValue(state, 4);

            std::string error;
            if (!Properties::SetProperty(*entity.GetScene(), entity, type, property, value, error))
                luaL_error(state, "%s", error.c_str());

            return 0;
        }

        int EntityGetVelocity(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const RigidBodyComponent* body = entity.TryGetComponent<RigidBodyComponent>();
            if (body == nullptr)
                luaL_error(state, "entity '%s' has no RigidBody component", entity.GetName().c_str());

            PushVector(state, body->LinearVelocity);
            return 1;
        }

        int EntitySetVelocity(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            const Vector3 velocity = ToVector(state, 2);

            RigidBodyComponent* body = entity.TryGetComponent<RigidBodyComponent>();
            if (body == nullptr)
                luaL_error(state, "entity '%s' has no RigidBody component", entity.GetName().c_str());

            body->LinearVelocity = velocity;
            if (auto* physics = static_cast<PhysicsWorld*>(lua_touserdata(state, lua_upvalueindex(1))))
                physics->SetLinearVelocity(entity, velocity);

            return 0;
        }

        int EntityApplyImpulse(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            auto* physics = static_cast<PhysicsWorld*>(lua_touserdata(state, lua_upvalueindex(1)));
            if (physics == nullptr)
                luaL_error(state, "physics is not available in this context");

            physics->ApplyImpulse(entity, ToVector(state, 2));
            return 0;
        }

        int EntityApplyForce(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            auto* physics = static_cast<PhysicsWorld*>(lua_touserdata(state, lua_upvalueindex(1)));
            if (physics == nullptr)
                luaL_error(state, "physics is not available in this context");

            physics->ApplyForce(entity, ToVector(state, 2));
            return 0;
        }

        int EntityEquals(lua_State* state)
        {
            const auto* left = static_cast<EntityHandle*>(luaL_testudata(state, 1, EntityMetatable));
            const auto* right = static_cast<EntityHandle*>(luaL_testudata(state, 2, EntityMetatable));

            // Handles are created per call, so equality compares identity, not the
            // userdata pointer.
            lua_pushboolean(state, left != nullptr && right != nullptr && left->Owner == right->Owner &&
                    left->Id == right->Id ? 1 : 0);
            return 1;
        }

        int EntityToString(lua_State* state)
        {
            const Entity entity = ResolveEntity(CheckEntityHandle(state, 1));
            if (!entity)
            {
                lua_pushliteral(state, "Entity(<destroyed>)");
                return 1;
            }

            lua_pushfstring(state, "Entity(%s)", entity.GetName().c_str());
            return 1;
        }
    }

    // -------------------------------------------------------------------------
    // Module bindings
    // -------------------------------------------------------------------------
    namespace
    {
        std::string JoinArguments(lua_State* state)
        {
            const int count = lua_gettop(state);
            std::string text;
            for (int index = 1; index <= count; ++index)
            {
                if (index > 1)
                    text += '\t';
                size_t length = 0;
                const char* fragment = luaL_tolstring(state, index, &length);
                if (fragment != nullptr)
                    text.append(fragment, length);
                lua_pop(state, 1);
            }
            return text;
        }

        int LuaLog(lua_State* state)
        {
            VELA_CORE_INFO("[Lua] %s", JoinArguments(state).c_str());
            return 0;
        }

        int LuaWarn(lua_State* state)
        {
            VELA_CORE_WARN("[Lua] %s", JoinArguments(state).c_str());
            return 0;
        }

        int LuaError(lua_State* state)
        {
            VELA_CORE_ERROR("[Lua] %s", JoinArguments(state).c_str());
            return 0;
        }

        int LuaCreateEntity(lua_State* state)
        {
            auto* scene = static_cast<Scene*>(lua_touserdata(state, lua_upvalueindex(1)));
            const char* name = luaL_optstring(state, 1, "Entity");
            PushEntity(state, scene->CreateEntity(name));
            return 1;
        }

        int LuaDestroyEntity(lua_State* state)
        {
            Entity entity = CheckAliveEntity(state, 1);
            entity.GetScene()->RequestDestroy(entity);
            return 0;
        }

        int LuaFindEntity(lua_State* state)
        {
            auto* scene = static_cast<Scene*>(lua_touserdata(state, lua_upvalueindex(1)));
            const char* name = luaL_checkstring(state, 1);
            PushEntity(state, scene->FindEntityByName(name));
            return 1;
        }

        int LuaFindEntityByUUID(lua_State* state)
        {
            auto* scene = static_cast<Scene*>(lua_touserdata(state, lua_upvalueindex(1)));
            const char* id = luaL_checkstring(state, 1);
            PushEntity(state, scene->FindEntityByUUID(UUID::FromString(id)));
            return 1;
        }

        int LuaGetEntityCount(lua_State* state)
        {
            auto* scene = static_cast<Scene*>(lua_touserdata(state, lua_upvalueindex(1)));
            lua_pushinteger(state, static_cast<lua_Integer>(scene->GetEntityCount()));
            return 1;
        }

        int LuaSpawnPrefab(lua_State* state)
        {
            auto* scene = static_cast<Scene*>(lua_touserdata(state, lua_upvalueindex(1)));
            const char* path = luaL_checkstring(state, 1);
            const Vector3 position = lua_gettop(state) >= 2 ? ToVector(state, 2) : Vector3(0.0f);

            const std::filesystem::path resolved = VFS::Resolve(path);
            if (!FileSystem::Exists(resolved))
                luaL_error(state, "prefab not found: %s", resolved.string().c_str());

            const Entity instance = Prefab::Instantiate(*scene, resolved, position);
            if (!instance)
                luaL_error(state, "failed to instantiate prefab: %s", path);

            PushEntity(state, instance);
            return 1;
        }

        int LuaRaycast(lua_State* state)
        {
            auto* physics = static_cast<PhysicsWorld*>(lua_touserdata(state, lua_upvalueindex(1)));
            if (physics == nullptr)
            {
                lua_pushnil(state);
                return 1;
            }

            const Vector3 origin = ToVector(state, 1);
            const Vector3 direction = lua_istable(state, 2) ? ToVector(state, 2) : ToVector(state, 4);
            const int distanceIndex = lua_istable(state, 2) ? 3 : 7;
            const float maxDistance = static_cast<float>(luaL_checknumber(state, distanceIndex));

            RaycastHit hit;
            if (!physics->Raycast(origin, direction, maxDistance, hit))
            {
                lua_pushnil(state);
                return 1;
            }

            lua_createtable(state, 0, 4);
            PushEntity(state, hit.HitEntity);
            lua_setfield(state, -2, "entity");
            PushVector(state, hit.Position);
            lua_setfield(state, -2, "position");
            PushVector(state, hit.Normal);
            lua_setfield(state, -2, "normal");
            lua_pushnumber(state, hit.Distance);
            lua_setfield(state, -2, "distance");
            return 1;
        }

        int LuaGetDeltaTime(lua_State* state)
        {
            auto* deltaTime = static_cast<double*>(lua_touserdata(state, lua_upvalueindex(1)));
            lua_pushnumber(state, *deltaTime);
            return 1;
        }

        int LuaSetGravity(lua_State* state)
        {
            auto* physics = static_cast<PhysicsWorld*>(lua_touserdata(state, lua_upvalueindex(1)));
            if (physics == nullptr)
                return 0;
            physics->SetGravity(ToVector(state, 1));
            return 0;
        }

        int LuaGetGravity(lua_State* state)
        {
            auto* physics = static_cast<PhysicsWorld*>(lua_touserdata(state, lua_upvalueindex(1)));
            PushVector(state, physics != nullptr ? physics->GetGravity() : Vector3(0.0f));
            return 1;
        }
    }

    namespace
    {
        void RegisterEntityMetatable(lua_State* state, PhysicsWorld* physics)
        {
            luaL_newmetatable(state, EntityMetatable);

            lua_newtable(state);
            auto set = [state](const char* name, lua_CFunction function, PhysicsWorld* upvalue)
            {
                if (upvalue != nullptr)
                {
                    lua_pushlightuserdata(state, upvalue);
                    lua_pushcclosure(state, function, 1);
                }
                else
                {
                    lua_pushcfunction(state, function);
                }
                lua_setfield(state, -2, name);
            };

            set("IsValid", EntityIsValid, nullptr);
            set("GetUUID", EntityGetUUID, nullptr);
            set("GetName", EntityGetName, nullptr);
            set("SetName", EntitySetName, nullptr);
            set("Destroy", EntityDestroy, nullptr);
            set("GetParent", EntityGetParent, nullptr);
            set("SetParent", EntitySetParent, nullptr);
            set("GetChildCount", EntityGetChildCount, nullptr);
            set("GetChild", EntityGetChild, nullptr);
            set("GetPosition", EntityGetPosition, nullptr);
            set("SetPosition", EntitySetPosition, nullptr);
            set("GetLocalPosition", EntityGetLocalPosition, nullptr);
            set("SetLocalPosition", EntitySetLocalPosition, nullptr);
            set("GetRotation", EntityGetRotation, nullptr);
            set("SetRotation", EntitySetRotation, nullptr);
            set("GetScale", EntityGetScale, nullptr);
            set("SetScale", EntitySetScale, nullptr);
            set("HasComponent", EntityHasComponent, nullptr);
            set("AddComponent", EntityAddComponent, nullptr);
            set("RemoveComponent", EntityRemoveComponent, nullptr);
            set("GetComponent", EntityGetComponent, nullptr);
            set("SetComponent", EntitySetComponent, nullptr);
            set("GetComponentProperty", EntityGetComponentProperty, nullptr);
            set("SetComponentProperty", EntitySetComponentProperty, nullptr);
            set("GetVelocity", EntityGetVelocity, nullptr);
            set("SetVelocity", EntitySetVelocity, physics);
            set("ApplyImpulse", EntityApplyImpulse, physics);
            set("ApplyForce", EntityApplyForce, physics);
            lua_setfield(state, -2, "__index");

            lua_pushcfunction(state, EntityToString);
            lua_setfield(state, -2, "__tostring");

            lua_pushcfunction(state, EntityEquals);
            lua_setfield(state, -2, "__eq");

            lua_pushliteral(state, "Vela.Entity");
            lua_setfield(state, -2, "__name");

            lua_pop(state, 1);
        }

        void RegisterModule(lua_State* state, Scene* scene, PhysicsWorld* physics, double* deltaTime)
        {
            lua_newtable(state);

            auto setScene = [state, scene](const char* name, lua_CFunction function)
            {
                lua_pushlightuserdata(state, scene);
                lua_pushcclosure(state, function, 1);
                lua_setfield(state, -2, name);
            };

            auto setPhysics = [state, physics](const char* name, lua_CFunction function)
            {
                lua_pushlightuserdata(state, physics);
                lua_pushcclosure(state, function, 1);
                lua_setfield(state, -2, name);
            };

            lua_pushcfunction(state, LuaLog);
            lua_setfield(state, -2, "Log");
            lua_pushcfunction(state, LuaWarn);
            lua_setfield(state, -2, "Warn");
            lua_pushcfunction(state, LuaError);
            lua_setfield(state, -2, "Error");

            setScene("CreateEntity", LuaCreateEntity);
            setScene("Destroy", LuaDestroyEntity);
            setScene("FindEntity", LuaFindEntity);
            setScene("FindEntityByUUID", LuaFindEntityByUUID);
            setScene("GetEntityCount", LuaGetEntityCount);
            setScene("SpawnPrefab", LuaSpawnPrefab);

            setPhysics("Raycast", LuaRaycast);
            setPhysics("SetGravity", LuaSetGravity);
            setPhysics("GetGravity", LuaGetGravity);

            lua_pushlightuserdata(state, deltaTime);
            lua_pushcclosure(state, LuaGetDeltaTime, 1);
            lua_setfield(state, -2, "GetDeltaTime");

            lua_setglobal(state, "Vela");
        }
    }

    // -------------------------------------------------------------------------
    // ScriptEngine
    // -------------------------------------------------------------------------

    ScriptEngine::ScriptEngine(Scene& scene, PhysicsWorld* physics)
        : m_Scene(scene), m_Physics(physics)
    {
    }

    ScriptEngine::~ScriptEngine() = default;

    bool ScriptEngine::Initialize()
    {
        if (m_Impl && m_Impl->State != nullptr)
            return true;

        m_Impl = CreateScope<Impl>(m_Scene, m_Physics);
        m_Impl->State = luaL_newstate();
        if (m_Impl->State == nullptr)
        {
            VELA_CORE_ERROR("Failed to create the Lua state");
            m_Impl.reset();
            return false;
        }

        luaL_openlibs(m_Impl->State);
        RegisterEntityMetatable(m_Impl->State, m_Physics);
        RegisterModule(m_Impl->State, &m_Scene, m_Physics, &m_Impl->DeltaTime);

        m_Impl->RefreshInstances();
        VELA_CORE_INFO("Script engine started with %zu script instances", m_Impl->Instances.size());
        return true;
    }

    void ScriptEngine::Shutdown()
    {
        if (!m_Impl)
            return;

        m_Impl->Close();
        m_Impl.reset();
    }

    bool ScriptEngine::IsRunning() const
    {
        return m_Impl != nullptr && m_Impl->State != nullptr;
    }

    void ScriptEngine::Update(float deltaTime)
    {
        if (!IsRunning())
        {
            m_Scene.FlushPendingDestruction();
            return;
        }

        m_Impl->DeltaTime = deltaTime;
        m_Impl->UpdateInstances(deltaTime);
    }

    float ScriptEngine::GetDeltaTime() const
    {
        return m_Impl != nullptr ? static_cast<float>(m_Impl->DeltaTime) : 0.0f;
    }

    bool ScriptEngine::StartEntity(Entity entity, std::string& outError)
    {
        if (!Initialize())
        {
            outError = "script engine failed to start";
            return false;
        }

        const ScriptComponent* script = entity.TryGetComponent<ScriptComponent>();
        if (script == nullptr || script->ScriptPath.empty())
        {
            outError = "entity '" + entity.GetName() + "' has no script assigned";
            return false;
        }

        // A failed instance is retried on request: fixing the file and asking again
        // is the normal authoring loop.
        if (const auto* existing = m_Impl->FindInstance(entity.GetUUID()))
        {
            if (!existing->Failed)
            {
                outError = "entity '" + entity.GetName() + "' already runs '" + existing->Path + "'";
                return false;
            }

            m_Impl->StopInstance(static_cast<size_t>(existing - m_Impl->Instances.data()));
        }

        return m_Impl->StartInstance(entity, script->ScriptPath, outError);
    }

    void ScriptEngine::StopEntity(Entity entity)
    {
        if (!m_Impl)
            return;

        for (size_t index = 0; index < m_Impl->Instances.size(); ++index)
        {
            if (m_Impl->Instances[index].Entity == entity.GetUUID())
            {
                m_Impl->StopInstance(index);
                return;
            }
        }
    }

    bool ScriptEngine::RunFile(std::string_view path, std::string& outError)
    {
        if (!Initialize())
        {
            outError = "script engine failed to start";
            return false;
        }

        const int base = lua_gettop(m_Impl->State);
        if (!m_Impl->LoadChunk(path, outError))
        {
            lua_settop(m_Impl->State, base);
            return false;
        }

        const bool called = m_Impl->ProtectedCall(0, LUA_MULTRET, outError);
        lua_settop(m_Impl->State, base);
        return called;
    }

    bool ScriptEngine::RunString(std::string_view source, std::string_view chunkName, std::string& outError)
    {
        if (!Initialize())
        {
            outError = "script engine failed to start";
            return false;
        }

        const int base = lua_gettop(m_Impl->State);
        const std::string name = "@" + std::string(chunkName);
        if (luaL_loadbufferx(m_Impl->State, source.data(), source.size(), name.c_str(), "t") != LUA_OK)
        {
            const char* message = lua_tostring(m_Impl->State, -1);
            outError = message != nullptr ? message : "failed to compile script";
            lua_settop(m_Impl->State, base);
            return false;
        }

        const bool called = m_Impl->ProtectedCall(0, LUA_MULTRET, outError);
        lua_settop(m_Impl->State, base);
        return called;
    }

    bool ScriptEngine::CallFunction(std::string_view functionName, std::string& outError)
    {
        if (!IsRunning())
        {
            outError = "script engine is not running";
            return false;
        }

        const int base = lua_gettop(m_Impl->State);
        lua_getglobal(m_Impl->State, std::string(functionName).c_str());
        if (!lua_isfunction(m_Impl->State, -1))
        {
            lua_settop(m_Impl->State, base);
            outError = "'" + std::string(functionName) + "' is not a function";
            return false;
        }

        const bool called = m_Impl->ProtectedCall(0, 0, outError);
        lua_settop(m_Impl->State, base);
        return called;
    }

    bool ScriptEngine::TryGetGlobalNumber(std::string_view name, double& outValue) const
    {
        if (!IsRunning())
            return false;

        lua_getglobal(m_Impl->State, std::string(name).c_str());
        const bool isNumber = lua_isnumber(m_Impl->State, -1) != 0;
        if (isNumber)
            outValue = lua_tonumber(m_Impl->State, -1);
        lua_pop(m_Impl->State, 1);
        return isNumber;
    }

    size_t ScriptEngine::GetInstanceCount() const
    {
        return m_Impl ? m_Impl->Instances.size() : 0u;
    }

    const std::vector<ScriptInstanceInfo>& ScriptEngine::GetInstances() const
    {
        static const std::vector<ScriptInstanceInfo> empty;
        if (!m_Impl)
            return empty;

        m_InstanceCache.clear();
        for (const Impl::Instance& instance : m_Impl->Instances)
            m_InstanceCache.push_back({instance.Entity, instance.Path, instance.Failed});
        return m_InstanceCache;
    }

    bool ScriptEngine::IsEntityScriptRunning(Entity entity) const
    {
        return m_Impl != nullptr && m_Impl->FindInstance(entity.GetUUID()) != nullptr;
    }
}
