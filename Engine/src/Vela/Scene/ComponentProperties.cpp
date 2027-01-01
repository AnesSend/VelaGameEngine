#include "VelaPch.h"

#include "Vela/Scene/ComponentProperties.h"

#include <charconv>
#include <sstream>

namespace Vela
{
    namespace
    {
        std::string NormalizeKey(std::string_view key)
        {
            std::string normalized;
            normalized.reserve(key.size());
            for (const char character : key)
            {
                if (character == '_' || character == ' ' || character == '-')
                    continue;
                normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
            }
            return normalized;
        }

        std::string ToLower(std::string_view text)
        {
            std::string lowered(text);
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return lowered;
        }

        std::string Trim(std::string_view text)
        {
            const size_t first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos)
                return {};
            const size_t last = text.find_last_not_of(" \t\r\n");
            return std::string(text.substr(first, last - first + 1));
        }

        bool ParseFloat(std::string_view text, float& outValue)
        {
            const std::string trimmed = Trim(text);
            if (trimmed.empty())
                return false;

            char* end = nullptr;
            const float value = std::strtof(trimmed.c_str(), &end);
            if (end == trimmed.c_str() || *end != '\0')
                return false;

            outValue = value;
            return true;
        }

        bool ParseBool(std::string_view text, bool& outValue)
        {
            const std::string lowered = ToLower(Trim(text));
            if (lowered == "true" || lowered == "1" || lowered == "yes" || lowered == "on")
            {
                outValue = true;
                return true;
            }
            if (lowered == "false" || lowered == "0" || lowered == "no" || lowered == "off")
            {
                outValue = false;
                return true;
            }
            return false;
        }

        bool ParseUInt(std::string_view text, uint32_t& outValue)
        {
            const std::string trimmed = Trim(text);
            if (trimmed.empty())
                return false;

            const char* begin = trimmed.data();
            const char* end = trimmed.data() + trimmed.size();
            const auto result = std::from_chars(begin, end, outValue);
            return result.ec == std::errc() && result.ptr == end;
        }

        bool ParseVector3(std::string_view text, Vector3& outValue)
        {
            float values[3] = {0.0f, 0.0f, 0.0f};
            std::string_view remaining = text;

            for (int index = 0; index < 3; ++index)
            {
                const size_t separator = remaining.find_first_of(",x ");
                const std::string_view part =
                    separator == std::string_view::npos ? remaining : remaining.substr(0, separator);
                if (!ParseFloat(part, values[index]))
                    return false;

                if (separator == std::string_view::npos)
                {
                    if (index != 2)
                        return false;
                    remaining = {};
                }
                else
                {
                    remaining = remaining.substr(separator + 1);
                }
            }

            outValue = Vector3(values[0], values[1], values[2]);
            return true;
        }

        std::string FormatFloat(float value)
        {
            std::ostringstream stream;
            stream << value;
            return stream.str();
        }

        std::string FormatVector(const Vector3& value)
        {
            return FormatFloat(value.x) + "," + FormatFloat(value.y) + "," + FormatFloat(value.z);
        }

