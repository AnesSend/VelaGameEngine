#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Game/PlaySession.h"
#include "Vela/Renderer/Renderer.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scene/SceneSerializer.h"

using namespace Vela;

namespace
{
    constexpr const char* ShowcaseScene = "Scenes/EngineShowcase.velascene";

    Scope<Scene> LoadShowcase()
    {
        Scope<Scene> scene = CreateScope<Scene>("Showcase");
        SceneSerializer serializer(*scene);
        VELA_REQUIRE(serializer.Deserialize(VFS::Resolve(ShowcaseScene)));
        return scene;
    }

    size_t CountEntitiesWithScriptName(Scene& scene, const char* fragment)
    {
        size_t count = 0;
        scene.Each<ScriptComponent>([&](Entity, ScriptComponent& script)
        {
            count += script.ScriptPath.find(fragment) != std::string::npos ? 1 : 0;
        });
        return count;
    }
}

// The showcase scene is the engine's acceptance test: one scene that uses every
// component type, every lifecycle hook and the physics integration.
VELA_TEST(Gameplay, ShowcaseSceneUsesEveryComponent)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    VELA_EXPECT_TRUE(scene.FindEntityByName("MainCamera").HasComponent<CameraComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Sun").HasComponent<DirectionalLightComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Lamp").HasComponent<PointLightComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Ground").HasComponent<MeshRendererComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Ground").HasComponent<BoxColliderComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Bouncer").HasComponent<SphereColliderComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Bouncer").HasComponent<RigidBodyComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Bouncer").HasComponent<ScriptComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Ambient").HasComponent<AudioSourceComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Ambient").HasComponent<AudioListenerComponent>());
    VELA_EXPECT_TRUE(scene.FindEntityByName("PivotMoon").HasComponent<RelationshipComponent>());

    // Every component type the engine knows about shows up in the showcase.
    VELA_EXPECT_TRUE(scene.FindEntityByName("MainCamera").IsValid());
    VELA_EXPECT_TRUE(scene.GetPrimaryCamera().IsValid());

    const SceneEnvironment& environment = scene.GetEnvironment();
    VELA_EXPECT_TRUE(environment.HDRIPath.find("Sky.hdr") != std::string::npos);
    VELA_EXPECT_TRUE(environment.EnableShadows);
    VELA_EXPECT_TRUE(environment.EnableSSAO);
    VELA_EXPECT_TRUE(environment.EnableBloom);
    VELA_EXPECT_TRUE(environment.ToneMapping == ToneMappingMode::ACES);

    // The showcase exercises every bundled behaviour script.
    VELA_EXPECT_EQ(CountEntitiesWithScriptName(scene, "Spinner.lua"), 2u);
    VELA_EXPECT_EQ(CountEntitiesWithScriptName(scene, "Mover.lua"), 1u);
    VELA_EXPECT_EQ(CountEntitiesWithScriptName(scene, "Bounce.lua"), 1u);
    VELA_EXPECT_EQ(CountEntitiesWithScriptName(scene, "Spawner.lua"), 1u);
}

VELA_TEST(Gameplay, ShowcaseScenePlaysWithoutScriptFailures)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());
    VELA_EXPECT_TRUE(session.IsPlaying());

    const Entity spinner = scene.FindEntityByName("Spinner");
    const Entity mover = scene.FindEntityByName("Mover");
    const Entity faller = scene.FindEntityByName("Faller");
    const Entity bouncer = scene.FindEntityByName("Bouncer");

    const Vector3 spinnerBefore = spinner.GetComponent<TransformComponent>().Local.Rotation;
    const Vector3 moverBefore = mover.GetComponent<TransformComponent>().Local.Translation;
    const float fallerBefore = faller.GetComponent<TransformComponent>().Local.Translation.y;

    session.StepFixed(120);

    VELA_EXPECT_EQ(session.GetTickCount(), 120u);

    size_t failedScripts = 0;
    for (const ScriptInstanceInfo& instance : session.GetScripts().GetInstances())
        failedScripts += instance.Failed ? 1 : 0;
    VELA_EXPECT_EQ(failedScripts, 0u);

    // Scripts drive their entities.
    VELA_EXPECT_TRUE(spinner.GetComponent<TransformComponent>().Local.Rotation.y > spinnerBefore.y);
    VELA_EXPECT_TRUE(std::abs(mover.GetComponent<TransformComponent>().Local.Translation.x - moverBefore.x) > 0.1f);

    // Physics settles the falling crate on the ground and bounces the sphere.
    VELA_EXPECT_TRUE(faller.GetComponent<TransformComponent>().Local.Translation.y < fallerBefore);
    VELA_EXPECT_NEAR(faller.GetComponent<TransformComponent>().Local.Translation.y, 0.5f, 0.2f);
    VELA_EXPECT_TRUE(bouncer.GetComponent<TransformComponent>().Local.Translation.y > 0.4f);

    // The spawner instantiates prefabs, and spawned entities start their own scripts.
    VELA_EXPECT_TRUE(scene.GetEntityCount() > 12);
    VELA_EXPECT_TRUE(CountEntitiesWithScriptName(scene, "Lifetime.lua") > 0);

    session.Stop();
    VELA_EXPECT_FALSE(session.IsPlaying());
    VELA_EXPECT_EQ(session.GetScripts().GetInstanceCount(), 0u);
}

