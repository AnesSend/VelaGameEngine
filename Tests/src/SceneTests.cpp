#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Time.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scene/SceneSerializer.h"

using namespace Vela;

namespace
{
    Entity CreateFullyFeaturedEntity(Scene& scene, const char* name)
    {
        Entity entity = scene.CreateEntity(name);

        TransformComponent& transform = entity.GetComponent<TransformComponent>();
        transform.Local.Translation = Vector3(1.0f, 2.0f, 3.0f);
        transform.Local.Rotation = Vector3(0.0f, 45.0f, 0.0f);
        transform.Local.Scale = Vector3(2.0f);

        MeshRendererComponent& mesh = entity.AddComponent<MeshRendererComponent>();
        mesh.MeshPath = "Models/Cube.gltf";
        mesh.MaterialPath = "Materials/RedMetal.velamat";
        mesh.PrimitiveIndex = 1;
        mesh.Visible = false;
        mesh.CastShadows = false;
        mesh.ReceiveShadows = false;

        CameraComponent& camera = entity.AddComponent<CameraComponent>();
        camera.Primary = false;
        camera.Orthographic = true;
        camera.FieldOfView = 45.0f;
        camera.OrthographicSize = 7.5f;
        camera.NearClip = 0.25f;
        camera.FarClip = 250.0f;

        DirectionalLightComponent& directional = entity.AddComponent<DirectionalLightComponent>();
        directional.Color = Vector3(1.0f, 0.9f, 0.8f);
        directional.Intensity = 4.0f;
        directional.CastShadows = false;
        directional.ShadowBias = 0.002f;

        PointLightComponent& point = entity.AddComponent<PointLightComponent>();
        point.Color = Vector3(0.2f, 0.4f, 1.0f);
        point.Intensity = 12.0f;
        point.Radius = 15.0f;

        RigidBodyComponent& body = entity.AddComponent<RigidBodyComponent>();
        body.Type = BodyType::Kinematic;
        body.Mass = 2.5f;
        body.Restitution = 0.6f;
        body.Friction = 0.2f;
        body.UseGravity = false;
        body.FreezeRotation = true;
        body.LinearVelocity = Vector3(1.0f, 0.0f, 0.0f);
        body.AngularVelocity = Vector3(0.0f, 2.0f, 0.0f);

        BoxColliderComponent& box = entity.AddComponent<BoxColliderComponent>();
        box.HalfExtents = Vector3(1.0f, 2.0f, 3.0f);
        box.Offset = Vector3(0.5f, 0.25f, -0.25f);
        box.IsTrigger = true;

        SphereColliderComponent& sphere = entity.AddComponent<SphereColliderComponent>();
        sphere.Radius = 1.5f;
        sphere.Offset = Vector3(0.0f, 1.0f, 0.0f);
        sphere.IsTrigger = false;

        ScriptComponent& script = entity.AddComponent<ScriptComponent>();
        script.ScriptPath = "Scripts/Spinner.lua";
        script.Enabled = false;

        AudioSourceComponent& audio = entity.AddComponent<AudioSourceComponent>();
        audio.ClipPath = "Audio/Tone.wav";
        audio.Volume = 0.25f;
        audio.Pitch = 1.5f;
        audio.Loop = true;
        audio.PlayOnStart = false;
        audio.SpatialBlend = 0.75f;
        audio.MinDistance = 2.0f;
        audio.MaxDistance = 25.0f;

        entity.AddComponent<AudioListenerComponent>(AudioListenerComponent{false});

        return entity;
    }

