#pragma once

#include "Vela/Core/Json.h"
#include "Vela/Core/UUID.h"
#include "Vela/Math/Math.h"

namespace Vela
{
    // Component definitions live in this header so the editor, the runtime and
    // the script bindings all see exactly the same data layout.

    struct TransformComponent
    {
        Transform Local;
    };

    // Parent/child links are stored as UUIDs so saved scenes stay valid when the
    // scene-local entity order changes.
    struct RelationshipComponent
    {
        UUID Parent;
        std::vector<UUID> Children;
    };

    struct MeshRendererComponent
    {
        std::string MeshPath;
        std::string MaterialPath; // optional override of the mesh material
        uint32_t PrimitiveIndex = 0;
        bool Visible = true;
        bool CastShadows = true;
        bool ReceiveShadows = true;
    };

    struct CameraComponent
    {
        bool Primary = true;
        bool Orthographic = false;
        float FieldOfView = 60.0f;
        float OrthographicSize = 10.0f;
        float NearClip = 0.1f;
        float FarClip = 1000.0f;
    };

    struct DirectionalLightComponent
    {
        Vector3 Color{1.0f, 1.0f, 1.0f};
        float Intensity = 3.0f;
        bool CastShadows = true;
        float ShadowBias = 0.0005f;
    };

    struct PointLightComponent
    {
        Vector3 Color{1.0f, 1.0f, 1.0f};
        float Intensity = 10.0f;
        float Radius = 10.0f;
    };

    enum class BodyType
    {
        Static = 0,
        Dynamic,
        Kinematic
    };

    struct RigidBodyComponent
    {
        BodyType Type = BodyType::Dynamic;
        float Mass = 1.0f;
        float Restitution = 0.3f;
        float Friction = 0.5f;
        float LinearDamping = 0.05f;
        float AngularDamping = 0.1f;
        bool UseGravity = true;
        bool FreezeRotation = false;
        Vector3 LinearVelocity{0.0f};
        Vector3 AngularVelocity{0.0f};
    };

    struct BoxColliderComponent
    {
        Vector3 HalfExtents{0.5f};
        Vector3 Offset{0.0f};
        bool IsTrigger = false;
    };

    struct SphereColliderComponent
    {
        float Radius = 0.5f;
        Vector3 Offset{0.0f};
        bool IsTrigger = false;
    };

    struct ScriptComponent
    {
        std::string ScriptPath;
        bool Enabled = true;
    };

    struct AudioSourceComponent
    {
        std::string ClipPath;
        float Volume = 1.0f;
        float Pitch = 1.0f;
        bool Loop = false;
        bool PlayOnStart = true;
        float SpatialBlend = 1.0f;
        float MinDistance = 1.0f;
        float MaxDistance = 50.0f;
    };

    struct AudioListenerComponent
    {
        bool Primary = true;
    };

    enum class ToneMappingMode
    {
        ACES = 0,
        Reinhard,
        None
    };

    // Scene-wide rendering settings.
    struct SceneEnvironment
    {
        std::string HDRIPath = "HDRI/Sky.hdr";
        float SkyIntensity = 1.0f;
        float Exposure = 1.0f;
        ToneMappingMode ToneMapping = ToneMappingMode::ACES;

        bool EnableShadows = true;
        uint32_t ShadowCascades = 3;
        uint32_t ShadowResolution = 2048;
        float ShadowDistance = 60.0f;
        float ShadowBias = 0.0005f;

        bool EnableSSAO = true;
        float SSAORadius = 0.5f;
        float SSAOIntensity = 1.0f;
        float SSAOBias = 0.02f;

        bool EnableBloom = true;
        float BloomThreshold = 1.0f;
        float BloomIntensity = 0.4f;

        bool EnableFog = false;
        Vector3 FogColor{0.5f, 0.6f, 0.7f};
        float FogDensity = 0.01f;
    };
}

namespace Vela
{
    template<typename T>
    struct ComponentName
    {
        static constexpr const char* Value = "Unknown";
    };

    template<> struct ComponentName<TransformComponent> { static constexpr const char* Value = "Transform"; };
    template<> struct ComponentName<RelationshipComponent> { static constexpr const char* Value = "Relationship"; };
    template<> struct ComponentName<MeshRendererComponent> { static constexpr const char* Value = "MeshRenderer"; };
    template<> struct ComponentName<CameraComponent> { static constexpr const char* Value = "Camera"; };
    template<> struct ComponentName<DirectionalLightComponent> { static constexpr const char* Value = "DirectionalLight"; };
    template<> struct ComponentName<PointLightComponent> { static constexpr const char* Value = "PointLight"; };
    template<> struct ComponentName<RigidBodyComponent> { static constexpr const char* Value = "RigidBody"; };
    template<> struct ComponentName<BoxColliderComponent> { static constexpr const char* Value = "BoxCollider"; };
    template<> struct ComponentName<SphereColliderComponent> { static constexpr const char* Value = "SphereCollider"; };
    template<> struct ComponentName<ScriptComponent> { static constexpr const char* Value = "Script"; };
    template<> struct ComponentName<AudioSourceComponent> { static constexpr const char* Value = "AudioSource"; };
    template<> struct ComponentName<AudioListenerComponent> { static constexpr const char* Value = "AudioListener"; };
}
