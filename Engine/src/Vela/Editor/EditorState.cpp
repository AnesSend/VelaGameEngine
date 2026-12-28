#include "VelaPch.h"

#include "Vela/Editor/EditorState.h"

#include "Vela/Game/GameExporter.h"
#include "Vela/Scene/ScenePicking.h"
#include "Vela/Scene/SceneSerializer.h"

namespace Vela
{
    EditorState::EditorState()
    {
        m_Commands.Execute("scene new Untitled");
        Log("Vela editor ready. Ctrl+S saves, Ctrl+Z undoes, Space toggles play mode.");
    }

    EditorState::~EditorState() = default;

    std::string EditorState::SerializeScene() const
    {
        SceneSerializer serializer(const_cast<Scene&>(m_Commands.GetScene()));
        return serializer.SerializeToString();
    }

    bool EditorState::Execute(std::string_view commandLine)
    {
        const std::string before = SerializeScene();
        const uint64_t versionBefore = m_Commands.GetScene().GetChangeVersion();

        const Cli::CommandResult result = m_Commands.Execute(commandLine);
        const bool mutated = m_Commands.GetScene().GetChangeVersion() != versionBefore;

        // A command that replaced the scene also dropped the play session.
        if (m_Playing && m_Commands.GetActivePlaySession() == nullptr)
            m_Playing = false;

        if (!result.Output.empty())
            Log(result.Output, !result.Success);

        if (mutated && result.Success && !m_UndoGroupOpen)
        {
            m_Undo.push_back({before, std::string(commandLine)});
            m_UndoLabel = std::string(commandLine);
            m_Redo.clear();
            m_RedoLabel.clear();
            TrimHistory(m_Undo);
        }

        return result.Success;
    }

    void EditorState::Log(std::string text, bool isError)
    {
        if (text.empty())
            return;

        m_Console.push_back({std::move(text), isError});
        if (m_Console.size() > MaxConsoleEntries)
            m_Console.erase(m_Console.begin(), m_Console.begin() + (m_Console.size() - MaxConsoleEntries));
    }

    void EditorState::ClearConsole()
    {
        m_Console.clear();
    }

    Entity EditorState::GetSelected() const
    {
        if (!m_Selected.IsValid())
            return Entity{};

        return m_Commands.GetScene().FindEntityByUUID(m_Selected);
    }

    void EditorState::Select(Entity entity)
    {
        m_Selected = entity.IsValid() ? m_Commands.GetScene().GetEntityUUID(entity) : UUID(0);
    }

    bool EditorState::Play()
    {
        if (m_Playing)
            return true;

        PlaySession& session = m_Commands.GetPlaySession();
        session.SetRestoreOnStop(true);
        m_Playing = session.Start();
        if (m_Playing)
            Log("Playing '" + m_Commands.GetScene().GetName() + "'");
        else
            Log("Failed to enter play mode", true);

        return m_Playing;
    }

    void EditorState::Stop()
    {
        if (!m_Playing)
            return;

        m_Commands.ResetPlaySession();
        m_Playing = false;
        Log("Stopped play mode; the scene is back to its authored state");
    }

    bool EditorState::TogglePlay()
    {
        if (m_Playing)
        {
            Stop();
            return false;
        }

        return Play();
    }

    Entity EditorState::CreateEntity(std::string_view name)
    {
        PushUndo("create entity");
        Scene& scene = m_Commands.GetScene();
        const Entity entity = scene.CreateEntity(name);
        Select(entity);
        return entity;
    }

    Entity EditorState::CreateChildEntity(std::string_view name)
    {
        const Entity parent = GetSelected();
        const Entity entity = CreateEntity(name);
        if (parent.IsValid())
            m_Commands.GetScene().SetParent(entity, parent);

        return entity;
    }

    bool EditorState::DeleteSelected()
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
            return false;

