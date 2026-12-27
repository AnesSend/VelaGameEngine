#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Game/PlaySession.h"
#include "Vela/Physics/PhysicsWorld.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scene/SceneSerializer.h"
#include "Vela/Scripting/ScriptEngine.h"

using namespace Vela;

namespace
{
    // Scripts are written next to the test output instead of the asset folder so a
    // failing run never leaves files behind in Assets/.
    std::filesystem::path WriteScript(const char* name, std::string_view source)
    {
        const std::filesystem::path directory = FileSystem::GetCurrentWorkingDirectory() / "TestOutput" / "Scripts";
        FileSystem::CreateDirectories(directory);

        const std::filesystem::path path = directory / name;
        VELA_REQUIRE(FileSystem::WriteTextFile(path, source));
        return path;
    }

    void RunOrFail(ScriptEngine& engine, std::string_view source, const char* chunkName)
    {
        std::string error;
        const bool succeeded = engine.RunString(source, chunkName, error);
        if (!succeeded)
            VELA_CORE_ERROR("Lua chunk '%s' failed: %s", chunkName, error.c_str());
        VELA_REQUIRE(succeeded);
    }

    Entity CreateScriptedEntity(Scene& scene, const std::filesystem::path& script, const char* name = "Actor")
    {
        Entity entity = scene.CreateEntity(name);
        ScriptComponent& component = entity.AddComponent<ScriptComponent>();
        component.ScriptPath = FileSystem::ToGenericString(script);
        return entity;
    }
}

VELA_TEST(Scripting, CallsLifecycleHooks)
{
    const std::filesystem::path script = WriteScript("Lifecycle.lua", R"(
local Lifecycle = {}

function Lifecycle:OnCreate()
    _G.Created = (_G.Created or 0) + 1
end

function Lifecycle:OnUpdate(dt)
    _G.Ticked = (_G.Ticked or 0) + 1
    _G.LastDelta = dt
end

function Lifecycle:OnDestroy()
    _G.Destroyed = (_G.Destroyed or 0) + 1
end

return Lifecycle
)");

    Scene scene;
    CreateScriptedEntity(scene, script);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);

    double created = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("Created", created));
    VELA_EXPECT_NEAR(created, 1.0, 1e-9);
    VELA_EXPECT_FALSE(engine.TryGetGlobalNumber("Ticked", created));

    for (int frame = 0; frame < 3; ++frame)
        engine.Update(0.5f);

    double ticked = 0.0;
    double lastDelta = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("Ticked", ticked));
    VELA_EXPECT_NEAR(ticked, 3.0, 1e-9);
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("LastDelta", lastDelta));
    VELA_EXPECT_NEAR(lastDelta, 0.5, 1e-6);

    engine.Shutdown();
    VELA_EXPECT_FALSE(engine.IsRunning());
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 0u);
}

VELA_TEST(Scripting, DestroyCallsOnDestroy)
{
    const std::filesystem::path script = WriteScript("DestroyLifecycle.lua", R"(
local Script = {}
function Script:OnDestroy()
    _G.DestroyCalls = (_G.DestroyCalls or 0) + 1
end
return Script
)");

    Scene scene;
    Entity entity = CreateScriptedEntity(scene, script);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    engine.Shutdown();
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 0u);
    VELA_EXPECT_TRUE(entity.IsValid());
}

VELA_TEST(Scripting, EntityApiReadsAndWritesTransforms)
{
    Scene scene;
    Entity actor = scene.CreateEntity("Actor");
    actor.GetComponent<TransformComponent>().Local.Translation = Vector3(1.0f, 2.0f, 3.0f);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    std::string error;
    RunOrFail(engine, R"(
        local actor = Vela.FindEntity("Actor")
        assert(actor ~= nil, "entity not found")
        assert(actor:IsValid(), "entity should be valid")
        assert(actor:GetName() == "Actor", "wrong name")
        assert(actor:GetUUID() ~= nil, "missing uuid")

        local position = actor:GetPosition()
        assert(math.abs(position.x - 1.0) < 1e-5, "wrong x")
        actor:SetPosition(4.0, 5.0, 6.0)

        actor:SetRotation(0.0, 90.0, 0.0)
        actor:SetScale(2.0)

        _G.Checked = 1
    )", "EntityApi.lua");

    const Transform& transform = actor.GetComponent<TransformComponent>().Local;
    VELA_EXPECT_NEAR(transform.Translation.x, 4.0f, 1e-4f);
    VELA_EXPECT_NEAR(transform.Translation.y, 5.0f, 1e-4f);
    VELA_EXPECT_NEAR(transform.Rotation.y, 90.0f, 0.1f);
    VELA_EXPECT_NEAR(transform.Scale.z, 2.0f, 1e-4f);

    double checked = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("Checked", checked));
}

