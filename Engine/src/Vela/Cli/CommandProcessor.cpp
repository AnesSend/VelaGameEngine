#include "Vela/Cli/CommandProcessor.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"
#include "Vela/Core/Log.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Renderer.h"
#include "Vela/Scene/SceneSerializer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace Vela::Cli
{
    namespace
    {
        std::string ToLower(std::string_view text)
        {
            std::string result(text);
            std::transform(result.begin(), result.end(), result.begin(),
                [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return result;
        }

        // Splits a command line into tokens. Double quotes group tokens that contain
        // spaces, which is how paths and entity names travel through the CLI.
        std::vector<std::string> SplitArguments(std::string_view line)
        {
            std::vector<std::string> tokens;
            std::string current;
            bool inQuotes = false;

            for (const char character : line)
            {
                if (character == '"')
                {
                    inQuotes = !inQuotes;
                    continue;
                }

                if (!inQuotes && std::isspace(static_cast<unsigned char>(character)))
                {
                    if (!current.empty())
                    {
                        tokens.push_back(current);
                        current.clear();
                    }
                    continue;
                }

                current.push_back(character);
            }

            if (!current.empty())
                tokens.push_back(current);
            return tokens;
        }

        bool TryGetProperty(const std::string& token, std::string_view key, std::string& outValue)
        {
            const size_t separator = token.find('=');
            if (separator == std::string::npos)
                return false;

            if (ToLower(std::string_view(token).substr(0, separator)) != key)
                return false;

            outValue = token.substr(separator + 1);
            return true;
        }

        bool ParseFloat(const std::string& text, float& outValue)
        {
            char* end = nullptr;
            const float value = std::strtof(text.c_str(), &end);
            if (end == text.c_str() || *end != '\0')
                return false;
            outValue = value;
            return true;
        }

        bool ParseUInt(const std::string& text, uint32_t& outValue)
        {
            char* end = nullptr;
            const unsigned long value = std::strtoul(text.c_str(), &end, 10);
            if (end == text.c_str() || *end != '\0')
                return false;
            outValue = static_cast<uint32_t>(value);
            return true;
        }

        bool ParseBool(const std::string& text, bool& outValue)
        {
            const std::string lowered = ToLower(text);
            if (lowered == "true" || lowered == "1" || lowered == "on" || lowered == "yes")
            {
                outValue = true;
                return true;
            }
            if (lowered == "false" || lowered == "0" || lowered == "off" || lowered == "no")
            {
                outValue = false;
                return true;
            }
            return false;
        }

        bool ParseVector3(const std::string& text, Vector3& outValue)
        {
            std::array<float, 3> values{0.0f, 0.0f, 0.0f};
            std::stringstream stream(text);
            std::string component;
            size_t index = 0;

            while (std::getline(stream, component, ','))
            {
                if (index >= values.size() || !ParseFloat(component, values[index]))
                    return false;
                ++index;
            }

            if (index != values.size())
                return false;

            outValue = Vector3(values[0], values[1], values[2]);
            return true;
        }

        json VectorToJson(const Vector3& vector)
        {
            return json::array({vector.x, vector.y, vector.z});
        }

        std::vector<std::string> GetComponentNames(Entity entity)
        {
            std::vector<std::string> names;
            auto add = [&](bool present, const char* name)
            {
                if (present)
                    names.emplace_back(name);
            };

            add(entity.HasComponent<TransformComponent>(), ComponentName<TransformComponent>::Value);
            add(entity.HasComponent<RelationshipComponent>(), ComponentName<RelationshipComponent>::Value);
            add(entity.HasComponent<MeshRendererComponent>(), ComponentName<MeshRendererComponent>::Value);
            add(entity.HasComponent<CameraComponent>(), ComponentName<CameraComponent>::Value);
            add(entity.HasComponent<DirectionalLightComponent>(), ComponentName<DirectionalLightComponent>::Value);
            add(entity.HasComponent<PointLightComponent>(), ComponentName<PointLightComponent>::Value);
            add(entity.HasComponent<RigidBodyComponent>(), ComponentName<RigidBodyComponent>::Value);
            add(entity.HasComponent<BoxColliderComponent>(), ComponentName<BoxColliderComponent>::Value);
            add(entity.HasComponent<SphereColliderComponent>(), ComponentName<SphereColliderComponent>::Value);
            add(entity.HasComponent<ScriptComponent>(), ComponentName<ScriptComponent>::Value);
            add(entity.HasComponent<AudioSourceComponent>(), ComponentName<AudioSourceComponent>::Value);
            add(entity.HasComponent<AudioListenerComponent>(), ComponentName<AudioListenerComponent>::Value);

            return names;
        }

        bool IsKnownComponentType(const std::string& type)
        {
            return type == "transform" || type == "meshrenderer" || type == "camera" ||
                type == "directionallight" || type == "pointlight" || type == "rigidbody" ||
                type == "boxcollider" || type == "spherecollider" || type == "script" ||
                type == "audiosource" || type == "audiolistener";
        }

        bool HasComponentByName(Entity entity, const std::string& type)
        {
            if (type == "transform")
                return entity.HasComponent<TransformComponent>();
            if (type == "meshrenderer")
                return entity.HasComponent<MeshRendererComponent>();
            if (type == "camera")
                return entity.HasComponent<CameraComponent>();
            if (type == "directionallight")
                return entity.HasComponent<DirectionalLightComponent>();
            if (type == "pointlight")
                return entity.HasComponent<PointLightComponent>();
            if (type == "rigidbody")
                return entity.HasComponent<RigidBodyComponent>();
            if (type == "boxcollider")
                return entity.HasComponent<BoxColliderComponent>();
            if (type == "spherecollider")
                return entity.HasComponent<SphereColliderComponent>();
            if (type == "script")
                return entity.HasComponent<ScriptComponent>();
            if (type == "audiosource")
                return entity.HasComponent<AudioSourceComponent>();
            if (type == "audiolistener")
                return entity.HasComponent<AudioListenerComponent>();
            return false;
        }

        const char* BodyTypeToString(BodyType type)
        {
            switch (type)
            {
                case BodyType::Static: return "static";
                case BodyType::Kinematic: return "kinematic";
                case BodyType::Dynamic:
                default: return "dynamic";
            }
        }

        const char* ToneMappingToString(ToneMappingMode mode)
        {
            switch (mode)
            {
                case ToneMappingMode::Reinhard: return "reinhard";
                case ToneMappingMode::None: return "none";
                case ToneMappingMode::ACES:
                default: return "aces";
            }
        }
    }

    CommandProcessor::CommandProcessor()
        : m_Scene(CreateScope<Scene>("Untitled"))
    {
    }

    CommandProcessor::~CommandProcessor() = default;

    const char* CommandProcessor::GetHelpText()
    {
        return R"(Vela scene commands
  scene new [name]                        Start an empty scene
  scene open <path>                       Load a .velascene file
  scene save [path]                       Save the scene
  scene info                              Print the scene as JSON
  scene validate                          Check that assets referenced by the scene exist
  scene env <key> <value>                 Set environment settings (exposure, skyIntensity, hdri,
                                          shadows, ssao, bloom, fog, tonemap)
  entity create <name> [position=x,y,z] [parent=<entity>]
  entity list                             Print every entity as JSON
  entity info <entity>                    Print one entity as JSON
  entity rename <entity> <name>
  entity parent <child> <parent>
  entity destroy <entity>
  component add <entity> <type> [key=value ...]
  component set <entity> <type> key=value [...]
  component remove <entity> <type>
  component list <entity>
  prefab instantiate <path> [position=x,y,z] [parent=<entity>]
  prefab save <entity> <path>
  render screenshot <path.png> [width=160] [height=120]
  help

<entity> is an entity name or its UUID. Component types: Transform, MeshRenderer, Camera,
DirectionalLight, PointLight, RigidBody, BoxCollider, SphereCollider, Script, AudioSource,
AudioListener. Scene and prefab paths resolve against the asset root (Assets/), while screenshot
paths are plain filesystem paths relative to the working directory.)";
    }

    CommandResult CommandProcessor::Execute(std::string_view line)
    {
        const size_t comment = line.find('#');
        if (comment != std::string_view::npos)
            line = line.substr(0, comment);

        const Arguments arguments = SplitArguments(line);
        if (arguments.empty())
            return CommandResult::Ok();

        const std::string verb = ToLower(arguments[0]);
        const Arguments rest(arguments.begin() + 1, arguments.end());

        if (verb == "help" || verb == "?")
            return CommandResult::Ok(GetHelpText());
        if (verb == "scene")
            return ExecuteScene(rest);
        if (verb == "entity")
            return ExecuteEntity(rest);
        if (verb == "component")
            return ExecuteComponent(rest);
        if (verb == "prefab")
            return ExecutePrefab(rest);
        if (verb == "render")
            return ExecuteRender(rest);

        return CommandResult::Error("Unknown command '" + arguments[0] + "'. Run 'help' for the command list.");
    }

    CommandResult CommandProcessor::ExecuteScript(std::string_view script)
    {
        std::stringstream stream{std::string(script)};
        std::string line;
        std::string output;
        size_t lineNumber = 0;

        while (std::getline(stream, line))
        {
            ++lineNumber;
            const CommandResult result = Execute(line);
            if (!result.Success)
                return CommandResult::Error("line " + std::to_string(lineNumber) + ": " + result.Output);

            if (!result.Output.empty())
            {
                if (!output.empty())
                    output.push_back('\n');
                output += result.Output;
            }
        }

        return CommandResult::Ok(output);
    }

    // -------------------------------------------------------------------------
    // scene
    // -------------------------------------------------------------------------

    CommandResult CommandProcessor::ExecuteScene(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("scene needs a subcommand: new, open, save, info, validate, env");

        const std::string subcommand = ToLower(arguments[0]);
        const Arguments rest(arguments.begin() + 1, arguments.end());

        if (subcommand == "new")
            return ExecuteSceneNew(rest);
        if (subcommand == "open")
            return ExecuteSceneOpen(rest);
        if (subcommand == "save")
            return ExecuteSceneSave(rest);
        if (subcommand == "info")
            return ExecuteSceneInfo();
        if (subcommand == "validate")
            return ExecuteSceneValidate();
        if (subcommand == "env")
            return ExecuteSceneEnvironment(rest);

        return CommandResult::Error("Unknown scene subcommand '" + arguments[0] + "'");
    }

    CommandResult CommandProcessor::ExecuteSceneNew(const Arguments& arguments)
    {
        const std::string name = arguments.empty() ? "Untitled" : arguments[0];
        m_Scene = CreateScope<Scene>(name);
        m_ScenePath.clear();
        m_Dirty = false;
        return CommandResult::Ok("created scene '" + name + "'");
    }

    CommandResult CommandProcessor::ExecuteSceneOpen(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: scene open <path>");

        const std::filesystem::path path = VFS::Resolve(arguments[0]);
        if (!FileSystem::Exists(path))
            return CommandResult::Error("scene file not found: " + path.string());

        Scope<Scene> scene = CreateScope<Scene>("Untitled");
        SceneSerializer serializer(*scene);
        if (!serializer.Deserialize(path))
            return CommandResult::Error("failed to load scene: " + path.string());

        m_Scene = std::move(scene);
        m_ScenePath = FileSystem::ToGenericString(path);
        m_Dirty = false;
        return CommandResult::Ok("loaded scene '" + m_Scene->GetName() + "' with " +
            std::to_string(m_Scene->GetEntityCount()) + " entities");
    }

    CommandResult CommandProcessor::ExecuteSceneSave(const Arguments& arguments)
    {
        std::string path = m_ScenePath;
        if (!arguments.empty())
            path = arguments[0];

        if (path.empty())
            return CommandResult::Error("usage: scene save <path>");

        const std::filesystem::path resolved = VFS::Resolve(path);
        if (!FileSystem::CreateDirectories(FileSystem::GetParent(resolved)))
            return CommandResult::Error("cannot create directory for " + resolved.string());

        SceneSerializer serializer(*m_Scene);
        if (!serializer.Serialize(resolved))
            return CommandResult::Error("failed to save scene: " + resolved.string());

        m_ScenePath = FileSystem::ToGenericString(resolved);
        m_Dirty = false;
        return CommandResult::Ok("saved scene to " + m_ScenePath);
    }

    CommandResult CommandProcessor::ExecuteSceneInfo()
    {
        const SceneEnvironment& environment = m_Scene->GetEnvironment();

        json info;
        info["name"] = m_Scene->GetName();
        info["path"] = m_ScenePath;
        info["dirty"] = m_Dirty;
        info["entities"] = m_Scene->GetEntityCount();
        info["rootEntities"] = m_Scene->GetRootEntities().size();

        json environmentJson;
        environmentJson["hdri"] = environment.HDRIPath;
        environmentJson["exposure"] = environment.Exposure;
        environmentJson["skyIntensity"] = environment.SkyIntensity;
        environmentJson["toneMapping"] = ToneMappingToString(environment.ToneMapping);
        environmentJson["shadows"] = environment.EnableShadows;
        environmentJson["shadowCascades"] = environment.ShadowCascades;
        environmentJson["shadowResolution"] = environment.ShadowResolution;
        environmentJson["ssao"] = environment.EnableSSAO;
        environmentJson["bloom"] = environment.EnableBloom;
        environmentJson["bloomIntensity"] = environment.BloomIntensity;
        environmentJson["fog"] = environment.EnableFog;
        info["environment"] = environmentJson;

        return CommandResult::Ok(Json::Serialize(info));
    }

    CommandResult CommandProcessor::ExecuteSceneValidate()
    {
        json errors = json::array();
        json warnings = json::array();

        uint32_t primaryCameras = 0;
        uint32_t meshRenderers = 0;

        m_Scene->EachEntity(
            [&](Entity entity)
            {
                if (const auto* camera = entity.TryGetComponent<CameraComponent>(); camera && camera->Primary)
                    ++primaryCameras;

                if (const auto* mesh = entity.TryGetComponent<MeshRendererComponent>())
                {
                    ++meshRenderers;
                    if (mesh->MeshPath.empty())
                        errors.push_back("entity '" + entity.GetName() + "' has an empty mesh path");
                    else if (!VFS::Exists(mesh->MeshPath))
                        errors.push_back("entity '" + entity.GetName() + "' references missing mesh '" +
                            mesh->MeshPath + "'");

                    if (!mesh->MaterialPath.empty() && !VFS::Exists(mesh->MaterialPath))
                        errors.push_back("entity '" + entity.GetName() + "' references missing material '" +
                            mesh->MaterialPath + "'");
                }

                if (const auto* script = entity.TryGetComponent<ScriptComponent>())
                {
                    if (script->ScriptPath.empty())
                        errors.push_back("entity '" + entity.GetName() + "' has an empty script path");
                    else if (!VFS::Exists(script->ScriptPath))
                        errors.push_back("entity '" + entity.GetName() + "' references missing script '" +
                            script->ScriptPath + "'");
                }

                if (const auto* audio = entity.TryGetComponent<AudioSourceComponent>())
                {
                    if (!audio->ClipPath.empty() && !VFS::Exists(audio->ClipPath))
                        errors.push_back("entity '" + entity.GetName() + "' references missing audio clip '" +
                            audio->ClipPath + "'");
                }

                if (entity.HasComponent<RigidBodyComponent>() &&
                    !entity.HasComponent<BoxColliderComponent>() && !entity.HasComponent<SphereColliderComponent>())
                {
                    warnings.push_back("entity '" + entity.GetName() +
                        "' has a RigidBody without a collider and will not collide");
                }
            });

        if (primaryCameras == 0)
            warnings.push_back("scene has no primary camera; rendering will fail");
        else if (primaryCameras > 1)
            warnings.push_back("scene has " + std::to_string(primaryCameras) +
                " primary cameras, only the first is used");

        if (meshRenderers == 0)
            warnings.push_back("scene has no MeshRenderer components");

        if (!m_Scene->GetEnvironment().HDRIPath.empty() && !VFS::Exists(m_Scene->GetEnvironment().HDRIPath))
            warnings.push_back("environment HDRI '" + m_Scene->GetEnvironment().HDRIPath +
                "' is missing, the renderer falls back to a neutral sky");

        json report;
        report["ok"] = errors.empty();
        report["errors"] = errors;
        report["warnings"] = warnings;

        const std::string output = Json::Serialize(report);
        return errors.empty() ? CommandResult::Ok(output) : CommandResult::Error(output);
    }

    CommandResult CommandProcessor::ExecuteSceneEnvironment(const Arguments& arguments)
    {
        if (arguments.size() < 2)
            return CommandResult::Error(
                "usage: scene env <key> <value> (exposure, skyIntensity, hdri, shadows, ssao, bloom, "
                "bloomIntensity, fog, tonemap)");

        SceneEnvironment& environment = m_Scene->GetEnvironment();
        const std::string key = ToLower(arguments[0]);
        const std::string& value = arguments[1];
        float number = 0.0f;
        bool flag = false;

        if (key == "exposure")
        {
            if (!ParseFloat(value, number))
                return CommandResult::Error("exposure expects a number");
            environment.Exposure = std::max(number, 0.0f);
        }
        else if (key == "skyintensity")
        {
            if (!ParseFloat(value, number))
                return CommandResult::Error("skyIntensity expects a number");
            environment.SkyIntensity = std::max(number, 0.0f);
        }
        else if (key == "bloomintensity")
        {
            if (!ParseFloat(value, number))
                return CommandResult::Error("bloomIntensity expects a number");
            environment.BloomIntensity = std::max(number, 0.0f);
        }
        else if (key == "hdri")
        {
            environment.HDRIPath = value;
        }
        else if (key == "shadows" || key == "ssao" || key == "bloom" || key == "fog")
        {
            if (!ParseBool(value, flag))
                return CommandResult::Error(key + " expects true or false");

            if (key == "shadows")
                environment.EnableShadows = flag;
            else if (key == "ssao")
                environment.EnableSSAO = flag;
            else if (key == "bloom")
                environment.EnableBloom = flag;
            else
                environment.EnableFog = flag;
        }
        else if (key == "tonemap")
        {
            const std::string mode = ToLower(value);
            if (mode == "aces")
                environment.ToneMapping = ToneMappingMode::ACES;
            else if (mode == "reinhard")
                environment.ToneMapping = ToneMappingMode::Reinhard;
            else if (mode == "none")
                environment.ToneMapping = ToneMappingMode::None;
            else
                return CommandResult::Error("tonemap expects aces, reinhard or none");
        }
        else
        {
            return CommandResult::Error("unknown environment key '" + arguments[0] + "'");
        }

        m_Dirty = true;
        return CommandResult::Ok("set " + key + " = " + value);
    }

    // -------------------------------------------------------------------------
    // entity
    // -------------------------------------------------------------------------

    CommandResult CommandProcessor::ExecuteEntity(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error(
                "entity needs a subcommand: create, list, info, rename, parent, destroy");

        const std::string subcommand = ToLower(arguments[0]);
        const Arguments rest(arguments.begin() + 1, arguments.end());

        if (subcommand == "create")
            return ExecuteEntityCreate(rest);
        if (subcommand == "list")
            return ExecuteEntityList();
        if (subcommand == "info")
            return ExecuteEntityInfo(rest);
        if (subcommand == "rename")
            return ExecuteEntityRename(rest);
        if (subcommand == "destroy")
            return ExecuteEntityDestroy(rest);
        if (subcommand == "parent")
            return ExecuteEntityParent(rest);

        return CommandResult::Error("Unknown entity subcommand '" + arguments[0] + "'");
    }

    CommandResult CommandProcessor::ExecuteEntityCreate(const Arguments& arguments)
    {
        std::string name = "Entity";
        std::string parentName;
        Vector3 position(0.0f);
        bool hasPosition = false;

        for (const std::string& argument : arguments)
        {
            std::string value;
            if (TryGetProperty(argument, "position", value))
            {
                if (!ParseVector3(value, position))
                    return CommandResult::Error("position expects x,y,z");
                hasPosition = true;
            }
            else if (TryGetProperty(argument, "parent", value))
            {
                parentName = value;
            }
            else
            {
                name = argument;
            }
        }

        const Entity entity = m_Scene->CreateEntity(name);
        if (!entity)
            return CommandResult::Error("failed to create entity");

        if (hasPosition)
            m_Scene->GetComponent<TransformComponent>(entity).Local.Translation = position;

        if (!parentName.empty())
        {
            std::string error;
            const Entity parent = FindEntity(parentName, error);
            if (!parent)
                return CommandResult::Error(error);

            m_Scene->SetParent(entity, parent);
        }

        m_Dirty = true;

        json result;
        result["name"] = entity.GetName();
        result["uuid"] = m_Scene->GetEntityUUID(entity).ToString();
        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecuteEntityList()
    {
        json entities = json::array();

        m_Scene->EachEntity(
            [&](Entity entity)
            {
                json entry;
                entry["name"] = entity.GetName();
                entry["uuid"] = m_Scene->GetEntityUUID(entity).ToString();

                const Entity parent = m_Scene->GetParent(entity);
                entry["parent"] = parent ? json(parent.GetName()) : json(nullptr);

                json components = json::array();
                for (const std::string& component : GetComponentNames(entity))
                    components.push_back(component);
                entry["components"] = components;

                entities.push_back(entry);
            });

        json result;
        result["count"] = m_Scene->GetEntityCount();
        result["entities"] = entities;
        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecuteEntityInfo(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: entity info <entity>");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        json info;
        info["name"] = entity.GetName();
        info["uuid"] = m_Scene->GetEntityUUID(entity).ToString();

        const Entity parent = m_Scene->GetParent(entity);
        info["parent"] = parent ? json(parent.GetName()) : json(nullptr);

        json children = json::array();
        for (const UUID& childId : entity.GetChildren())
        {
            if (const Entity child = m_Scene->FindEntityByUUID(childId))
                children.push_back(child.GetName());
        }
        info["children"] = children;

        json components = json::array();
        for (const std::string& component : GetComponentNames(entity))
            components.push_back(component);
        info["components"] = components;

        const Vector3 translation = m_Scene->GetWorldTranslation(entity);
        info["worldPosition"] = VectorToJson(translation);

        if (const auto* transform = entity.TryGetComponent<TransformComponent>())
        {
            info["localPosition"] = VectorToJson(transform->Local.Translation);
            info["localRotation"] = VectorToJson(transform->Local.Rotation);
            info["localScale"] = VectorToJson(transform->Local.Scale);
        }

        if (const auto* mesh = entity.TryGetComponent<MeshRendererComponent>())
        {
            info["mesh"] = mesh->MeshPath;
            info["material"] = mesh->MaterialPath;
        }

        if (const auto* script = entity.TryGetComponent<ScriptComponent>())
        {
            info["script"] = script->ScriptPath;
            info["scriptEnabled"] = script->Enabled;
        }

        if (const auto* body = entity.TryGetComponent<RigidBodyComponent>())
            info["bodyType"] = BodyTypeToString(body->Type);

        return CommandResult::Ok(Json::Serialize(info));
    }

    CommandResult CommandProcessor::ExecuteEntityRename(const Arguments& arguments)
    {
        if (arguments.size() < 2)
            return CommandResult::Error("usage: entity rename <entity> <name>");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        const std::string previous = entity.GetName();
        entity.SetName(arguments[1]);
        m_Dirty = true;
        return CommandResult::Ok("renamed '" + previous + "' to '" + arguments[1] + "'");
    }

    CommandResult CommandProcessor::ExecuteEntityDestroy(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: entity destroy <entity>");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        const std::string name = entity.GetName();
        m_Scene->DestroyEntity(entity);
        m_Dirty = true;
        return CommandResult::Ok("destroyed '" + name + "'");
    }

    CommandResult CommandProcessor::ExecuteEntityParent(const Arguments& arguments)
    {
        if (arguments.size() < 2)
            return CommandResult::Error("usage: entity parent <child> <parent>");

        std::string error;
        const Entity child = FindEntity(arguments[0], error);
        if (!child)
            return CommandResult::Error(error);

        const Entity parent = FindEntity(arguments[1], error);
        if (!parent)
            return CommandResult::Error(error);

        if (m_Scene->GetParent(child) == parent)
            return CommandResult::Ok("'" + child.GetName() + "' is already a child of '" + parent.GetName() + "'");

        // Scene::SetParent rejects cycles, so walk up first to report the failure
        // instead of silently doing nothing.
        for (Entity current = parent; current; current = m_Scene->GetParent(current))
        {
            if (current == child)
                return CommandResult::Error("rejected parenting: it would create a cycle");
        }

        m_Scene->SetParent(child, parent);
        m_Dirty = true;
        return CommandResult::Ok("parented '" + child.GetName() + "' to '" + parent.GetName() + "'");
    }

    // -------------------------------------------------------------------------
    // component
    // -------------------------------------------------------------------------

    CommandResult CommandProcessor::ExecuteComponent(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("component needs a subcommand: add, set, remove, list");

        const std::string subcommand = ToLower(arguments[0]);
        const Arguments rest(arguments.begin() + 1, arguments.end());

        if (subcommand == "add")
            return ExecuteComponentAdd(rest);
        if (subcommand == "set")
            return ExecuteComponentSet(rest);
        if (subcommand == "remove")
            return ExecuteComponentRemove(rest);
        if (subcommand == "list")
            return ExecuteComponentList(rest);

        return CommandResult::Error("Unknown component subcommand '" + arguments[0] + "'");
    }

    CommandResult CommandProcessor::ExecuteComponentAdd(const Arguments& arguments)
    {
        if (arguments.size() < 2)
            return CommandResult::Error("usage: component add <entity> <type> [key=value ...]");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        const std::string typeName = arguments[1];
        if (!AddComponentByName(entity, typeName, error))
            return CommandResult::Error(error);

        const Arguments properties(arguments.begin() + 2, arguments.end());
        if (!ApplyProperties(entity, typeName, properties, error))
            return CommandResult::Error(error);

        m_Dirty = true;
        return CommandResult::Ok("added " + typeName + " to '" + entity.GetName() + "'");
    }

    CommandResult CommandProcessor::ExecuteComponentSet(const Arguments& arguments)
    {
        if (arguments.size() < 3)
            return CommandResult::Error("usage: component set <entity> <type> key=value [key=value ...]");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        const std::string typeName = arguments[1];
        const Arguments properties(arguments.begin() + 2, arguments.end());
        if (!ApplyProperties(entity, typeName, properties, error))
            return CommandResult::Error(error);

        m_Dirty = true;
        return CommandResult::Ok("updated " + typeName + " on '" + entity.GetName() + "'");
    }

    CommandResult CommandProcessor::ExecuteComponentRemove(const Arguments& arguments)
    {
        if (arguments.size() < 2)
            return CommandResult::Error("usage: component remove <entity> <type>");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        const std::string type = ToLower(arguments[1]);
        if (type == "meshrenderer")
            entity.RemoveComponent<MeshRendererComponent>();
        else if (type == "camera")
            entity.RemoveComponent<CameraComponent>();
        else if (type == "directionallight")
            entity.RemoveComponent<DirectionalLightComponent>();
        else if (type == "pointlight")
            entity.RemoveComponent<PointLightComponent>();
        else if (type == "rigidbody")
            entity.RemoveComponent<RigidBodyComponent>();
        else if (type == "boxcollider")
            entity.RemoveComponent<BoxColliderComponent>();
        else if (type == "spherecollider")
            entity.RemoveComponent<SphereColliderComponent>();
        else if (type == "script")
            entity.RemoveComponent<ScriptComponent>();
        else if (type == "audiosource")
            entity.RemoveComponent<AudioSourceComponent>();
        else if (type == "audiolistener")
            entity.RemoveComponent<AudioListenerComponent>();
        else
            return CommandResult::Error("cannot remove component '" + arguments[1] + "'");

        m_Dirty = true;
        return CommandResult::Ok("removed " + arguments[1] + " from '" + entity.GetName() + "'");
    }

    CommandResult CommandProcessor::ExecuteComponentList(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: component list <entity>");

        std::string error;
        Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        json result;
        result["entity"] = entity.GetName();
        result["components"] = GetComponentNames(entity);
        return CommandResult::Ok(Json::Serialize(result));
    }

    // -------------------------------------------------------------------------
    // prefab
    // -------------------------------------------------------------------------

    CommandResult CommandProcessor::ExecutePrefab(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("prefab needs a subcommand: instantiate, save");

        const std::string subcommand = ToLower(arguments[0]);

        if (subcommand == "instantiate")
        {
            if (arguments.size() < 2)
                return CommandResult::Error("usage: prefab instantiate <path> [position=x,y,z] [parent=<entity>]");

            Vector3 position(0.0f);
            std::string parentName;
            for (size_t index = 2; index < arguments.size(); ++index)
            {
                std::string value;
                if (TryGetProperty(arguments[index], "position", value))
                {
                    if (!ParseVector3(value, position))
                        return CommandResult::Error("position expects x,y,z");
                }
                else if (TryGetProperty(arguments[index], "parent", value))
                {
                    parentName = value;
                }
            }

            const std::filesystem::path path = VFS::Resolve(arguments[1]);
            if (!FileSystem::Exists(path))
                return CommandResult::Error("prefab file not found: " + path.string());

            const Entity instance = Prefab::Instantiate(*m_Scene, path, position);
            if (!instance)
                return CommandResult::Error("failed to instantiate prefab: " + path.string());

            if (!parentName.empty())
            {
                std::string error;
                const Entity parent = FindEntity(parentName, error);
                if (!parent)
                    return CommandResult::Error(error);
                m_Scene->SetParent(instance, parent);
            }

            m_Dirty = true;

            json result;
            result["name"] = instance.GetName();
            result["uuid"] = m_Scene->GetEntityUUID(instance).ToString();
            return CommandResult::Ok(Json::Serialize(result));
        }

        if (subcommand == "save")
        {
            if (arguments.size() < 3)
                return CommandResult::Error("usage: prefab save <entity> <path>");

            std::string error;
            Entity entity = FindEntity(arguments[1], error);
            if (!entity)
                return CommandResult::Error(error);

            const std::filesystem::path path = VFS::Resolve(arguments[2]);
            if (!FileSystem::CreateDirectories(FileSystem::GetParent(path)))
                return CommandResult::Error("cannot create directory for " + path.string());

            if (!Prefab::Save(entity, path))
                return CommandResult::Error("failed to save prefab: " + path.string());

            return CommandResult::Ok("saved prefab to " + FileSystem::ToGenericString(path));
        }

        return CommandResult::Error("Unknown prefab subcommand '" + arguments[0] + "'");
    }

    // -------------------------------------------------------------------------
    // render
    // -------------------------------------------------------------------------

    CommandResult CommandProcessor::ExecuteRender(const Arguments& arguments)
    {
        if (arguments.empty() || ToLower(arguments[0]) != "screenshot")
            return CommandResult::Error("usage: render screenshot <path.png> [width=160] [height=120]");

        if (arguments.size() < 2)
            return CommandResult::Error("usage: render screenshot <path.png> [width=160] [height=120]");

        const std::filesystem::path outputPath = arguments[1];
        uint32_t width = 160;
        uint32_t height = 120;

        for (size_t index = 2; index < arguments.size(); ++index)
        {
            std::string value;
            if (TryGetProperty(arguments[index], "width", value))
            {
                if (!ParseUInt(value, width) || width == 0)
                    return CommandResult::Error("width expects a positive integer");
            }
            else if (TryGetProperty(arguments[index], "height", value))
            {
                if (!ParseUInt(value, height) || height == 0)
                    return CommandResult::Error("height expects a positive integer");
            }
        }

        if (!m_Scene->GetPrimaryCamera())
            return CommandResult::Error("scene has no primary camera; add a Camera component first");

        if (!FileSystem::CreateDirectories(FileSystem::GetParent(outputPath)))
            return CommandResult::Error("cannot create directory for " + outputPath.string());

        RendererSpec spec;
        spec.Headless = true;
        spec.Width = width;
        spec.Height = height;

        Renderer renderer;
        if (!renderer.Init(spec))
            return CommandResult::Error("failed to initialise the renderer");

        bool rendered = renderer.BeginFrame();
        if (rendered)
        {
            renderer.RenderScene(*m_Scene);
            renderer.EndFrame();
        }

        nvrhi::ITexture* display = renderer.GetDisplayTexture();
        const bool saved = display != nullptr && renderer.SaveTextureToPNG(display, outputPath);
        renderer.Shutdown();

        if (!rendered)
            return CommandResult::Error("the renderer could not start a frame");
        if (!saved)
            return CommandResult::Error("failed to write " + outputPath.string());

        json result;
        result["path"] = FileSystem::ToGenericString(outputPath);
        result["width"] = width;
        result["height"] = height;
        return CommandResult::Ok(Json::Serialize(result));
    }

    // -------------------------------------------------------------------------
    // helpers
    // -------------------------------------------------------------------------

    Entity CommandProcessor::FindEntity(std::string_view nameOrUuid, std::string& outError) const
    {
        if (nameOrUuid.empty())
        {
            outError = "entity name is empty";
            return Entity::Null;
        }

        if (const Entity byName = m_Scene->FindEntityByName(nameOrUuid))
            return byName;

        if (const UUID uuid = UUID::FromString(nameOrUuid); uuid.IsValid())
        {
            if (const Entity byUuid = m_Scene->FindEntityByUUID(uuid))
                return byUuid;
        }

        outError = "entity '" + std::string(nameOrUuid) + "' not found";
        return Entity::Null;
    }

    bool CommandProcessor::AddComponentByName(Entity entity, std::string_view typeName, std::string& outError)
    {
        const std::string type = ToLower(typeName);

        if (type == "transform")
        {
            if (!entity.HasComponent<TransformComponent>())
                entity.AddComponent<TransformComponent>();
        }
        else if (type == "meshrenderer")
        {
            if (!entity.HasComponent<MeshRendererComponent>())
                entity.AddComponent<MeshRendererComponent>();
        }
        else if (type == "camera")
        {
            if (!entity.HasComponent<CameraComponent>())
                entity.AddComponent<CameraComponent>();
        }
        else if (type == "directionallight")
        {
            if (!entity.HasComponent<DirectionalLightComponent>())
                entity.AddComponent<DirectionalLightComponent>();
        }
        else if (type == "pointlight")
        {
            if (!entity.HasComponent<PointLightComponent>())
                entity.AddComponent<PointLightComponent>();
        }
        else if (type == "rigidbody")
        {
            if (!entity.HasComponent<RigidBodyComponent>())
                entity.AddComponent<RigidBodyComponent>();
        }
        else if (type == "boxcollider")
        {
            if (!entity.HasComponent<BoxColliderComponent>())
                entity.AddComponent<BoxColliderComponent>();
        }
        else if (type == "spherecollider")
        {
            if (!entity.HasComponent<SphereColliderComponent>())
                entity.AddComponent<SphereColliderComponent>();
        }
        else if (type == "script")
        {
            if (!entity.HasComponent<ScriptComponent>())
                entity.AddComponent<ScriptComponent>();
        }
        else if (type == "audiosource")
        {
            if (!entity.HasComponent<AudioSourceComponent>())
                entity.AddComponent<AudioSourceComponent>();
        }
        else if (type == "audiolistener")
        {
            if (!entity.HasComponent<AudioListenerComponent>())
                entity.AddComponent<AudioListenerComponent>();
        }
        else
        {
            outError = "unknown component type '" + std::string(typeName) + "'";
            return false;
        }

        return true;
    }

    bool CommandProcessor::ApplyProperties(Entity entity, std::string_view typeName, const Arguments& properties,
        std::string& outError)
    {
        const std::string type = ToLower(typeName);

        if (!IsKnownComponentType(type))
        {
            outError = "unknown component type '" + std::string(typeName) + "'";
            return false;
        }

        if (!HasComponentByName(entity, type))
        {
            outError = "entity '" + entity.GetName() + "' has no " + std::string(typeName) + " component";
            return false;
        }

        auto fail = [&](const std::string& key, const std::string& expected)
        {
            outError = std::string(typeName) + "." + key + " expects " + expected;
            return false;
        };

        for (const std::string& property : properties)
        {
            const size_t separator = property.find('=');
            if (separator == std::string::npos || separator == 0)
            {
                outError = "malformed property '" + property + "', expected key=value";
                return false;
            }

            const std::string key = ToLower(property.substr(0, separator));
            const std::string value = property.substr(separator + 1);

            if (type == "transform")
            {
                auto& transform = entity.GetComponent<TransformComponent>().Local;
                Vector3 vector;
                if (key == "position" || key == "translation")
                {
                    if (!ParseVector3(value, vector))
                        return fail(key, "x,y,z");
                    transform.Translation = vector;
                }
                else if (key == "rotation")
                {
                    if (!ParseVector3(value, vector))
                        return fail(key, "x,y,z (degrees)");
                    transform.Rotation = vector;
                }
                else if (key == "scale")
                {
                    if (!ParseVector3(value, vector))
                        return fail(key, "x,y,z");
                    transform.Scale = vector;
                }
                else
                {
                    outError = "unknown Transform property '" + key + "'";
                    return false;
                }
            }
            else if (type == "meshrenderer")
            {
                auto& mesh = entity.GetComponent<MeshRendererComponent>();
                if (key == "mesh")
                    mesh.MeshPath = value;
                else if (key == "material")
                    mesh.MaterialPath = value;
                else if (key == "primitive")
                {
                    if (!ParseUInt(value, mesh.PrimitiveIndex))
                        return fail(key, "an integer");
                }
                else if (key == "visible" || key == "castshadows" || key == "receiveshadows")
                {
                    bool flag = false;
                    if (!ParseBool(value, flag))
                        return fail(key, "true or false");
                    if (key == "visible")
                        mesh.Visible = flag;
                    else if (key == "castshadows")
                        mesh.CastShadows = flag;
                    else
                        mesh.ReceiveShadows = flag;
                }
                else
                {
                    outError = "unknown MeshRenderer property '" + key + "'";
                    return false;
                }
            }
            else if (type == "camera")
            {
                auto& camera = entity.GetComponent<CameraComponent>();
                float number = 0.0f;
                if (key == "primary" || key == "orthographic")
                {
                    bool flag = false;
                    if (!ParseBool(value, flag))
                        return fail(key, "true or false");
                    if (key == "primary")
                        camera.Primary = flag;
                    else
                        camera.Orthographic = flag;
                }
                else if (key == "fov" || key == "orthographicsize" || key == "near" || key == "far")
                {
                    if (!ParseFloat(value, number))
                        return fail(key, "a number");
                    if (key == "fov")
                        camera.FieldOfView = std::clamp(number, 1.0f, 179.0f);
                    else if (key == "orthographicsize")
                        camera.OrthographicSize = std::max(number, 0.001f);
                    else if (key == "near")
                        camera.NearClip = std::max(number, 0.0001f);
                    else
                        camera.FarClip = std::max(number, camera.NearClip + 0.001f);
                }
                else
                {
                    outError = "unknown Camera property '" + key + "'";
                    return false;
                }
            }
            else if (type == "directionallight")
            {
                auto& light = entity.GetComponent<DirectionalLightComponent>();
                float number = 0.0f;
                if (key == "color")
                {
                    if (!ParseVector3(value, light.Color))
                        return fail(key, "r,g,b");
                }
                else if (key == "intensity" || key == "bias")
                {
                    if (!ParseFloat(value, number))
                        return fail(key, "a number");
                    if (key == "intensity")
                        light.Intensity = std::max(number, 0.0f);
                    else
                        light.ShadowBias = number;
                }
                else if (key == "castshadows")
                {
                    if (!ParseBool(value, light.CastShadows))
                        return fail(key, "true or false");
                }
                else
                {
                    outError = "unknown DirectionalLight property '" + key + "'";
                    return false;
                }
            }
            else if (type == "pointlight")
            {
                auto& light = entity.GetComponent<PointLightComponent>();
                float number = 0.0f;
                if (key == "color")
                {
                    if (!ParseVector3(value, light.Color))
                        return fail(key, "r,g,b");
                }
                else if (key == "intensity" || key == "radius")
                {
                    if (!ParseFloat(value, number))
                        return fail(key, "a number");
                    if (key == "intensity")
                        light.Intensity = std::max(number, 0.0f);
                    else
                        light.Radius = std::max(number, 0.001f);
                }
                else
                {
                    outError = "unknown PointLight property '" + key + "'";
                    return false;
                }
            }
            else if (type == "rigidbody")
            {
                auto& body = entity.GetComponent<RigidBodyComponent>();
                float number = 0.0f;
                if (key == "type")
                {
                    const std::string bodyType = ToLower(value);
                    if (bodyType == "static")
                        body.Type = BodyType::Static;
                    else if (bodyType == "dynamic")
                        body.Type = BodyType::Dynamic;
                    else if (bodyType == "kinematic")
                        body.Type = BodyType::Kinematic;
                    else
                        return fail(key, "static, dynamic or kinematic");
                }
                else if (key == "mass" || key == "restitution" || key == "friction" || key == "lineardamping" ||
                    key == "angulardamping")
                {
                    if (!ParseFloat(value, number))
                        return fail(key, "a number");
                    if (key == "mass")
                        body.Mass = std::max(number, 0.001f);
                    else if (key == "restitution")
                        body.Restitution = std::clamp(number, 0.0f, 1.0f);
                    else if (key == "friction")
                        body.Friction = std::max(number, 0.0f);
                    else if (key == "lineardamping")
                        body.LinearDamping = std::max(number, 0.0f);
                    else
                        body.AngularDamping = std::max(number, 0.0f);
                }
                else if (key == "gravity" || key == "freezerotation")
                {
                    bool flag = false;
                    if (!ParseBool(value, flag))
                        return fail(key, "true or false");
                    if (key == "gravity")
                        body.UseGravity = flag;
                    else
                        body.FreezeRotation = flag;
                }
                else
                {
                    outError = "unknown RigidBody property '" + key + "'";
                    return false;
                }
            }
            else if (type == "boxcollider")
            {
                auto& collider = entity.GetComponent<BoxColliderComponent>();
                if (key == "halfextents")
                {
                    if (!ParseVector3(value, collider.HalfExtents))
                        return fail(key, "x,y,z");
                }
                else if (key == "offset")
                {
                    if (!ParseVector3(value, collider.Offset))
                        return fail(key, "x,y,z");
                }
                else if (key == "trigger")
                {
                    if (!ParseBool(value, collider.IsTrigger))
                        return fail(key, "true or false");
                }
                else
                {
                    outError = "unknown BoxCollider property '" + key + "'";
                    return false;
                }
            }
            else if (type == "spherecollider")
            {
                auto& collider = entity.GetComponent<SphereColliderComponent>();
                if (key == "radius")
                {
                    if (!ParseFloat(value, collider.Radius))
                        return fail(key, "a number");
                    collider.Radius = std::max(collider.Radius, 0.001f);
                }
                else if (key == "offset")
                {
                    if (!ParseVector3(value, collider.Offset))
                        return fail(key, "x,y,z");
                }
                else if (key == "trigger")
                {
                    if (!ParseBool(value, collider.IsTrigger))
                        return fail(key, "true or false");
                }
                else
                {
                    outError = "unknown SphereCollider property '" + key + "'";
                    return false;
                }
            }
            else if (type == "script")
            {
                auto& script = entity.GetComponent<ScriptComponent>();
                if (key == "script" || key == "path")
                    script.ScriptPath = value;
                else if (key == "enabled")
                {
                    if (!ParseBool(value, script.Enabled))
                        return fail(key, "true or false");
                }
                else
                {
                    outError = "unknown Script property '" + key + "'";
                    return false;
                }
            }
            else if (type == "audiosource")
            {
                auto& audio = entity.GetComponent<AudioSourceComponent>();
                float number = 0.0f;
                if (key == "clip")
                    audio.ClipPath = value;
                else if (key == "volume" || key == "pitch" || key == "spatialblend" || key == "mindistance" ||
                    key == "maxdistance")
                {
                    if (!ParseFloat(value, number))
                        return fail(key, "a number");
                    if (key == "volume")
                        audio.Volume = std::clamp(number, 0.0f, 1.0f);
                    else if (key == "pitch")
                        audio.Pitch = std::max(number, 0.01f);
                    else if (key == "spatialblend")
                        audio.SpatialBlend = std::clamp(number, 0.0f, 1.0f);
                    else if (key == "mindistance")
                        audio.MinDistance = std::max(number, 0.0f);
                    else
                        audio.MaxDistance = std::max(number, audio.MinDistance);
                }
                else if (key == "loop" || key == "playonstart")
                {
                    bool flag = false;
                    if (!ParseBool(value, flag))
                        return fail(key, "true or false");
                    if (key == "loop")
                        audio.Loop = flag;
                    else
                        audio.PlayOnStart = flag;
                }
                else
                {
                    outError = "unknown AudioSource property '" + key + "'";
                    return false;
                }
            }
            else if (type == "audiolistener")
            {
                if (key == "primary")
                {
                    if (!ParseBool(value, entity.GetComponent<AudioListenerComponent>().Primary))
                        return fail(key, "true or false");
                }
                else
                {
                    outError = "unknown AudioListener property '" + key + "'";
                    return false;
                }
            }
            else
            {
                outError = "unknown component type '" + std::string(typeName) + "'";
                return false;
            }
        }

        return true;
    }
}
