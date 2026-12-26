#include "VelaPch.h"

#include "Vela/Scene/SceneSerializer.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/JsonMath.h"

namespace Vela
{
    namespace
    {
        using ComponentSerializeFn = void (*)(const Scene&, Entity, json&);
        using ComponentDeserializeFn = void (*)(Scene&, Entity, const json&);
        using ComponentHasFn = bool (*)(const Scene&, Entity);

        struct ComponentCodec
        {
            const char* Name;
            ComponentHasFn Has;
            ComponentSerializeFn Serialize;
            ComponentDeserializeFn Deserialize;
        };

        template<typename T>
        bool HasComponentOfType(const Scene& scene, Entity entity)
        {
            return scene.HasComponent<T>(entity);
        }

        // --- Transform -------------------------------------------------------
        void SerializeTransform(const Scene& scene, Entity entity, json& out)
        {
            out = ToJson(scene.GetComponent<TransformComponent>(entity).Local);
        }

        void DeserializeTransform(Scene& scene, Entity entity, const json& in)
        {
            scene.GetComponent<TransformComponent>(entity).Local = TransformFromJson(in);
        }

        // --- MeshRenderer ----------------------------------------------------
        void SerializeMeshRenderer(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<MeshRendererComponent>(entity);
            out = json{{"MeshPath", component.MeshPath},
                       {"MaterialPath", component.MaterialPath},
                       {"PrimitiveIndex", component.PrimitiveIndex},
                       {"Visible", component.Visible},
                       {"CastShadows", component.CastShadows},
                       {"ReceiveShadows", component.ReceiveShadows}};
        }

        void DeserializeMeshRenderer(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<MeshRendererComponent>(entity);
            component.MeshPath = in.value("MeshPath", std::string());
            component.MaterialPath = in.value("MaterialPath", std::string());
            component.PrimitiveIndex = in.value("PrimitiveIndex", 0u);
            component.Visible = in.value("Visible", true);
            component.CastShadows = in.value("CastShadows", true);
            component.ReceiveShadows = in.value("ReceiveShadows", true);
        }

        // --- Camera ----------------------------------------------------------
        void SerializeCamera(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<CameraComponent>(entity);
            out = json{{"Primary", component.Primary},
                       {"Orthographic", component.Orthographic},
                       {"FieldOfView", component.FieldOfView},
                       {"OrthographicSize", component.OrthographicSize},
                       {"NearClip", component.NearClip},
                       {"FarClip", component.FarClip}};
        }

        void DeserializeCamera(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<CameraComponent>(entity);
            component.Primary = in.value("Primary", true);
            component.Orthographic = in.value("Orthographic", false);
            component.FieldOfView = in.value("FieldOfView", 60.0f);
            component.OrthographicSize = in.value("OrthographicSize", 10.0f);
            component.NearClip = in.value("NearClip", 0.1f);
            component.FarClip = in.value("FarClip", 1000.0f);
        }

        // --- Directional light ----------------------------------------------
        void SerializeDirectionalLight(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<DirectionalLightComponent>(entity);
            out = json{{"Color", ToJson(component.Color)},
                       {"Intensity", component.Intensity},
                       {"CastShadows", component.CastShadows},
                       {"ShadowBias", component.ShadowBias}};
        }

        void DeserializeDirectionalLight(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<DirectionalLightComponent>(entity);
            if (in.contains("Color"))
                component.Color = Vector3FromJson(in["Color"], Vector3(1.0f));
            component.Intensity = in.value("Intensity", 3.0f);
            component.CastShadows = in.value("CastShadows", true);
            component.ShadowBias = in.value("ShadowBias", 0.0005f);
        }

        // --- Point light -----------------------------------------------------
        void SerializePointLight(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<PointLightComponent>(entity);
            out = json{{"Color", ToJson(component.Color)},
                       {"Intensity", component.Intensity},
                       {"Radius", component.Radius}};
        }

