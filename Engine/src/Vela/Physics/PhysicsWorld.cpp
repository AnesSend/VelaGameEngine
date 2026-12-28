#include "VelaPch.h"

#include "Vela/Physics/PhysicsWorld.h"

#include "Vela/Core/Log.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <mutex>

namespace Vela
{
    namespace
    {
        namespace Layers
        {
            constexpr JPH::ObjectLayer NonMoving = 0;
            constexpr JPH::ObjectLayer Moving = 1;
            constexpr JPH::ObjectLayer Count = 2;
        }

        namespace BroadPhaseLayers
        {
            constexpr JPH::BroadPhaseLayer NonMoving(0);
            constexpr JPH::BroadPhaseLayer Moving(1);
            constexpr JPH::uint Count = 2;
        }

        class BroadPhaseLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface
        {
        public:
            JPH::uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::Count; }

            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
            {
                return layer == Layers::NonMoving ? BroadPhaseLayers::NonMoving : BroadPhaseLayers::Moving;
            }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
            const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override
            {
                return layer == BroadPhaseLayers::NonMoving ? "NonMoving" : "Moving";
            }
#endif
        };

        class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter
        {
        public:
            bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhaseLayer) const override
            {
                return layer == Layers::Moving || broadPhaseLayer == BroadPhaseLayers::Moving;
            }
        };

        class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter
        {
        public:
            bool ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const override
            {
                return first == Layers::Moving || second == Layers::Moving;
            }
        };

        // Ray queries must not stop on trigger volumes: they are gameplay logic,
        // not geometry.
        class SensorBodyFilter final : public JPH::BodyFilter
        {
        public:
            bool ShouldCollideLocked(const JPH::Body& body) const override { return !body.IsSensor(); }
        };

        inline JPH::Vec3 ToJolt(const Vector3& value) { return JPH::Vec3(value.x, value.y, value.z); }

        inline Vector3 FromJolt(const JPH::Vec3& value) { return Vector3(value.GetX(), value.GetY(), value.GetZ()); }

        inline JPH::Quat ToJolt(const Quaternion& value)
        {
            return JPH::Quat(value.x, value.y, value.z, value.w).Normalized();
        }

        inline Quaternion FromJolt(const JPH::Quat& value)
        {
            return Quaternion(value.GetW(), value.GetX(), value.GetY(), value.GetZ());
        }

        // Jolt keeps global registries, so they are ref counted across worlds.
        std::mutex g_RegistryMutex;
        uint32_t g_RegistryUsers = 0;

        void AcquireJoltRegistry()
        {
            const std::lock_guard<std::mutex> lock(g_RegistryMutex);
            if (g_RegistryUsers++ > 0)
                return;

            JPH::RegisterDefaultAllocator();
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
        }

        void ReleaseJoltRegistry()
        {
            const std::lock_guard<std::mutex> lock(g_RegistryMutex);
            if (g_RegistryUsers == 0 || --g_RegistryUsers > 0)
                return;

            JPH::UnregisterTypes();
            delete JPH::Factory::sInstance;
            JPH::Factory::sInstance = nullptr;
        }
    }

    struct PhysicsWorld::Impl
    {
        struct BodyRecord
        {
            JPH::BodyID Body;
            Matrix4 LastWorldTransform{1.0f};
            BodyType Type = BodyType::Dynamic;
        };

        // Jolt objects call through function pointers that RegisterDefaultAllocator
        // installs, so the registry has to come alive before anything else and go
        // away after everything else.
        struct RegistryGuard
        {
            RegistryGuard() { AcquireJoltRegistry(); }
            ~RegistryGuard() { ReleaseJoltRegistry(); }

            RegistryGuard(const RegistryGuard&) = delete;
            RegistryGuard& operator=(const RegistryGuard&) = delete;
        };

        RegistryGuard Registry;
        BroadPhaseLayerInterfaceImpl BroadPhaseLayerInterface;
        ObjectVsBroadPhaseLayerFilterImpl ObjectVsBroadPhaseLayerFilter;
        ObjectLayerPairFilterImpl ObjectLayerPairFilter;
        JPH::PhysicsSystem System;
        JPH::TempAllocatorImpl TempAllocator{8 * 1024 * 1024};
        JPH::JobSystemSingleThreaded JobSystem{2048};
        std::unordered_map<uint64_t, BodyRecord> Bodies;

        Impl()
        {
            const JPH::uint maxBodies = 4096;
            const JPH::uint numBodyMutexes = 0;
            const JPH::uint maxBodyPairs = 8192;
            const JPH::uint maxContactConstraints = 4096;

            System.Init(maxBodies, numBodyMutexes, maxBodyPairs, maxContactConstraints,
                BroadPhaseLayerInterface, ObjectVsBroadPhaseLayerFilter, ObjectLayerPairFilter);
        }

        ~Impl()
        {
            DestroyAllBodies();
        }

        JPH::BodyInterface& GetBodyInterface() { return System.GetBodyInterface(); }

        void DestroyAllBodies()
        {
            JPH::BodyInterface& bodyInterface = GetBodyInterface();
            for (auto& [uuid, record] : Bodies)
            {
                if (!record.Body.IsInvalid())
                {
                    bodyInterface.RemoveBody(record.Body);
                    bodyInterface.DestroyBody(record.Body);
                }
            }
            Bodies.clear();
        }

        void DestroyBody(uint64_t uuid)
        {
            const auto it = Bodies.find(uuid);
            if (it == Bodies.end())
                return;

            JPH::BodyInterface& bodyInterface = GetBodyInterface();
            if (!it->second.Body.IsInvalid())
            {
                bodyInterface.RemoveBody(it->second.Body);
                bodyInterface.DestroyBody(it->second.Body);
            }
            Bodies.erase(it);
        }
    };

    PhysicsWorld::PhysicsWorld(Scene& scene)
        : m_Scene(scene), m_Impl(CreateScope<Impl>())
    {
    }

    PhysicsWorld::~PhysicsWorld() = default;

    void PhysicsWorld::Initialize()
    {
        if (m_Initialized)
            return;

        m_Impl->System.SetGravity(ToJolt(m_Gravity));
        m_Initialized = true;
        Rebuild();
        VELA_CORE_INFO("Physics world initialized with %u bodies", GetBodyCount());
    }

    void PhysicsWorld::Shutdown()
    {
        if (!m_Initialized)
            return;

        m_Impl->DestroyAllBodies();
        m_PendingTime = 0.0f;
        m_StepCount = 0;
        m_Initialized = false;
    }

    bool PhysicsWorld::IsInitialized() const
    {
        return m_Initialized;
    }

    void PhysicsWorld::Rebuild()
    {
        m_Impl->DestroyAllBodies();
        if (!m_Initialized)
            return;

        m_Scene.EachEntity([this](Entity entity)
        {
            if (entity.HasComponent<BoxColliderComponent>() || entity.HasComponent<SphereColliderComponent>())
                CreateBodyForEntity(entity);
        });
    }

    void PhysicsWorld::CreateBodyForEntity(Entity entity)
    {
        const BoxColliderComponent* box = entity.TryGetComponent<BoxColliderComponent>();
        const SphereColliderComponent* sphere = entity.TryGetComponent<SphereColliderComponent>();
        if (!box && !sphere)
            return;

        // A collider without a RigidBody is static level geometry.
        static const RigidBodyComponent s_StaticBody{BodyType::Static};
        const RigidBodyComponent* rigidBodyComponent = entity.TryGetComponent<RigidBodyComponent>();
        const RigidBodyComponent* rigidBody = rigidBodyComponent ? rigidBodyComponent : &s_StaticBody;

        const Matrix4 world = m_Scene.GetWorldTransform(entity);
        Vector3 translation(0.0f);
        Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
        Vector3 scale(1.0f);
        Math::DecomposeTransform(world, translation, rotation, scale);
        const Vector3 absScale = glm::max(glm::abs(scale), Vector3(0.0005f));

        JPH::ShapeRefC shape;
        Vector3 offset(0.0f);
        bool isTrigger = false;

        if (box)
        {
            const Vector3 halfExtents = glm::max(box->HalfExtents * absScale, Vector3(0.0005f));
            JPH::ShapeRefC boxShape = new JPH::BoxShape(ToJolt(halfExtents));
            shape = boxShape;
            offset = box->Offset * absScale;
            isTrigger = box->IsTrigger;
        }
        else
        {
            const float maxScale = std::max({absScale.x, absScale.y, absScale.z});
            const float radius = std::max(sphere->Radius * maxScale, 0.0005f);
            JPH::ShapeRefC sphereShape = new JPH::SphereShape(radius);
            shape = sphereShape;
            offset = sphere->Offset * absScale;
            isTrigger = sphere->IsTrigger;
        }

        if (glm::length2(offset) > 0.0f)
            shape = new JPH::RotatedTranslatedShape(ToJolt(offset), JPH::Quat::sIdentity(), shape);

        JPH::EMotionType motionType = JPH::EMotionType::Dynamic;
        JPH::ObjectLayer layer = Layers::Moving;
        switch (rigidBody->Type)
        {
            case BodyType::Static:
                motionType = JPH::EMotionType::Static;
                layer = Layers::NonMoving;
                break;
            case BodyType::Kinematic:
                motionType = JPH::EMotionType::Kinematic;
                break;
            case BodyType::Dynamic:
            default:
                break;
        }

        JPH::BodyCreationSettings settings(shape, ToJolt(translation), ToJolt(rotation), motionType, layer);
        settings.mFriction = std::max(rigidBody->Friction, 0.0f);
        settings.mRestitution = glm::clamp(rigidBody->Restitution, 0.0f, 1.0f);
        settings.mLinearDamping = std::max(rigidBody->LinearDamping, 0.0f);
        settings.mAngularDamping = std::max(rigidBody->AngularDamping, 0.0f);
        settings.mGravityFactor = rigidBody->UseGravity ? 1.0f : 0.0f;
        settings.mAllowSleeping = true;
        settings.mIsSensor = isTrigger;

        if (rigidBody->Type == BodyType::Dynamic)
        {
            settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = std::max(rigidBody->Mass, 0.001f);
        }

        if (rigidBody->FreezeRotation)
        {
            settings.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationY |
                JPH::EAllowedDOFs::TranslationZ;
        }

        if (rigidBody->Type != BodyType::Static)
        {
            settings.mLinearVelocity = ToJolt(rigidBody->LinearVelocity);
            settings.mAngularVelocity = ToJolt(rigidBody->AngularVelocity);
        }

        JPH::BodyInterface& bodyInterface = m_Impl->GetBodyInterface();
        const JPH::BodyID bodyId = bodyInterface.CreateAndAddBody(settings, JPH::EActivation::Activate);
        if (bodyId.IsInvalid())
        {
            VELA_CORE_ERROR("Failed to create a physics body for entity '%s'", entity.GetName().c_str());
            return;
        }

        bodyInterface.SetUserData(bodyId, entity.GetUUID().Value());

        Impl::BodyRecord& record = m_Impl->Bodies[entity.GetUUID().Value()];
        record.Body = bodyId;
        record.LastWorldTransform = world;
        record.Type = rigidBody->Type;
    }

    void PhysicsWorld::SetGravity(const Vector3& gravity)
    {
        m_Gravity = gravity;
        m_Impl->System.SetGravity(ToJolt(gravity));
    }

    Vector3 PhysicsWorld::GetGravity() const
    {
        return m_Gravity;
    }

    void PhysicsWorld::Step()
    {
        if (!m_Initialized)
            return;

        SyncBodySet();
        PushMovedBodies();

        m_Impl->System.Update(FixedTimeStep, 2, &m_Impl->TempAllocator, &m_Impl->JobSystem);
        ++m_StepCount;

        WriteBackTransforms();
        m_Scene.FlushPendingDestruction();
    }

    uint32_t PhysicsWorld::Advance(float deltaTime)
    {
        if (!m_Initialized || deltaTime <= 0.0f)
            return 0;

        m_PendingTime += deltaTime;

        uint32_t steps = 0;
        while (m_PendingTime >= FixedTimeStep && steps < MaxStepsPerAdvance)
        {
            Step();
            m_PendingTime -= FixedTimeStep;
            ++steps;
        }

        if (steps == MaxStepsPerAdvance)
            m_PendingTime = 0.0f;

        return steps;
    }

    void PhysicsWorld::SyncBodySet()
    {
        std::vector<uint64_t> stale;
        stale.reserve(m_Impl->Bodies.size());

        for (const auto& [uuid, record] : m_Impl->Bodies)
        {
            const Entity entity = m_Scene.FindEntityByUUID(UUID(uuid));
            if (!entity || (!entity.HasComponent<BoxColliderComponent>() &&
                !entity.HasComponent<SphereColliderComponent>()))
            {
                stale.push_back(uuid);
            }
        }

        for (const uint64_t uuid : stale)
            m_Impl->DestroyBody(uuid);

        std::vector<Entity> missing;
        m_Scene.EachEntity([this, &missing](Entity entity)
        {
            if (m_Impl->Bodies.find(entity.GetUUID().Value()) == m_Impl->Bodies.end() &&
                (entity.HasComponent<BoxColliderComponent>() || entity.HasComponent<SphereColliderComponent>()))
            {
                missing.push_back(entity);
            }
        });

        for (Entity entity : missing)
            CreateBodyForEntity(entity);
    }

    // Static and kinematic bodies follow the scene: moving them with the gizmo or a
    // script has to be visible to the simulation before the step.
    void PhysicsWorld::PushMovedBodies()
    {
        JPH::BodyInterface& bodyInterface = m_Impl->GetBodyInterface();

        for (auto& [uuid, record] : m_Impl->Bodies)
        {
            if (record.Type == BodyType::Dynamic)
                continue;

            const Entity entity = m_Scene.FindEntityByUUID(UUID(uuid));
            if (!entity)
                continue;

            const Matrix4 world = m_Scene.GetWorldTransform(entity);
            bool changed = false;
            for (int column = 0; column < 4 && !changed; ++column)
            {
                for (int row = 0; row < 4; ++row)
                {
                    if (std::abs(world[column][row] - record.LastWorldTransform[column][row]) > 1e-5f)
                    {
                        changed = true;
                        break;
                    }
                }
            }

            if (!changed)
                continue;

            Vector3 translation(0.0f);
            Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
            Vector3 scale(1.0f);
            Math::DecomposeTransform(world, translation, rotation, scale);

            bodyInterface.SetPositionAndRotation(record.Body, ToJolt(translation), ToJolt(rotation),
                JPH::EActivation::Activate);
            record.LastWorldTransform = world;
        }
    }

    void PhysicsWorld::WriteBackTransforms()
    {
        JPH::BodyInterface& bodyInterface = m_Impl->GetBodyInterface();

        for (auto& [uuid, record] : m_Impl->Bodies)
        {
            if (record.Type == BodyType::Static)
                continue;

            const Entity entity = m_Scene.FindEntityByUUID(UUID(uuid));
            if (!entity)
                continue;

            const JPH::RMat44 transform = bodyInterface.GetWorldTransform(record.Body);
            const JPH::RVec3 translation = transform.GetTranslation();
            const Vector3 position(static_cast<float>(translation.GetX()), static_cast<float>(translation.GetY()),
                static_cast<float>(translation.GetZ()));
            const Quaternion rotation = FromJolt(transform.GetQuaternion());

            m_Scene.SetWorldTransform(entity, Math::ComposeTransform(position, rotation, Vector3(1.0f)));
            record.LastWorldTransform = m_Scene.GetWorldTransform(entity);

            if (RigidBodyComponent* rigidBody = entity.TryGetComponent<RigidBodyComponent>())
            {
                rigidBody->LinearVelocity = FromJolt(bodyInterface.GetLinearVelocity(record.Body));
                rigidBody->AngularVelocity = FromJolt(bodyInterface.GetAngularVelocity(record.Body));
            }
        }
    }

    bool PhysicsWorld::HasBody(Entity entity) const
    {
        return entity && m_Impl->Bodies.find(entity.GetUUID().Value()) != m_Impl->Bodies.end();
    }

    bool PhysicsWorld::SyncBodyFromEntity(Entity entity)
    {
        if (!entity)
            return false;

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it == m_Impl->Bodies.end())
            return false;

        const Matrix4 world = m_Scene.GetWorldTransform(entity);
        Vector3 translation(0.0f);
        Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
        Vector3 scale(1.0f);
        Math::DecomposeTransform(world, translation, rotation, scale);

        m_Impl->GetBodyInterface().SetPositionAndRotation(it->second.Body, ToJolt(translation), ToJolt(rotation),
            JPH::EActivation::Activate);
        it->second.LastWorldTransform = world;
        return true;
    }

    bool PhysicsWorld::SyncEntityFromBody(Entity entity)
    {
        if (!entity)
            return false;

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it == m_Impl->Bodies.end())
            return false;

        const JPH::RMat44 transform = m_Impl->GetBodyInterface().GetWorldTransform(it->second.Body);
        const JPH::RVec3 translation = transform.GetTranslation();
        const Vector3 position(static_cast<float>(translation.GetX()), static_cast<float>(translation.GetY()),
            static_cast<float>(translation.GetZ()));
        const Quaternion rotation = FromJolt(transform.GetQuaternion());

        m_Scene.SetWorldTransform(entity, Math::ComposeTransform(position, rotation, Vector3(1.0f)));
        it->second.LastWorldTransform = m_Scene.GetWorldTransform(entity);
        return true;
    }

    void PhysicsWorld::SetLinearVelocity(Entity entity, const Vector3& velocity)
    {
        if (!entity)
            return;

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it != m_Impl->Bodies.end())
            m_Impl->GetBodyInterface().SetLinearVelocity(it->second.Body, ToJolt(velocity));

        if (RigidBodyComponent* rigidBody = entity.TryGetComponent<RigidBodyComponent>())
            rigidBody->LinearVelocity = velocity;
    }

    Vector3 PhysicsWorld::GetLinearVelocity(Entity entity) const
    {
        if (!entity)
            return Vector3(0.0f);

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it == m_Impl->Bodies.end())
            return Vector3(0.0f);

        return FromJolt(m_Impl->GetBodyInterface().GetLinearVelocity(it->second.Body));
    }

    void PhysicsWorld::ApplyImpulse(Entity entity, const Vector3& impulse)
    {
        if (!entity)
            return;

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it != m_Impl->Bodies.end())
            m_Impl->GetBodyInterface().AddImpulse(it->second.Body, ToJolt(impulse));
    }

    void PhysicsWorld::ApplyForce(Entity entity, const Vector3& force)
    {
        if (!entity)
            return;

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it != m_Impl->Bodies.end())
            m_Impl->GetBodyInterface().AddForce(it->second.Body, ToJolt(force));
    }

    void PhysicsWorld::WakeUp(Entity entity)
    {
        if (!entity)
            return;

        const auto it = m_Impl->Bodies.find(entity.GetUUID().Value());
        if (it != m_Impl->Bodies.end())
            m_Impl->GetBodyInterface().ActivateBody(it->second.Body);
    }

    bool PhysicsWorld::Raycast(const Vector3& origin, const Vector3& direction, float maxDistance, RaycastHit& outHit) const
    {
        outHit = RaycastHit{};

        if (!m_Initialized || maxDistance <= 0.0f)
            return false;

        const Vector3 normalized = Math::SafeNormalize(direction);
        if (glm::length2(normalized) < 0.5f)
            return false;

        const JPH::RRayCast ray{ToJolt(origin), ToJolt(normalized * maxDistance)};
        JPH::RayCastResult result;
        const SensorBodyFilter bodyFilter;
        if (!m_Impl->System.GetNarrowPhaseQuery().CastRay(ray, result, {}, {}, bodyFilter))
            return false;

        const JPH::BodyLockRead lock(m_Impl->System.GetBodyLockInterface(), result.mBodyID);
        if (!lock.Succeeded())
            return false;

        const JPH::Body& body = lock.GetBody();
        const JPH::Vec3 normal = body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, ray.GetPointOnRay(result.mFraction));

        outHit.Distance = result.mFraction * maxDistance;
        outHit.Position = FromJolt(ray.GetPointOnRay(result.mFraction));
        outHit.Normal = FromJolt(normal);
        outHit.HitEntity = m_Scene.FindEntityByUUID(UUID(body.GetUserData()));
        return true;
    }

    uint32_t PhysicsWorld::GetBodyCount() const
    {
        return static_cast<uint32_t>(m_Impl->Bodies.size());
    }

    uint32_t PhysicsWorld::GetStepCount() const
    {
        return m_StepCount;
    }
}