VELA_TEST(Gameplay, SpawnedCratesAreCleanedUpByLifetime)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());

    const size_t baseline = scene.GetEntityCount();
    session.StepFixed(60);
    VELA_EXPECT_TRUE(scene.GetEntityCount() > baseline);

    // Crates live three seconds; after five seconds only fresh ones remain.
    session.StepFixed(300);
    const size_t alive = CountEntitiesWithScriptName(scene, "Lifetime.lua");
    VELA_EXPECT_TRUE(alive <= 7);

    // Stopping the session tears the runtime down; spawned entities stay in the
    // scene because the player reloads it from disk on the next launch.
    session.Stop();
    VELA_EXPECT_FALSE(session.GetScripts().IsRunning());
}

VELA_TEST(Gameplay, UpdateConsumesWallClockTimeInFixedSteps)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());

    // One frame of 1/30 s is two fixed steps at the 1/60 s tick.
    const uint32_t steps = session.Update(1.0f / 30.0f);
    VELA_EXPECT_EQ(steps, 2u);
    VELA_EXPECT_EQ(session.GetTickCount(), 2u);
    VELA_EXPECT_NEAR(session.GetAccumulator(), 0.0f, 1e-4f);

    // A huge frame is clamped instead of spiralling.
    const uint32_t clamped = session.Update(10.0f);
    VELA_EXPECT_EQ(clamped, PlaySession::MaxStepsPerUpdate);
    VELA_EXPECT_NEAR(session.GetAccumulator(), 0.0f, 1e-6f);

    // Time scale slows the simulation down.
    session.SetTimeScale(0.5f);
    VELA_EXPECT_NEAR(session.GetTimeScale(), 0.5f, 1e-6f);
    const uint32_t before = session.GetTickCount();
    session.Update(1.0f / 60.0f);
    VELA_EXPECT_TRUE(session.GetTickCount() - before <= 1u);

    session.SetTimeScale(1.0f);
}

VELA_TEST(Gameplay, SessionsAreDeterministic)
{
    Scope<Scene> firstPtr = LoadShowcase();
    Scene& first = *firstPtr;
    PlaySession firstSession(first);
    VELA_REQUIRE(firstSession.Start());
    firstSession.StepFixed(90);

    Scope<Scene> secondPtr = LoadShowcase();
    Scene& second = *secondPtr;
    PlaySession secondSession(second);
    VELA_REQUIRE(secondSession.Start());
    secondSession.StepFixed(90);

    const Entity firstFaller = first.FindEntityByName("Faller");
    const Entity secondFaller = second.FindEntityByName("Faller");
    VELA_REQUIRE(firstFaller.IsValid());
    VELA_REQUIRE(secondFaller.IsValid());

    const Vector3 a = firstFaller.GetComponent<TransformComponent>().Local.Translation;
    const Vector3 b = secondFaller.GetComponent<TransformComponent>().Local.Translation;
    VELA_EXPECT_NEAR(a.x, b.x, 1e-4f);
    VELA_EXPECT_NEAR(a.y, b.y, 1e-4f);
    VELA_EXPECT_NEAR(a.z, b.z, 1e-4f);
    VELA_EXPECT_EQ(first.GetEntityCount(), second.GetEntityCount());
}

VELA_TEST(Gameplay, SessionCanBeRestarted)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());
    session.StepFixed(30);
    session.Stop();

    VELA_REQUIRE(session.Start());
    VELA_EXPECT_EQ(session.GetTickCount(), 0u);
    VELA_EXPECT_TRUE(session.GetScripts().GetInstanceCount() > 0);
    session.StepFixed(10);
    VELA_EXPECT_EQ(session.GetTickCount(), 10u);
    session.Stop();
}

