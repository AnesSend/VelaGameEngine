#include "VelaPch.h"

#include "Vela/ImGui/OpenGLImGuiRenderer.h"

#include "Vela/Core/Log.h"
#include "Vela/ImGui/ImGuiContext.h"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

namespace Vela
{
    OpenGLImGuiRenderer::OpenGLImGuiRenderer() = default;

    OpenGLImGuiRenderer::~OpenGLImGuiRenderer()
    {
        Shutdown();
    }

    bool OpenGLImGuiRenderer::Init(GLFWwindow* window)
    {
        if (m_Initialized)
            return true;

        if (!CreateImGuiContext(window, ImGuiPlatform::OpenGL))
            return false;

        m_HasPlatformBackend = window != nullptr;

        // The engine targets GLSL 4.00 because that is the newest shader language the
        // Intel Ivy Bridge driver accepts, see docs/OpenGLBackend.md.
        if (!ImGui_ImplOpenGL3_Init("#version 400 core"))
        {
            VELA_CORE_ERROR("Failed to initialize the ImGui OpenGL backend");
            DestroyImGuiContext();
            m_HasPlatformBackend = false;
            return false;
        }

        m_Initialized = true;
        VELA_CORE_INFO("ImGui %s ready (OpenGL)", ImGui::GetVersion());
        return true;
    }

    void OpenGLImGuiRenderer::Shutdown()
    {
        if (!m_Initialized)
            return;

        ImGui_ImplOpenGL3_Shutdown();
        m_HasPlatformBackend = false;
        DestroyImGuiContext();
        m_Initialized = false;
    }

    void OpenGLImGuiRenderer::BeginFrame()
    {
        if (!m_Initialized)
            return;

        if (m_HasPlatformBackend)
            ImGui_ImplGlfw_NewFrame();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
    }

    void OpenGLImGuiRenderer::EndFrame()
    {
        if (m_Initialized)
            ImGui::Render();
    }

    void OpenGLImGuiRenderer::Render()
    {
        if (!m_Initialized)
            return;

        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
}
