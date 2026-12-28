#pragma once

#include "Vela/Renderer/RendererBackend.h"

#include "imgui.h"

namespace Vela
{
    class EditorState;

    // Drives the ImGuizmo handles for the viewport's selected entity.
    //
    // The gizmo is the one part of the editor that needs wiring into Dear ImGui's
    // input pipeline, so that wiring lives here instead of in EditorApp: a drag has
    // to start on the exact frame the left button goes down, has to beat picking,
    // and has to reach EditorState as a single undo step.
    class GizmoController
    {
    public:
        struct Viewport
        {
            ImVec2 Position{0.0f, 0.0f};
            ImVec2 Size{1.0f, 1.0f};
        };

        // Starts the ImGui frame for ImGuizmo. Call once per frame after NewFrame.
        // ImGuizmo latches "a handle owns the mouse" into a flag that only this call
        // clears, so without it the handles stop responding after the first hover.
        static void BeginFrame();

        // Draws the gizmo for the selected entity and applies a drag to it. Returns
        // true while a drag is in progress.
        bool Draw(EditorState& editor, const RenderView& view, const Viewport& viewport);

        // True while the mouse is over a handle, so the viewport click that starts a
        // drag never re-picks the scene underneath it. This is latched by Draw rather
        // than read straight from ImGuizmo, whose drag state is global and can outlive
        // the entity it was dragging.
        bool IsOver() const { return m_Over || m_Dragging; }
        bool IsDragging() const { return m_Dragging; }

    private:
        void EndDrag(EditorState& editor);

        bool m_Dragging = false;
        bool m_Over = false;
    };
}