        void DeserializePointLight(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<PointLightComponent>(entity);
            if (in.contains("Color"))
                component.Color = Vector3FromJson(in["Color"], Vector3(1.0f));
            component.Intensity = in.value("Intensity", 10.0f);
            component.Radius = in.value("Radius", 10.0f);
        }

        // --- Rigid body ------------------------------------------------------
        void SerializeRigidBody(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<RigidBodyComponent>(entity);
            out = json{{"Type", static_cast<int>(component.Type)},
                       {"Mass", component.Mass},
                       {"Restitution", component.Restitution},
                       {"Friction", component.Friction},
                       {"LinearDamping", component.LinearDamping},
                       {"AngularDamping", component.AngularDamping},
                       {"UseGravity", component.UseGravity},
                       {"FreezeRotation", component.FreezeRotation},
                       {"LinearVelocity", ToJson(component.LinearVelocity)},
                       {"AngularVelocity", ToJson(component.AngularVelocity)}};
        }

        void DeserializeRigidBody(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<RigidBodyComponent>(entity);
            component.Type = static_cast<BodyType>(std::clamp(in.value("Type", 1), 0, 2));
            component.Mass = in.value("Mass", 1.0f);
            component.Restitution = in.value("Restitution", 0.3f);
            component.Friction = in.value("Friction", 0.5f);
            component.LinearDamping = in.value("LinearDamping", 0.05f);
            component.AngularDamping = in.value("AngularDamping", 0.1f);
            component.UseGravity = in.value("UseGravity", true);
            component.FreezeRotation = in.value("FreezeRotation", false);
            if (in.contains("LinearVelocity"))
                component.LinearVelocity = Vector3FromJson(in["LinearVelocity"]);
            if (in.contains("AngularVelocity"))
                component.AngularVelocity = Vector3FromJson(in["AngularVelocity"]);
        }

        // --- Colliders -------------------------------------------------------
        void SerializeBoxCollider(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<BoxColliderComponent>(entity);
            out = json{{"HalfExtents", ToJson(component.HalfExtents)},
                       {"Offset", ToJson(component.Offset)},
                       {"IsTrigger", component.IsTrigger}};
        }

        void DeserializeBoxCollider(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<BoxColliderComponent>(entity);
            if (in.contains("HalfExtents"))
                component.HalfExtents = Vector3FromJson(in["HalfExtents"], Vector3(0.5f));
            if (in.contains("Offset"))
                component.Offset = Vector3FromJson(in["Offset"]);
            component.IsTrigger = in.value("IsTrigger", false);
        }

        void SerializeSphereCollider(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<SphereColliderComponent>(entity);
            out = json{{"Radius", component.Radius},
                       {"Offset", ToJson(component.Offset)},
                       {"IsTrigger", component.IsTrigger}};
        }

        void DeserializeSphereCollider(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<SphereColliderComponent>(entity);
            component.Radius = in.value("Radius", 0.5f);
            if (in.contains("Offset"))
                component.Offset = Vector3FromJson(in["Offset"]);
            component.IsTrigger = in.value("IsTrigger", false);
        }

        // --- Script ----------------------------------------------------------
        void SerializeScript(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<ScriptComponent>(entity);
            out = json{{"ScriptPath", component.ScriptPath}, {"Enabled", component.Enabled}};
        }

        void DeserializeScript(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<ScriptComponent>(entity);
            component.ScriptPath = in.value("ScriptPath", std::string());
            component.Enabled = in.value("Enabled", true);
        }

        // --- Audio -----------------------------------------------------------
        void SerializeAudioSource(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<AudioSourceComponent>(entity);
            out = json{{"ClipPath", component.ClipPath},
                       {"Volume", component.Volume},
                       {"Pitch", component.Pitch},
                       {"Loop", component.Loop},
                       {"PlayOnStart", component.PlayOnStart},
                       {"SpatialBlend", component.SpatialBlend},
                       {"MinDistance", component.MinDistance},
                       {"MaxDistance", component.MaxDistance}};
        }