    void VerifyFullyFeaturedEntity(const Scene& scene, Entity entity)
    {
        const TransformComponent& transform = scene.GetComponent<TransformComponent>(entity);
        VELA_EXPECT_NEAR(transform.Local.Translation.x, 1.0f, 1e-5f);
        VELA_EXPECT_NEAR(transform.Local.Translation.y, 2.0f, 1e-5f);
        VELA_EXPECT_NEAR(transform.Local.Translation.z, 3.0f, 1e-5f);
        VELA_EXPECT_NEAR(transform.Local.Rotation.y, 45.0f, 1e-5f);
        VELA_EXPECT_NEAR(transform.Local.Scale.x, 2.0f, 1e-5f);

        const MeshRendererComponent& mesh = scene.GetComponent<MeshRendererComponent>(entity);
        VELA_EXPECT_STREQ(mesh.MeshPath, "Models/Cube.gltf");
        VELA_EXPECT_STREQ(mesh.MaterialPath, "Materials/RedMetal.velamat");
        VELA_EXPECT_EQ(mesh.PrimitiveIndex, 1u);
        VELA_EXPECT_FALSE(mesh.Visible);
        VELA_EXPECT_FALSE(mesh.CastShadows);
        VELA_EXPECT_FALSE(mesh.ReceiveShadows);

        const CameraComponent& camera = scene.GetComponent<CameraComponent>(entity);
        VELA_EXPECT_FALSE(camera.Primary);
        VELA_EXPECT_TRUE(camera.Orthographic);
        VELA_EXPECT_NEAR(camera.FieldOfView, 45.0f, 1e-5f);
        VELA_EXPECT_NEAR(camera.OrthographicSize, 7.5f, 1e-5f);
        VELA_EXPECT_NEAR(camera.NearClip, 0.25f, 1e-5f);
        VELA_EXPECT_NEAR(camera.FarClip, 250.0f, 1e-5f);

        const DirectionalLightComponent& directional = scene.GetComponent<DirectionalLightComponent>(entity);
        VELA_EXPECT_NEAR(directional.Color.y, 0.9f, 1e-5f);
        VELA_EXPECT_NEAR(directional.Intensity, 4.0f, 1e-5f);
        VELA_EXPECT_FALSE(directional.CastShadows);
        VELA_EXPECT_NEAR(directional.ShadowBias, 0.002f, 1e-6f);

        const PointLightComponent& point = scene.GetComponent<PointLightComponent>(entity);
        VELA_EXPECT_NEAR(point.Color.z, 1.0f, 1e-5f);
        VELA_EXPECT_NEAR(point.Intensity, 12.0f, 1e-5f);
        VELA_EXPECT_NEAR(point.Radius, 15.0f, 1e-5f);

        const RigidBodyComponent& body = scene.GetComponent<RigidBodyComponent>(entity);
        VELA_EXPECT_EQ(body.Type, BodyType::Kinematic);
        VELA_EXPECT_NEAR(body.Mass, 2.5f, 1e-5f);
        VELA_EXPECT_NEAR(body.Restitution, 0.6f, 1e-5f);
        VELA_EXPECT_NEAR(body.Friction, 0.2f, 1e-5f);
        VELA_EXPECT_FALSE(body.UseGravity);
        VELA_EXPECT_TRUE(body.FreezeRotation);
        VELA_EXPECT_NEAR(body.LinearVelocity.x, 1.0f, 1e-5f);
        VELA_EXPECT_NEAR(body.AngularVelocity.y, 2.0f, 1e-5f);

        const BoxColliderComponent& box = scene.GetComponent<BoxColliderComponent>(entity);
        VELA_EXPECT_NEAR(box.HalfExtents.y, 2.0f, 1e-5f);
        VELA_EXPECT_NEAR(box.Offset.x, 0.5f, 1e-5f);
        VELA_EXPECT_TRUE(box.IsTrigger);

        const SphereColliderComponent& sphere = scene.GetComponent<SphereColliderComponent>(entity);
        VELA_EXPECT_NEAR(sphere.Radius, 1.5f, 1e-5f);
        VELA_EXPECT_NEAR(sphere.Offset.y, 1.0f, 1e-5f);
        VELA_EXPECT_FALSE(sphere.IsTrigger);

        const ScriptComponent& script = scene.GetComponent<ScriptComponent>(entity);
        VELA_EXPECT_STREQ(script.ScriptPath, "Scripts/Spinner.lua");
        VELA_EXPECT_FALSE(script.Enabled);

        const AudioSourceComponent& audio = scene.GetComponent<AudioSourceComponent>(entity);
        VELA_EXPECT_STREQ(audio.ClipPath, "Audio/Tone.wav");
        VELA_EXPECT_NEAR(audio.Volume, 0.25f, 1e-5f);
        VELA_EXPECT_NEAR(audio.Pitch, 1.5f, 1e-5f);
        VELA_EXPECT_TRUE(audio.Loop);
        VELA_EXPECT_FALSE(audio.PlayOnStart);
        VELA_EXPECT_NEAR(audio.SpatialBlend, 0.75f, 1e-5f);
        VELA_EXPECT_NEAR(audio.MinDistance, 2.0f, 1e-5f);
        VELA_EXPECT_NEAR(audio.MaxDistance, 25.0f, 1e-5f);

        const AudioListenerComponent& listener = scene.GetComponent<AudioListenerComponent>(entity);
        VELA_EXPECT_FALSE(listener.Primary);
    }
}

