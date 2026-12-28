#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Renderer/GraphicsTypes.h"
#include "Vela/Renderer/RendererBackend.h"

#include <filesystem>
#include <vector>

struct GLFWwindow;

namespace Vela
{
    class Scene;
    class Camera;

    // Front end the editor, the runtime and the tests use. It owns the window and
    // exactly one backend, so nothing above this class knows whether the frames are
    // drawn with Vulkan or OpenGL.
    //
    // Backend selection: RendererSpec::Backend picks one explicitly, BackendKind::Auto
    // tries Vulkan and falls back to OpenGL when the machine has no Vulkan 1.3 driver.
    // The VELA_BACKEND environment variable ("vulkan" or "opengl") overrides Auto.
    class Renderer
    {
    public:
        Renderer();
        ~Renderer();

        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        bool Init(const RendererSpec& spec);
        void Shutdown();

        // Starts recording the frame. Returns false if the swapchain needs to be
        // recreated (the caller should resize and try again next frame).
        bool BeginFrame();
        void EndFrame();

        void OnWindowResize(uint32_t width, uint32_t height);

        // Resizes the internal scene targets. The editor calls this with the
        // viewport size, the runtime with the window size.
        void SetViewportSize(uint32_t width, uint32_t height);

        void RenderScene(Scene& scene, const RenderView& view);
        void RenderScene(Scene& scene);

        // Copies the tonemapped scene image into the swapchain. The runtime lets
        // EndFrame do this; the editor turns it off with SetCompositeToSwapchain
        // and draws the scene texture plus its UI itself.
        void Composite();
        void SetCompositeToSwapchain(bool enable);
        bool GetCompositeToSwapchain() const;

        // Fills the current swapchain image, used by the editor as a UI backdrop.
        void ClearSwapchain(const Vector4& color);
        void ClearToColor(const Vector4& color);
        void WaitIdle();

        // Tonemapped, display referred image of the last rendered scene.
        TextureHandle GetDisplayTexture() const;
        uint32_t GetDisplayWidth() const;
        uint32_t GetDisplayHeight() const;
        uint32_t GetViewportWidth() const;
        uint32_t GetViewportHeight() const;
        bool IsHeadless() const;

        const RendererStats& GetStats() const;
        const GraphicsCapabilities& GetCapabilities() const;
        BackendKind GetBackendKind() const;
        bool HasBackend() const { return m_Backend != nullptr; }

        // Copies a texture into RGBA8 pixels, row 0 first.
        bool ReadbackTexture(TextureHandle texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
            uint32_t& outHeight);
        bool SaveTextureToPNG(TextureHandle texture, const std::filesystem::path& path);

        // Dear ImGui, used by the editor.
        bool InitUi(GLFWwindow* window);
        void ShutdownUi();
        void BeginUiFrame();
        void EndUiFrame();
        void RenderUi(bool capture);
        uint64_t GetUiTextureId(TextureHandle texture);
        void InvalidateUiTextureCache();
        TextureHandle GetUiCaptureTexture() const;

        // Window created for the backend, null when running headless on Vulkan.
        GLFWwindow* GetWindow() const { return m_Window; }

    private:
        bool InitBackend(BackendKind kind, const RendererSpec& spec);
        bool CreateNativeWindow(BackendKind kind, const RendererSpec& spec, bool visible);
        void DestroyNativeWindow();

        Scope<RendererBackend> m_Backend;
        GLFWwindow* m_Window = nullptr;
        bool m_OwnsWindow = false;
        bool m_OwnsGlfw = false;
        uint32_t m_Width = 0;
        uint32_t m_Height = 0;
        bool m_Headless = false;
        GraphicsCapabilities m_NoCapabilities;
        RendererStats m_NoStats;
    };
}