        void DeserializeAudioSource(Scene& scene, Entity entity, const json& in)
        {
            auto& component = scene.GetComponent<AudioSourceComponent>(entity);
            component.ClipPath = in.value("ClipPath", std::string());
            component.Volume = in.value("Volume", 1.0f);
            component.Pitch = in.value("Pitch", 1.0f);
            component.Loop = in.value("Loop", false);
            component.PlayOnStart = in.value("PlayOnStart", true);
            component.SpatialBlend = in.value("SpatialBlend", 1.0f);
            component.MinDistance = in.value("MinDistance", 1.0f);
            component.MaxDistance = in.value("MaxDistance", 50.0f);
        }

        void SerializeAudioListener(const Scene& scene, Entity entity, json& out)
        {
            const auto& component = scene.GetComponent<AudioListenerComponent>(entity);
            out = json{{"Primary", component.Primary}};
        }

        void DeserializeAudioListener(Scene& scene, Entity entity, const json& in)
        {
            scene.GetComponent<AudioListenerComponent>(entity).Primary = in.value("Primary", true);
        }

        const ComponentCodec& GetTransformCodec()
        {
            static const ComponentCodec codec{"Transform", HasComponentOfType<TransformComponent>,
                SerializeTransform, DeserializeTransform};
            return codec;
        }

        const std::vector<ComponentCodec>& GetComponentCodecs()
        {
            static const std::vector<ComponentCodec> codecs = {
                GetTransformCodec(),
                {"MeshRenderer", HasComponentOfType<MeshRendererComponent>, SerializeMeshRenderer,
                    DeserializeMeshRenderer},
                {"Camera", HasComponentOfType<CameraComponent>, SerializeCamera, DeserializeCamera},
                {"DirectionalLight", HasComponentOfType<DirectionalLightComponent>, SerializeDirectionalLight,
                    DeserializeDirectionalLight},
                {"PointLight", HasComponentOfType<PointLightComponent>, SerializePointLight, DeserializePointLight},
                {"RigidBody", HasComponentOfType<RigidBodyComponent>, SerializeRigidBody, DeserializeRigidBody},
                {"BoxCollider", HasComponentOfType<BoxColliderComponent>, SerializeBoxCollider,
                    DeserializeBoxCollider},
                {"SphereCollider", HasComponentOfType<SphereColliderComponent>, SerializeSphereCollider,
                    DeserializeSphereCollider},
                {"Script", HasComponentOfType<ScriptComponent>, SerializeScript, DeserializeScript},
                {"AudioSource", HasComponentOfType<AudioSourceComponent>, SerializeAudioSource,
                    DeserializeAudioSource},
                {"AudioListener", HasComponentOfType<AudioListenerComponent>, SerializeAudioListener,
                    DeserializeAudioListener},
            };
            return codecs;
        }

        json SerializeEnvironment(const SceneEnvironment& environment)
        {
            return json{
                {"HDRIPath", environment.HDRIPath},
                {"SkyIntensity", environment.SkyIntensity},
                {"Exposure", environment.Exposure},
                {"ToneMapping", static_cast<int>(environment.ToneMapping)},
                {"EnableShadows", environment.EnableShadows},
                {"ShadowCascades", environment.ShadowCascades},
                {"ShadowResolution", environment.ShadowResolution},
                {"ShadowDistance", environment.ShadowDistance},
                {"ShadowBias", environment.ShadowBias},
                {"EnableSSAO", environment.EnableSSAO},
                {"SSAORadius", environment.SSAORadius},
                {"SSAOIntensity", environment.SSAOIntensity},
                {"SSAOBias", environment.SSAOBias},
                {"EnableBloom", environment.EnableBloom},
                {"BloomThreshold", environment.BloomThreshold},
                {"BloomIntensity", environment.BloomIntensity},
                {"EnableFog", environment.EnableFog},
                {"FogColor", ToJson(environment.FogColor)},
                {"FogDensity", environment.FogDensity},
            };
        }

