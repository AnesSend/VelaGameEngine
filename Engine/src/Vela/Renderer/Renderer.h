#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"
#include "Vela/Renderer/VulkanContext.h"

#include <nvrhi/nvrhi.h>

struct GLFWwindow;

namespace Vela
{
    class Scene;
    class Camera;

    struct RendererSpec
    {
        GLFWwindow* Window = nullptr;
        bool Headless = false;
        bool EnableValidation = false;
        bool VSync = true;
        uint32_t Width = 1280;
        uint32_t Height = 720;
    };

    // Per-frame statistics surfaced in the editor and the tests.
    struct RendererStats
    {
        uint32_t DrawCalls = 0;
        uint32_t VisibleObjects = 0;
        uint32_t CulledObjects = 0;
        uint32_t ShadowCasters = 0;
        uint32_t Triangles = 0;
        uint32_t PointLights = 0;
    };

    // Describes the camera used to render a frame.
    struct RenderView
    {
        Matrix4 View{1.0f};
        Matrix4 Projection{1.0f};
        Vector3 Position{0.0f};
        float NearClip = 0.1f;
        float FarClip = 1000.0f;
        uint32_t Width = 1;
        uint32_t Height = 1;

        Matrix4 GetViewProjection() const { return Projection * View; }
        static RenderView FromCamera(const Camera& camera);
    };

    // Forward PBR renderer: cascaded soft shadows, IBL, SSAO, HDR bloom and
    // tonemapping. Scene frames are rendered into an internal LDR texture so the
    // editor can present them inside a viewport, while the runtime composites
    // that texture straight into the swapchain.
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
        void SetLowPowerPreview(bool enabled) { m_LowPowerPreview = enabled; }

        void RenderScene(Scene& scene, const RenderView& view);
        void RenderScene(Scene& scene);

        // Copies the tonemapped scene image into the swapchain. The runtime lets
        // EndFrame do this; the editor turns it off with SetCompositeToSwapchain
        // and draws the scene texture plus its UI itself.
        void Composite();
        void SetCompositeToSwapchain(bool enable) { m_CompositeToSwapchain = enable; }
        bool GetCompositeToSwapchain() const { return m_CompositeToSwapchain; }

        // Fills the current swapchain image, used by the editor as a UI backdrop.
        void ClearSwapchain(const Vector4& color);

        VulkanContext& GetContext() { return m_Context; }
        const VulkanContext& GetContext() const { return m_Context; }
        nvrhi::IDevice* GetDevice() const { return m_Context.GetNvrhiDevice(); }
        nvrhi::ICommandList* GetCommandList() const;

        // Tonemapped, display referred image of the last rendered scene.
        nvrhi::ITexture* GetDisplayTexture() const;
        // HDR image before tonemapping, useful for debugging.
        nvrhi::ITexture* GetHDRTexture() const;
        nvrhi::IFramebuffer* GetSwapchainFramebuffer() const;

        uint32_t GetDisplayWidth() const { return m_DisplayWidth; }
        uint32_t GetDisplayHeight() const { return m_DisplayHeight; }
        uint32_t GetViewportWidth() const { return m_ViewportWidth; }
        uint32_t GetViewportHeight() const { return m_ViewportHeight; }

        bool IsHeadless() const { return m_Context.IsHeadless(); }

        const RendererStats& GetStats() const { return m_Stats; }

        void ClearToColor(const Vector4& color);
        void WaitIdle();

        // Offscreen helpers used by the editor and automated tests.
        bool ReadbackTexture(nvrhi::ITexture* texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
            uint32_t& outHeight);
        bool SaveTextureToPNG(nvrhi::ITexture* texture, const std::filesystem::path& path);
        nvrhi::TextureHandle CreateRenderTexture(uint32_t width, uint32_t height, nvrhi::Format format,
            bool withMips = false);
        nvrhi::TextureHandle CreateDepthTexture(uint32_t width, uint32_t height, const char* debugName);

    private:
        struct Data;

        void CreateBindingLayouts();
        void CreatePipelines();
        void CreateSamplers();
        void CreateDefaultTextures();
        void EnsureTargets();
        void EnsureSwapchainFramebuffer();
        void DestroyTargets();
        void CreateTargets();
        void RebuildFrameBindingSet();

        void UpdateFrameConstants(Scene& scene, const RenderView& view);
        void CollectDrawItems(Scene& scene, const RenderView& view);
        void EnsureEnvironment(Scene& scene);
        void PrepareSceneResources(Scene& scene);
        void EnsureConstantBuffers();
        void RenderShadowMaps(Scene& scene);
        void RenderPrepass(Scene& scene);
        void RenderAmbientOcclusion();
        void RenderOpaque(Scene& scene);
        void RenderSky();
        void RenderTransparent(Scene& scene);
        void RenderBloom();
        void RenderTonemap();

        VulkanContext m_Context;
        Scope<Data> m_Data;
        nvrhi::CommandListHandle m_CommandList;
        nvrhi::FramebufferHandle m_SwapchainFramebuffer;
        nvrhi::GraphicsPipelineHandle m_CompositePipeline;
        nvrhi::Format m_CompositeFormat = nvrhi::Format::UNKNOWN;
        uint32_t m_DisplayWidth = 0;
        uint32_t m_DisplayHeight = 0;
        uint32_t m_ViewportWidth = 0;
        uint32_t m_ViewportHeight = 0;
        RendererStats m_Stats;
        bool m_Initialized = false;
        bool m_CompositePending = false;
        bool m_CompositeToSwapchain = true;
        bool m_LowPowerPreview = false;
        float m_ElapsedSeconds = 0.0f;
    };
}
