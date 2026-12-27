#include "VelaTest.h"

#include "Vela/Physics/PhysicsWorld.h"
#include "Vela/Scene/Scene.h"

using namespace Vela;

namespace
{
    Entity CreateGround(Scene& scene)
    {
        Entity ground = scene.CreateEntity("Ground");
        ground.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, -0.5f, 0.0f);

        BoxColliderComponent& collider = ground.AddComponent<BoxColliderComponent>();
        collider.HalfExtents = Vector3(10.0f, 0.5f, 10.0f);
        return ground;
    }

    Entity CreateDynamicSphere(Scene& scene, const char* name, const Vector3& position)
    {
        Entity sphere = scene.CreateEntity(name);
        sphere.GetComponent<TransformComponent>().Local.Translation = position;

        RigidBodyComponent& body = sphere.AddComponent<RigidBodyComponent>();
        body.Type = BodyType::Dynamic;
        body.Mass = 1.0f;

        SphereColliderComponent& collider = sphere.AddComponent<SphereColliderComponent>();
        collider.Radius = 0.5f;
        return sphere;
    }

    void Simulate(PhysicsWorld& world, float seconds)
    {
        const uint32_t steps = static_cast<uint32_t>(std::round(seconds / PhysicsWorld::FixedTimeStep));
        for (uint32_t step = 0; step < steps; ++step)
            world.Step();
    }

    Vector3 GetPosition(Entity entity)
    {
        return entity.GetComponent<TransformComponent>().Local.Translation;
    }
}

VELA_TEST(Physics, CreatesBodiesForColliderEntities)
{
    Scene scene;
    CreateGround(scene);
    CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 5.0f, 0.0f));

    PhysicsWorld world(scene);
    VELA_EXPECT_FALSE(world.IsInitialized());
    VELA_EXPECT_EQ(world.GetBodyCount(), 0u);

    world.Initialize();
    VELA_EXPECT_TRUE(world.IsInitialized());
    VELA_EXPECT_EQ(world.GetBodyCount(), 2u);

    Entity body = scene.CreateEntity("LateComer");
    body.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(1.0f);
    VELA_EXPECT_EQ(world.GetBodyCount(), 2u);

    world.Step();
    VELA_EXPECT_EQ(world.GetBodyCount(), 3u);
    VELA_EXPECT_TRUE(world.HasBody(body));
}

VELA_TEST(Physics, RigidBodyWithoutColliderIsIgnored)
{
    Scene scene;
    Entity entity = scene.CreateEntity("NoShape");
    entity.AddComponent<RigidBodyComponent>();

    PhysicsWorld world(scene);
    world.Initialize();

    VELA_EXPECT_EQ(world.GetBodyCount(), 0u);
    world.Step();
    VELA_EXPECT_EQ(world.GetBodyCount(), 0u);
}

VELA_TEST(Physics, DynamicBodyFallsAndRestsOnGround)
{
    Scene scene;
    CreateGround(scene);
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 4.0f, 0.0f));

    PhysicsWorld world(scene);
    world.Initialize();

    Simulate(world, 1.0f);
    const float afterOneSecond = GetPosition(ball).y;
    VELA_EXPECT_TRUE(afterOneSecond < 4.0f);

    Simulate(world, 3.0f);
    const Vector3 resting = GetPosition(ball);
    // The ground top sits at y = 0, the sphere radius is 0.5.
    VELA_EXPECT_NEAR(resting.y, 0.5f, 0.15f);
    VELA_EXPECT_NEAR(resting.x, 0.0f, 0.05f);
    VELA_EXPECT_TRUE(world.GetStepCount() >= 240u);
}

VELA_TEST(Physics, StaticBodyDoesNotMove)
{
    Scene scene;
    Entity ground = CreateGround(scene);
    ground.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 3.0f, 0.0f);

    PhysicsWorld world(scene);
    world.Initialize();
    Simulate(world, 1.0f);

    VELA_EXPECT_NEAR(GetPosition(ground).y, 3.0f, 1e-5f);
}

VELA_TEST(Physics, ColliderWithoutRigidBodyActsAsStaticGeometry)
{
    Scene scene;
    CreateGround(scene);
    Entity crate = scene.CreateEntity("Crate");
    crate.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 3.0f, 0.0f);
    crate.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(0.5f);

    PhysicsWorld world(scene);
    world.Initialize();
    Simulate(world, 2.0f);

    VELA_EXPECT_NEAR(GetPosition(crate).y, 3.0f, 1e-5f);
}

VELA_TEST(Physics, DynamicBodyVelocityIsWrittenBack)
{
    Scene scene;
    CreateGround(scene);
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 6.0f, 0.0f));

    PhysicsWorld world(scene);
    world.Initialize();
    Simulate(world, 0.25f);

    const Vector3 velocity = ball.GetComponent<RigidBodyComponent>().LinearVelocity;
    VELA_EXPECT_TRUE(velocity.y < -1.0f);
    VELA_EXPECT_NEAR(world.GetLinearVelocity(ball).y, velocity.y, 1e-3f);
}