VELA_TEST(Scene, CreateAndDestroyEntities)
{
    Scene scene("Test");
    VELA_EXPECT_EQ(scene.GetEntityCount(), 0u);

    Entity first = scene.CreateEntity("First");
    Entity second = scene.CreateEntity("Second");

    VELA_REQUIRE(first.IsValid());
    VELA_REQUIRE(second.IsValid());
    VELA_EXPECT_EQ(scene.GetEntityCount(), 2u);
    VELA_EXPECT_NE(first.GetUUID(), second.GetUUID());
    VELA_EXPECT_STREQ(first.GetName(), "First");
    VELA_EXPECT_EQ(scene.FindEntityByName("Second"), second);
    VELA_EXPECT_EQ(scene.FindEntityByUUID(second.GetUUID()), second);

    first.SetName("Renamed");
    VELA_EXPECT_STREQ(first.GetName(), "Renamed");
    VELA_EXPECT_EQ(scene.FindEntityByName("Renamed"), first);

    const UUID destroyedUUID = second.GetUUID();
    scene.DestroyEntity(second);
    VELA_EXPECT_FALSE(second.IsValid());
    VELA_EXPECT_EQ(scene.GetEntityCount(), 1u);
    VELA_EXPECT_FALSE(scene.FindEntityByUUID(destroyedUUID));
    VELA_EXPECT_FALSE(scene.FindEntityByName("Second"));

    // Handles to recycled slots must not resurrect old entities.
    Entity third = scene.CreateEntity("Third");
    VELA_EXPECT_TRUE(third.IsValid());

    scene.Clear();
    VELA_EXPECT_EQ(scene.GetEntityCount(), 0u);
    VELA_EXPECT_FALSE(first.IsValid());
    VELA_EXPECT_FALSE(third.IsValid());
}

VELA_TEST(Scene, AddGetRemoveComponents)
{
    Scene scene("Components");
    Entity entity = scene.CreateEntity("Entity");

    VELA_EXPECT_TRUE(entity.HasComponent<TransformComponent>());
    VELA_EXPECT_TRUE(entity.HasComponent<RelationshipComponent>());
    VELA_EXPECT_FALSE(entity.HasComponent<CameraComponent>());

    CameraComponent& camera = entity.AddComponent<CameraComponent>();
    camera.FieldOfView = 90.0f;
    VELA_EXPECT_TRUE(entity.HasComponent<CameraComponent>());
    VELA_EXPECT_NEAR(entity.GetComponent<CameraComponent>().FieldOfView, 90.0f, 1e-5f);
    VELA_EXPECT_EQ(scene.GetComponentCount<CameraComponent>(), 1u);

    entity.RemoveComponent<CameraComponent>();
    VELA_EXPECT_FALSE(entity.HasComponent<CameraComponent>());
    VELA_EXPECT_EQ(scene.GetComponentCount<CameraComponent>(), 0u);

    Entity other = scene.CreateEntity("Other");
    other.AddComponent<PointLightComponent>();
    VELA_EXPECT_EQ(scene.GetComponentCount<PointLightComponent>(), 1u);
    VELA_EXPECT_EQ(scene.GetComponents<PointLightComponent>().size(), 1u);
}

