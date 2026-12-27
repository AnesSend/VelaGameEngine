#pragma once

#include "Vela/Cli/CommandProcessor.h"
#include "Vela/Core/UUID.h"
#include "Vela/Game/PlaySession.h"
#include "Vela/Math/Math.h"
#include "Vela/Scene/ComponentProperties.h"
#include "Vela/Scene/Scene.h"

#include <deque>

namespace Vela
{
    // Everything the editor panels talk to. It holds no UI code so the editor's
    // behaviour can be tested headlessly, and it mutates the scene through the
    // same ComponentProperties and command layer the CLI uses, so a field that
    // works in one works in the other.
    class EditorState
    {
    public:
        struct ConsoleEntry
        {
            std::string Text;
            bool IsError = false;
        };

        enum class GizmoMode
        {
            Translate = 0,
            Rotate,
            Scale
        };

        EditorState();
        ~EditorState();

        Cli::CommandProcessor& GetCommands() { return m_Commands; }
        Scene& GetScene() { return m_Commands.GetScene(); }
        const Scene& GetScene() const { return m_Commands.GetScene(); }

        // Runs a command line and echoes the result into the console.
        bool Execute(std::string_view commandLine);
        const std::vector<ConsoleEntry>& GetConsole() const { return m_Console; }
        void ClearConsole();
        void Log(std::string text, bool isError = false);

        // Selection is kept as a UUID so it survives undo, redo and the scene
        // reload that happens when play mode stops.
        Entity GetSelected() const;
        UUID GetSelectedUUID() const { return m_Selected; }
        void Select(Entity entity);
        void Select(UUID uuid) { m_Selected = uuid; }
        void ClearSelection() { m_Selected = UUID(0); }

        bool IsPlaying() const { return m_Playing; }
        bool Play();
        void Stop();
        bool TogglePlay();

        Entity CreateEntity(std::string_view name = "Entity");
        Entity CreateChildEntity(std::string_view name = "Entity");
        bool DeleteSelected();
        bool RenameSelected(std::string_view name);
        bool AddComponent(std::string_view type);
        bool RemoveComponent(std::string_view type);

        // Selects the nearest mesh under the ray. Returns the invalid entity when
        // the ray hits nothing, which the editor treats as "clear the selection".
        Entity PickEntity(const Ray& ray);

        bool HasComponent(std::string_view type) const;
        bool GetProperty(std::string_view type, std::string_view property, PropertyValue& outValue) const;
        bool SetProperty(std::string_view type, std::string_view property, const PropertyValue& value);
        // Used by the viewport gizmo; decomposes into the entity's local transform.
        bool SetSelectedWorldTransform(const Matrix4& world);
        Matrix4 GetSelectedWorldTransform() const;

        bool NewScene(std::string_view name = "Untitled");
        bool OpenScene(const std::filesystem::path& path);
        bool SaveScene();
        bool SaveSceneAs(const std::filesystem::path& path);
        const std::string& GetScenePath() const { return m_Commands.GetScenePath(); }
        // Cooks the saved scene into a runnable folder; the console reports the result.
        bool ExportGame(const std::filesystem::path& outputDirectory);
        bool IsDirty() const { return m_Commands.IsDirty(); }

        // Undo and redo keep whole scene snapshots. Snapshots are small for the
        // scenes an editor session touches and they cannot desynchronise.
        bool Undo();
        bool Redo();
        bool CanUndo() const { return !m_Undo.empty(); }
        bool CanRedo() const { return !m_Redo.empty(); }
        const std::string& GetUndoLabel() const { return m_UndoLabel; }
        const std::string& GetRedoLabel() const { return m_RedoLabel; }
        // A gizmo drag pushes a single undo entry for the whole drag.
        void BeginUndoGroup(std::string_view label);
        void EndUndoGroup();
        bool IsUndoGroupOpen() const { return m_UndoGroupOpen; }

        GizmoMode GetGizmoMode() const { return m_GizmoMode; }
        void SetGizmoMode(GizmoMode mode) { m_GizmoMode = mode; }
        static const char* GetGizmoModeName(GizmoMode mode);

        static constexpr size_t MaxConsoleEntries = 500;
        static constexpr size_t MaxHistoryEntries = 32;

    private:
        struct HistoryEntry
        {
            std::string Snapshot;
            std::string Label;
        };

        std::string SerializeScene() const;
        void PushUndo(std::string_view label);
        void PushRedo(std::string_view label);
        bool RestoreSnapshot(const std::string& snapshot);
        void TrimHistory(std::deque<HistoryEntry>& history);

        Cli::CommandProcessor m_Commands;
        std::vector<ConsoleEntry> m_Console;
        UUID m_Selected{0};
        bool m_Playing = false;
        GizmoMode m_GizmoMode = GizmoMode::Translate;

        std::deque<HistoryEntry> m_Undo;
        std::deque<HistoryEntry> m_Redo;
        std::string m_UndoLabel;
        std::string m_RedoLabel;

        std::string m_UndoGroupSnapshot;
        std::string m_UndoGroupLabel;
        bool m_UndoGroupOpen = false;
    };
}