        void DeserializeEnvironment(const json& in, SceneEnvironment& environment)
        {
            if (!in.is_object())
                return;

            environment.HDRIPath = in.value("HDRIPath", environment.HDRIPath);
            environment.SkyIntensity = in.value("SkyIntensity", environment.SkyIntensity);
            environment.Exposure = in.value("Exposure", environment.Exposure);
            environment.ToneMapping = static_cast<ToneMappingMode>(std::clamp(in.value("ToneMapping", 0), 0, 2));
            environment.EnableShadows = in.value("EnableShadows", environment.EnableShadows);
            environment.ShadowCascades = in.value("ShadowCascades", environment.ShadowCascades);
            environment.ShadowResolution = in.value("ShadowResolution", environment.ShadowResolution);
            environment.ShadowDistance = in.value("ShadowDistance", environment.ShadowDistance);
            environment.ShadowBias = in.value("ShadowBias", environment.ShadowBias);
            environment.EnableSSAO = in.value("EnableSSAO", environment.EnableSSAO);
            environment.SSAORadius = in.value("SSAORadius", environment.SSAORadius);
            environment.SSAOIntensity = in.value("SSAOIntensity", environment.SSAOIntensity);
            environment.SSAOBias = in.value("SSAOBias", environment.SSAOBias);
            environment.EnableBloom = in.value("EnableBloom", environment.EnableBloom);
            environment.BloomThreshold = in.value("BloomThreshold", environment.BloomThreshold);
            environment.BloomIntensity = in.value("BloomIntensity", environment.BloomIntensity);
            environment.EnableFog = in.value("EnableFog", environment.EnableFog);
            if (in.contains("FogColor"))
                environment.FogColor = Vector3FromJson(in["FogColor"], environment.FogColor);
            environment.FogDensity = in.value("FogDensity", environment.FogDensity);
        }

        json SerializeEntity(const Scene& scene, Entity entity)
        {
            json components = json::object();
            for (const ComponentCodec& codec : GetComponentCodecs())
            {
                if (!codec.Has(scene, entity))
                    continue;
                json componentJson;
                codec.Serialize(scene, entity, componentJson);
                components[codec.Name] = std::move(componentJson);
            }

            json result{{"UUID", entity.GetUUID().ToString()},
                        {"Name", entity.GetName()},
                        {"Parent", ""},
                        {"Components", std::move(components)}};

            if (Entity parent = entity.GetParent())
                result["Parent"] = parent.GetUUID().ToString();

            return result;
        }

        json SerializeEntities(const Scene& scene, const std::vector<UUID>& roots, bool includeEnvironment)
        {
            json result;
            result["VelaScene"] = SceneSerializer::FormatVersion;
            result["Name"] = scene.GetName();

            if (includeEnvironment)
                result["Environment"] = SerializeEnvironment(scene.GetEnvironment());

            json entities = json::array();
            std::function<void(Entity)> appendEntity = [&](Entity entity)
            {
                entities.push_back(SerializeEntity(scene, entity));
                for (const UUID& childUUID : entity.GetChildren())
                {
                    if (Entity child = scene.FindEntityByUUID(childUUID))
                        appendEntity(child);
                }
            };

            for (const UUID& rootUUID : roots)
            {
                if (Entity root = scene.FindEntityByUUID(rootUUID))
                    appendEntity(root);
            }

            result["Entities"] = std::move(entities);
            return result;
        }