        const char* BodyTypeName(BodyType type)
        {
            switch (type)
            {
                case BodyType::Static: return "Static";
                case BodyType::Kinematic: return "Kinematic";
                case BodyType::Dynamic:
                default: return "Dynamic";
            }
        }

    }

    std::string PropertyValue::ToDisplayString() const
    {
        switch (m_Kind)
        {
            case Kind::Bool: return m_Bool ? "true" : "false";
            case Kind::Number: return FormatFloat(static_cast<float>(m_Number));
            case Kind::Vector: return FormatVector(m_Vector);
            case Kind::Text: return m_Text;
            case Kind::None:
            default: return {};
        }
    }

    namespace Properties
    {
        const std::vector<std::string>& GetComponentTypeNames()
        {
            static const std::vector<std::string> names{
                "transform", "relationship", "meshrenderer", "camera", "directionallight", "pointlight",
                "rigidbody", "boxcollider", "spherecollider", "script", "audiosource", "audiolistener"};
            return names;
        }

        bool IsComponentType(std::string_view type)
        {
            const std::string normalized = NormalizeKey(type);
            const auto& names = GetComponentTypeNames();
            return std::find(names.begin(), names.end(), normalized) != names.end();
        }

        std::string GetDisplayName(std::string_view type)
        {
            const std::string normalized = NormalizeKey(type);
            if (normalized == "transform") return "Transform";
            if (normalized == "relationship") return "Relationship";
            if (normalized == "meshrenderer") return "MeshRenderer";
            if (normalized == "camera") return "Camera";
            if (normalized == "directionallight") return "DirectionalLight";
            if (normalized == "pointlight") return "PointLight";
            if (normalized == "rigidbody") return "RigidBody";
            if (normalized == "boxcollider") return "BoxCollider";
            if (normalized == "spherecollider") return "SphereCollider";
            if (normalized == "script") return "Script";
            if (normalized == "audiosource") return "AudioSource";
            if (normalized == "audiolistener") return "AudioListener";
            return {};
        }

        bool HasComponent(const Scene& scene, Entity entity, std::string_view type)
        {
            const std::string normalized = NormalizeKey(type);
            if (normalized == "transform") return scene.HasComponent<TransformComponent>(entity);
            if (normalized == "relationship") return scene.HasComponent<RelationshipComponent>(entity);
            if (normalized == "meshrenderer") return scene.HasComponent<MeshRendererComponent>(entity);
            if (normalized == "camera") return scene.HasComponent<CameraComponent>(entity);
            if (normalized == "directionallight") return scene.HasComponent<DirectionalLightComponent>(entity);
            if (normalized == "pointlight") return scene.HasComponent<PointLightComponent>(entity);
            if (normalized == "rigidbody") return scene.HasComponent<RigidBodyComponent>(entity);
            if (normalized == "boxcollider") return scene.HasComponent<BoxColliderComponent>(entity);
            if (normalized == "spherecollider") return scene.HasComponent<SphereColliderComponent>(entity);
            if (normalized == "script") return scene.HasComponent<ScriptComponent>(entity);
            if (normalized == "audiosource") return scene.HasComponent<AudioSourceComponent>(entity);
            if (normalized == "audiolistener") return scene.HasComponent<AudioListenerComponent>(entity);
            return false;
        }

        bool AddComponent(Scene& scene, Entity entity, std::string_view type, std::string& outError)
        {
            const std::string normalized = NormalizeKey(type);
            if (!IsComponentType(normalized))
            {
                outError = "unknown component type '" + std::string(type) + "'";
                return false;
            }

            // Adding a component that is already present is a no-op: authoring
            // scripts stay re-runnable.
            if (HasComponent(scene, entity, normalized))
                return true;

            if (normalized == "transform") scene.AddComponent<TransformComponent>(entity);
            else if (normalized == "meshrenderer") scene.AddComponent<MeshRendererComponent>(entity);
            else if (normalized == "camera") scene.AddComponent<CameraComponent>(entity);
            else if (normalized == "directionallight") scene.AddComponent<DirectionalLightComponent>(entity);
            else if (normalized == "pointlight") scene.AddComponent<PointLightComponent>(entity);
            else if (normalized == "rigidbody") scene.AddComponent<RigidBodyComponent>(entity);
            else if (normalized == "boxcollider") scene.AddComponent<BoxColliderComponent>(entity);
            else if (normalized == "spherecollider") scene.AddComponent<SphereColliderComponent>(entity);
            else if (normalized == "script") scene.AddComponent<ScriptComponent>(entity);
            else if (normalized == "audiosource") scene.AddComponent<AudioSourceComponent>(entity);
            else if (normalized == "audiolistener") scene.AddComponent<AudioListenerComponent>(entity);
            else
            {
                outError = "'" + std::string(type) + "' cannot be added directly";
                return false;
            }

            return true;
        }

        bool RemoveComponent(Scene& scene, Entity entity, std::string_view type, std::string& outError)
        {
            const std::string normalized = NormalizeKey(type);
            if (normalized == "transform" || normalized == "relationship")
            {
                outError = "the " + GetDisplayName(normalized) + " component cannot be removed";
                return false;
            }

            if (!HasComponent(scene, entity, normalized))
            {
                outError = "entity '" + entity.GetName() + "' has no " + GetDisplayName(normalized) + " component";
                return false;
            }

            if (normalized == "relationship") scene.RemoveComponent<RelationshipComponent>(entity);
            else if (normalized == "meshrenderer") scene.RemoveComponent<MeshRendererComponent>(entity);
            else if (normalized == "camera") scene.RemoveComponent<CameraComponent>(entity);
            else if (normalized == "directionallight") scene.RemoveComponent<DirectionalLightComponent>(entity);
            else if (normalized == "pointlight") scene.RemoveComponent<PointLightComponent>(entity);
            else if (normalized == "rigidbody") scene.RemoveComponent<RigidBodyComponent>(entity);
            else if (normalized == "boxcollider") scene.RemoveComponent<BoxColliderComponent>(entity);
            else if (normalized == "spherecollider") scene.RemoveComponent<SphereColliderComponent>(entity);
            else if (normalized == "script") scene.RemoveComponent<ScriptComponent>(entity);
            else if (normalized == "audiosource") scene.RemoveComponent<AudioSourceComponent>(entity);
            else if (normalized == "audiolistener") scene.RemoveComponent<AudioListenerComponent>(entity);
            else
            {
                outError = "unknown component type '" + std::string(type) + "'";
                return false;
            }

            return true;
        }

        std::vector<std::string> GetPropertyNames(std::string_view type)
        {
            const std::string normalized = NormalizeKey(type);
            if (normalized == "transform") return {"position", "rotation", "scale"};
            if (normalized == "relationship") return {"parent"};
            if (normalized == "meshrenderer")
                return {"mesh", "material", "primitive", "visible", "castshadows", "receiveshadows"};
            if (normalized == "camera")
                return {"primary", "orthographic", "fov", "orthographicsize", "near", "far"};
            if (normalized == "directionallight") return {"color", "intensity", "castshadows", "bias"};
            if (normalized == "pointlight") return {"color", "intensity", "radius"};
            if (normalized == "rigidbody")
                return {"type", "mass", "restitution", "friction", "lineardamping", "angulardamping", "gravity",
                    "freezerotation", "velocity", "angularvelocity"};
            if (normalized == "boxcollider") return {"halfextents", "offset", "trigger"};
            if (normalized == "spherecollider") return {"radius", "offset", "trigger"};
            if (normalized == "script") return {"script", "enabled"};
            if (normalized == "audiosource")
                return {"clip", "volume", "pitch", "loop", "playonstart", "spatialblend", "mindistance", "maxdistance"};
            if (normalized == "audiolistener") return {"primary"};
            return {};
        }

        std::vector<std::string> GetEnumOptions(std::string_view type, std::string_view property)
        {
            const std::string normalizedType = NormalizeKey(type);
            const std::string key = NormalizeKey(property);

            if (normalizedType == "rigidbody" && key == "type")
                return {"Static", "Dynamic", "Kinematic"};

            return {};
        }

        bool GetProperty(const Scene& scene, Entity entity, std::string_view type, std::string_view property,
            PropertyValue& outValue)
        {
            outValue = PropertyValue{};
            const std::string normalizedType = NormalizeKey(type);
            const std::string key = NormalizeKey(property);

            if (!HasComponent(scene, entity, normalizedType))
                return false;

            if (normalizedType == "transform")
            {
                const Transform& transform = scene.GetComponent<TransformComponent>(entity).Local;
                if (key == "position" || key == "translation")
                    outValue = PropertyValue::FromVector(transform.Translation);
                else if (key == "rotation")
                    outValue = PropertyValue::FromVector(transform.Rotation);
                else if (key == "scale")
                    outValue = PropertyValue::FromVector(transform.Scale);
            }
            else if (normalizedType == "relationship")
            {
                if (key == "parent")
                {
                    const Entity parent = entity.GetParent();
                    outValue = PropertyValue::FromText(parent ? parent.GetUUID().ToString() : std::string());
                }
            }
            else if (normalizedType == "meshrenderer")
            {
                const MeshRendererComponent& mesh = scene.GetComponent<MeshRendererComponent>(entity);
                if (key == "mesh") outValue = PropertyValue::FromText(mesh.MeshPath);
                else if (key == "material") outValue = PropertyValue::FromText(mesh.MaterialPath);
                else if (key == "primitive") outValue = PropertyValue::FromNumber(mesh.PrimitiveIndex);
                else if (key == "visible") outValue = PropertyValue::FromBool(mesh.Visible);
                else if (key == "castshadows") outValue = PropertyValue::FromBool(mesh.CastShadows);
                else if (key == "receiveshadows") outValue = PropertyValue::FromBool(mesh.ReceiveShadows);
            }
            else if (normalizedType == "camera")
            {
                const CameraComponent& camera = scene.GetComponent<CameraComponent>(entity);
                if (key == "primary") outValue = PropertyValue::FromBool(camera.Primary);
                else if (key == "orthographic") outValue = PropertyValue::FromBool(camera.Orthographic);
                else if (key == "fov") outValue = PropertyValue::FromNumber(camera.FieldOfView);
                else if (key == "orthographicsize") outValue = PropertyValue::FromNumber(camera.OrthographicSize);
                else if (key == "near") outValue = PropertyValue::FromNumber(camera.NearClip);
                else if (key == "far") outValue = PropertyValue::FromNumber(camera.FarClip);
            }
            else if (normalizedType == "directionallight")
            {
                const DirectionalLightComponent& light = scene.GetComponent<DirectionalLightComponent>(entity);
                if (key == "color") outValue = PropertyValue::FromVector(light.Color);
                else if (key == "intensity") outValue = PropertyValue::FromNumber(light.Intensity);
                else if (key == "castshadows") outValue = PropertyValue::FromBool(light.CastShadows);
                else if (key == "bias") outValue = PropertyValue::FromNumber(light.ShadowBias);
            }
            else if (normalizedType == "pointlight")
            {
                const PointLightComponent& light = scene.GetComponent<PointLightComponent>(entity);
                if (key == "color") outValue = PropertyValue::FromVector(light.Color);
                else if (key == "intensity") outValue = PropertyValue::FromNumber(light.Intensity);
                else if (key == "radius") outValue = PropertyValue::FromNumber(light.Radius);
            }
            else if (normalizedType == "rigidbody")
            {
                const RigidBodyComponent& body = scene.GetComponent<RigidBodyComponent>(entity);
                if (key == "type") outValue = PropertyValue::FromText(BodyTypeName(body.Type));
                else if (key == "mass") outValue = PropertyValue::FromNumber(body.Mass);
                else if (key == "restitution") outValue = PropertyValue::FromNumber(body.Restitution);
                else if (key == "friction") outValue = PropertyValue::FromNumber(body.Friction);
                else if (key == "lineardamping") outValue = PropertyValue::FromNumber(body.LinearDamping);
                else if (key == "angulardamping") outValue = PropertyValue::FromNumber(body.AngularDamping);
                else if (key == "gravity") outValue = PropertyValue::FromBool(body.UseGravity);
                else if (key == "freezerotation") outValue = PropertyValue::FromBool(body.FreezeRotation);
                else if (key == "velocity") outValue = PropertyValue::FromVector(body.LinearVelocity);
                else if (key == "angularvelocity") outValue = PropertyValue::FromVector(body.AngularVelocity);
            }
            else if (normalizedType == "boxcollider")
            {
                const BoxColliderComponent& collider = scene.GetComponent<BoxColliderComponent>(entity);
                if (key == "halfextents") outValue = PropertyValue::FromVector(collider.HalfExtents);
                else if (key == "offset") outValue = PropertyValue::FromVector(collider.Offset);
                else if (key == "trigger") outValue = PropertyValue::FromBool(collider.IsTrigger);
            }
            else if (normalizedType == "spherecollider")
            {
                const SphereColliderComponent& collider = scene.GetComponent<SphereColliderComponent>(entity);
                if (key == "radius") outValue = PropertyValue::FromNumber(collider.Radius);
                else if (key == "offset") outValue = PropertyValue::FromVector(collider.Offset);
                else if (key == "trigger") outValue = PropertyValue::FromBool(collider.IsTrigger);
            }
            else if (normalizedType == "script")
            {
                const ScriptComponent& script = scene.GetComponent<ScriptComponent>(entity);
                if (key == "script" || key == "path") outValue = PropertyValue::FromText(script.ScriptPath);
                else if (key == "enabled") outValue = PropertyValue::FromBool(script.Enabled);
            }
            else if (normalizedType == "audiosource")
            {
                const AudioSourceComponent& audio = scene.GetComponent<AudioSourceComponent>(entity);
                if (key == "clip") outValue = PropertyValue::FromText(audio.ClipPath);
                else if (key == "volume") outValue = PropertyValue::FromNumber(audio.Volume);
                else if (key == "pitch") outValue = PropertyValue::FromNumber(audio.Pitch);
                else if (key == "loop") outValue = PropertyValue::FromBool(audio.Loop);
                else if (key == "playonstart") outValue = PropertyValue::FromBool(audio.PlayOnStart);
                else if (key == "spatialblend") outValue = PropertyValue::FromNumber(audio.SpatialBlend);
                else if (key == "mindistance") outValue = PropertyValue::FromNumber(audio.MinDistance);
                else if (key == "maxdistance") outValue = PropertyValue::FromNumber(audio.MaxDistance);
            }
            else if (normalizedType == "audiolistener")
            {
                if (key == "primary")
                    outValue = PropertyValue::FromBool(scene.GetComponent<AudioListenerComponent>(entity).Primary);
            }

            return outValue.IsValid();
        }

        bool SetProperty(Scene& scene, Entity entity, std::string_view type, std::string_view property,
            const PropertyValue& value, std::string& outError)
        {
            const std::string normalizedType = NormalizeKey(type);
            const std::string key = NormalizeKey(property);

            if (!IsComponentType(normalizedType))
            {
                outError = "unknown component type '" + std::string(type) + "'";
                return false;
            }

            if (!HasComponent(scene, entity, normalizedType))
            {
                outError = "entity '" + entity.GetName() + "' has no " + GetDisplayName(normalizedType) + " component";
                return false;
            }

            const std::string display = GetDisplayName(normalizedType);
            auto fail = [&](const std::string& expected)
            {
                outError = display + "." + key + " expects " + expected;
                return false;
            };

            auto applyFloat = [&](float& destination, float minimum, float maximum) -> bool
            {
                if (value.GetKind() != PropertyValue::Kind::Number && value.GetKind() != PropertyValue::Kind::Bool)
                    return fail("a number");
                destination = std::clamp(value.AsFloat(), minimum, maximum);
                return true;
            };

            auto applyVector = [&](Vector3& destination) -> bool
            {
                if (value.GetKind() != PropertyValue::Kind::Vector)
                    return fail("x,y,z");
                destination = value.AsVector();
                return true;
            };

            auto applyBool = [&](bool& destination) -> bool
            {
                if (value.GetKind() != PropertyValue::Kind::Bool)
                    return fail("true or false");
                destination = value.AsBool();
                return true;
            };

            auto applyText = [&](std::string& destination) -> bool
            {
                if (value.GetKind() != PropertyValue::Kind::Text)
                    return fail("text");
                destination = value.AsText();
                return true;
            };

            constexpr float kUnbounded = std::numeric_limits<float>::max();

            if (normalizedType == "transform")
            {
                Transform& transform = scene.GetComponent<TransformComponent>(entity).Local;
                if (key == "position" || key == "translation") return applyVector(transform.Translation);
                if (key == "rotation") return applyVector(transform.Rotation);
                if (key == "scale") return applyVector(transform.Scale);
                outError = "unknown Transform property '" + key + "'";
                return false;
            }

            if (normalizedType == "relationship")
            {
                if (key != "parent")
                {
                    outError = "unknown Relationship property '" + key + "'";
                    return false;
                }

                const std::string parentId =
                    value.GetKind() == PropertyValue::Kind::Text ? value.AsText() : std::string();
                if (parentId.empty())
                {
                    entity.DetachFromParent();
                    return true;
                }

                const Entity parent = scene.FindEntityByUUID(UUID::FromString(parentId));
                if (!parent)
                {
                    outError = "parent entity '" + parentId + "' was not found";
                    return false;
                }

                entity.SetParent(parent);
                return true;
            }

            if (normalizedType == "meshrenderer")
            {
                MeshRendererComponent& mesh = scene.GetComponent<MeshRendererComponent>(entity);
                if (key == "mesh") return applyText(mesh.MeshPath);
                if (key == "material") return applyText(mesh.MaterialPath);
                if (key == "primitive")
                {
                    if (value.GetKind() != PropertyValue::Kind::Number)
                        return fail("an integer");
                    mesh.PrimitiveIndex = static_cast<uint32_t>(std::max(value.AsNumber(), 0.0));
                    return true;
                }
                if (key == "visible") return applyBool(mesh.Visible);
                if (key == "castshadows") return applyBool(mesh.CastShadows);
                if (key == "receiveshadows") return applyBool(mesh.ReceiveShadows);
                outError = "unknown MeshRenderer property '" + key + "'";
                return false;
            }

            if (normalizedType == "camera")
            {
                CameraComponent& camera = scene.GetComponent<CameraComponent>(entity);
                if (key == "primary") return applyBool(camera.Primary);
                if (key == "orthographic") return applyBool(camera.Orthographic);
                if (key == "fov") return applyFloat(camera.FieldOfView, 1.0f, 179.0f);
                if (key == "orthographicsize") return applyFloat(camera.OrthographicSize, 0.001f, kUnbounded);
                if (key == "near") return applyFloat(camera.NearClip, 0.0001f, kUnbounded);
                if (key == "far")
                {
                    const float minimumFar = camera.NearClip + 0.001f;
                    return applyFloat(camera.FarClip, minimumFar, kUnbounded);
                }
                outError = "unknown Camera property '" + key + "'";
                return false;
            }

            if (normalizedType == "directionallight")
            {
                DirectionalLightComponent& light = scene.GetComponent<DirectionalLightComponent>(entity);
                if (key == "color") return applyVector(light.Color);
                if (key == "intensity") return applyFloat(light.Intensity, 0.0f, kUnbounded);
                if (key == "castshadows") return applyBool(light.CastShadows);
                if (key == "bias") return applyFloat(light.ShadowBias, -kUnbounded, kUnbounded);
                outError = "unknown DirectionalLight property '" + key + "'";
                return false;
            }

            if (normalizedType == "pointlight")
            {
                PointLightComponent& light = scene.GetComponent<PointLightComponent>(entity);
                if (key == "color") return applyVector(light.Color);
                if (key == "intensity") return applyFloat(light.Intensity, 0.0f, kUnbounded);
                if (key == "radius") return applyFloat(light.Radius, 0.001f, kUnbounded);
                outError = "unknown PointLight property '" + key + "'";
                return false;
            }

            if (normalizedType == "rigidbody")
            {
                RigidBodyComponent& body = scene.GetComponent<RigidBodyComponent>(entity);
                if (key == "type")
                {
                    if (value.GetKind() != PropertyValue::Kind::Text)
                        return fail("static, dynamic or kinematic");

                    const std::string bodyType = ToLower(value.AsText());
                    if (bodyType == "static") body.Type = BodyType::Static;
                    else if (bodyType == "dynamic") body.Type = BodyType::Dynamic;
                    else if (bodyType == "kinematic") body.Type = BodyType::Kinematic;
                    else return fail("static, dynamic or kinematic");
                    return true;
                }
                if (key == "mass") return applyFloat(body.Mass, 0.001f, kUnbounded);
                if (key == "restitution") return applyFloat(body.Restitution, 0.0f, 1.0f);
                if (key == "friction") return applyFloat(body.Friction, 0.0f, kUnbounded);
                if (key == "lineardamping") return applyFloat(body.LinearDamping, 0.0f, kUnbounded);
                if (key == "angulardamping") return applyFloat(body.AngularDamping, 0.0f, kUnbounded);
                if (key == "gravity") return applyBool(body.UseGravity);
                if (key == "freezerotation") return applyBool(body.FreezeRotation);
                if (key == "velocity") return applyVector(body.LinearVelocity);
                if (key == "angularvelocity") return applyVector(body.AngularVelocity);
                outError = "unknown RigidBody property '" + key + "'";
                return false;
            }

            if (normalizedType == "boxcollider")
            {
                BoxColliderComponent& collider = scene.GetComponent<BoxColliderComponent>(entity);
                if (key == "halfextents") return applyVector(collider.HalfExtents);
                if (key == "offset") return applyVector(collider.Offset);
                if (key == "trigger") return applyBool(collider.IsTrigger);
                outError = "unknown BoxCollider property '" + key + "'";
                return false;
            }

            if (normalizedType == "spherecollider")
            {
                SphereColliderComponent& collider = scene.GetComponent<SphereColliderComponent>(entity);
                if (key == "radius") return applyFloat(collider.Radius, 0.001f, kUnbounded);
                if (key == "offset") return applyVector(collider.Offset);
                if (key == "trigger") return applyBool(collider.IsTrigger);
                outError = "unknown SphereCollider property '" + key + "'";
                return false;
            }

            if (normalizedType == "script")
            {
                ScriptComponent& script = scene.GetComponent<ScriptComponent>(entity);
                if (key == "script" || key == "path") return applyText(script.ScriptPath);
                if (key == "enabled") return applyBool(script.Enabled);
                outError = "unknown Script property '" + key + "'";
                return false;
            }

            if (normalizedType == "audiosource")
            {
                AudioSourceComponent& audio = scene.GetComponent<AudioSourceComponent>(entity);
                if (key == "clip") return applyText(audio.ClipPath);
                if (key == "volume") return applyFloat(audio.Volume, 0.0f, 1.0f);
                if (key == "pitch") return applyFloat(audio.Pitch, 0.01f, kUnbounded);
                if (key == "loop") return applyBool(audio.Loop);
                if (key == "playonstart") return applyBool(audio.PlayOnStart);
                if (key == "spatialblend") return applyFloat(audio.SpatialBlend, 0.0f, 1.0f);
                if (key == "mindistance") return applyFloat(audio.MinDistance, 0.0f, kUnbounded);
                if (key == "maxdistance") return applyFloat(audio.MaxDistance, audio.MinDistance, kUnbounded);
                outError = "unknown AudioSource property '" + key + "'";
                return false;
            }

            if (normalizedType == "audiolistener")
            {
                AudioListenerComponent& listener = scene.GetComponent<AudioListenerComponent>(entity);
                if (key == "primary") return applyBool(listener.Primary);
                outError = "unknown AudioListener property '" + key + "'";
                return false;
            }

            outError = "unknown component type '" + std::string(type) + "'";
            return false;
        }

        bool GetPropertyAsString(const Scene& scene, Entity entity, std::string_view type, std::string_view property,
            std::string& outValue)
        {
            PropertyValue value;
            if (!GetProperty(scene, entity, type, property, value))
                return false;

            outValue = value.ToDisplayString();
            return true;
        }

        bool SetPropertyFromString(Scene& scene, Entity entity, std::string_view type, std::string_view property,
            std::string_view text, std::string& outError)
        {
            PropertyValue existing;
            if (!GetProperty(scene, entity, type, property, existing))
            {
                if (!HasComponent(scene, entity, type))
                {
                    outError = "entity '" + entity.GetName() + "' has no " + GetDisplayName(type) + " component";
                    return false;
                }
                outError = "unknown " + GetDisplayName(type) + " property '" + std::string(property) + "'";
                return false;
            }

            const std::string display = GetDisplayName(type);
            const std::string key = NormalizeKey(property);

            PropertyValue parsed;
            switch (existing.GetKind())
            {
                case PropertyValue::Kind::Bool:
                {
                    bool flag = false;
                    if (!ParseBool(text, flag))
                    {
                        outError = display + "." + key + " expects true or false";
                        return false;
                    }
                    parsed = PropertyValue::FromBool(flag);
                    break;
                }
                case PropertyValue::Kind::Number:
                {
                    // Primitive indices are integers; everything else is a float.
                    if (NormalizeKey(type) == "meshrenderer" && key == "primitive")
                    {
                        uint32_t index = 0;
                        if (!ParseUInt(text, index))
                        {
                            outError = display + "." + key + " expects an integer";
                            return false;
                        }
                        parsed = PropertyValue::FromNumber(index);
                    }
                    else
                    {
                        float number = 0.0f;
                        if (!ParseFloat(text, number))
                        {
                            outError = display + "." + key + " expects a number";
                            return false;
                        }
                        parsed = PropertyValue::FromNumber(number);
                    }
                    break;
                }
                case PropertyValue::Kind::Vector:
                {
                    Vector3 vector(0.0f);
                    if (!ParseVector3(text, vector))
                    {
                        outError = display + "." + key + " expects x,y,z";
                        return false;
                    }
                    parsed = PropertyValue::FromVector(vector);
                    break;
                }
                case PropertyValue::Kind::Text:
                    parsed = PropertyValue::FromText(Trim(text));
                    break;
                case PropertyValue::Kind::None:
                default:
                    outError = "unknown " + display + " property '" + std::string(property) + "'";
                    return false;
            }

            return SetProperty(scene, entity, type, property, parsed, outError);
        }
    }
}