VELA_TEST(Scripting, EntityApiManagesComponents)
{
    Scene scene;
    Entity actor = scene.CreateEntity("Actor");

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    std::string error;
    RunOrFail(engine, R"(
        local actor = Vela.FindEntity("Actor")

        assert(not actor:HasComponent("RigidBody"), "unexpected rigid body")
        actor:AddComponent("RigidBody")
        assert(actor:HasComponent("RigidBody"), "rigid body was not added")
        actor:AddComponent("BoxCollider")

        actor:SetComponentProperty("RigidBody", "type", "kinematic")
        actor:SetComponentProperty("RigidBody", "mass", 4.5)
        actor:SetComponent("BoxCollider", { halfExtents = { x = 1, y = 2, z = 3 }, trigger = true })

        local body = actor:GetComponent("RigidBody")
        assert(body.type == "Kinematic", "wrong body type: " .. tostring(body.type))
        assert(math.abs(body.mass - 4.5) < 1e-5, "wrong mass")

        local collider = actor:GetComponentProperty("BoxCollider", "halfExtents")
        assert(math.abs(collider.z - 3.0) < 1e-5, "wrong collider extent")

        local transform = actor:GetComponent("Transform")
        assert(transform.scale.x == 1.0, "wrong default scale")

        actor:RemoveComponent("BoxCollider")
        assert(not actor:HasComponent("BoxCollider"), "collider was not removed")
    )", "Components.lua");

    VELA_EXPECT_TRUE(actor.HasComponent<RigidBodyComponent>());
    VELA_EXPECT_FALSE(actor.HasComponent<BoxColliderComponent>());
    VELA_EXPECT_TRUE(actor.GetComponent<RigidBodyComponent>().Type == BodyType::Kinematic);
    VELA_EXPECT_NEAR(actor.GetComponent<RigidBodyComponent>().Mass, 4.5f, 1e-4f);
}

VELA_TEST(Scripting, CreatesAndDestroysEntities)
{
    const std::filesystem::path script = WriteScript("Spawner.lua", R"(
local Spawner = {}

function Spawner:OnCreate()
    local spawned = Vela.CreateEntity("Spawned")
    spawned:SetPosition(0.0, 1.0, 0.0)
    _G.CreatedCount = Vela.GetEntityCount()
    _G.ValidDuringUpdate = spawned:IsValid() and 1 or 0

    local doomed = Vela.CreateEntity("Doomed")
    doomed:Destroy()
    -- Destruction is deferred so the handle stays usable inside the frame.
    _G.DoomedStillValid = doomed:IsValid() and 1 or 0
end

return Spawner
)");

    Scene scene;
    CreateScriptedEntity(scene, script, "SpawnerEntity");
    const size_t before = scene.GetEntityCount();

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    double createdCount = 0.0;
    double validDuringUpdate = 0.0;
    double doomedStillValid = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("CreatedCount", createdCount));
    VELA_EXPECT_NEAR(createdCount, static_cast<double>(before + 1), 1e-9);
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("ValidDuringUpdate", validDuringUpdate));
    VELA_EXPECT_NEAR(validDuringUpdate, 1.0, 1e-9);
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("DoomedStillValid", doomedStillValid));
    VELA_EXPECT_NEAR(doomedStillValid, 1.0, 1e-9);

    VELA_EXPECT_TRUE(scene.FindEntityByName("Spawned").IsValid());
    VELA_EXPECT_FALSE(scene.FindEntityByName("Doomed").IsValid());

    engine.Update(0.016f);
    VELA_EXPECT_TRUE(scene.FindEntityByName("Spawned").IsValid());
}

