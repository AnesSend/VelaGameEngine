#include "VelaTest.h"

#include "GizmoController.h"

#include "Vela/Editor/EditorCamera.h"
#include "Vela/Editor/EditorState.h"

#include "imgui.h"
#include "ImGuizmo.h"

#include <cmath>

using namespace Vela;

namespace
{
    // A headless viewport: a real Dear ImGui frame around the real GizmoController,
    // with the same id-less image item the editor submits, so the press handling is
    // exercised exactly as it is in the editor.
    class ViewportHarness
    {
    public:
        static constexpr float Width = 960.0f;
        static constexpr float Height = 600.0f;

        ViewportHarness()
        {
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.DisplaySize = ImVec2(Width, Height);
            io.IniFilename = nullptr;
            // No renderer backend uploads the atlas here, so build it up front.
            unsigned char* pixels = nullptr;
            int atlasWidth = 0;
            int atlasHeight = 0;
            io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
            ImGuizmo::SetImGuiContext(ImGui::GetCurrentContext());

            Camera.SetViewportSize(static_cast<uint32_t>(Width), static_cast<uint32_t>(Height));
            Camera.SetYawPitch(0.7f, -0.35f);
            Camera.Focus(Vector3(0.0f, 0.5f, 0.0f), 3.0f);
        }

        ~ViewportHarness()
        {
            ImGui::DestroyContext();
        }

        ViewportHarness(const ViewportHarness&) = delete;
        ViewportHarness& operator=(const ViewportHarness&) = delete;

        EditorState& Editor() { return State; }
        GizmoController& Gizmo() { return Controller; }

        // One editor-style frame: the scene image, then the gizmo, then picking.
        void Frame(const ImVec2& mouse, bool leftButtonDown)
        {
            ImGuiIO& io = ImGui::GetIO();
            io.AddMousePosEvent(mouse.x, mouse.y);
            io.AddMouseButtonEvent(0, leftButtonDown);

            ImGui::NewFrame();
            GizmoController::BeginFrame();

            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(Width, Height));
            ImGui::Begin("Viewport", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus);

            ImGui::Image(static_cast<ImTextureID>(1), ImVec2(Width, Height));

            const GizmoController::Viewport viewport{ImVec2(0.0f, 0.0f), ImVec2(Width, Height)};
            Controller.Draw(State, Camera.GetRenderView(), viewport);

            ImGui::End();
            ImGui::Render();
        }

        // Screen position of a world point through the camera the gizmo sees.
        ImVec2 Project(const Vector3& worldPoint) const
        {
            const RenderView view = Camera.GetRenderView();
            const Vector4 clip = view.Projection * view.View * Vector4(worldPoint, 1.0f);
            return ImVec2((clip.x / clip.w * 0.5f + 0.5f) * Width, (1.0f - (clip.y / clip.w * 0.5f + 0.5f)) * Height);
        }

        // Distance in pixels from the gizmo origin to the middle of an axis handle.
        float HandleReach(const Vector3& origin, const Vector3& axis) const
        {
            const ImVec2 centre = Project(origin);
            const ImVec2 along = Project(origin + axis);
            return std::sqrt((along.x - centre.x) * (along.x - centre.x) + (along.y - centre.y) * (along.y - centre.y));
        }

        ImVec2 HandlePoint(const Vector3& origin, const Vector3& axis, float fraction) const
        {
            const ImVec2 centre = Project(origin);
            const ImVec2 along = Project(origin + axis);
            return ImVec2(centre.x + (along.x - centre.x) * fraction, centre.y + (along.y - centre.y) * fraction);
        }

        // ImGuizmo sizes its handles in clip space, so tests find the handle by
        // hovering outwards until the gizmo reports it, instead of hardcoding a
        // length that would break whenever the style changes.
        ImVec2 FindHandle(const Vector3& origin, const Vector3& axis)
        {
            const ImVec2 centre = Project(origin);
            const ImVec2 along = Project(origin + axis);
            const float deltaX = along.x - centre.x;
            const float deltaY = along.y - centre.y;
            const float length = std::sqrt(deltaX * deltaX + deltaY * deltaY);
            VELA_REQUIRE(length > 1.0f);

            for (float reach = 20.0f; reach <= 80.0f; reach += 4.0f)
            {
                const ImVec2 candidate(centre.x + deltaX / length * reach, centre.y + deltaY / length * reach);
                Frame(candidate, false);
                Frame(candidate, false);
                if (Controller.IsOver())
                    return candidate;
            }

            VELA_EXPECT_TRUE(false);
            return centre;
        }