        void AddMissingComponents(Scene& scene, Entity entity, const json& components)
        {
            if (components.contains("MeshRenderer") && !scene.HasComponent<MeshRendererComponent>(entity))
                scene.AddComponent<MeshRendererComponent>(entity);
            if (components.contains("Camera") && !scene.HasComponent<CameraComponent>(entity))
                scene.AddComponent<CameraComponent>(entity);
            if (components.contains("DirectionalLight") && !scene.HasComponent<DirectionalLightComponent>(entity))
                scene.AddComponent<DirectionalLightComponent>(entity);
            if (components.contains("PointLight") && !scene.HasComponent<PointLightComponent>(entity))
                scene.AddComponent<PointLightComponent>(entity);
            if (components.contains("RigidBody") && !scene.HasComponent<RigidBodyComponent>(entity))
                scene.AddComponent<RigidBodyComponent>(entity);
            if (components.contains("BoxCollider") && !scene.HasComponent<BoxColliderComponent>(entity))
                scene.AddComponent<BoxColliderComponent>(entity);
            if (components.contains("SphereCollider") && !scene.HasComponent<SphereColliderComponent>(entity))
                scene.AddComponent<SphereColliderComponent>(entity);
            if (components.contains("Script") && !scene.HasComponent<ScriptComponent>(entity))
                scene.AddComponent<ScriptComponent>(entity);
            if (components.contains("AudioSource") && !scene.HasComponent<AudioSourceComponent>(entity))
                scene.AddComponent<AudioSourceComponent>(entity);
            if (components.contains("AudioListener") && !scene.HasComponent<AudioListenerComponent>(entity))
                scene.AddComponent<AudioListenerComponent>(entity);
        }

        // Creates entities and components from serialized data. When remapUUIDs
        // is true every entity receives a fresh UUID so prefab instances are
        // fully independent of each other.
        bool DeserializeEntities(Scene& scene, const json& entities, bool remapUUIDs, std::vector<UUID>* outRoots)
        {
            if (!entities.is_array())
                return false;

            struct PendingParent
            {
                Entity Child;
                UUID OldParent;
            };

            std::unordered_map<uint64_t, UUID> uuidMap;
            std::vector<PendingParent> pendingParents;
            std::vector<UUID> roots;

            for (const json& entityJson : entities)
            {
                if (!entityJson.is_object())
                    continue;

                const UUID oldUUID = UUID::FromString(entityJson.value("UUID", std::string()));
                UUID newUUID = remapUUIDs ? UUID::Generate() : oldUUID;
                if (!newUUID.IsValid())
                    newUUID = UUID::Generate();
                if (oldUUID.IsValid())
                    uuidMap[oldUUID.Value()] = newUUID;

                Entity entity = scene.CreateEntityWithUUID(newUUID, entityJson.value("Name", std::string("Entity")));

                if (entityJson.contains("Components") && entityJson["Components"].is_object())
                {
                    const json& components = entityJson["Components"];
                    AddMissingComponents(scene, entity, components);

                    for (const ComponentCodec& codec : GetComponentCodecs())
                    {
                        if (components.contains(codec.Name))
                            codec.Deserialize(scene, entity, components[codec.Name]);
                    }
                }

                const UUID oldParent = UUID::FromString(entityJson.value("Parent", std::string()));
                if (oldParent.IsValid())
                    pendingParents.push_back({entity, oldParent});
                else
                    roots.push_back(newUUID);
            }

            for (const PendingParent& pending : pendingParents)
            {
                const auto it = uuidMap.find(pending.OldParent.Value());
                if (it == uuidMap.end())
                    continue;
                if (Entity parent = scene.FindEntityByUUID(it->second))
                    scene.SetParent(pending.Child, parent);
            }

            scene.RebuildHierarchy();

            if (outRoots)
                *outRoots = std::move(roots);

            return true;
        }
    }

    SceneSerializer::SceneSerializer(Scene& scene)
        : m_Scene(scene)
    {
    }

    std::string SceneSerializer::SerializeToString() const
    {
        std::vector<UUID> roots = m_Scene.GetRootEntities();
        return SerializeEntities(m_Scene, roots, true).dump(2);
    }

    bool SceneSerializer::Serialize(const std::filesystem::path& filepath) const
    {
        if (!FileSystem::WriteTextFile(filepath, SerializeToString()))
        {
            VELA_CORE_ERROR("Failed to write scene file '%s'", filepath.string().c_str());
            return false;
        }
        return true;
    }

