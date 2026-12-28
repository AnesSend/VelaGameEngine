#include "VelaPch.h"

#include "Vela/ImGui/ImGuiContext.h"

#include "Vela/Core/Log.h"

#include "imgui.h"
#include "imgui_impl_glfw.h"

#include <GLFW/glfw3.h>

namespace Vela
{
    bool CreateImGuiContext(GLFWwindow* window, ImGuiPlatform platform)
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();

        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.BackendRendererName = platform == ImGuiPlatform::Vulkan ? "nvrhi" : "OpenGL";

        ImGui::StyleColorsDark();
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 4.0f;
        style.FrameRounding = 3.0f;
        style.GrabRounding = 3.0f;
        style.WindowBorderSize = 1.0f;
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.09f, 0.11f, 1.0f);
        style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.16f, 0.18f, 0.24f, 1.0f);
        style.Colors[ImGuiCol_Header] = ImVec4(0.22f, 0.32f, 0.48f, 0.85f);
        style.Colors[ImGuiCol_Button] = ImVec4(0.20f, 0.26f, 0.36f, 1.0f);
        style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.38f, 0.52f, 1.0f);

        if (window)
        {
            const bool installed = platform == ImGuiPlatform::Vulkan
                ? ImGui_ImplGlfw_InitForVulkan(window, true)
                : ImGui_ImplGlfw_InitForOpenGL(window, true);
            if (!installed)
            {
                VELA_CORE_ERROR("Failed to initialize the ImGui GLFW backend");
                ImGui::DestroyContext();
                return false;
            }
        }

        return true;
    }

    void DestroyImGuiContext()
    {
        if (ImGui::GetCurrentContext() == nullptr)
            return;

        if (ImGui::GetIO().BackendPlatformUserData != nullptr)
            ImGui_ImplGlfw_Shutdown();

        ImGui::DestroyContext();
    }
}
