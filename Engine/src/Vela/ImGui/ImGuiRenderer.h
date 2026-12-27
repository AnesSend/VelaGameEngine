#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Renderer/VulkanRenderer.h"
#include "Vela/Renderer/ShaderLibrary.h"

#include <nvrhi/nvrhi.h>

#include "imgui.h"

struct GLFWwindow;

namespace Vela
{
    // Dear ImGui on NVRHI, used by the Vulkan backend so the editor UI shares one
    // device, one command list and one frame with the renderer instead of fighting it
    // for the swapchain. Textures handed to ImGui::Image are plain nvrhi textures.
    class ImGuiRenderer
    {
    public:
        ImGuiRenderer();
        ~ImGuiRenderer();

        ImGuiRenderer(const ImGuiRenderer&) = delete;
        ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

        bool Init(GLFWwindow* window, VulkanRenderer& renderer);
        void Shutdown();
        bool IsInitialized() const { return m_Initialized; }

        // Wraps ImGui::NewFrame for the platform input backend.
        void BeginFrame();
        // Wraps ImGui::Render and keeps the draw data for Render().
        void EndFrame();

        // Records the UI into the current command list, drawing on top of whatever
        // the framebuffer already contains.
        void Render(nvrhi::ICommandList* commandList, nvrhi::IFramebuffer* framebuffer);

        // Binding sets are cached per texture; call this when targets are recreated.
        void ClearTextureCache();

        static ImTextureID ToTextureID(nvrhi::ITexture* texture);
        static nvrhi::ITexture* FromTextureID(ImTextureID textureID);

    private:
        void CreatePipeline(nvrhi::Format colorFormat);
        void UpdateTextures(const ImVector<ImTextureData*>& textures, nvrhi::ICommandList* commandList);
        void DestroyTextures();
        nvrhi::IBindingSet* GetTextureBindingSet(nvrhi::ITexture* texture);
        void EnsureBuffers(uint32_t vertexCount, uint32_t indexCount);

        struct Data;
        Scope<Data> m_Data;
        Scope<ShaderLibrary> m_Shaders;
        nvrhi::IDevice* m_Device = nullptr;
        VulkanRenderer* m_Renderer = nullptr;
        GLFWwindow* m_Window = nullptr;
        bool m_Initialized = false;
        bool m_FrameOpen = false;
        bool m_HasPlatformBackend = false;
    };
}
