#include "EditorApp.h"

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
        constexpr float ToolbarHeight = 40.0f;
        constexpr float ConsoleHeight = 190.0f;

        float GetHierarchyWidth(float mainWidth)
        {
            return std::clamp(mainWidth * 0.175f, 240.0f, 280.0f);
        }

        float GetInspectorWidth(float mainWidth)
        {
            return std::clamp(mainWidth * 0.225f, 320.0f, 360.0f);
        }

        float GetConsoleHeight(float mainHeight)
        {
            return std::clamp(mainHeight * 0.205f, 160.0f, ConsoleHeight);
        }

        const ImGuiWindowFlags PanelFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus;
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
        bool m_GizmoHovered = false;

        std::unordered_map<std::string, std::string> m_TextBuffers;
        std::vector<std::string> m_SceneFiles;

        bool m_ShowOpenScene = false;
        bool m_ShowSaveAs = false;
        bool m_ShowAbout = false;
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
        if (!m_ViewportHovered || m_GizmoHovered || m_GizmoDragging || ImGuizmo::IsUsing())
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
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 0.0f));
        ImGui::Begin("##Toolbar", nullptr,
            PanelFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        ImGui::SetCursorPosY((ToolbarHeight - ImGui::GetFrameHeight()) * 0.5f);

        if (m_Editor.IsPlaying())
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.65f, 0.20f, 0.20f, 1.0f));
            if (ImGui::Button("Stop", ImVec2(64.0f, 24.0f)))
                m_Editor.Stop();
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.24f, 1.0f));
            if (ImGui::Button("Play", ImVec2(64.0f, 24.0f)))
                m_Editor.Play();
            ImGui::PopStyleColor();
        }

        ImGui::SameLine(0.0f, 10.0f);
        ImGui::TextUnformatted("|");
        ImGui::SameLine(0.0f, 10.0f);

        for (EditorState::GizmoMode mode : {EditorState::GizmoMode::Translate, EditorState::GizmoMode::Rotate,
                 EditorState::GizmoMode::Scale})
        {
            const bool active = m_Editor.GetGizmoMode() == mode;
            if (active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.42f, 0.62f, 1.0f));
            const float width = mode == EditorState::GizmoMode::Translate ? 72.0f :
                mode == EditorState::GizmoMode::Rotate ? 64.0f : 56.0f;
            if (ImGui::Button(EditorState::GetGizmoModeName(mode), ImVec2(width, 24.0f)))
                m_Editor.SetGizmoMode(mode);
            if (active)
                ImGui::PopStyleColor();
            ImGui::SameLine();
        }

        const bool localSpace = m_Editor.GetGizmoSpace() == EditorState::GizmoSpace::Local;
        if (localSpace)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.42f, 0.62f, 1.0f));
        if (ImGui::Button(localSpace ? "Local" : "World", ImVec2(64.0f, 24.0f)))
            m_Editor.SetGizmoSpace(localSpace ? EditorState::GizmoSpace::World : EditorState::GizmoSpace::Local);
        if (localSpace)
            ImGui::PopStyleColor();

        ImGui::SameLine(0.0f, 10.0f);
        ImGui::TextUnformatted("|");
        ImGui::SameLine(0.0f, 10.0f);
        if (ImGui::Button("Undo", ImVec2(56.0f, 24.0f)) && m_Editor.CanUndo())
            m_Editor.Undo();
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button("Redo", ImVec2(56.0f, 24.0f)) && m_Editor.CanRedo())
            m_Editor.Redo();

        if (viewport->Size.x >= 980.0f)
        {
            const RendererStats& stats = m_Graphics.GetStats();
            char sceneLabel[128];
            std::snprintf(sceneLabel, sizeof(sceneLabel), "%s%s",
                m_Editor.GetScene().GetName().c_str(), m_Editor.IsDirty() ? " *" : "");
            char summary[160];
            std::snprintf(summary, sizeof(summary), "%u draws  %u tris  %u lights",
                stats.DrawCalls, stats.Triangles, stats.PointLights);

            const float rightWidth = std::max(ImGui::CalcTextSize(sceneLabel).x +
                ImGui::CalcTextSize(summary).x + 32.0f, 280.0f);
            ImGui::SetCursorPosX(std::max(viewport->Size.x - rightWidth - 8.0f,
                ImGui::GetCursorPosX() + 16.0f));
            ImGui::SetCursorPosY((ToolbarHeight - ImGui::GetFrameHeight()) * 0.5f);
            ImGui::Text("%s", sceneLabel);
            ImGui::SameLine(0.0f, 16.0f);
            ImGui::TextDisabled("%s", summary);
        }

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
        const float hierarchyWidth = GetHierarchyWidth(viewport->Size.x);

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, top));
        ImGui::SetNextWindowSize(ImVec2(hierarchyWidth, viewport->Size.y - (top - viewport->Pos.y)));
        ImGui::Begin("Hierarchy", nullptr, PanelFlags);

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
        if (ImGui::Button("Create", ImVec2(66.0f, 24.0f)))
            m_Editor.CreateEntity("Entity");
        ImGui::SameLine();
        if (ImGui::Button("Child", ImVec2(66.0f, 24.0f)) && m_Editor.GetSelected().IsValid())
            m_Editor.CreateChildEntity("Entity");
        ImGui::SameLine();
        if (ImGui::Button("Delete", ImVec2(66.0f, 24.0f)) && m_Editor.GetSelected().IsValid())
            m_Editor.DeleteSelected();
        ImGui::PopStyleVar();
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
        const float inspectorWidth = GetInspectorWidth(viewport->Size.x);

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x - inspectorWidth, top));
        ImGui::SetNextWindowSize(ImVec2(inspectorWidth, viewport->Size.y - (top - viewport->Pos.y)));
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
        const float hierarchyWidth = GetHierarchyWidth(viewport->Size.x);
        const float inspectorWidth = GetInspectorWidth(viewport->Size.x);
        const float consoleHeight = GetConsoleHeight(viewport->Size.y);
        const float width = std::max(viewport->Size.x - hierarchyWidth - inspectorWidth, 120.0f);
        const float height = std::max(viewport->Size.y - (top - viewport->Pos.y) - consoleHeight, 120.0f);

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + hierarchyWidth, top));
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

        // Gizmo for the selected entity.
        const Entity selected = m_Editor.GetSelected();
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

            const ImGuizmo::MODE mode = m_Editor.GetGizmoSpace() == EditorState::GizmoSpace::Local
                ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
            ImGuizmo::Manipulate(glm::value_ptr(viewMatrix), glm::value_ptr(projectionMatrix), operation,
                mode, glm::value_ptr(transform));
            m_GizmoHovered = ImGuizmo::IsOver();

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
        else
        {
            m_GizmoHovered = false;
            if (m_GizmoDragging)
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
        const float hierarchyWidth = GetHierarchyWidth(viewport->Size.x);
        const float inspectorWidth = GetInspectorWidth(viewport->Size.x);
        const float height = GetConsoleHeight(viewport->Size.y);
        const float width = std::max(viewport->Size.x - hierarchyWidth - inspectorWidth, 120.0f);

        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + hierarchyWidth, viewport->Pos.y + viewport->Size.y - height));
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