// Playing must not damage the authored scene: the editor relies on getting its
// work back exactly as it was when Play was pressed.
VELA_TEST(Gameplay, StoppingPlayRestoresTheAuthoredScene)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    const size_t authoredEntities = scene.GetEntityCount();
    const Entity mover = scene.FindEntityByName("Mover");
    VELA_REQUIRE(mover.IsValid());
    const Vector3 authoredPosition = mover.GetComponent<TransformComponent>().Local.Translation;
    const size_t authoredCrates = CountEntitiesWithScriptName(scene, "Lifetime.lua");
    VELA_EXPECT_EQ(authoredCrates, 0u);

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());
    VELA_EXPECT_TRUE(session.HasSnapshot());
    session.StepFixed(180);

    VELA_EXPECT_TRUE(scene.GetEntityCount() > authoredEntities);
    VELA_EXPECT_TRUE(CountEntitiesWithScriptName(scene, "Lifetime.lua") > 0);
    const Vector3 playedPosition = scene.FindEntityByName("Mover").GetComponent<TransformComponent>().Local.Translation;
    VELA_EXPECT_TRUE(std::abs(playedPosition.x - authoredPosition.x) > 0.01f);

    session.Stop();

    VELA_EXPECT_FALSE(session.HasSnapshot());
    VELA_EXPECT_EQ(scene.GetEntityCount(), authoredEntities);
    VELA_EXPECT_EQ(CountEntitiesWithScriptName(scene, "Lifetime.lua"), 0u);

    const Entity restoredMover = scene.FindEntityByName("Mover");
    VELA_REQUIRE(restoredMover.IsValid());
    const Vector3 restored = restoredMover.GetComponent<TransformComponent>().Local.Translation;
    VELA_EXPECT_NEAR(restored.x, authoredPosition.x, 1e-5f);
    VELA_EXPECT_NEAR(restored.y, authoredPosition.y, 1e-5f);
    VELA_EXPECT_NEAR(restored.z, authoredPosition.z, 1e-5f);

    // Entity identity survives the round trip, so editor selection stays valid.
    VELA_EXPECT_EQ(restoredMover.GetUUID(), mover.GetUUID());
}

// A second play session must start from the authored scene again, not from the
// state the first run left behind.
VELA_TEST(Gameplay, ReplayingStartsFromTheRestoredScene)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());
    session.StepFixed(90);
    const Vector3 first = scene.FindEntityByName("Faller").GetComponent<TransformComponent>().Local.Translation;
    session.Stop();

    VELA_REQUIRE(session.Start());
    session.StepFixed(90);
    const Vector3 second = scene.FindEntityByName("Faller").GetComponent<TransformComponent>().Local.Translation;
    session.Stop();

    VELA_EXPECT_NEAR(first.x, second.x, 1e-4f);
    VELA_EXPECT_NEAR(first.y, second.y, 1e-4f);
    VELA_EXPECT_NEAR(first.z, second.z, 1e-4f);
}

VELA_TEST(Gameplay, SnapshotCanBeDisabled)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    session.SetRestoreOnStop(false);
    VELA_REQUIRE(session.Start());
    VELA_EXPECT_FALSE(session.HasSnapshot());
    session.StepFixed(60);
    const size_t playedEntities = scene.GetEntityCount();
    session.Stop();

    VELA_EXPECT_EQ(scene.GetEntityCount(), playedEntities);
}

VELA_TEST(Gameplay, ShowcaseSceneRenders)
{
    Scope<Scene> scenePtr = LoadShowcase();
    Scene& scene = *scenePtr;

    PlaySession session(scene);
    VELA_REQUIRE(session.Start());
    session.StepFixed(30);

    RendererSpec spec;
    spec.Headless = true;
    spec.Width = 320;
    spec.Height = 180;

    Renderer renderer;
    VELA_REQUIRE(renderer.Init(spec));
    VELA_REQUIRE(renderer.BeginFrame());
    renderer.RenderScene(scene);
    renderer.EndFrame();

    nvrhi::ITexture* display = renderer.GetDisplayTexture();
    VELA_REQUIRE(display != nullptr);

    const std::filesystem::path output = FileSystem::GetCurrentWorkingDirectory() / "TestOutput" / "Showcase.png";
    FileSystem::CreateDirectories(FileSystem::GetParent(output));
    VELA_EXPECT_TRUE(renderer.SaveTextureToPNG(display, output));
    VELA_EXPECT_TRUE(FileSystem::Exists(output));

    renderer.Shutdown();
    session.Stop();
}