    bool SceneSerializer::DeserializeFromString(std::string_view jsonText)
    {
        json document;
        try
        {
            document = json::parse(jsonText);
        }
        catch (const json::exception& exception)
        {
            VELA_CORE_ERROR("Failed to parse scene JSON: %s", exception.what());
            return false;
        }

        if (!document.is_object() || !document.contains("Entities"))
        {
            VELA_CORE_ERROR("Scene file is missing the Entities array");
            return false;
        }

        const uint32_t version = document.value("VelaScene", 0u);
        if (version != FormatVersion)
        {
            VELA_CORE_ERROR("Unsupported scene format version %u (expected %u)", version, FormatVersion);
            return false;
        }

        m_Scene.Clear();
        m_Scene.SetName(document.value("Name", std::string("Untitled")));
        if (document.contains("Environment"))
            DeserializeEnvironment(document["Environment"], m_Scene.GetEnvironment());

        std::vector<UUID> roots;
        if (!DeserializeEntities(m_Scene, document["Entities"], false, &roots))
            return false;

        VELA_CORE_INFO("Loaded scene '%s' with %zu entities", m_Scene.GetName().c_str(), m_Scene.GetEntityCount());
        return true;
    }

    bool SceneSerializer::Deserialize(const std::filesystem::path& filepath)
    {
        const std::optional<std::string> contents = FileSystem::ReadTextFile(filepath);
        if (!contents)
        {
            VELA_CORE_ERROR("Failed to read scene file '%s'", filepath.string().c_str());
            return false;
        }

        return DeserializeFromString(*contents);
    }

    namespace Prefab
    {
        bool Save(Entity root, const std::filesystem::path& filepath)
        {
            if (!root)
            {
                VELA_CORE_ERROR("Cannot save a prefab from an invalid entity");
                return false;
            }

            Scene* scene = root.GetScene();
            std::vector<UUID> roots{root.GetUUID()};
            const json document = SerializeEntities(*scene, roots, false);

            if (!FileSystem::WriteTextFile(filepath, document.dump(2)))
            {
                VELA_CORE_ERROR("Failed to write prefab '%s'", filepath.string().c_str());
                return false;
            }
            return true;
        }

        bool Save(const Scene& scene, UUID rootUUID, const std::filesystem::path& filepath)
        {
            if (Entity root = scene.FindEntityByUUID(rootUUID))
                return Save(root, filepath);
            return false;
        }

        Entity Instantiate(Scene& targetScene, const std::filesystem::path& filepath, const Vector3& position)
        {
            const std::optional<std::string> contents = FileSystem::ReadTextFile(filepath);
            if (!contents)
            {
                VELA_CORE_ERROR("Failed to read prefab '%s'", filepath.string().c_str());
                return Entity::Null;
            }

            json document;
            try
            {
                document = json::parse(*contents);
            }
            catch (const json::exception& exception)
            {
                VELA_CORE_ERROR("Failed to parse prefab JSON: %s", exception.what());
                return Entity::Null;
            }

            if (!document.contains("Entities") || !document["Entities"].is_array())
            {
                VELA_CORE_ERROR("Prefab '%s' has no entities", filepath.string().c_str());
                return Entity::Null;
            }

            std::vector<UUID> roots;
            if (!DeserializeEntities(targetScene, document["Entities"], true, &roots) || roots.empty())
            {
                VELA_CORE_ERROR("Failed to instantiate prefab '%s'", filepath.string().c_str());
                return Entity::Null;
            }

            Entity root = targetScene.FindEntityByUUID(roots.front());
            if (root)
            {
                root.GetComponent<TransformComponent>().Local.Translation += position;
                targetScene.BumpChangeVersion();
            }

            VELA_CORE_INFO("Instantiated prefab '%s'", filepath.string().c_str());
            return root;
        }
    }
}
