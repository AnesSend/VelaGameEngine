#include "EditorApp.h"

#include "Vela/Asset/AssetManager.h"
#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/Core/Version.h"
#include "Vela/Editor/EditorCamera.h"
#include "Vela/Editor/EditorState.h"
#include "Vela/ImGui/ImGuiRenderer.h"
#include "Vela/Renderer/Renderer.h"
#include "Vela/Scene/ComponentProperties.h"
#include "Vela/Scene/Scene.h"

#include "ImGuizmo.h"
#include "imgui.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace Vela
{
    namespace
    {
        constexpr float HierarchyWidth = 280.0f;
        constexpr float InspectorWidth = 360.0f;
        constexpr float ConsoleHeight = 190.0f;
        constexpr float ToolbarHeight = 34.0f;

        const ImGuiWindowFlags PanelFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus;

        // Rebuilds a world space box from the eight corners of a local bounds.
        Bounds TransformBounds(const Bounds& local, const Matrix4& transform)
        {
            Bounds world;
            for (int i = 0; i < 8; ++i)
            {
                const Vector3 corner(
                    (i & 1) ? local.Max.x : local.Min.x,
                    (i & 2) ? local.Max.y : local.Min.y,
                    (i & 4) ? local.Max.z : local.Min.z);
                world.Expand(Vector3(transform * Vector4(corner, 1.0f)));
            }
            return world;
        }

        // Projects a world point into ImGui screen coordinates inside the viewport.
        // Returns false for points behind the camera.
        bool ProjectToViewport(const Matrix4& viewProjection, const Vector3& world, const ImVec2& viewportPosition,
            const ImVec2& viewportSize, ImVec2& outScreen)
        {
            const Vector4 clip = viewProjection * Vector4(world, 1.0f);
            if (clip.w <= 0.0f)
                return false;

            const Vector3 ndc(clip.x / clip.w, clip.y / clip.w, clip.z / clip.w);
            outScreen.x = viewportPosition.x + (ndc.x * 0.5f + 0.5f) * viewportSize.x;
            outScreen.y = viewportPosition.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * viewportSize.y;
            return true;
        }

        // Lists logical asset paths under an Assets subfolder matching the given extensions.
        std::vector<std::string> ListAssetPaths(const std::string& folder, std::initializer_list<const char*> extensions)
        {
            std::vector<std::string> results;
            const std::filesystem::path& root = VFS::GetAssetRoot();
            const std::filesystem::path directory = root / folder;
            if (!FileSystem::IsDirectory(directory))
                return results;

            for (const std::filesystem::path& entry : FileSystem::ListDirectory(directory, true))
            {
                std::string ext = FileSystem::GetExtension(entry);
                std::transform(ext.begin(), ext.end(), ext.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

                bool match = false;
                for (const char* allowed : extensions)
                {
                    if (ext == allowed)
                    {
                        match = true;
                        break;
                    }
                }
                if (!match)
                    continue;

                std::error_code ec;
                const std::filesystem::path relative = std::filesystem::relative(entry, root, ec);
                if (!ec)
                    results.push_back(FileSystem::ToGenericString(relative));
            }

            std::sort(results.begin(), results.end());
            return results;
        }

        enum class LucideIcon
        {
            Play,
            Stop,
            Move,
            RotateCw,
            Maximize2,
            Undo2,
            Redo2,
            Plus,
            GitBranch,
            Trash2
        };

        // Renders exact 24x24 Lucide icon geometry via ImDrawList so icons stay
        // razor-sharp at any DPI without introducing an SVG rasterizer dependency.
        void DrawLucideIcon(ImDrawList* drawList, LucideIcon icon, const ImVec2& center, float size, ImU32 color)
        {
            const float s = size / 24.0f;
            const float ox = center.x - size * 0.5f;
            const float oy = center.y - size * 0.5f;
            const float thickness = std::max(1.35f, 1.9f * s);
            auto P = [ox, oy, s](float x, float y) { return ImVec2(ox + x * s, oy + y * s); };

            switch (icon)
            {
                case LucideIcon::Play:
                {
                    // Lucide "play": polygon points="6 3 20 12 6 21 6 3"
                    const ImVec2 pts[3] = {P(6.0f, 3.5f), P(19.5f, 12.0f), P(6.0f, 20.5f)};
                    drawList->AddTriangleFilled(pts[0], pts[1], pts[2], color);
                    break;
                }
                case LucideIcon::Stop:
                {
                    // Lucide "square": rounded rect 4,4 -> 20,20
                    drawList->AddRectFilled(P(5.5f, 5.5f), P(18.5f, 18.5f), color, 2.0f * s);
                    break;
                }
                case LucideIcon::Move:
                {
                    // Lucide "move": crosshair with 4 arrowheads
                    drawList->AddLine(P(2.0f, 12.0f), P(22.0f, 12.0f), color, thickness);
                    drawList->AddLine(P(12.0f, 2.0f), P(12.0f, 22.0f), color, thickness);
                    const ImVec2 left[3] = {P(5.0f, 9.0f), P(2.0f, 12.0f), P(5.0f, 15.0f)};
                    const ImVec2 right[3] = {P(19.0f, 9.0f), P(22.0f, 12.0f), P(19.0f, 15.0f)};
                    const ImVec2 up[3] = {P(9.0f, 5.0f), P(12.0f, 2.0f), P(15.0f, 5.0f)};
                    const ImVec2 down[3] = {P(9.0f, 19.0f), P(12.0f, 22.0f), P(15.0f, 19.0f)};
                    drawList->AddPolyline(left, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddPolyline(right, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddPolyline(up, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddPolyline(down, 3, color, ImDrawFlags_None, thickness);
                    break;
                }
                case LucideIcon::RotateCw:
                {
                    // Lucide "rotate-cw": 270deg arc + arrow tip at top-right
                    drawList->PathArcTo(P(12.0f, 12.0f), 8.2f * s, 0.25f, 5.55f, 20);
                    drawList->PathStroke(color, ImDrawFlags_None, thickness);
                    const ImVec2 arrow[3] = {P(16.0f, 3.0f), P(21.0f, 3.0f), P(21.0f, 8.0f)};
                    drawList->AddPolyline(arrow, 3, color, ImDrawFlags_None, thickness);
                    break;
                }
                case LucideIcon::Maximize2:
                {
                    // Lucide "maximize-2": two diagonal opposing corners
                    const ImVec2 tr[3] = {P(15.0f, 3.0f), P(21.0f, 3.0f), P(21.0f, 9.0f)};
                    const ImVec2 bl[3] = {P(9.0f, 21.0f), P(3.0f, 21.0f), P(3.0f, 15.0f)};
                    drawList->AddPolyline(tr, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddPolyline(bl, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddLine(P(21.0f, 3.0f), P(14.0f, 10.0f), color, thickness);
                    drawList->AddLine(P(3.0f, 21.0f), P(10.0f, 14.0f), color, thickness);
                    break;
                }
                case LucideIcon::Undo2:
                {
                    // Lucide "undo-2"
                    const ImVec2 arrow[3] = {P(9.0f, 14.0f), P(4.0f, 9.0f), P(9.0f, 4.0f)};
                    drawList->AddPolyline(arrow, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddLine(P(4.0f, 9.0f), P(14.5f, 9.0f), color, thickness);
                    drawList->PathArcTo(P(14.5f, 14.5f), 5.5f * s, -1.5708f, 1.5708f, 12);
                    drawList->PathStroke(color, ImDrawFlags_None, thickness);
                    drawList->AddLine(P(14.5f, 20.0f), P(11.0f, 20.0f), color, thickness);
                    break;
                }
                case LucideIcon::Redo2:
                {
                    // Lucide "redo-2"
                    const ImVec2 arrow[3] = {P(15.0f, 14.0f), P(20.0f, 9.0f), P(15.0f, 4.0f)};
                    drawList->AddPolyline(arrow, 3, color, ImDrawFlags_None, thickness);
                    drawList->AddLine(P(20.0f, 9.0f), P(9.5f, 9.0f), color, thickness);
                    drawList->PathArcTo(P(9.5f, 14.5f), 5.5f * s, 1.5708f, 4.7124f, 12);
                    drawList->PathStroke(color, ImDrawFlags_None, thickness);
                    drawList->AddLine(P(9.5f, 20.0f), P(13.0f, 20.0f), color, thickness);
                    break;
                }
                case LucideIcon::Plus:
                {
                    // Lucide "plus"
                    drawList->AddLine(P(5.0f, 12.0f), P(19.0f, 12.0f), color, thickness);
                    drawList->AddLine(P(12.0f, 5.0f), P(12.0f, 19.0f), color, thickness);
                    break;
                }
                case LucideIcon::GitBranch:
                {
                    // Lucide "git-branch" (used for Create Child)
                    drawList->AddLine(P(6.0f, 3.0f), P(6.0f, 15.0f), color, thickness);
                    drawList->AddCircle(P(18.0f, 6.0f), 2.8f * s, color, 12, thickness);
                    drawList->AddCircle(P(6.0f, 18.0f), 2.8f * s, color, 12, thickness);
                    drawList->AddBezierCubic(P(18.0f, 9.0f), P(18.0f, 14.0f), P(11.0f, 15.0f), P(8.5f, 16.5f),
                        color, thickness, 12);
                    break;
                }
                case LucideIcon::Trash2:
                {
                    // Lucide "trash-2"
                    drawList->AddLine(P(3.0f, 6.0f), P(21.0f, 6.0f), color, thickness);
                    drawList->AddLine(P(8.0f, 6.0f), P(8.0f, 4.0f), color, thickness);
                    drawList->AddLine(P(8.0f, 4.0f), P(16.0f, 4.0f), color, thickness);
                    drawList->AddLine(P(16.0f, 4.0f), P(16.0f, 6.0f), color, thickness);
                    const ImVec2 body[4] = {P(19.0f, 6.0f), P(18.0f, 20.0f), P(6.0f, 20.0f), P(5.0f, 6.0f)};
                    drawList->AddPolyline(body, 4, color, ImDrawFlags_None, thickness);
                    drawList->AddLine(P(10.0f, 11.0f), P(10.0f, 16.0f), color, thickness);
                    drawList->AddLine(P(14.0f, 11.0f), P(14.0f, 16.0f), color, thickness);
                    break;
                }
            }
        }

        bool IconButton(const char* id, LucideIcon icon, const char* tooltip, bool active = false,
            bool enabled = true, const ImVec4& activeColor = ImVec4(0.231f, 0.510f, 0.965f, 0.92f),
            float buttonSize = 26.0f, float iconSize = 15.0f)
        {
            ImGui::BeginDisabled(!enabled);
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, activeColor);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                    ImVec4(std::min(activeColor.x + 0.08f, 1.0f), std::min(activeColor.y + 0.08f, 1.0f),
                        std::min(activeColor.z + 0.08f, 1.0f), 1.0f));
            }
            const bool pressed = ImGui::Button(id, ImVec2(buttonSize, buttonSize));
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
            const ImU32 iconColor = enabled
                ? (active ? IM_COL32(255, 255, 255, 255) : IM_COL32(220, 224, 232, 240))
                : IM_COL32(115, 120, 132, 160);
            DrawLucideIcon(ImGui::GetWindowDrawList(), icon, center, iconSize, iconColor);
            if (active)
                ImGui::PopStyleColor(2);
            if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", tooltip);
            ImGui::EndDisabled();
            return pressed;
        }
    }

    struct EditorApp::Impl
    {
        explicit Impl(EditorOptions options)
            : m_Options(std::move(options))
        {
        }

        EditorOptions m_Options;
        GLFWwindow* m_Window = nullptr;
        Renderer m_Graphics;
        ImGuiRenderer m_Ui;
        EditorState m_Editor;
        EditorCamera m_Camera;

        bool m_Running = false;
        bool m_ImGuiReady = false;
        uint32_t m_FrameIndex = 0;
        double m_LastTime = 0.0;
        int m_FramebufferWidth = 0;
        int m_FramebufferHeight = 0;

        ImVec2 m_ViewportPosition{0.0f, 0.0f};
        ImVec2 m_ViewportSize{1.0f, 1.0f};
        bool m_ViewportHovered = false;
        bool m_GizmoDragging = false;

        std::unordered_map<std::string, std::string> m_TextBuffers;
        std::vector<std::string> m_SceneFiles;

        bool m_ShowOpenScene = false;
        bool m_ShowSaveAs = false;
        bool m_ShowAbout = false;
        bool m_ShowColliders = true;
        char m_PathBuffer[512] = {};

        nvrhi::TextureHandle m_CaptureTexture;
        nvrhi::TextureHandle m_UiTexture;
        nvrhi::FramebufferHandle m_UiFramebuffer;
        bool m_GlfwInitialized = false;

        bool Init();
        void Shutdown();
        void RenderFrame(float deltaTime);

        void DrawMenuBar();
        void DrawToolbar();
        void DrawHierarchy();
        void DrawInspector();
        void DrawViewport();
        void DrawSelectionOutline();
        void DrawColliderOutlines();
        void DrawConsole();
        void DrawModals();

        void DrawEntityNode(Entity entity);
        void DrawComponent(Entity entity, const std::string& type);
        void DrawProperty(Entity entity, const std::string& type, const std::string& property);
        void UpdateCameraInput(float deltaTime);
        void FocusSelection();

        bool SaveScreenshot(const std::filesystem::path& path);
        bool CreateUiTarget();
        nvrhi::IFramebuffer* GetUiFramebuffer();
        nvrhi::ITexture* GetUiTexture();
        std::string DescribeSelection() const;
    };

    bool EditorApp::Impl::Init()
    {
        if (!m_Options.Headless)
        {
            if (!glfwInit())
            {
                VELA_CORE_ERROR("Failed to initialize GLFW");
                return false;
            }

            m_GlfwInitialized = true;
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
            glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
            m_Window = glfwCreateWindow(static_cast<int>(m_Options.Width), static_cast<int>(m_Options.Height),
                "Vela Editor", nullptr, nullptr);
            if (!m_Window)
            {
                VELA_CORE_ERROR("Failed to create the editor window");
                return false;
            }
        }

        RendererSpec spec;
        spec.Window = m_Window;
        spec.Headless = m_Options.Headless;
        spec.Width = m_Options.Width;
        spec.Height = m_Options.Height;
        spec.VSync = m_Options.VSync;
        spec.EnableValidation = m_Options.EnableValidation;
        if (!m_Graphics.Init(spec))
        {
            VELA_CORE_ERROR("Failed to initialize the renderer");
            return false;
        }

        m_ImGuiReady = m_Ui.Init(m_Window, m_Graphics);
        if (!m_ImGuiReady)
        {
            VELA_CORE_ERROR("Failed to initialize the editor UI");
            return false;
        }

        if (m_Options.Headless && !CreateUiTarget())
        {
            VELA_CORE_ERROR("Failed to create the offscreen editor target");
            return false;
        }

        // The UI owns the swapchain; the scene is presented inside the viewport.
        m_Graphics.SetCompositeToSwapchain(false);
        ImGuizmo::SetImGuiContext(ImGui::GetCurrentContext());

        if (!m_Options.ScenePath.empty())
        {
            if (!m_Editor.OpenScene(m_Options.ScenePath))
                VELA_CORE_WARN("Could not open '%s', starting with an empty scene",
                    m_Options.ScenePath.string().c_str());
        }
        else if (VFS::Exists("Scenes/EngineShowcase.velascene"))
        {
            m_Editor.OpenScene(VFS::Resolve("Scenes/EngineShowcase.velascene"));
        }

        if (const Entity camera = m_Editor.GetScene().GetPrimaryCamera())
            m_Camera.Focus(m_Editor.GetScene().GetWorldTranslation(camera), 4.0f);

        if (!m_Options.SelectEntity.empty())
        {
            const Entity entity = m_Editor.GetScene().FindEntityByName(m_Options.SelectEntity);
            if (entity.IsValid())
            {
                m_Editor.Select(entity);
                m_Camera.Focus(m_Editor.GetScene().GetWorldTranslation(entity), 3.0f);
            }
            else
            {
                m_Editor.Log("No entity named '" + m_Options.SelectEntity + "'", true);
            }
        }

        if (m_Options.PlayOnStart)
            m_Editor.Play();

        m_LastTime = glfwGetTime();
        m_Running = true;
        return true;
    }

    void EditorApp::Impl::Shutdown()
    {
        if (m_Editor.IsPlaying())
            m_Editor.Stop();

        m_CaptureTexture = nullptr;
        m_UiFramebuffer = nullptr;
        m_UiTexture = nullptr;
        if (m_ImGuiReady)
        {
            m_Ui.Shutdown();
            m_ImGuiReady = false;
        }

        m_Graphics.Shutdown();

        if (m_Window && m_GlfwInitialized)
        {
            glfwDestroyWindow(m_Window);
            m_Window = nullptr;
        }

        if (m_GlfwInitialized)
        {
            glfwTerminate();
            m_GlfwInitialized = false;
        }

        m_Running = false;
    }

    bool EditorApp::Impl::CreateUiTarget()
    {
        nvrhi::TextureDesc desc;
        desc.width = m_Options.Width;
        desc.height = m_Options.Height;
        desc.format = nvrhi::Format::RGBA8_UNORM;
        desc.isRenderTarget = true;
        desc.isShaderResource = true;
        desc.initialState = nvrhi::ResourceStates::RenderTarget;
        desc.keepInitialState = true;
        desc.debugName = "EditorUiTarget";

        m_UiTexture = m_Graphics.GetDevice()->createTexture(desc);
        if (!m_UiTexture)
            return false;

        m_UiFramebuffer = m_Graphics.GetDevice()->createFramebuffer(
            nvrhi::FramebufferDesc().addColorAttachment(m_UiTexture));
        return m_UiFramebuffer != nullptr;
    }

    nvrhi::IFramebuffer* EditorApp::Impl::GetUiFramebuffer()
    {
        if (m_Options.Headless)
            return m_UiFramebuffer;

        return m_Graphics.GetSwapchainFramebuffer();
    }

    nvrhi::ITexture* EditorApp::Impl::GetUiTexture()
    {
        if (m_Options.Headless)
            return m_UiTexture;

        return m_Graphics.GetContext().GetCurrentSwapchainTexture();
    }

    void EditorApp::Impl::UpdateCameraInput(float deltaTime)
    {
        ImGuiIO& io = ImGui::GetIO();
        if (!m_ViewportHovered)
            return;

        const float orbitSpeed = 0.005f;
        const float panSpeed = 0.0018f * std::max(m_Camera.GetDistance(), 1.0f);

        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right) && !io.KeyShift)
            m_Camera.Orbit(-io.MouseDelta.x * orbitSpeed, -io.MouseDelta.y * orbitSpeed);

        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) ||
            (ImGui::IsMouseDragging(ImGuiMouseButton_Right) && io.KeyShift))
        {
            m_Camera.Pan(-io.MouseDelta.x * panSpeed, io.MouseDelta.y * panSpeed);
        }

        if (io.MouseWheel != 0.0f)
            m_Camera.Dolly(io.MouseWheel * 0.15f);

        Vector3 movement(0.0f);
        const float speed = std::max(m_Camera.GetDistance(), 1.0f) * 0.9f * deltaTime;
        if (ImGui::IsKeyDown(ImGuiKey_W)) movement.z += speed;
        if (ImGui::IsKeyDown(ImGuiKey_S)) movement.z -= speed;
        if (ImGui::IsKeyDown(ImGuiKey_A)) movement.x -= speed;
        if (ImGui::IsKeyDown(ImGuiKey_D)) movement.x += speed;
        if (ImGui::IsKeyDown(ImGuiKey_E)) movement.y += speed;
        if (ImGui::IsKeyDown(ImGuiKey_Q)) movement.y -= speed;
        if (glm::length(movement) > 0.0f)
            m_Camera.Move(movement);

        if (ImGui::IsKeyPressed(ImGuiKey_F))
            FocusSelection();
    }

    void EditorApp::Impl::FocusSelection()
    {
        const Entity selected = m_Editor.GetSelected();
        if (!selected.IsValid())
        {
            m_Camera.SetTarget(Vector3(0.0f, 1.0f, 0.0f));
            return;
        }

        m_Camera.Focus(m_Editor.GetScene().GetWorldTranslation(selected), 1.5f);
    }

    void EditorApp::Impl::DrawMenuBar()
    {
        if (!ImGui::BeginMainMenuBar())
            return;

        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("New Scene", "Ctrl+N"))
                m_Editor.NewScene("Untitled");
            if (ImGui::MenuItem("Open Scene...", "Ctrl+O"))
            {
                m_SceneFiles.clear();
                for (const std::filesystem::path& path : FileSystem::ListDirectory(VFS::Resolve("Scenes")))
                {
                    if (path.extension() == ".velascene")
                        m_SceneFiles.push_back(path.filename().string());
                }

                m_ShowOpenScene = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Save", "Ctrl+S", false, !m_Editor.GetScenePath().empty()))
                m_Editor.SaveScene();
            if (ImGui::MenuItem("Save As..."))
            {
                std::snprintf(m_PathBuffer, sizeof(m_PathBuffer), "Scenes/%s.velascene",
                    m_Editor.GetScene().GetName().c_str());
                m_ShowSaveAs = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit"))
                m_Running = false;

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Edit"))
        {
            if (ImGui::MenuItem(m_Editor.CanUndo() ? ("Undo " + m_Editor.GetUndoLabel()).c_str() : "Undo", "Ctrl+Z",
                    false, m_Editor.CanUndo()))
                m_Editor.Undo();
            if (ImGui::MenuItem(m_Editor.CanRedo() ? ("Redo " + m_Editor.GetRedoLabel()).c_str() : "Redo", "Ctrl+Y",
                    false, m_Editor.CanRedo()))
                m_Editor.Redo();
            ImGui::Separator();
            if (ImGui::MenuItem("Delete Selected", "Del", false, m_Editor.GetSelected().IsValid()))
                m_Editor.DeleteSelected();

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Entity"))
        {
            if (ImGui::MenuItem("Create Empty"))
                m_Editor.CreateEntity("Entity");
            if (ImGui::MenuItem("Create Child", nullptr, false, m_Editor.GetSelected().IsValid()))
                m_Editor.CreateChildEntity("Entity");
            ImGui::Separator();
            if (ImGui::BeginMenu("Add Component", m_Editor.GetSelected().IsValid()))
            {
                for (const std::string& type : Properties::GetComponentTypeNames())
                {
                    if (type == "transform" || type == "relationship")
                        continue;

                    if (ImGui::MenuItem(Properties::GetDisplayName(type).c_str()))
                        m_Editor.AddComponent(type);
                }

                ImGui::EndMenu();
            }

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("View"))
        {
            if (ImGui::MenuItem("Frame Selected", "F"))
                FocusSelection();
            if (ImGui::MenuItem("Reset Camera"))
                m_Camera = EditorCamera();
            ImGui::MenuItem("Show Colliders", nullptr, &m_ShowColliders);
            ImGui::Separator();
            for (EditorState::GizmoMode mode : {EditorState::GizmoMode::Translate, EditorState::GizmoMode::Rotate,
                     EditorState::GizmoMode::Scale})
            {
                const bool selected = m_Editor.GetGizmoMode() == mode;
                if (ImGui::MenuItem(EditorState::GetGizmoModeName(mode), nullptr, selected))
                    m_Editor.SetGizmoMode(mode);
            }

            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Help"))
        {
            if (ImGui::MenuItem("About Vela"))
                m_ShowAbout = true;
            ImGui::EndMenu();
        }

        ImGui::EndMainMenuBar();
    }

    void EditorApp::Impl::DrawToolbar()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float menuHeight = ImGui::GetFrameHeight();

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + menuHeight));
        ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, ToolbarHeight));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 4.0f));
        ImGui::Begin("##Toolbar", nullptr,
            PanelFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (m_Editor.IsPlaying())
        {
            if (IconButton("##stop", LucideIcon::Stop, "Stop (Space)", true, true, ImVec4(0.78f, 0.24f, 0.24f, 0.95f)))
                m_Editor.Stop();
        }
        else
        {
            if (IconButton("##play", LucideIcon::Play, "Play (Space)", true, true, ImVec4(0.16f, 0.58f, 0.31f, 0.95f)))
                m_Editor.Play();
        }

        ImGui::SameLine(0.0f, 10.0f);
        if (IconButton("##move", LucideIcon::Move, "Translate",
                m_Editor.GetGizmoMode() == EditorState::GizmoMode::Translate))
            m_Editor.SetGizmoMode(EditorState::GizmoMode::Translate);
        ImGui::SameLine(0.0f, 4.0f);
        if (IconButton("##rotate", LucideIcon::RotateCw, "Rotate",
                m_Editor.GetGizmoMode() == EditorState::GizmoMode::Rotate))
            m_Editor.SetGizmoMode(EditorState::GizmoMode::Rotate);
        ImGui::SameLine(0.0f, 4.0f);
        if (IconButton("##scale", LucideIcon::Maximize2, "Scale",
                m_Editor.GetGizmoMode() == EditorState::GizmoMode::Scale))
            m_Editor.SetGizmoMode(EditorState::GizmoMode::Scale);

        ImGui::SameLine(0.0f, 10.0f);
        if (IconButton("##undo", LucideIcon::Undo2, "Undo (Ctrl+Z)", false, m_Editor.CanUndo()))
            m_Editor.Undo();
        ImGui::SameLine(0.0f, 4.0f);
        if (IconButton("##redo", LucideIcon::Redo2, "Redo (Ctrl+Y)", false, m_Editor.CanRedo()))
            m_Editor.Redo();

        ImGui::SameLine(0.0f, 14.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s%s", m_Editor.GetScene().GetName().c_str(), m_Editor.IsDirty() ? " *" : "");

        const RendererStats& stats = m_Graphics.GetStats();
        char summary[256];
        std::snprintf(summary, sizeof(summary), "   %u draws   %u tris   %u lights   %s", stats.DrawCalls,
            stats.Triangles, stats.PointLights, m_Editor.IsPlaying() ? "playing" : "editing");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", summary);

        ImGui::End();
        ImGui::PopStyleVar();
    }

    void EditorApp::Impl::DrawEntityNode(Entity entity)
    {
        Scene& scene = m_Editor.GetScene();
        const std::string& name = scene.GetEntityName(entity);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
            ImGuiTreeNodeFlags_DefaultOpen;
        const bool hasChildren = entity.HasComponent<RelationshipComponent>() &&
            !entity.GetComponent<RelationshipComponent>().Children.empty();
        if (!hasChildren)
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        if (m_Editor.GetSelectedUUID().IsValid() && m_Editor.GetSelectedUUID() == scene.GetEntityUUID(entity))
            flags |= ImGuiTreeNodeFlags_Selected;

        const bool open = ImGui::TreeNodeEx(
            reinterpret_cast<void*>(static_cast<uintptr_t>(scene.GetEntityUUID(entity).Value())), flags, "%s",
            name.c_str());

        if (ImGui::IsItemClicked())
            m_Editor.Select(entity);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            FocusSelection();

        if (ImGui::BeginPopupContextItem())
        {
            if (ImGui::MenuItem("Focus"))
            {
                m_Editor.Select(entity);
                FocusSelection();
            }
            if (ImGui::MenuItem("Create Child"))
            {
                m_Editor.Select(entity);
                m_Editor.CreateChildEntity("Entity");
            }
            if (ImGui::MenuItem("Delete"))
            {
                m_Editor.Select(entity);
                m_Editor.DeleteSelected();
            }

            ImGui::EndPopup();
        }

        if (open && hasChildren)
        {
            std::vector<UUID> children = entity.GetComponent<RelationshipComponent>().Children;
            for (const UUID& childUUID : children)
            {
                const Entity child = scene.FindEntityByUUID(childUUID);
                if (child.IsValid())
                    DrawEntityNode(child);
            }

            ImGui::TreePop();
        }
    }

    void EditorApp::Impl::DrawHierarchy()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float top = viewport->Pos.y + ImGui::GetFrameHeight() + ToolbarHeight;

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, top));
        ImGui::SetNextWindowSize(ImVec2(HierarchyWidth, viewport->Size.y - (top - viewport->Pos.y)));
        ImGui::Begin("Hierarchy", nullptr, PanelFlags);

        const bool hasSelection = m_Editor.GetSelected().IsValid();
        if (IconButton("##create", LucideIcon::Plus, "Create Entity"))
            m_Editor.CreateEntity("Entity");
        ImGui::SameLine(0.0f, 4.0f);
        if (IconButton("##child", LucideIcon::GitBranch, "Create Child Entity", false, hasSelection))
            m_Editor.CreateChildEntity("Entity");
        ImGui::SameLine(0.0f, 4.0f);
        if (IconButton("##delete", LucideIcon::Trash2, "Delete Selected (Del)", false, hasSelection))
            m_Editor.DeleteSelected();
        ImGui::Separator();

        Scene& scene = m_Editor.GetScene();
        std::vector<UUID> roots = scene.GetRootEntities();
        for (const UUID& rootUUID : roots)
        {
            const Entity root = scene.FindEntityByUUID(rootUUID);
            if (root.IsValid())
                DrawEntityNode(root);
        }

        ImGui::End();
    }

    void EditorApp::Impl::DrawProperty(Entity entity, const std::string& type, const std::string& property)
    {
        PropertyValue value;
        if (!Properties::GetProperty(m_Editor.GetScene(), entity, type, property, value))
            return;

        ImGui::PushID(property.c_str());
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(property.c_str());
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-FLT_MIN);

        bool edited = false;
        switch (value.GetKind())
        {
            case PropertyValue::Kind::Bool:
            {
                bool current = value.AsBool();
                if (ImGui::Checkbox("##value", &current))
                {
                    m_Editor.SetProperty(type, property, PropertyValue::FromBool(current));
                    edited = true;
                }
                break;
            }
            case PropertyValue::Kind::Number:
            {
                float current = value.AsFloat();
                if (ImGui::DragFloat("##value", &current, 0.01f))
                {
                    m_Editor.SetProperty(type, property, PropertyValue::FromNumber(current));
                    edited = true;
                }
                break;
            }
            case PropertyValue::Kind::Vector:
            {
                Vector3 current = value.AsVector();
                if (ImGui::DragFloat3("##value", &current.x, 0.01f))
                {
                    m_Editor.SetProperty(type, property, PropertyValue::FromVector(current));
                    edited = true;
                }
                break;
            }
            case PropertyValue::Kind::Text:
            {
                const std::vector<std::string> options = Properties::GetEnumOptions(type, property);
                const bool isMeshPicker = (type == "meshrenderer" && property == "mesh");
                const bool isMaterialPicker = (type == "meshrenderer" && property == "material");
                const bool isScriptPicker = (type == "script" && property == "script");

                if (!options.empty())
                {
                    const std::string current = value.AsText();
                    if (ImGui::BeginCombo("##value", current.c_str()))
                    {
                        for (const std::string& option : options)
                        {
                            if (ImGui::Selectable(option.c_str(), option == current))
                            {
                                m_Editor.SetProperty(type, property, PropertyValue::FromText(option));
                                edited = true;
                            }
                        }

                        ImGui::EndCombo();
                    }
                }
                else if (isMeshPicker || isMaterialPicker || isScriptPicker)
                {
                    const std::string current = value.AsText();
                    const char* preview = current.empty() ? "(None)" : current.c_str();
                    if (ImGui::BeginCombo("##value", preview))
                    {
                        if (ImGui::Selectable("(None)", current.empty()))
                        {
                            m_Editor.SetProperty(type, property, PropertyValue::FromText(""));
                            edited = true;
                        }

                        std::vector<std::string> assets;
                        if (isMeshPicker)
                            assets = ListAssetPaths("Models", {".gltf", ".glb"});
                        else if (isMaterialPicker)
                            assets = ListAssetPaths("Materials", {".velamat"});
                        else
                            assets = ListAssetPaths("Scripts", {".lua"});

                        for (const std::string& asset : assets)
                        {
                            if (ImGui::Selectable(asset.c_str(), asset == current))
                            {
                                m_Editor.SetProperty(type, property, PropertyValue::FromText(asset));
                                edited = true;
                            }
                        }

                        ImGui::EndCombo();
                    }
                }
                else
                {
                    const std::string key = type + "." + property;
                    std::string& buffer = m_TextBuffers[key];
                    if (!ImGui::IsAnyItemActive())
                        buffer = value.AsText();

                    char text[512];
                    std::snprintf(text, sizeof(text), "%s", buffer.c_str());
                    if (ImGui::InputText("##value", text, sizeof(text)))
                        buffer = text;
                    if (ImGui::IsItemDeactivatedAfterEdit())
                    {
                        m_Editor.SetProperty(type, property, PropertyValue::FromText(buffer));
                        edited = true;
                    }
                }
                break;
            }
            case PropertyValue::Kind::None:
            default:
                ImGui::TextDisabled("-");
                break;
        }

        // A drag becomes one undo entry instead of one per frame.
        if (ImGui::IsItemActivated())
            m_Editor.BeginUndoGroup("edit " + type + "." + property);
        if (ImGui::IsItemDeactivatedAfterEdit() && m_Editor.IsUndoGroupOpen())
            m_Editor.EndUndoGroup();

        (void)edited;
        ImGui::PopID();
    }

    void EditorApp::Impl::DrawComponent(Entity entity, const std::string& type)
    {
        const std::string displayName = Properties::GetDisplayName(type);
        ImGui::PushID(type.c_str());

        const bool removable = type != "transform" && type != "relationship";
        const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth |
            ImGuiTreeNodeFlags_AllowOverlap;
        const bool open = ImGui::CollapsingHeader(displayName.c_str(), flags);

        if (removable && ImGui::BeginPopupContextItem("##componentMenu"))
        {
            if (ImGui::MenuItem("Remove"))
                m_Editor.RemoveComponent(type);
            ImGui::EndPopup();
        }

        if (open)
        {
            if (ImGui::BeginTable("##properties", 2, ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthFixed, 130.0f);
                ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
                for (const std::string& property : Properties::GetPropertyNames(type))
                    DrawProperty(entity, type, property);
                ImGui::EndTable();
            }
        }

        ImGui::PopID();
    }

    void EditorApp::Impl::DrawInspector()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float top = viewport->Pos.y + ImGui::GetFrameHeight() + ToolbarHeight;

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x - InspectorWidth, top));
        ImGui::SetNextWindowSize(ImVec2(InspectorWidth, viewport->Size.y - (top - viewport->Pos.y)));
        ImGui::Begin("Inspector", nullptr, PanelFlags);

        const Entity selected = m_Editor.GetSelected();
        if (!selected.IsValid())
        {
            ImGui::TextDisabled("Nothing selected");
            ImGui::TextWrapped("Pick an entity in the Hierarchy to inspect it.");
            ImGui::End();
            return;
        }

        Scene& scene = m_Editor.GetScene();

        char name[256];
        std::snprintf(name, sizeof(name), "%s", scene.GetEntityName(selected).c_str());
        if (ImGui::InputText("Name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue))
            m_Editor.RenameSelected(name);

        ImGui::TextDisabled("UUID %s", scene.GetEntityUUID(selected).ToString().c_str());
        ImGui::Separator();

        for (const std::string& type : Properties::GetComponentTypeNames())
        {
            if (Properties::HasComponent(scene, selected, type))
                DrawComponent(selected, type);
        }

        ImGui::Separator();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##addComponent", "Add Component..."))
        {
            for (const std::string& type : Properties::GetComponentTypeNames())
            {
                if (type == "transform" || type == "relationship")
                    continue;
                if (Properties::HasComponent(scene, selected, type))
                    continue;
                if (ImGui::Selectable(Properties::GetDisplayName(type).c_str()))
                    m_Editor.AddComponent(type);
            }

            ImGui::EndCombo();
        }

        ImGui::End();
    }

    void EditorApp::Impl::DrawViewport()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float top = viewport->Pos.y + ImGui::GetFrameHeight() + ToolbarHeight;
        const float width = std::max(viewport->Size.x - HierarchyWidth - InspectorWidth, 120.0f);
        const float height = std::max(viewport->Size.y - (top - viewport->Pos.y) - ConsoleHeight, 120.0f);

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + HierarchyWidth, top));
        ImGui::SetNextWindowSize(ImVec2(width, height));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin("Viewport", nullptr, PanelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        const ImVec2 available = ImGui::GetContentRegionAvail();
        m_ViewportPosition = ImGui::GetCursorScreenPos();
        m_ViewportSize = ImVec2(std::max(available.x, 1.0f), std::max(available.y, 1.0f));

        if (nvrhi::ITexture* display = m_Graphics.GetDisplayTexture())
        {
            ImGui::Image(ImGuiRenderer::ToTextureID(display), m_ViewportSize);
            m_ViewportHovered = ImGui::IsItemHovered();
        }
        else
        {
            m_ViewportHovered = ImGui::IsWindowHovered();
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();

        if (m_ShowColliders)
            DrawColliderOutlines();

        const Entity selected = m_Editor.GetSelected();

        // A coloured outline around the selection so it reads at a glance, even
        // when the gizmo is idle.
        if (selected.IsValid() && !m_Editor.IsPlaying())
            DrawSelectionOutline();

        // Gizmo for the selected entity.
        if (selected.IsValid() && !m_Editor.IsPlaying())
        {
            ImGuizmo::SetOrthographic(false);
            ImGuizmo::SetDrawlist(drawList);
            ImGuizmo::SetRect(m_ViewportPosition.x, m_ViewportPosition.y, m_ViewportSize.x, m_ViewportSize.y);

            const RenderView view = m_Camera.GetRenderView();
            Matrix4 viewMatrix = view.View;
            Matrix4 projectionMatrix = view.Projection;
            Matrix4 transform = m_Editor.GetSelectedWorldTransform();

            ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
            if (m_Editor.GetGizmoMode() == EditorState::GizmoMode::Rotate)
                operation = ImGuizmo::ROTATE;
            else if (m_Editor.GetGizmoMode() == EditorState::GizmoMode::Scale)
                operation = ImGuizmo::SCALE;

            ImGuizmo::Manipulate(glm::value_ptr(viewMatrix), glm::value_ptr(projectionMatrix), operation,
                ImGuizmo::LOCAL, glm::value_ptr(transform));

            if (ImGuizmo::IsUsing())
            {
                if (!m_GizmoDragging)
                {
                    m_GizmoDragging = true;
                    m_Editor.BeginUndoGroup(std::string("gizmo ") + EditorState::GetGizmoModeName(m_Editor.GetGizmoMode()));
                }

                m_Editor.SetSelectedWorldTransform(transform);
            }
            else if (m_GizmoDragging)
            {
                m_GizmoDragging = false;
                m_Editor.EndUndoGroup();
            }
        }

        // Overlay text.
        const ImVec2 textPosition = ImVec2(m_ViewportPosition.x + 10.0f, m_ViewportPosition.y + 8.0f);
        const RendererStats& stats = m_Graphics.GetStats();
        char overlay[256];
        std::snprintf(overlay, sizeof(overlay), "%s | %u draws | %u tris | %s", m_Editor.IsPlaying() ? "PLAY" : "EDIT",
            stats.DrawCalls, stats.Triangles, DescribeSelection().c_str());
        drawList->AddText(textPosition, IM_COL32(220, 230, 245, 220), overlay);

        if (m_Editor.IsPlaying())
        {
            drawList->AddRect(ImVec2(m_ViewportPosition.x, m_ViewportPosition.y),
                ImVec2(m_ViewportPosition.x + m_ViewportSize.x, m_ViewportPosition.y + m_ViewportSize.y),
                IM_COL32(90, 200, 120, 220), 0.0f, 0, 3.0f);
        }

        ImGui::End();
        ImGui::PopStyleVar();
    }

    void EditorApp::Impl::DrawSelectionOutline()
    {
        const Entity selected = m_Editor.GetSelected();
        if (!selected.IsValid())
            return;

        Scene& scene = m_Editor.GetScene();
        const Matrix4 world = scene.GetWorldTransform(selected);

        const Vector3 center = Vector3(world * Vector4(0.0f, 0.0f, 0.0f, 1.0f));
        Vector3 minimum = center - Vector3(0.25f);
        Vector3 maximum = center + Vector3(0.25f);

        // Mesh bearing entities are outlined with their world bounds; everything
        // else (lights, cameras, empty anchors) gets a small marker box.
        if (const MeshRendererComponent* meshRenderer = selected.TryGetComponent<MeshRendererComponent>();
            meshRenderer != nullptr && !meshRenderer->MeshPath.empty())
        {
            if (const Ref<Mesh> mesh = AssetManager::LoadMesh(meshRenderer->MeshPath);
                mesh != nullptr && !mesh->Primitives.empty() && mesh->LocalBounds.IsValid())
            {
                const Bounds bounds = TransformBounds(mesh->LocalBounds, world);
                minimum = bounds.Min;
                maximum = bounds.Max;
            }
        }

        const RenderView view = m_Camera.GetRenderView();
        const Matrix4 viewProjection = view.GetViewProjection();

        Vector3 corners[8];
        for (int i = 0; i < 8; ++i)
        {
            corners[i] = Vector3(
                (i & 1) ? maximum.x : minimum.x,
                (i & 2) ? maximum.y : minimum.y,
                (i & 4) ? maximum.z : minimum.z);
        }

        ImVec2 screen[8];
        bool projected[8] = {};
        bool anyVisible = false;
        for (int i = 0; i < 8; ++i)
        {
            projected[i] = ProjectToViewport(viewProjection, corners[i], m_ViewportPosition, m_ViewportSize, screen[i]);
            anyVisible = anyVisible || projected[i];
        }

        if (!anyVisible)
            return;

        static constexpr int EdgePairs[12][2] = {
            {0, 1}, {1, 3}, {3, 2}, {2, 0},
            {4, 5}, {5, 7}, {7, 6}, {6, 4},
            {0, 4}, {1, 5}, {2, 6}, {3, 7}
        };

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImU32 color = IM_COL32(255, 170, 60, 255);
        const ImU32 glow = IM_COL32(255, 170, 60, 80);

        for (const auto& edge : EdgePairs)
        {
            if (!projected[edge[0]] || !projected[edge[1]])
                continue;
            drawList->AddLine(screen[edge[0]], screen[edge[1]], glow, 5.0f);
            drawList->AddLine(screen[edge[0]], screen[edge[1]], color, 1.8f);
        }
    }

    void EditorApp::Impl::DrawColliderOutlines()
    {
        Scene& scene = m_Editor.GetScene();
        const RenderView view = m_Camera.GetRenderView();
        const Matrix4 viewProjection = view.GetViewProjection();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        static constexpr int EdgePairs[12][2] = {
            {0, 1}, {1, 3}, {3, 2}, {2, 0},
            {4, 5}, {5, 7}, {7, 6}, {6, 4},
            {0, 4}, {1, 5}, {2, 6}, {3, 7}
        };

        scene.EachEntity([&](Entity entity)
        {
            const BoxColliderComponent* box = entity.TryGetComponent<BoxColliderComponent>();
            const SphereColliderComponent* sphere = entity.TryGetComponent<SphereColliderComponent>();
            if (!box && !sphere)
                return;

            const Matrix4 world = scene.GetWorldTransform(entity);
            Vector3 translation(0.0f);
            Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
            Vector3 scale(1.0f);
            Math::DecomposeTransform(world, translation, rotation, scale);
            const Vector3 absScale = glm::max(glm::abs(scale), Vector3(0.0005f));

            const bool isTrigger = box ? box->IsTrigger : sphere->IsTrigger;
            const ImU32 color = isTrigger ? IM_COL32(250, 204, 21, 225) : IM_COL32(74, 222, 128, 225);

            if (box)
            {
                const Vector3 half = glm::max(box->HalfExtents * absScale, Vector3(0.0005f));
                const Vector3 center = translation + (rotation * (box->Offset * absScale));
                const Vector3 right = rotation * Vector3(half.x, 0.0f, 0.0f);
                const Vector3 up = rotation * Vector3(0.0f, half.y, 0.0f);
                const Vector3 forward = rotation * Vector3(0.0f, 0.0f, half.z);

                ImVec2 screen[8];
                bool projected[8] = {};
                for (int i = 0; i < 8; ++i)
                {
                    const Vector3 corner = center
                        + ((i & 1) ? right : -right)
                        + ((i & 2) ? up : -up)
                        + ((i & 4) ? forward : -forward);
                    projected[i] = ProjectToViewport(viewProjection, corner, m_ViewportPosition, m_ViewportSize,
                        screen[i]);
                }

                for (const auto& edge : EdgePairs)
                {
                    if (!projected[edge[0]] || !projected[edge[1]])
                        continue;
                    drawList->AddLine(screen[edge[0]], screen[edge[1]], color, 1.4f);
                }
            }

            if (sphere)
            {
                const float maxScale = std::max({absScale.x, absScale.y, absScale.z});
                const float radius = std::max(sphere->Radius * maxScale, 0.0005f);
                const Vector3 center = translation + (rotation * (sphere->Offset * absScale));
                const Vector3 axes[3] = {
                    rotation * Vector3(1.0f, 0.0f, 0.0f),
                    rotation * Vector3(0.0f, 1.0f, 0.0f),
                    rotation * Vector3(0.0f, 0.0f, 1.0f)
                };

                constexpr int Segments = 24;
                for (int plane = 0; plane < 3; ++plane)
                {
                    const Vector3& a = axes[plane];
                    const Vector3& b = axes[(plane + 1) % 3];
                    ImVec2 prev{};
                    bool prevValid = false;
                    for (int s = 0; s <= Segments; ++s)
                    {
                        const float angle = (static_cast<float>(s) / static_cast<float>(Segments)) * 6.2831853f;
                        const Vector3 pt = center + (a * std::cos(angle) + b * std::sin(angle)) * radius;
                        ImVec2 cur{};
                        const bool curValid = ProjectToViewport(viewProjection, pt, m_ViewportPosition,
                            m_ViewportSize, cur);
                        if (prevValid && curValid)
                            drawList->AddLine(prev, cur, color, 1.4f);
                        prev = cur;
                        prevValid = curValid;
                    }
                }
            }
        });
    }

    std::string EditorApp::Impl::DescribeSelection() const
    {
        const Entity selected = m_Editor.GetSelected();
        if (!selected.IsValid())
            return "no selection";

        return m_Editor.GetScene().GetEntityName(selected);
    }

    void EditorApp::Impl::DrawConsole()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float height = ConsoleHeight;
        const float width = std::max(viewport->Size.x - HierarchyWidth - InspectorWidth, 120.0f);

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + HierarchyWidth, viewport->Pos.y + viewport->Size.y - height));
        ImGui::SetNextWindowSize(ImVec2(width, height));
        ImGui::Begin("Console", nullptr, PanelFlags);

        if (ImGui::Button("Clear"))
            m_Editor.ClearConsole();
        ImGui::SameLine();
        ImGui::TextDisabled("%zu entries", m_Editor.GetConsole().size());
        ImGui::Separator();

        ImGui::BeginChild("##consoleScroll", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_HorizontalScrollbar);
        const std::vector<EditorState::ConsoleEntry>& entries = m_Editor.GetConsole();
        for (const EditorState::ConsoleEntry& entry : entries)
        {
            if (entry.IsError)
                ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), "%s", entry.Text.c_str());
            else
                ImGui::TextUnformatted(entry.Text.c_str());
        }

        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f)
            ImGui::SetScrollHereY(1.0f);

        ImGui::EndChild();
        ImGui::End();
    }

    void EditorApp::Impl::DrawModals()
    {
        if (m_ShowOpenScene)
        {
            ImGui::OpenPopup("Open Scene");
            m_ShowOpenScene = false;
        }

        if (ImGui::BeginPopupModal("Open Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextDisabled("Scenes in %s", VFS::Resolve("Scenes").string().c_str());
            ImGui::Separator();
            for (const std::string& file : m_SceneFiles)
            {
                if (ImGui::Selectable(file.c_str()))
                {
                    m_Editor.OpenScene(VFS::Resolve("Scenes/" + file));
                    ImGui::CloseCurrentPopup();
                }
            }

            if (ImGui::Button("Cancel"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (m_ShowSaveAs)
        {
            ImGui::OpenPopup("Save Scene As");
            m_ShowSaveAs = false;
        }

        if (ImGui::BeginPopupModal("Save Scene As", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextDisabled("Paths resolve against %s", VFS::GetAssetRoot().string().c_str());
            ImGui::SetNextItemWidth(420.0f);
            ImGui::InputText("##path", m_PathBuffer, sizeof(m_PathBuffer));
            if (ImGui::Button("Save"))
            {
                const std::filesystem::path path = m_PathBuffer[0] == '/' || m_PathBuffer[0] == '.'
                    ? std::filesystem::path(m_PathBuffer)
                    : VFS::Resolve(m_PathBuffer);
                if (m_Editor.SaveSceneAs(path))
                    ImGui::CloseCurrentPopup();
            }

            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (m_ShowAbout)
        {
            ImGui::OpenPopup("About Vela");
            m_ShowAbout = false;
        }

        if (ImGui::BeginPopupModal("About Vela", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Text("%s %s", EngineName, EngineVersionString);
            ImGui::TextDisabled("%s", m_Graphics.GetContext().GetDeviceName().c_str());
            ImGui::TextDisabled("Dear ImGui %s, ImGuizmo, Lua 5.4, Jolt Physics", ImGui::GetVersion());
            ImGui::Separator();
            ImGui::TextUnformatted("Everything the editor does is also a VelaCli command:");
            ImGui::TextUnformatted("  VelaCli --scene Scenes/EngineShowcase.velascene --command \"simulate 2\"");
            if (ImGui::Button("Close"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    void EditorApp::Impl::RenderFrame(float deltaTime)
    {
        ImGuiIO& io = ImGui::GetIO();
        if (m_Options.Headless)
        {
            io.DisplaySize = ImVec2(static_cast<float>(m_Options.Width), static_cast<float>(m_Options.Height));
            io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
            io.DeltaTime = deltaTime > 0.0f ? deltaTime : 1.0f / 60.0f;
        }

        if (!io.WantTextInput)
        {
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S) && !m_Editor.GetScenePath().empty())
                m_Editor.SaveScene();
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z))
                m_Editor.Undo();
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y))
                m_Editor.Redo();
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N))
                m_Editor.NewScene("Untitled");
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete) && m_Editor.GetSelected().IsValid() && !io.WantTextInput)
            m_Editor.DeleteSelected();
        if (ImGui::IsKeyPressed(ImGuiKey_Space) && !io.WantTextInput)
            m_Editor.TogglePlay();

        UpdateCameraInput(deltaTime);

        if (m_Editor.IsPlaying())
        {
            PlaySession* session = m_Editor.GetCommands().GetActivePlaySession();
            if (session)
                session->Update(deltaTime);
        }

        // The scene is rendered with the size the viewport had last frame, which is
        // all the layout needs: a resize settles within one frame.
        m_Graphics.SetViewportSize(static_cast<uint32_t>(m_ViewportSize.x), static_cast<uint32_t>(m_ViewportSize.y));

        if (!m_Graphics.BeginFrame())
        {
            if (m_Window)
            {
                int width = 0;
                int height = 0;
                glfwGetFramebufferSize(m_Window, &width, &height);
                if (width > 0 && height > 0)
                    m_Graphics.OnWindowResize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
            }

            return;
        }

        // The scene is drawn first: rendering may recreate the targets, and the
        // viewport image must point at the texture this frame produced.
        Scene& scene = m_Editor.GetScene();
        if (m_Editor.IsPlaying() && scene.GetPrimaryCamera().IsValid())
            m_Graphics.RenderScene(scene);
        else
            m_Graphics.RenderScene(scene, m_Camera.GetRenderView());

        m_Ui.BeginFrame();

        DrawMenuBar();
        DrawToolbar();
        DrawHierarchy();
        DrawInspector();
        DrawViewport();
        DrawConsole();
        DrawModals();

        m_Ui.EndFrame();

        nvrhi::ITexture* uiTexture = GetUiTexture();
        nvrhi::IFramebuffer* uiFramebuffer = GetUiFramebuffer();
        if (uiTexture && uiFramebuffer)
        {
            if (m_Options.Headless)
                m_Graphics.GetCommandList()->clearTextureFloat(uiTexture, nvrhi::AllSubresources,
                    nvrhi::Color(0.055f, 0.06f, 0.075f, 1.0f));
            else
                m_Graphics.ClearSwapchain(Vector4(0.055f, 0.06f, 0.075f, 1.0f));

            m_Ui.Render(m_Graphics.GetCommandList(), uiFramebuffer);

            const bool captureThisFrame = !m_Options.ScreenshotPath.empty() &&
                (m_Options.Frames == 0 || m_FrameIndex + 1 >= m_Options.Frames);
            if (captureThisFrame && !m_Options.Headless)
            {
                // The swapchain is not readable after present, so copy it inside the frame.
                if (!m_CaptureTexture)
                {
                    const nvrhi::TextureDesc desc = uiTexture->getDesc();
                    m_CaptureTexture = m_Graphics.CreateRenderTexture(desc.width, desc.height, desc.format);
                    if (m_CaptureTexture)
                        m_Ui.ClearTextureCache();
                }

                if (m_CaptureTexture)
                {
                    nvrhi::ICommandList* commandList = m_Graphics.GetCommandList();
                    commandList->setTextureState(m_CaptureTexture, nvrhi::AllSubresources,
                        nvrhi::ResourceStates::CopyDest);
                    commandList->copyTexture(m_CaptureTexture, nvrhi::TextureSlice(), uiTexture, nvrhi::TextureSlice());
                    commandList->setTextureState(m_CaptureTexture, nvrhi::AllSubresources,
                        nvrhi::ResourceStates::Common);
                }
            }
            else if (captureThisFrame)
            {
                m_CaptureTexture = m_UiTexture;
            }
        }

        m_Graphics.EndFrame();
        ++m_FrameIndex;
    }

    bool EditorApp::Impl::SaveScreenshot(const std::filesystem::path& path)
    {
        if (!m_CaptureTexture)
        {
            VELA_CORE_ERROR("No frame was captured for the screenshot");
            return false;
        }

        m_Graphics.WaitIdle();
        const bool saved = m_Graphics.SaveTextureToPNG(m_CaptureTexture, path);
        if (m_Options.Headless)
            m_CaptureTexture = nullptr;

        return saved;
    }

    EditorApp::EditorApp(EditorOptions options)
        : m_Impl(CreateScope<Impl>(std::move(options)))
    {
    }

    EditorApp::~EditorApp()
    {
        if (m_Impl)
            m_Impl->Shutdown();
    }

    int EditorApp::Run()
    {
        if (!m_Impl->Init())
        {
            m_Impl->Shutdown();
            return 1;
        }

        VELA_CORE_INFO("Vela editor running. Play/Stop, gizmos and the inspector are all command backed.");

        const uint32_t frameLimit = m_Impl->m_Options.Headless ? std::max(m_Impl->m_Options.Frames, 1u)
                                                             : m_Impl->m_Options.Frames;

        while (m_Impl->m_Running)
        {
            if (!m_Impl->m_Options.Headless)
            {
                glfwPollEvents();
                if (glfwWindowShouldClose(m_Impl->m_Window))
                    m_Impl->m_Running = false;

                int width = 0;
                int height = 0;
                glfwGetFramebufferSize(m_Impl->m_Window, &width, &height);
                if (width <= 0 || height <= 0)
                    continue;

                if (width != m_Impl->m_FramebufferWidth || height != m_Impl->m_FramebufferHeight)
                {
                    m_Impl->m_FramebufferWidth = width;
                    m_Impl->m_FramebufferHeight = height;
                    m_Impl->m_Graphics.OnWindowResize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                    m_Impl->m_Ui.ClearTextureCache();
                }
            }

            float deltaTime = 1.0f / 60.0f;
            if (!m_Impl->m_Options.Headless)
            {
                const double now = glfwGetTime();
                deltaTime = std::clamp(static_cast<float>(now - m_Impl->m_LastTime), 0.0f, 0.1f);
                m_Impl->m_LastTime = now;
            }

            m_Impl->RenderFrame(deltaTime);

            if (frameLimit != 0 && m_Impl->m_FrameIndex >= frameLimit)
                m_Impl->m_Running = false;
        }

        int exitCode = 0;
        if (!m_Impl->m_Options.ScreenshotPath.empty())
        {
            const std::filesystem::path output = std::filesystem::absolute(m_Impl->m_Options.ScreenshotPath);
            if (m_Impl->SaveScreenshot(output))
                VELA_CORE_INFO("Wrote editor screenshot to %s", output.string().c_str());
            else
            {
                VELA_CORE_ERROR("Failed to write the editor screenshot");
                exitCode = 1;
            }
        }

        return exitCode;
    }
}
