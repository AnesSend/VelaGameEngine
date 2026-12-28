#include "GizmoController.h"

#include "Vela/Editor/EditorState.h"

#include "ImGuizmo.h"

#include <string>

namespace Vela
{
    namespace
    {
        ImGuizmo::OPERATION ToOperation(EditorState::GizmoMode mode)
        {
            switch (mode)
            {
            case EditorState::GizmoMode::Rotate:
                return ImGuizmo::ROTATE;
            case EditorState::GizmoMode::Scale:
                return ImGuizmo::SCALE;
            case EditorState::GizmoMode::Translate:
                break;
            }

            return ImGuizmo::TRANSLATE;
        }
    }

    void GizmoController::BeginFrame()
    {
        // Snapshots the handle hovered last frame, which is what IsOver() reports.
        ImGuizmo::BeginFrame();
    }

    bool GizmoController::Draw(EditorState& editor, const RenderView& view, const Viewport& viewport)
    {
        const Entity selected = editor.GetSelected();
        if (!selected.IsValid() || editor.IsPlaying())
        {
            m_Over = false;
            EndDrag(editor);
            return false;
        }

        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
        ImGuizmo::SetRect(viewport.Position.x, viewport.Position.y, viewport.Size.x, viewport.Size.y);

        Matrix4 viewMatrix = view.View;
        Matrix4 projectionMatrix = view.Projection;
        Matrix4 transform = editor.GetSelectedWorldTransform();

        const EditorState::GizmoMode mode = editor.GetGizmoMode();
        ImGuizmo::Manipulate(glm::value_ptr(viewMatrix), glm::value_ptr(projectionMatrix), ToOperation(mode),
            ImGuizmo::LOCAL, glm::value_ptr(transform));

        if (!ImGuizmo::IsUsing())
        {
            m_Over = ImGuizmo::IsOver();
            EndDrag(editor);
            return false;
        }

        if (!m_Dragging)
        {
            m_Dragging = true;
            editor.BeginUndoGroup(std::string("gizmo ") + EditorState::GetGizmoModeName(mode));
        }

        m_Over = true;
        editor.SetSelectedWorldTransform(transform);
        return true;
    }

    void GizmoController::EndDrag(EditorState& editor)
    {
        if (!m_Dragging)
            return;

        m_Dragging = false;
        editor.EndUndoGroup();
    }
}