        void DragFrom(const ImVec2& start, const ImVec2& end)
        {
            Frame(start, false);
            Frame(start, true);
            Frame(ImVec2((start.x + end.x) * 0.5f, (start.y + end.y) * 0.5f), true);
            Frame(end, true);
            Frame(end, true);
            Frame(end, false);
            Frame(end, false);
        }

    private:
        EditorState State;
        EditorCamera Camera;
        GizmoController Controller;
    };

    Matrix4 Translate(const Vector3& translation)
    {
        return glm::translate(Matrix4(1.0f), translation);
    }
}

VELA_TEST(Gizmo, HoveringAHandleReportsItAndAHoverAloneChangesNothing)
{
    ViewportHarness harness;
    harness.Editor().CreateEntity("Cube");
    harness.Editor().SetSelectedWorldTransform(Translate(Vector3(1.0f, 1.0f, 0.0f)));

    const ImVec2 handle = harness.FindHandle(Vector3(1.0f, 1.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f));
    VELA_EXPECT_TRUE(harness.Gizmo().IsOver());
    VELA_EXPECT_FALSE(harness.Gizmo().IsDragging());

    const Matrix4 transform = harness.Editor().GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(transform[3][0], 1.0f, 0.001f);
    VELA_EXPECT_NEAR(transform[3][1], 1.0f, 0.001f);
    (void)handle;
}

