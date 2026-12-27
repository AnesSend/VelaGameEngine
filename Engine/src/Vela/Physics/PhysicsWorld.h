#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Core/UUID.h"
#include "Vela/Math/Math.h"
#include "Vela/Scene/Scene.h"

namespace Vela
{
    struct RaycastHit
    {
        Entity HitEntity;
        Vector3 Position{0.0f};
        Vector3 Normal{0.0f, 1.0f, 0.0f};
        float Distance = 0.0f;
    };

    // Wraps a Jolt physics world and keeps it mirrored against a scene.
    //
    // Bodies are created for entities that own a RigidBodyComponent plus a
    // BoxColliderComponent or a SphereColliderComponent. The world steps at a
    // fixed rate: variable frame times are accumulated by Advance() so the
    // simulation stays reproducible no matter how long a frame took.
    class PhysicsWorld
    {
    public:
        static constexpr float FixedTimeStep = 1.0f / 60.0f;
        // Upper bound on the catch-up steps in one Advance() call, so a long stall
        // cannot spiral the simulation.
        static constexpr uint32_t MaxStepsPerAdvance = 8;

        explicit PhysicsWorld(Scene& scene);
        ~PhysicsWorld();

        PhysicsWorld(const PhysicsWorld&) = delete;
        PhysicsWorld& operator=(const PhysicsWorld&) = delete;

        // Creates bodies for every entity that already has a collider and starts
        // tracking the scene.
        void Initialize();
        void Shutdown();
        bool IsInitialized() const;

        // Drops every body and rebuilds them from the current scene state. Called
        // after a scene is reloaded or a body definition changed in the editor.
        void Rebuild();

        void SetGravity(const Vector3& gravity);
        Vector3 GetGravity() const;

        // Steps the simulation exactly once and writes the results back.
        void Step();

        // Consumes `deltaTime` in fixed steps and returns how many ran.
        uint32_t Advance(float deltaTime);

        // Pushes the entity's world transform into its body. Static and kinematic
        // bodies are re-synced automatically every step.
        bool SyncBodyFromEntity(Entity entity);
        // Copies the body transform back into the entity's transform.
        bool SyncEntityFromBody(Entity entity);

        bool HasBody(Entity entity) const;

        void SetLinearVelocity(Entity entity, const Vector3& velocity);
        Vector3 GetLinearVelocity(Entity entity) const;
        void ApplyImpulse(Entity entity, const Vector3& impulse);
        void ApplyForce(Entity entity, const Vector3& force);
        // Wakes a sleeping body, used after teleporting it.
        void WakeUp(Entity entity);

        // Closest hit along the ray, ignoring trigger volumes.
        bool Raycast(const Vector3& origin, const Vector3& direction, float maxDistance, RaycastHit& outHit) const;

        uint32_t GetBodyCount() const;
        uint32_t GetStepCount() const;

    private:
        void CreateBodyForEntity(Entity entity);
        void SyncBodySet();
        void PushMovedBodies();
        void WriteBackTransforms();

        struct Impl;

        Scene& m_Scene;
        Scope<Impl> m_Impl;
        Vector3 m_Gravity{0.0f, -9.81f, 0.0f};
        float m_PendingTime = 0.0f;
        uint32_t m_StepCount = 0;
        bool m_Initialized = false;
    };
}