        PushUndo("delete entity");
        m_Commands.GetScene().DestroyEntity(entity);
        ClearSelection();
        return true;
    }

    bool EditorState::RenameSelected(std::string_view name)
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid() || name.empty())
            return false;

        PushUndo("rename entity");
        m_Commands.GetScene().SetEntityName(entity, std::string(name));
        return true;
    }

    bool EditorState::AddComponent(std::string_view type)
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
        {
            Log("Select an entity first", true);
            return false;
        }

        PushUndo(std::string("add ") + Properties::GetDisplayName(type));

        std::string error;
        if (!Properties::AddComponent(m_Commands.GetScene(), entity, type, error))
        {
            Log(error, true);
            return false;
        }

        Log("Added " + Properties::GetDisplayName(type) + " to " + m_Commands.GetScene().GetEntityName(entity));
        return true;
    }

    bool EditorState::RemoveComponent(std::string_view type)
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
            return false;

        PushUndo(std::string("remove ") + Properties::GetDisplayName(type));

        std::string error;
        if (!Properties::RemoveComponent(m_Commands.GetScene(), entity, type, error))
        {
            Log(error, true);
            return false;
        }

        return true;
    }

    bool EditorState::HasComponent(std::string_view type) const
    {
        const Entity entity = GetSelected();
        return entity.IsValid() && Properties::HasComponent(m_Commands.GetScene(), entity, type);
    }

    bool EditorState::GetProperty(std::string_view type, std::string_view property, PropertyValue& outValue) const
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
            return false;

        return Properties::GetProperty(m_Commands.GetScene(), entity, type, property, outValue);
    }

    bool EditorState::SetProperty(std::string_view type, std::string_view property, const PropertyValue& value)
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
            return false;

        PushUndo(std::string("set ") + Properties::GetDisplayName(type) + "." + std::string(property));

        std::string error;
        if (!Properties::SetProperty(m_Commands.GetScene(), entity, type, property, value, error))
        {
            Log(error, true);
            return false;
        }

        return true;
    }

    Entity EditorState::PickEntity(const Ray& ray)
    {
        const std::optional<Picking::Hit> hit = Picking::RaycastScene(GetScene(), ray);
        if (!hit)
        {
            ClearSelection();
            return Entity();
        }

        Select(hit->Entity);
        return hit->Entity;
    }

    bool EditorState::SetSelectedWorldTransform(const Matrix4& world)
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
            return false;

        m_Commands.GetScene().SetWorldTransform(entity, world);
        return true;
    }

    Matrix4 EditorState::GetSelectedWorldTransform() const
    {
        const Entity entity = GetSelected();
        if (!entity.IsValid())
            return Matrix4(1.0f);

        return m_Commands.GetScene().GetWorldTransform(entity);
    }

    bool EditorState::ExportGame(const std::filesystem::path& outputDirectory)
    {
        if (IsPlaying())
            Stop();

        if (GetScenePath().empty())
        {
            Log("Export needs a saved scene: File > Save first", true);
            return false;
        }

        GameExportOptions options;
        options.ScenePath = GetScenePath();
        options.OutputDirectory = outputDirectory;

        const GameExporter exporter;
        const GameExportResult result = exporter.Export(options);
        Log(result.Message, !result.Success);
        return result.Success;
    }

    bool EditorState::NewScene(std::string_view name)
    {
        if (IsPlaying())
            Stop();

        const bool ok = Execute("scene new " + std::string(name));
        if (ok)
        {
            m_Undo.clear();
            m_Redo.clear();
            ClearSelection();
        }

        return ok;
    }

    bool EditorState::OpenScene(const std::filesystem::path& path)
    {
        if (IsPlaying())
            Stop();

        const bool ok = Execute("scene open " + path.string());
        if (ok)
        {
            m_Undo.clear();
            m_Redo.clear();
            ClearSelection();
        }

        return ok;
    }

    bool EditorState::SaveScene()
    {
        if (m_Commands.GetScenePath().empty())
            return false;

        return Execute("scene save");
    }

    bool EditorState::SaveSceneAs(const std::filesystem::path& path)
    {
        return Execute("scene save " + path.string());
    }

    const char* EditorState::GetGizmoModeName(GizmoMode mode)
    {
        switch (mode)
        {
            case GizmoMode::Translate: return "Translate";
            case GizmoMode::Rotate: return "Rotate";
            case GizmoMode::Scale: return "Scale";
        }

        return "Translate";
    }

    bool EditorState::Undo()
    {
        if (m_Undo.empty())
            return false;

        HistoryEntry entry = std::move(m_Undo.back());
        m_Undo.pop_back();

        const std::string current = SerializeScene();
        if (!RestoreSnapshot(entry.Snapshot))
        {
            Log("Failed to restore the scene for undo", true);
            return false;
        }

        m_Redo.push_back({current, entry.Label});
        m_RedoLabel = entry.Label;
        m_UndoLabel = m_Undo.empty() ? std::string() : m_Undo.back().Label;
        TrimHistory(m_Redo);
        Log("Undo: " + entry.Label);
        return true;
    }

    bool EditorState::Redo()
    {
        if (m_Redo.empty())
            return false;

        HistoryEntry entry = std::move(m_Redo.back());
        m_Redo.pop_back();

        const std::string current = SerializeScene();
        if (!RestoreSnapshot(entry.Snapshot))
        {
            Log("Failed to restore the scene for redo", true);
            return false;
        }

        m_Undo.push_back({current, entry.Label});
        m_UndoLabel = entry.Label;
        m_RedoLabel = m_Redo.empty() ? std::string() : m_Redo.back().Label;
        TrimHistory(m_Undo);
        Log("Redo: " + entry.Label);
        return true;
    }

    void EditorState::BeginUndoGroup(std::string_view label)
    {
        if (m_UndoGroupOpen)
            return;

        m_UndoGroupOpen = true;
        m_UndoGroupSnapshot = SerializeScene();
        m_UndoGroupLabel = std::string(label);
    }

    void EditorState::EndUndoGroup()
    {
        if (!m_UndoGroupOpen)
            return;

        m_UndoGroupOpen = false;
        const bool changed = SerializeScene() != m_UndoGroupSnapshot;
        if (changed)
        {
            m_Undo.push_back({m_UndoGroupSnapshot, m_UndoGroupLabel});
            m_UndoLabel = m_UndoGroupLabel;
            m_Redo.clear();
            m_RedoLabel.clear();
            TrimHistory(m_Undo);
        }

        m_UndoGroupSnapshot.clear();
        m_UndoGroupLabel.clear();
    }

    void EditorState::PushUndo(std::string_view label)
    {
        if (m_UndoGroupOpen)
            return;

        m_Undo.push_back({SerializeScene(), std::string(label)});
        m_UndoLabel = std::string(label);
        m_Redo.clear();
        m_RedoLabel.clear();
        TrimHistory(m_Undo);
    }

    void EditorState::PushRedo(std::string_view label)
    {
        m_Redo.push_back({SerializeScene(), std::string(label)});
        TrimHistory(m_Redo);
    }

    bool EditorState::RestoreSnapshot(const std::string& snapshot)
    {
        SceneSerializer serializer(m_Commands.GetScene());
        if (!serializer.DeserializeFromString(snapshot))
            return false;

        // Play mode would hold pointers into the destroyed scene.
        if (m_Playing)
        {
            m_Commands.ResetPlaySession();
            m_Playing = false;
        }

        return true;
    }

    void EditorState::TrimHistory(std::deque<HistoryEntry>& history)
    {
        while (history.size() > MaxHistoryEntries)
            history.pop_front();
    }
}