VELA_TEST(Physics, SetLinearVelocityLaunchesBody)
{
    Scene scene;
    CreateGround(scene);
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 2.0f, 0.0f));

    PhysicsWorld world(scene);
    world.Initialize();
    world.SetLinearVelocity(ball, Vector3(0.0f, 5.0f, 0.0f));

    VELA_EXPECT_TRUE(GetPosition(ball).y < 2.5f);
    Simulate(world, 0.25f);
    VELA_EXPECT_TRUE(GetPosition(ball).y > 2.5f);
    VELA_EXPECT_TRUE(ball.GetComponent<RigidBodyComponent>().LinearVelocity.y > 0.0f);
}

VELA_TEST(Physics, GravityCanBeDisabledPerBody)
{
    Scene scene;
    Entity floater = CreateDynamicSphere(scene, "Floater", Vector3(0.0f, 5.0f, 0.0f));
    floater.GetComponent<RigidBodyComponent>().UseGravity = false;

    PhysicsWorld world(scene);
    world.Initialize();
    Simulate(world, 1.0f);

    VELA_EXPECT_NEAR(GetPosition(floater).y, 5.0f, 1e-4f);
}

VELA_TEST(Physics, WorldGravityIsConfigurable)
{
    Scene scene;
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 5.0f, 0.0f));

    PhysicsWorld world(scene);
    world.Initialize();
    VELA_EXPECT_NEAR(world.GetGravity().y, -9.81f, 1e-4f);

    world.SetGravity(Vector3(0.0f, 4.0f, 0.0f));
    Simulate(world, 0.5f);

    VELA_EXPECT_TRUE(GetPosition(ball).y > 5.0f);
    VELA_EXPECT_NEAR(world.GetGravity().y, 4.0f, 1e-4f);
}

VELA_TEST(Physics, FreezeRotationKeepsOrientation)
{
    Scene scene;
    CreateGround(scene);

    Entity crate = scene.CreateEntity("Crate");
    crate.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 3.0f, 0.0f);
    crate.GetComponent<TransformComponent>().Local.Rotation = Vector3(0.0f, 30.0f, 0.0f);
    RigidBodyComponent& body = crate.AddComponent<RigidBodyComponent>();
    body.FreezeRotation = true;
    crate.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(0.5f);

    PhysicsWorld world(scene);
    world.Initialize();
    Simulate(world, 2.0f);

    const Vector3 rotation = crate.GetComponent<TransformComponent>().Local.Rotation;
    VELA_EXPECT_NEAR(rotation.y, 30.0f, 1e-3f);
    VELA_EXPECT_NEAR(rotation.x, 0.0f, 1e-3f);
}

VELA_TEST(Physics, TriggerVolumesDoNotBlockBodies)
{
    Scene scene;
    CreateGround(scene);

    Entity sensor = scene.CreateEntity("Sensor");
    sensor.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 2.0f, 0.0f);
    sensor.AddComponent<BoxColliderComponent>().IsTrigger = true;

    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 5.0f, 0.0f));

    PhysicsWorld world(scene);
    world.Initialize();
    Simulate(world, 3.0f);

    // The sphere falls through the trigger and comes to rest on the ground.
    VELA_EXPECT_NEAR(GetPosition(ball).y, 0.5f, 0.15f);
}

VELA_TEST(Physics, KinematicBodyFollowsTransform)
{
    Scene scene;
    Entity platform = scene.CreateEntity("Platform");
    RigidBodyComponent& body = platform.AddComponent<RigidBodyComponent>();
    body.Type = BodyType::Kinematic;
    body.UseGravity = false;
    platform.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(2.0f, 0.25f, 2.0f);

    PhysicsWorld world(scene);
    world.Initialize();
    VELA_EXPECT_TRUE(world.HasBody(platform));

    world.Step();
    platform.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 1.0f, 0.0f);
    world.Step();
    platform.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 2.0f, 0.0f);
    world.Step();

    VELA_EXPECT_NEAR(GetPosition(platform).y, 2.0f, 1e-4f);
    VELA_EXPECT_TRUE(world.SyncBodyFromEntity(platform));
}

VELA_TEST(Physics, RaycastHitsGround)
{
    Scene scene;
    Entity ground = CreateGround(scene);

    PhysicsWorld world(scene);
    world.Initialize();

    RaycastHit hit;
    VELA_EXPECT_TRUE(world.Raycast(Vector3(1.0f, 10.0f, 0.0f), Vector3(0.0f, -1.0f, 0.0f), 100.0f, hit));
    VELA_EXPECT_TRUE(hit.HitEntity == ground);
    VELA_EXPECT_NEAR(hit.Distance, 10.0f, 1e-3f);
    VELA_EXPECT_NEAR(hit.Position.y, 0.0f, 1e-3f);
    VELA_EXPECT_NEAR(hit.Normal.y, 1.0f, 1e-3f);

    RaycastHit miss;
    VELA_EXPECT_FALSE(world.Raycast(Vector3(100.0f, 10.0f, 0.0f), Vector3(0.0f, -1.0f, 0.0f), 5.0f, miss));
    VELA_EXPECT_FALSE(world.Raycast(Vector3(0.0f, 10.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f), 100.0f, miss));
    VELA_EXPECT_FALSE(world.Raycast(Vector3(0.0f, 10.0f, 0.0f), Vector3(0.0f, -1.0f, 0.0f), 0.0f, miss));
}

