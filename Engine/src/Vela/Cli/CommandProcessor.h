#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Scene/Scene.h"

#include <string>
#include <string_view>
#include <vector>

namespace Vela
{
    class PlaySession;
}

namespace Vela::Cli
{
    // Outcome of one command. Data commands answer with JSON in `Output` so agents can
    // parse the result, state changing commands answer with a short human message.
    struct CommandResult
    {
        bool Success = false;
        std::string Output;

        static CommandResult Ok(std::string output = {})
        {
            CommandResult result;
            result.Success = true;
            result.Output = std::move(output);
            return result;
        }

        static CommandResult Error(std::string message)
        {
            CommandResult result;
            result.Success = false;
            result.Output = std::move(message);
            return result;
        }
    };

    // Line oriented command surface over a scene. The editor UI and the VelaCli
    // executable both drive the engine through this class, so every authoring
    // operation an agent needs is available without a graphical session.
    //
    // Syntax: `verb noun [arguments]`, arguments are positional or `key=value`.
    class CommandProcessor
    {
    public:
        CommandProcessor();
        ~CommandProcessor();

        CommandProcessor(const CommandProcessor&) = delete;
        CommandProcessor& operator=(const CommandProcessor&) = delete;

        // Runs a single command line. Blank lines and `#` comments succeed silently.
        CommandResult Execute(std::string_view line);

        // Runs newline separated commands, stopping at the first failure.
        CommandResult ExecuteScript(std::string_view script);

        Scene& GetScene() { return *m_Scene; }
        const Scene& GetScene() const { return *m_Scene; }
        const std::string& GetScenePath() const { return m_ScenePath; }
        bool IsDirty() const { return m_Dirty; }

        // Play mode is created on demand the first time a physics, script or
        // simulate command runs, and dropped whenever the scene is replaced.
        PlaySession& GetPlaySession();
        // Null until something entered play mode; the editor uses it to notice
        // that a command replaced the scene under its feet.
        PlaySession* GetActivePlaySession() const { return m_Session.get(); }
        void ResetPlaySession();
        // Installs a new scene, tearing the play session down first.
        void ReplaceScene(Scope<Scene> scene);

        static const char* GetHelpText();

    private:
        using Arguments = std::vector<std::string>;

        CommandResult ExecuteScene(const Arguments& arguments);
        CommandResult ExecuteEntity(const Arguments& arguments);
        CommandResult ExecuteComponent(const Arguments& arguments);
        CommandResult ExecutePrefab(const Arguments& arguments);
        CommandResult ExecuteRender(const Arguments& arguments);
        CommandResult ExecutePhysics(const Arguments& arguments);
        CommandResult ExecuteScriptCommand(const Arguments& arguments);
        CommandResult ExecuteSimulate(const Arguments& arguments);
        CommandResult ExecuteExport(const Arguments& arguments);

        CommandResult ExecutePhysicsInfo();
        CommandResult ExecutePhysicsRaycast(const Arguments& arguments);
        CommandResult ExecutePhysicsGravity(const Arguments& arguments);
        CommandResult ExecutePhysicsStep(const Arguments& arguments);

        CommandResult ExecuteScriptList();
        CommandResult ExecuteScriptStart(const Arguments& arguments);
        CommandResult ExecuteScriptStop(const Arguments& arguments);
        CommandResult ExecuteScriptRun(const Arguments& arguments);

        CommandResult ExecuteSceneNew(const Arguments& arguments);
        CommandResult ExecuteSceneOpen(const Arguments& arguments);
        CommandResult ExecuteSceneSave(const Arguments& arguments);
        CommandResult ExecuteSceneInfo();
        CommandResult ExecuteSceneValidate();
        CommandResult ExecuteSceneEnvironment(const Arguments& arguments);
        CommandResult ExecuteScenePick(const Arguments& arguments);

        CommandResult ExecuteEntityCreate(const Arguments& arguments);
        CommandResult ExecuteEntityList();
        CommandResult ExecuteEntityInfo(const Arguments& arguments);
        CommandResult ExecuteEntityRename(const Arguments& arguments);
        CommandResult ExecuteEntityDestroy(const Arguments& arguments);
        CommandResult ExecuteEntityParent(const Arguments& arguments);

        CommandResult ExecuteComponentAdd(const Arguments& arguments);
        CommandResult ExecuteComponentRemove(const Arguments& arguments);
        CommandResult ExecuteComponentSet(const Arguments& arguments);
        CommandResult ExecuteComponentList(const Arguments& arguments);

        Entity FindEntity(std::string_view nameOrUuid, std::string& outError) const;
        bool ApplyProperties(Entity entity, std::string_view typeName, const Arguments& properties,
            std::string& outError);
        bool AddComponentByName(Entity entity, std::string_view typeName, std::string& outError);

        Scope<Scene> m_Scene;
        Scope<PlaySession> m_Session;
        Scene* m_SessionScene = nullptr;
        std::string m_ScenePath;
        bool m_Dirty = false;
    };
}