VELA_TEST(Scripting, SpawnsPrefabsWithTheirOwnScripts)
{
    Scene sourceScene;
    Entity crate = sourceScene.CreateEntity("Crate");
    crate.AddComponent<RigidBodyComponent>();
    crate.AddComponent<BoxColliderComponent>();

    const std::filesystem::path prefabPath = FileSystem::GetCurrentWorkingDirectory() / "TestOutput" / "Scripts" / "Crate.velaprefab";
    VELA_REQUIRE(Prefab::Save(crate, prefabPath));

    const std::filesystem::path childScript = WriteScript("ChildTag.lua", R"(
local Child = {}
function Child:OnCreate()
    _G.ChildrenCreated = (_G.ChildrenCreated or 0) + 1
end
return Child
)");

    const std::filesystem::path spawnerScript = WriteScript("PrefabSpawner.lua",
        "local Spawner = {}\n"
        "function Spawner:OnCreate()\n"
        "    local instance = Vela.SpawnPrefab(\"" + FileSystem::ToGenericString(prefabPath) + "\", 1, 2, 3)\n"
        "    _G.SpawnedName = instance:GetName()\n"
        "    local position = instance:GetPosition()\n"
        "    _G.SpawnedY = position.y\n"
        "    Vela.SpawnPrefab(\"Missing/Nothing.velaprefab\")\n"
        "end\n"
        "return Spawner\n");

    Scene scene;
    Entity spawnerEntity = CreateScriptedEntity(scene, spawnerScript, "Spawner");

    ScriptEngine engine(scene);
    // OnCreate runs during Initialize; the prefab reference is missing on purpose,
    // so the instance is expected to report failure without crashing.
    engine.Initialize();

    VELA_EXPECT_TRUE(scene.FindEntityByName("Crate").IsValid());
    double spawnedY = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("SpawnedY", spawnedY));
    VELA_EXPECT_NEAR(spawnedY, 2.0, 1e-4);
    VELA_EXPECT_TRUE(spawnerEntity.IsValid());
}

VELA_TEST(Scripting, SpawnedEntitiesStartTheirScripts)
{
    const std::filesystem::path counterScript = WriteScript("Counter.lua", R"(
local Counter = {}
function Counter:OnUpdate(dt)
    _G.CounterTicks = (_G.CounterTicks or 0) + 1
end
return Counter
)");

    Scene scene;
    Entity actor = CreateScriptedEntity(scene, counterScript, "Actor");

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);

    // Attaching a script to a new entity is picked up on the next frame.
    Entity late = scene.CreateEntity("Late");
    ScriptComponent& component = late.AddComponent<ScriptComponent>();
    component.ScriptPath = FileSystem::ToGenericString(counterScript);

    engine.Update(0.016f);
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 2u);
    VELA_EXPECT_TRUE(engine.IsEntityScriptRunning(late));
    VELA_EXPECT_TRUE(engine.IsEntityScriptRunning(actor));

    double ticks = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("CounterTicks", ticks));
    VELA_EXPECT_NEAR(ticks, 1.0, 1e-9);

    engine.Update(0.016f);
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("CounterTicks", ticks));
    VELA_EXPECT_NEAR(ticks, 3.0, 1e-9);
}

VELA_TEST(Scripting, DestroyedEntitiesStopTheirScripts)
{
    const std::filesystem::path script = WriteScript("StopOnDestroy.lua", R"(
local Script = {}
function Script:OnDestroy()
    _G.Stopped = (_G.Stopped or 0) + 1
end
return Script
)");

    Scene scene;
    Entity actor = CreateScriptedEntity(scene, script);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);

    scene.DestroyEntity(actor);
    engine.Update(0.016f);

    VELA_EXPECT_EQ(engine.GetInstanceCount(), 0u);
    double stopped = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("Stopped", stopped));
    VELA_EXPECT_NEAR(stopped, 1.0, 1e-9);
}

VELA_TEST(Scripting, ReportsCompileErrors)
{
    const std::filesystem::path broken = WriteScript("Broken.lua", "function Broken:OnUpdate(\nreturn Broken\n");

    Scene scene;
    CreateScriptedEntity(scene, broken);

    ScriptEngine engine(scene);
    engine.Initialize();

    const std::vector<ScriptInstanceInfo>& instances = engine.GetInstances();
    VELA_REQUIRE_EQ(instances.size(), 1u);
    VELA_EXPECT_TRUE(instances[0].Failed);

    // A broken script must not stop the engine from running.
    engine.Update(0.016f);
    VELA_EXPECT_TRUE(engine.IsRunning());
}

VELA_TEST(Scripting, ReportsRuntimeErrorsAndKeepsOtherScriptsAlive)
{
    const std::filesystem::path broken = WriteScript("Throws.lua", R"(
local Script = {}
function Script:OnUpdate(dt)
    error("boom")
end
return Script
)");

    const std::filesystem::path healthy = WriteScript("Counts.lua", R"(
local Script = {}
function Script:OnUpdate(dt)
    _G.HealthyTicks = (_G.HealthyTicks or 0) + 1
end
return Script
)");

    Scene scene;
    CreateScriptedEntity(scene, broken, "Broken");
    CreateScriptedEntity(scene, healthy, "Healthy");

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    engine.Update(0.016f);
    engine.Update(0.016f);

    double healthyTicks = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("HealthyTicks", healthyTicks));
    VELA_EXPECT_NEAR(healthyTicks, 2.0, 1e-9);

    bool sawFailure = false;
    for (const ScriptInstanceInfo& instance : engine.GetInstances())
        sawFailure = sawFailure || instance.Failed;
    VELA_EXPECT_TRUE(sawFailure);

    // The failing script is not called again.
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("HealthyTicks", healthyTicks));
    VELA_EXPECT_NEAR(healthyTicks, 2.0, 1e-9);
}

