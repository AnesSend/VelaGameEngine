#include "Vela/Cli/CommandProcessor.h"

#include "Vela/Game/GameExporter.h"
#include "Vela/Game/PlaySession.h"
#include "Vela/Scene/ComponentProperties.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"
#include "Vela/Core/Log.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Renderer.h"
#include "Vela/Scene/ScenePicking.h"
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
  scene pick <x,y,z> <dx,dy,dz>           Pick the nearest mesh along a ray and print it as JSON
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
  physics info                            Play mode summary (bodies, steps, gravity) as JSON
  physics raycast <x,y,z> <dx,dy,dz> <max>  Cast a ray and print the closest hit as JSON
  physics gravity [x,y,z]                 Read or set world gravity
  physics step [count]                    Advance the simulation by fixed steps
  script list                             Print running script instances as JSON
  script start <entity>                   Start the entity's script now
  script stop <entity>                    Stop the entity's script
  script run <path>                       Execute a script file once
  simulate <seconds>                      Run scripts and physics for a number of seconds
  export [output=<dir>] [name=<name>] [width=<px>] [height=<px>]
                                          Cook the saved scene into a runnable folder
  help

<entity> is an entity name or its UUID. Component types: Transform, MeshRenderer, Camera,
DirectionalLight, PointLight, RigidBody, BoxCollider, SphereCollider, Script, AudioSource,
AudioListener. Scene and prefab paths resolve against the asset root (Assets/), while screenshot
paths are plain filesystem paths relative to the working directory.
physics, script and simulate enter play mode: scripts run and physics steps until the scene is
replaced with scene new or scene open.
export writes the runtime executable, the assets the scene reaches and a game.velaconfig the
runtime reads when it starts without arguments; the output folder defaults to
Exports/<scene name> and needs the scene to be saved first.)";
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
        if (verb == "physics")
            return ExecutePhysics(rest);
        if (verb == "script")
            return ExecuteScriptCommand(rest);
        if (verb == "simulate")
            return ExecuteSimulate(rest);
        if (verb == "export")
            return ExecuteExport(rest);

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
        if (subcommand == "pick")
            return ExecuteScenePick(rest);

        return CommandResult::Error("Unknown scene subcommand '" + arguments[0] + "'");
    }

    CommandResult CommandProcessor::ExecuteSceneNew(const Arguments& arguments)
    {
        const std::string name = arguments.empty() ? "Untitled" : arguments[0];
        ReplaceScene(CreateScope<Scene>(name));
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

        ReplaceScene(std::move(scene));
        m_ScenePath = FileSystem::ToGenericString(path);
        m_Dirty = false;
        return CommandResult::Ok("loaded scene '" + m_Scene->GetName() + "' with " +
            std::to_string(m_Scene->GetEntityCount()) + " entities");
    }

    CommandResult CommandProcessor::ExecuteScenePick(const Arguments& arguments)
    {
        if (arguments.size() < 2)
            return CommandResult::Error("usage: scene pick <x,y,z> <dx,dy,dz>");

        Ray ray;
        if (!ParseVector3(arguments[0], ray.Origin) || !ParseVector3(arguments[1], ray.Direction))
            return CommandResult::Error("pick expects an origin and a direction like 0,1,5 0,0,-1");

        if (glm::length2(ray.Direction) < Epsilon)
            return CommandResult::Error("pick direction must not be zero");

        ray.Direction = glm::normalize(ray.Direction);

        json result;
        const std::optional<Picking::Hit> hit = Picking::RaycastScene(*m_Scene, ray);
        result["hit"] = hit.has_value();
        if (hit)
        {
            result["entity"] = m_Scene->GetEntityName(hit->Entity);
            result["uuid"] = m_Scene->GetEntityUUID(hit->Entity).ToString();
            result["distance"] = hit->Distance;
            result["position"] = json::array({hit->Position.x, hit->Position.y, hit->Position.z});
        }

        return CommandResult::Ok(Json::Serialize(result));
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

        if (!Properties::RemoveComponent(*m_Scene, entity, arguments[1], error))
            return CommandResult::Error(error);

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
    // physics, scripts and simulation
    // -------------------------------------------------------------------------

    // Play mode is shared by the physics, script and simulate commands: the first
    // one starts it, and every later command sees the same running world.
    PlaySession& CommandProcessor::GetPlaySession()
    {
        if (!m_Session || m_SessionScene != m_Scene.get())
        {
            m_Session = CreateScope<PlaySession>(*m_Scene);
            m_SessionScene = m_Scene.get();
        }

        if (!m_Session->IsPlaying())
            m_Session->Start();

        return *m_Session;
    }

    void CommandProcessor::ReplaceScene(Scope<Scene> scene)
    {
        // The play session holds a reference to the scene, so it has to go first.
        ResetPlaySession();
        m_Scene = std::move(scene);
    }

    void CommandProcessor::ResetPlaySession()
    {
        m_Session.reset();
        m_SessionScene = nullptr;
    }

    CommandResult CommandProcessor::ExecutePhysics(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("physics needs a subcommand: info, raycast, gravity, step");

        const std::string subcommand = ToLower(arguments[0]);
        const Arguments rest(arguments.begin() + 1, arguments.end());

        if (subcommand == "info")
            return ExecutePhysicsInfo();
        if (subcommand == "raycast")
            return ExecutePhysicsRaycast(rest);
        if (subcommand == "gravity")
            return ExecutePhysicsGravity(rest);
        if (subcommand == "step")
            return ExecutePhysicsStep(rest);

        return CommandResult::Error("Unknown physics subcommand '" + arguments[0] + "'");
    }

    CommandResult CommandProcessor::ExecutePhysicsInfo()
    {
        PlaySession& session = GetPlaySession();
        const PhysicsWorld& physics = session.GetPhysics();

        json info;
        info["bodies"] = physics.GetBodyCount();
        info["steps"] = physics.GetStepCount();
        info["ticks"] = session.GetTickCount();
        info["gravity"] = VectorToJson(physics.GetGravity());
        info["scripts"] = session.GetScripts().GetInstanceCount();
        return CommandResult::Ok(Json::Serialize(info));
    }

    CommandResult CommandProcessor::ExecutePhysicsRaycast(const Arguments& arguments)
    {
        if (arguments.size() < 3)
            return CommandResult::Error("usage: physics raycast <x,y,z> <dx,dy,dz> <maxDistance>");

        Vector3 origin(0.0f);
        Vector3 direction(0.0f);
        float maxDistance = 0.0f;

        if (!ParseVector3(arguments[0], origin))
            return CommandResult::Error("origin expects x,y,z");
        if (!ParseVector3(arguments[1], direction))
            return CommandResult::Error("direction expects dx,dy,dz");
        if (!ParseFloat(arguments[2], maxDistance) || maxDistance <= 0.0f)
            return CommandResult::Error("maxDistance expects a positive number");

        const PhysicsWorld& physics = GetPlaySession().GetPhysics();

        json result;
        RaycastHit hit;
        result["hit"] = physics.Raycast(origin, direction, maxDistance, hit);
        if (result["hit"].get<bool>())
        {
            result["entity"] = hit.HitEntity ? hit.HitEntity.GetName() : "";
            result["uuid"] = hit.HitEntity ? hit.HitEntity.GetUUID().ToString() : "";
            result["distance"] = hit.Distance;
            result["position"] = VectorToJson(hit.Position);
            result["normal"] = VectorToJson(hit.Normal);
        }

        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecutePhysicsGravity(const Arguments& arguments)
    {
        PlaySession& session = GetPlaySession();

        if (!arguments.empty())
        {
            Vector3 gravity(0.0f);
            if (!ParseVector3(arguments[0], gravity))
                return CommandResult::Error("gravity expects x,y,z");
            session.GetPhysics().SetGravity(gravity);
        }

        json result;
        result["gravity"] = VectorToJson(session.GetPhysics().GetGravity());
        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecutePhysicsStep(const Arguments& arguments)
    {
        uint32_t steps = 1;
        if (!arguments.empty() && (!ParseUInt(arguments[0], steps) || steps == 0 || steps > 100000))
            return CommandResult::Error("steps expects a positive integer");

        PlaySession& session = GetPlaySession();
        session.StepFixed(steps);

        json result;
        result["steps"] = steps;
        result["ticks"] = session.GetTickCount();
        result["bodies"] = session.GetPhysics().GetBodyCount();
        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecuteScriptCommand(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("script needs a subcommand: list, start, stop, run");

        const std::string subcommand = ToLower(arguments[0]);
        const Arguments rest(arguments.begin() + 1, arguments.end());

        if (subcommand == "list")
            return ExecuteScriptList();
        if (subcommand == "start")
            return ExecuteScriptStart(rest);
        if (subcommand == "stop")
            return ExecuteScriptStop(rest);
        if (subcommand == "run")
            return ExecuteScriptRun(rest);

        return CommandResult::Error("Unknown script subcommand '" + arguments[0] + "'");
    }

    CommandResult CommandProcessor::ExecuteScriptList()
    {
        PlaySession& session = GetPlaySession();

        json scripts = json::array();
        for (const ScriptInstanceInfo& instance : session.GetScripts().GetInstances())
        {
            const Entity entity = m_Scene->FindEntityByUUID(instance.Entity);

            json item;
            item["entity"] = entity ? entity.GetName() : "";
            item["uuid"] = instance.Entity.ToString();
            item["path"] = instance.Path;
            item["failed"] = instance.Failed;
            scripts.push_back(item);
        }

        json result;
        result["count"] = scripts.size();
        result["scripts"] = scripts;
        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecuteScriptStart(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: script start <entity>");

        std::string error;
        const Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        if (!GetPlaySession().GetScripts().StartEntity(entity, error))
            return CommandResult::Error(error);

        return CommandResult::Ok("started script on '" + entity.GetName() + "'");
    }

    CommandResult CommandProcessor::ExecuteScriptStop(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: script stop <entity>");

        std::string error;
        const Entity entity = FindEntity(arguments[0], error);
        if (!entity)
            return CommandResult::Error(error);

        GetPlaySession().GetScripts().StopEntity(entity);
        return CommandResult::Ok("stopped script on '" + entity.GetName() + "'");
    }

    CommandResult CommandProcessor::ExecuteScriptRun(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: script run <path>");

        std::string error;
        if (!GetPlaySession().GetScripts().RunFile(arguments[0], error))
            return CommandResult::Error(error);

        return CommandResult::Ok("ran script " + arguments[0]);
    }

    CommandResult CommandProcessor::ExecuteSimulate(const Arguments& arguments)
    {
        if (arguments.empty())
            return CommandResult::Error("usage: simulate <seconds>");

        float seconds = 0.0f;
        if (!ParseFloat(arguments[0], seconds) || seconds <= 0.0f || seconds > 600.0f)
            return CommandResult::Error("seconds expects a number between 0 and 600");

        PlaySession& session = GetPlaySession();
        const uint32_t steps = static_cast<uint32_t>(std::lround(seconds / PlaySession::FixedTimeStep));
        session.StepFixed(steps);

        size_t failedScripts = 0;
        for (const ScriptInstanceInfo& instance : session.GetScripts().GetInstances())
            failedScripts += instance.Failed ? 1 : 0;

        json result;
        const double simulatedSeconds = static_cast<double>(steps) * static_cast<double>(PlaySession::FixedTimeStep);
        result["seconds"] = std::round(simulatedSeconds * 10000.0) / 10000.0;
        result["steps"] = steps;
        result["ticks"] = session.GetTickCount();
        result["entities"] = m_Scene->GetEntityCount();
        result["bodies"] = session.GetPhysics().GetBodyCount();
        result["scripts"] = session.GetScripts().GetInstanceCount();
        result["failedScripts"] = failedScripts;
        return CommandResult::Ok(Json::Serialize(result));
    }

    CommandResult CommandProcessor::ExecuteExport(const Arguments& arguments)
    {
        if (m_ScenePath.empty())
            return CommandResult::Error("save the scene before exporting; export packages the file on disk");

        GameExportOptions options;
        options.ScenePath = m_ScenePath;

        std::string output;
        for (const std::string& argument : arguments)
        {
            std::string value;
            if (TryGetProperty(argument, "output", value))
                output = value;
            else if (TryGetProperty(argument, "name", value))
                options.GameName = value;
            else if (TryGetProperty(argument, "width", value))
            {
                if (!ParseUInt(value, options.WindowWidth))
                    return CommandResult::Error("width expects a pixel count");
            }
            else if (TryGetProperty(argument, "height", value))
            {
                if (!ParseUInt(value, options.WindowHeight))
                    return CommandResult::Error("height expects a pixel count");
            }
            else if (output.empty())
                output = argument;
            else
                return CommandResult::Error("unexpected argument '" + argument + "'");
        }

        if (output.empty())
            output = "Exports/" + m_Scene->GetName();

        options.OutputDirectory = output;

        const GameExporter exporter;
        const GameExportResult exportResult = exporter.Export(options);
        if (!exportResult.Success)
            return CommandResult::Error("export failed: " + exportResult.Message);

        return CommandResult::Ok(exportResult.Message);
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
        return Properties::AddComponent(*m_Scene, entity, typeName, outError);
    }

    bool CommandProcessor::ApplyProperties(Entity entity, std::string_view typeName, const Arguments& properties,
        std::string& outError)
    {
        for (const std::string& property : properties)
        {
            const size_t separator = property.find('=');
            if (separator == std::string::npos || separator == 0)
            {
                outError = "malformed property '" + property + "', expected key=value";
                return false;
            }

            const std::string key = property.substr(0, separator);
            const std::string value = property.substr(separator + 1);
            if (!Properties::SetPropertyFromString(*m_Scene, entity, typeName, key, value, outError))
                return false;
        }

        return true;
    }
}