VELA_TEST(Gizmo, PressingEmptyViewportDoesNotStartADrag)
{
    ViewportHarness harness;
    harness.Editor().CreateEntity("Cube");
    harness.Editor().SetSelectedWorldTransform(Matrix4(1.0f));

    harness.Frame(ImVec2(40.0f, 40.0f), false);
    harness.Frame(ImVec2(40.0f, 40.0f), true);
    harness.Frame(ImVec2(40.0f, 40.0f), true);
    VELA_EXPECT_FALSE(harness.Gizmo().IsDragging());
    VELA_EXPECT_FALSE(harness.Gizmo().IsOver());

    const Matrix4 transform = harness.Editor().GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(transform[3][0], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(transform[3][1], 0.0f, 0.001f);

    harness.Frame(ImVec2(40.0f, 40.0f), false);
}

VELA_TEST(Gizmo, DraggingTheYHandleMovesTheEntityUp)
{
    ViewportHarness harness;
    harness.Editor().CreateEntity("Cube");
    harness.Editor().SetSelectedWorldTransform(Translate(Vector3(1.0f, 1.0f, 0.0f)));

    const Vector3 origin(1.0f, 1.0f, 0.0f);
    const ImVec2 handle = harness.FindHandle(origin, Vector3(0.0f, 1.0f, 0.0f));
    const ImVec2 target(handle.x, handle.y - 90.0f);

    harness.Frame(handle, false);
    harness.Frame(handle, true);
    VELA_EXPECT_TRUE(harness.Gizmo().IsDragging());
    VELA_EXPECT_TRUE(harness.Gizmo().IsOver());

    harness.Frame(target, true);
    harness.Frame(target, true);
    harness.Frame(target, false);

    VELA_EXPECT_FALSE(harness.Gizmo().IsDragging());
    VELA_EXPECT_FALSE(harness.Gizmo().IsOver());

    const Matrix4 transform = harness.Editor().GetSelectedWorldTransform();
    // The drag started on the Y arrow, so the entity moved up and nowhere else.
    VELA_EXPECT_NEAR(transform[3][1], 2.1f, 0.3f);
    VELA_EXPECT_NEAR(transform[3][0], 1.0f, 0.02f);
    VELA_EXPECT_NEAR(transform[3][2], 0.0f, 0.02f);
}

VELA_TEST(Gizmo, DraggingTheXHandleMovesTheEntityAlongX)
{
    ViewportHarness harness;
    harness.Editor().CreateEntity("Cube");
    harness.Editor().SetSelectedWorldTransform(Translate(Vector3(0.0f)));

    const ImVec2 handle = harness.FindHandle(Vector3(0.0f), Vector3(1.0f, 0.0f, 0.0f));
    const ImVec2 centre = harness.Project(Vector3(0.0f));
    const float deltaX = handle.x - centre.x;
    const float deltaY = handle.y - centre.y;

    harness.DragFrom(handle, ImVec2(handle.x + deltaX * 1.5f, handle.y + deltaY * 1.5f));

    const Matrix4 transform = harness.Editor().GetSelectedWorldTransform();
    VELA_EXPECT_TRUE(transform[3][0] > 0.5f);
    VELA_EXPECT_NEAR(transform[3][1], 0.0f, 0.02f);
    VELA_EXPECT_NEAR(transform[3][2], 0.0f, 0.02f);
}

VELA_TEST(Gizmo, RotateModeTurnsTheEntityWithoutMovingIt)
{
    ViewportHarness harness;
    harness.Editor().CreateEntity("Cube");
    harness.Editor().SetGizmoMode(EditorState::GizmoMode::Rotate);

    const Vector3 origin(0.0f);
    const ImVec2 centre = harness.Project(origin);
    const ImVec2 handle = harness.FindHandle(origin, Vector3(1.0f, 0.0f, 0.0f));

    // Sweep the ring: a quarter turn around the axis the handle belongs to.
    const float dx = handle.x - centre.x;
    const float dy = handle.y - centre.y;
    const float radius = std::sqrt(dx * dx + dy * dy);
    const float angle = std::atan2(handle.y - centre.y, handle.x - centre.x);
    const ImVec2 target(centre.x + std::cos(angle + 1.2f) * radius, centre.y + std::sin(angle + 1.2f) * radius);

    harness.DragFrom(handle, target);

    const Matrix4 transform = harness.Editor().GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(glm::length(Vector3(transform[0])), 1.0f, 0.05f);
    VELA_EXPECT_NEAR(transform[3][0], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(transform[3][1], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(transform[3][2], 0.0f, 0.001f);
    // A rotation that leaves the first axis untouched would prove nothing.
    VELA_EXPECT_TRUE(std::abs(transform[0][0] - 1.0f) > 0.01f || std::abs(transform[0][2]) > 0.01f);
}

VELA_TEST(Gizmo, ScaleModeScalesTheEntityWithoutMovingIt)
{
    ViewportHarness harness;
    EditorState& editor = harness.Editor();
    editor.CreateEntity("Cube");
    editor.SetGizmoMode(EditorState::GizmoMode::Scale);

    const Vector3 origin(0.0f);
    const ImVec2 handle = harness.FindHandle(origin, Vector3(1.0f, 0.0f, 0.0f));
    const ImVec2 centre = harness.Project(origin);
    const float deltaX = handle.x - centre.x;
    const float deltaY = handle.y - centre.y;

    harness.DragFrom(handle, ImVec2(handle.x + deltaX * 0.8f, handle.y + deltaY * 0.8f));

    const Matrix4 transform = editor.GetSelectedWorldTransform();
    VELA_EXPECT_TRUE(glm::length(Vector3(transform[0])) > 1.2f);
    VELA_EXPECT_NEAR(transform[3][0], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(transform[3][1], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(transform[3][2], 0.0f, 0.001f);
}

VELA_TEST(Gizmo, AWholeDragIsOneUndoStep)
{
    ViewportHarness harness;
    EditorState& editor = harness.Editor();
    editor.CreateEntity("Cube");
    editor.SetSelectedWorldTransform(Translate(Vector3(0.0f)));

    const ImVec2 handle = harness.FindHandle(Vector3(0.0f), Vector3(1.0f, 0.0f, 0.0f));
    const ImVec2 centre = harness.Project(Vector3(0.0f));

    harness.Frame(handle, true);
    harness.Frame(ImVec2(handle.x + (handle.x - centre.x) * 0.5f, handle.y + (handle.y - centre.y) * 0.5f), true);
    harness.Frame(ImVec2(handle.x + (handle.x - centre.x), handle.y + (handle.y - centre.y)), true);
    harness.Frame(ImVec2(handle.x + (handle.x - centre.x), handle.y + (handle.y - centre.y)), false);
    harness.Frame(ImVec2(handle.x + (handle.x - centre.x), handle.y + (handle.y - centre.y)), false);

    VELA_REQUIRE(editor.CanUndo());
    const Matrix4 moved = editor.GetSelectedWorldTransform();
    VELA_EXPECT_TRUE(moved[3][0] > 0.3f);

    editor.Undo();
    const Matrix4 restored = editor.GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(restored[3][0], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(restored[3][1], 0.0f, 0.001f);
    VELA_EXPECT_NEAR(restored[3][2], 0.0f, 0.001f);
}

VELA_TEST(Gizmo, NoGizmoWithoutASelection)
{
    ViewportHarness harness;
    VELA_EXPECT_FALSE(harness.Editor().GetSelected().IsValid());

    harness.Frame(ImVec2(ViewportHarness::Width * 0.5f, ViewportHarness::Height * 0.5f), true);
    VELA_EXPECT_FALSE(harness.Gizmo().IsOver());
    VELA_EXPECT_FALSE(harness.Gizmo().IsDragging());
    harness.Frame(ImVec2(ViewportHarness::Width * 0.5f, ViewportHarness::Height * 0.5f), false);
}

VELA_TEST(Gizmo, PlayModeHidesTheGizmoAndIgnoresTheMouse)
{
    ViewportHarness harness;
    EditorState& editor = harness.Editor();
    editor.CreateEntity("Cube");
    editor.SetSelectedWorldTransform(Translate(Vector3(0.0f)));
    const ImVec2 handle = harness.FindHandle(Vector3(0.0f), Vector3(1.0f, 0.0f, 0.0f));

    editor.TogglePlay();
    VELA_REQUIRE(editor.IsPlaying());

    harness.DragFrom(handle, ImVec2(handle.x + 60.0f, handle.y));

    VELA_EXPECT_FALSE(harness.Gizmo().IsDragging());
    VELA_EXPECT_FALSE(harness.Gizmo().IsOver());
    const Matrix4 transform = editor.GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(transform[3][0], 0.0f, 0.001f);
}

VELA_TEST(Gizmo, HoverClearsWhenTheMouseLeavesTheGizmo)
{
    ViewportHarness harness;
    harness.Editor().CreateEntity("Cube");
    harness.Editor().SetSelectedWorldTransform(Translate(Vector3(0.0f)));

    const ImVec2 handle = harness.FindHandle(Vector3(0.0f), Vector3(0.0f, 1.0f, 0.0f));
    VELA_EXPECT_TRUE(harness.Gizmo().IsOver());

    harness.Frame(ImVec2(20.0f, 20.0f), false);
    harness.Frame(ImVec2(20.0f, 20.0f), false);
    VELA_EXPECT_FALSE(harness.Gizmo().IsOver());

    harness.Frame(handle, false);
    harness.Frame(handle, false);
    VELA_EXPECT_TRUE(harness.Gizmo().IsOver());
}

VELA_TEST(Gizmo, HandlesKeepRespondingAfterAHoverOverAnotherEntity)
{
    // Regression: ImGuizmo latches the hovered handle into a flag that only
    // ImGuizmo::BeginFrame clears. Without that call the second hover, and every
    // drag after it, went dead because a handle was considered already owned.
    ViewportHarness harness;
    EditorState& editor = harness.Editor();
    editor.CreateEntity("First");
    editor.SetSelectedWorldTransform(Translate(Vector3(-2.0f, 0.5f, 0.0f)));
    const ImVec2 firstHandle = harness.FindHandle(Vector3(-2.0f, 0.5f, 0.0f), Vector3(0.0f, 1.0f, 0.0f));

    editor.CreateEntity("Second");
    editor.SetSelectedWorldTransform(Translate(Vector3(2.0f, 0.5f, 0.0f)));
    const ImVec2 secondHandle = harness.FindHandle(Vector3(2.0f, 0.5f, 0.0f), Vector3(0.0f, 1.0f, 0.0f));
    VELA_EXPECT_TRUE(harness.Gizmo().IsOver());

    const ImVec2 centre = harness.Project(Vector3(2.0f, 0.5f, 0.0f));
    harness.DragFrom(secondHandle, ImVec2(secondHandle.x, centre.y - 70.0f));

    const Matrix4 transform = editor.GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(transform[3][0], 2.0f, 0.02f);
    VELA_EXPECT_TRUE(transform[3][1] > 0.9f);
    (void)firstHandle;
    VELA_EXPECT_FALSE(harness.Gizmo().IsDragging());
}