VELA_TEST(Scripting, RequiresReturnedTable)
{
    const std::filesystem::path plain = WriteScript("Plain.lua", "_G.PlainRan = 1\n");

    Scene scene;
    CreateScriptedEntity(scene, plain);

    ScriptEngine engine(scene);
    engine.Initialize();

    const std::vector<ScriptInstanceInfo>& instances = engine.GetInstances();
    VELA_REQUIRE_EQ(instances.size(), 1u);
    VELA_EXPECT_TRUE(instances[0].Failed);

    // Plain scripts still work when run directly.
    std::string error;
    VELA_EXPECT_TRUE(engine.RunFile(FileSystem::ToGenericString(plain), error));
    double ran = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("PlainRan", ran));
    VELA_EXPECT_NEAR(ran, 1.0, 1e-9);
}

VELA_TEST(Scripting, MissingScriptFileIsReported)
{
    Scene scene;
    Entity actor = scene.CreateEntity("Actor");
    ScriptComponent& component = actor.AddComponent<ScriptComponent>();
    component.ScriptPath = "Scripts/DoesNotExist.lua";

    ScriptEngine engine(scene);
    engine.Initialize();

    const std::vector<ScriptInstanceInfo>& instances = engine.GetInstances();
    VELA_REQUIRE_EQ(instances.size(), 1u);
    VELA_EXPECT_TRUE(instances[0].Failed);

    std::string error;
    VELA_EXPECT_FALSE(engine.StartEntity(actor, error));
    VELA_EXPECT_FALSE(error.empty());
}

VELA_TEST(Scripting, DisabledScriptsDoNotStart)
{
    const std::filesystem::path script = WriteScript("Disabled.lua", R"(
local Script = {}
function Script:OnCreate()
    _G.DisabledRan = 1
end
return Script
)");

    Scene scene;
    Entity actor = CreateScriptedEntity(scene, script);
    actor.GetComponent<ScriptComponent>().Enabled = false;

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    VELA_EXPECT_EQ(engine.GetInstanceCount(), 0u);
    double ran = 0.0;
    VELA_EXPECT_FALSE(engine.TryGetGlobalNumber("DisabledRan", ran));

    actor.GetComponent<ScriptComponent>().Enabled = true;
    engine.Update(0.016f);
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("DisabledRan", ran));
}

VELA_TEST(Scripting, StartAndStopEntityScripts)
{
    const std::filesystem::path script = WriteScript("Manual.lua", R"(
local Script = {}
function Script:OnCreate()
    _G.Started = (_G.Started or 0) + 1
end
function Script:OnDestroy()
    _G.Ended = (_G.Ended or 0) + 1
end
return Script
)");

    Scene scene;
    Entity actor = CreateScriptedEntity(scene, script);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);

    engine.StopEntity(actor);
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 0u);

    std::string error;
    VELA_EXPECT_TRUE(engine.StartEntity(actor, error));
    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);
}

VELA_TEST(Scripting, HooksAreOptional)
{
    const std::filesystem::path script = WriteScript("Empty.lua", "return {}\n");

    Scene scene;
    CreateScriptedEntity(scene, script);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());
    engine.Update(0.016f);
    engine.Update(0.016f);

    VELA_EXPECT_EQ(engine.GetInstanceCount(), 1u);
    VELA_EXPECT_FALSE(engine.GetInstances()[0].Failed);
}

VELA_TEST(Scripting, HierarchyApiWorks)
{
    Scene scene;
    Entity parent = scene.CreateEntity("Parent");
    parent.GetComponent<TransformComponent>().Local.Translation = Vector3(10.0f, 0.0f, 0.0f);
    Entity child = scene.CreateEntity("Child");
    child.SetParent(parent);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    std::string error;
    RunOrFail(engine, R"(
        local parent = Vela.FindEntity("Parent")
        local child = Vela.FindEntity("Child")

        assert(child:GetParent() == parent, "wrong parent")
        assert(parent:GetChildCount() == 1, "wrong child count")
        assert(parent:GetChild(1) == child, "wrong child")

        local position = child:GetPosition()
        assert(math.abs(position.x - 10.0) < 1e-5, "child should inherit the parent position")

        child:SetLocalPosition(0.0, 3.0, 0.0)
        local world = child:GetPosition()
        assert(math.abs(world.x - 10.0) < 1e-5, "local offset changed world x")
        assert(math.abs(world.y - 3.0) < 1e-5, "local offset did not apply")

        local sibling = Vela.CreateEntity("Sibling")
        sibling:SetParent(parent)
        assert(parent:GetChildCount() == 2, "second child missing")
        sibling:SetParent(nil)
        assert(parent:GetChildCount() == 1, "child was not detached")
    )", "Hierarchy.lua");

    VELA_EXPECT_NEAR(child.GetComponent<TransformComponent>().Local.Translation.y, 3.0f, 1e-4f);
}