VELA_TEST(Scene, IterateWithComponentFilter)
{
    Scene scene("Iteration");
    Entity a = scene.CreateEntity("A");
    Entity b = scene.CreateEntity("B");
    Entity c = scene.CreateEntity("C");

    a.AddComponent<PointLightComponent>();
    b.AddComponent<PointLightComponent>();
    c.AddComponent<CameraComponent>();

    int visited = 0;
    scene.Each<PointLightComponent>([&](Entity, PointLightComponent& light)
    {
        light.Intensity = 5.0f;
        visited++;
    });
    VELA_EXPECT_EQ(visited, 2);

    int cameras = 0;
    scene.Each<CameraComponent, TransformComponent>([&](Entity, CameraComponent&, TransformComponent&)
    {
        cameras++;
    });
    VELA_EXPECT_EQ(cameras, 1);
}

VELA_TEST(Scene, HierarchyWorldTransform)
{
    Scene scene("Hierarchy");

    Entity parent = scene.CreateEntity("Parent");
    parent.GetComponent<TransformComponent>().Local.Translation = Vector3(10.0f, 0.0f, 0.0f);

    Entity child = scene.CreateEntity("Child");
    child.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 5.0f, 0.0f);
    scene.SetParent(child, parent);

    VELA_EXPECT_EQ(child.GetParent(), parent);
    VELA_REQUIRE_EQ(parent.GetChildren().size(), 1u);
    VELA_EXPECT_EQ(parent.GetChildren().front(), child.GetUUID());
    VELA_EXPECT_EQ(parent.GetParent(), Entity::Null);

    const Vector3 world = child.GetWorldTranslation();
    VELA_EXPECT_NEAR(world.x, 10.0f, 1e-5f);
    VELA_EXPECT_NEAR(world.y, 5.0f, 1e-5f);

    // Cycles are rejected.
    scene.SetParent(parent, child);
    VELA_EXPECT_EQ(parent.GetParent(), Entity::Null);

    // Destroying a parent destroys its descendants.
    scene.DestroyEntity(parent);
    VELA_EXPECT_FALSE(parent.IsValid());
    VELA_EXPECT_FALSE(child.IsValid());
    VELA_EXPECT_EQ(scene.GetEntityCount(), 0u);
}

VELA_TEST(Scene, DeferredDestruction)
{
    Scene scene("Deferred");
    Entity entity = scene.CreateEntity("Doomed");
    scene.RequestDestroy(entity);

    VELA_EXPECT_TRUE(entity.IsValid());
    VELA_EXPECT_EQ(scene.GetPendingDestructionCount(), 1u);

    scene.FlushPendingDestruction();
    VELA_EXPECT_FALSE(entity.IsValid());
    VELA_EXPECT_EQ(scene.GetPendingDestructionCount(), 0u);
}

VELA_TEST(Scene, PrimaryCameraSelection)
{
    Scene scene("Cameras");
    VELA_EXPECT_EQ(scene.GetPrimaryCamera(), Entity::Null);

    Entity fallback = scene.CreateEntity("Fallback");
    fallback.AddComponent<CameraComponent>(CameraComponent{false});

    Entity primary = scene.CreateEntity("Primary");
    primary.AddComponent<CameraComponent>(CameraComponent{true});

    VELA_EXPECT_EQ(scene.GetPrimaryCamera(), primary);
}