VELA_TEST(Physics, RaycastSkipsTriggers)
{
    Scene scene;
    Entity sensor = scene.CreateEntity("Sensor");
    sensor.GetComponent<TransformComponent>().Local.Translation = Vector3(0.0f, 5.0f, 0.0f);
    sensor.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(2.0f);
    sensor.GetComponent<BoxColliderComponent>().IsTrigger = true;

    Entity ground = CreateGround(scene);

    PhysicsWorld world(scene);
    world.Initialize();

    RaycastHit hit;
    VELA_EXPECT_TRUE(world.Raycast(Vector3(0.0f, 20.0f, 0.0f), Vector3(0.0f, -1.0f, 0.0f), 100.0f, hit));
    VELA_EXPECT_TRUE(hit.HitEntity == ground);
    VELA_EXPECT_NEAR(hit.Distance, 20.0f, 1e-3f);
}

VELA_TEST(Physics, DestroyedEntitiesLoseTheirBodies)
{
    Scene scene;
    CreateGround(scene);
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 3.0f, 0.0f));

    PhysicsWorld world(scene);
    world.Initialize();
    VELA_EXPECT_EQ(world.GetBodyCount(), 2u);

    scene.DestroyEntity(ball);
    world.Step();

    VELA_EXPECT_EQ(world.GetBodyCount(), 1u);
    VELA_EXPECT_FALSE(world.HasBody(ball));
    VELA_EXPECT_FALSE(world.SyncEntityFromBody(ball));
}

VELA_TEST(Physics, RebuildRecreatesBodies)
{
    Scene scene;
    CreateGround(scene);

    PhysicsWorld world(scene);
    world.Initialize();
    VELA_EXPECT_EQ(world.GetBodyCount(), 1u);

    Entity extra = scene.CreateEntity("Wall");
    extra.AddComponent<BoxColliderComponent>().HalfExtents = Vector3(1.0f);

    world.Rebuild();
    VELA_EXPECT_EQ(world.GetBodyCount(), 2u);

    world.Shutdown();
    VELA_EXPECT_FALSE(world.IsInitialized());
    VELA_EXPECT_EQ(world.GetBodyCount(), 0u);
    VELA_EXPECT_EQ(world.Advance(1.0f), 0u);
}

VELA_TEST(Physics, AdvanceConsumesWholeStepsOnly)
{
    Scene scene;
    CreateGround(scene);

    PhysicsWorld world(scene);
    world.Initialize();

    VELA_EXPECT_EQ(world.Advance(0.005f), 0u);
    VELA_EXPECT_EQ(world.Advance(PhysicsWorld::FixedTimeStep), 1u);
    VELA_EXPECT_EQ(world.Advance(PhysicsWorld::FixedTimeStep * 3.0f), 3u);
    VELA_EXPECT_EQ(world.GetStepCount(), 4u);

    // A long stall is clamped so the simulation cannot spiral.
    VELA_EXPECT_EQ(world.Advance(10.0f), PhysicsWorld::MaxStepsPerAdvance);
    VELA_EXPECT_EQ(world.Advance(PhysicsWorld::FixedTimeStep), 1u);
}

VELA_TEST(Physics, ImpulseChangesVelocity)
{
    Scene scene;
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 5.0f, 0.0f));
    ball.GetComponent<RigidBodyComponent>().UseGravity = false;

    PhysicsWorld world(scene);
    world.Initialize();

    world.ApplyImpulse(ball, Vector3(2.0f, 0.0f, 0.0f));
    world.Step();

    VELA_EXPECT_NEAR(world.GetLinearVelocity(ball).x, 2.0f, 0.05f);
    VELA_EXPECT_TRUE(GetPosition(ball).x > 0.0f);
}

VELA_TEST(Physics, OffsetsShiftTheCollider)
{
    Scene scene;
    Entity ball = CreateDynamicSphere(scene, "Ball", Vector3(0.0f, 10.0f, 0.0f));
    ball.GetComponent<RigidBodyComponent>().UseGravity = false;
    ball.GetComponent<SphereColliderComponent>().Offset = Vector3(0.0f, -3.0f, 0.0f);

    PhysicsWorld world(scene);
    world.Initialize();

    RaycastHit hit;
    const bool didHit = world.Raycast(Vector3(0.0f, 10.0f, 0.0f), Vector3(0.0f, -1.0f, 0.0f), 20.0f, hit);
    VELA_EXPECT_TRUE(didHit);
    VELA_EXPECT_TRUE(hit.HitEntity == ball);
    VELA_EXPECT_NEAR(hit.Distance, 2.5f, 1e-2f);
}