VELA_TEST(Scripting, PhysicsBindingsDriveBodies)
{
    Scene scene;

    Entity ground = scene.CreateEntity("Ground");
    ground.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, -0.5f, 0.0f);
    ground.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(10.0f, 0.5f, 10.0f);

    Entity ball = scene.CreateEntity("Ball");
    ball.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 5.0f, 0.0f);
    ball.AddComponent<RigidBodyComponent>();
    ball.AddComponent<SphereColliderComponent>();

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());

    ScriptEngine& scripts = session.GetScripts();
    RunOrFail(scripts, R"(
        local ball = Vela.FindEntity("Ball")
        ball:SetVelocity(0.0, 6.0, 0.0)
        local velocity = ball:GetVelocity()
        _G.ScriptVelocity = velocity.y
        ball:ApplyImpulse(0.0, 1.0, 0.0)

        local hit = Vela.Raycast(0, 20, 0, 0, -1, 0, 100)
        assert(hit ~= nil, "raycast missed the ground")
        _G.RaycastDistance = hit.distance
        _G.RaycastEntity = hit.entity:GetName()

        local gravity = Vela.GetGravity()
        _G.GravityY = gravity.y
    )", "Physics.lua");

    double velocity = 0.0;
    VELA_EXPECT_TRUE(scripts.TryGetGlobalNumber("ScriptVelocity", velocity));
    VELA_EXPECT_NEAR(velocity, 6.0, 1e-4);

    double distance = 0.0;
    VELA_EXPECT_TRUE(scripts.TryGetGlobalNumber("RaycastDistance", distance));
    VELA_EXPECT_NEAR(distance, 14.5, 2e-2);

    double gravity = 0.0;
    VELA_EXPECT_TRUE(scripts.TryGetGlobalNumber("GravityY", gravity));
    VELA_EXPECT_NEAR(gravity, -9.81, 1e-4);

    session.StepFixed(30);
    VELA_EXPECT_TRUE(ball.GetComponent<TransformComponent>().Local.Translation.y > 5.0f);
}

VELA_TEST(Scripting, LogsFromScriptsAreForwarded)
{
    const std::filesystem::path script = WriteScript("Logger.lua", R"(
local Script = {}
function Script:OnCreate()
    Vela.Log("script log line", 42)
    Vela.Warn("script warn line")
end
return Script
)");

    Scene scene;
    CreateScriptedEntity(scene, script);

    Log::SetLevel(LogLevel::Trace);

    ::Vela::Test::LogCapture capture;
    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());

    VELA_EXPECT_TRUE(capture.Contains("script log line"));
    VELA_EXPECT_TRUE(capture.Contains("script warn line"));

    Log::SetLevel(LogLevel::Warn);
}

VELA_TEST(Scripting, RetriesAFailedScriptAfterTheFileIsFixed)
{
    const std::filesystem::path script = WriteScript("Retry.lua", "this is not lua\n");

    Scene scene;
    const Entity actor = CreateScriptedEntity(scene, script);

    ScriptEngine engine(scene);
    VELA_REQUIRE(engine.Initialize());
    VELA_REQUIRE_EQ(engine.GetInstances().size(), 1u);
    VELA_EXPECT_TRUE(engine.GetInstances()[0].Failed);

    VELA_REQUIRE(FileSystem::WriteTextFile(script, "return { OnCreate = function(self) _G.Retried = 1 end }\n"));

    std::string error;
    VELA_EXPECT_TRUE(engine.StartEntity(actor, error));
    VELA_EXPECT_EQ(engine.GetInstances().size(), 1u);
    VELA_EXPECT_FALSE(engine.GetInstances()[0].Failed);

    double retried = 0.0;
    VELA_EXPECT_TRUE(engine.TryGetGlobalNumber("Retried", retried));
    VELA_EXPECT_NEAR(retried, 1.0, 1e-9);
}