VELA_TEST(Scene, SerializeRoundTrip)
{
    Scene scene("RoundTrip");

    SceneEnvironment& environment = scene.GetEnvironment();
    environment.HDRIPath = "HDRI/Test.hdr";
    environment.Exposure = 1.75f;
    environment.EnableSSAO = false;
    environment.SSAORadius = 0.8f;
    environment.BloomIntensity = 0.9f;
    environment.ToneMapping = ToneMappingMode::Reinhard;

    Entity root = CreateFullyFeaturedEntity(scene, "Featured");
    Entity child = scene.CreateEntity("Child");
    child.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 1.0f, 0.0f);
    scene.SetParent(child, root);

    SceneSerializer serializer(scene);
    const std::string text = serializer.SerializeToString();
    VELA_EXPECT_FALSE(text.empty());

    Scene loaded("Empty");
    SceneSerializer loadedSerializer(loaded);
    VELA_REQUIRE(loadedSerializer.DeserializeFromString(text));

    VELA_EXPECT_EQ(loaded.GetEntityCount(), 2u);
    VELA_EXPECT_STREQ(loaded.GetName(), "RoundTrip");

    const SceneEnvironment& loadedEnvironment = loaded.GetEnvironment();
    VELA_EXPECT_STREQ(loadedEnvironment.HDRIPath, "HDRI/Test.hdr");
    VELA_EXPECT_NEAR(loadedEnvironment.Exposure, 1.75f, 1e-5f);
    VELA_EXPECT_FALSE(loadedEnvironment.EnableSSAO);
    VELA_EXPECT_NEAR(loadedEnvironment.SSAORadius, 0.8f, 1e-5f);
    VELA_EXPECT_NEAR(loadedEnvironment.BloomIntensity, 0.9f, 1e-5f);
    VELA_EXPECT_EQ(loadedEnvironment.ToneMapping, ToneMappingMode::Reinhard);

    Entity loadedRoot = loaded.FindEntityByName("Featured");
    VELA_REQUIRE(loadedRoot.IsValid());
    VELA_EXPECT_EQ(loadedRoot.GetUUID(), root.GetUUID());
    VerifyFullyFeaturedEntity(loaded, loadedRoot);

    Entity loadedChild = loaded.FindEntityByName("Child");
    VELA_REQUIRE(loadedChild.IsValid());
    VELA_EXPECT_EQ(loadedChild.GetParent(), loadedRoot);
    VELA_EXPECT_EQ(loadedRoot.GetChildren().size(), 1u);
}

VELA_TEST(Scene, SerializeToFile)
{
    Scene scene("FileScene");
    scene.CreateEntity("Entity");

    const std::filesystem::path path = std::filesystem::path("TestOutput") / "Scene.velascene";
    SceneSerializer serializer(scene);
    VELA_REQUIRE(serializer.Serialize(path));
    VELA_EXPECT_TRUE(FileSystem::Exists(path));

    Scene loaded("Empty");
    SceneSerializer loadedSerializer(loaded);
    VELA_REQUIRE(loadedSerializer.Deserialize(path));
    VELA_EXPECT_STREQ(loaded.GetName(), "FileScene");
    VELA_EXPECT_EQ(loaded.GetEntityCount(), 1u);
}

VELA_TEST(Scene, PrefabInstantiation)
{
    Scene source("Source");
    Entity root = source.CreateEntity("PrefabRoot");
    root.GetComponent<TransformComponent>().Local.Translation = Vector3(1.0f, 0.0f, 0.0f);
    root.AddComponent<MeshRendererComponent>(MeshRendererComponent{"Models/Cube.gltf"});

    Entity child = source.CreateEntity("PrefabChild");
    child.AddComponent<PointLightComponent>();
    source.SetParent(child, root);

    const std::filesystem::path path = std::filesystem::path("TestOutput") / "Prefab.velaprefab";
    FileSystem::CreateDirectories(path.parent_path());
    VELA_REQUIRE(Prefab::Save(root, path));
    VELA_EXPECT_TRUE(FileSystem::Exists(path));

    Entity first = Prefab::Instantiate(source, path, Vector3(0.0f, 2.0f, 0.0f));
    VELA_REQUIRE(first.IsValid());
    VELA_EXPECT_STREQ(first.GetName(), "PrefabRoot");
    VELA_EXPECT_NEAR(first.GetComponent<TransformComponent>().Local.Translation.y, 2.0f, 1e-5f);
    VELA_REQUIRE_EQ(first.GetChildren().size(), 1u);

    Entity second = Prefab::Instantiate(source, path, Vector3(5.0f, 0.0f, 0.0f));
    VELA_REQUIRE(second.IsValid());
    VELA_EXPECT_NE(second.GetUUID(), first.GetUUID());
    VELA_EXPECT_NE(second.GetChildren().front(), first.GetChildren().front());
    VELA_EXPECT_NE(second.GetUUID(), root.GetUUID());
}
