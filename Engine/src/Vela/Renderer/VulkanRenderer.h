#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"
#include "Vela/Renderer/RendererBackend.h"
#include "Vela/Renderer/VulkanContext.h"

#include <nvrhi/nvrhi.h>

struct GLFWwindow;

namespace Vela
{
    class Scene;
    class Camera;
    class ImGuiRenderer;

    // Forward PBR renderer on Vulkan: cascaded soft shadows, IBL, SSAO, HDR bloom
    // and tonemapping. Scene frames are rendered into an internal LDR texture so the
    // editor can present them inside a viewport, while the runtime composites that
    // texture straight into the swapchain.
    //
    // Everything above RendererBackend is API agnostic; the nvrhi accessors below
    // are only for code that is part of this backend (the Dear ImGui bindings).
    class VulkanRenderer : public RendererBackend
    {
    public:
        VulkanRenderer();
        ~VulkanRenderer() override;

        VulkanRenderer(const VulkanRenderer&) = delete;
        VulkanRenderer& operator=(const VulkanRenderer&) = delete;

        BackendKind GetKind() const override { return BackendKind::Vulkan; }
        const GraphicsCapabilities& GetCapabilities() const override { return m_Capabilities; }

        bool Init(const RendererSpec& spec) override;
        void Shutdown() override;

        bool BeginFrame() override;
        void EndFrame() override;

        void OnWindowResize(uint32_t width, uint32_t height) override;

        void SetViewportSize(uint32_t width, uint32_t height) override;

        void RenderScene(Scene& scene, const RenderView& view) override;
        void RenderScene(Scene& scene) override;

        void Composite() override;
        void SetCompositeToSwapchain(bool enable) override { m_CompositeToSwapchain = enable; }
        bool GetCompositeToSwapchain() const override { return m_CompositeToSwapchain; }

        void ClearSwapchain(const Vector4& color) override;
        void ClearToColor(const Vector4& color) override;
        void WaitIdle() override;

        TextureHandle GetDisplayTexture() const override;
        // Size of the tonemapped image, which follows the viewport rather than the
        // window, so the editor can render at a different resolution than it presents.
        uint32_t GetDisplayWidth() const override;
        uint32_t GetDisplayHeight() const override;
        uint32_t GetViewportWidth() const override { return m_ViewportWidth; }
        uint32_t GetViewportHeight() const override { return m_ViewportHeight; }
        bool IsHeadless() const override { return m_Context.IsHeadless(); }
        const RendererStats& GetStats() const override { return m_Stats; }

        bool ReadbackTexture(TextureHandle texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
            uint32_t& outHeight) override;
        bool SaveTextureToPNG(TextureHandle texture, const std::filesystem::path& path) override;

        bool InitUi(GLFWwindow* window) override;
        void ShutdownUi() override;
        void BeginUiFrame() override;
        void EndUiFrame() override;
        void RenderUi(bool capture) override;
        uint64_t GetUiTextureId(TextureHandle texture) override;
        void InvalidateUiTextureCache() override;
        TextureHandle GetUiCaptureTexture() const override;

        VulkanContext& GetContext() { return m_Context; }
        const VulkanContext& GetContext() const { return m_Context; }
        nvrhi::IDevice* GetDevice() const { return m_Context.GetNvrhiDevice(); }
        nvrhi::ICommandList* GetCommandList() const;
        // Tonemapped scene image as a raw nvrhi texture, for backend-internal code.
        nvrhi::ITexture* GetDisplayTexturePointer() const;
        // HDR image before tonemapping, useful for debugging.
        nvrhi::ITexture* GetHDRTexture() const;
        nvrhi::IFramebuffer* GetSwapchainFramebuffer() const;

        // Offscreen helpers used by the editor and automated tests.
        bool ReadbackTexture(nvrhi::ITexture* texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
            uint32_t& outHeight);
        bool SaveTextureToPNG(nvrhi::ITexture* texture, const std::filesystem::path& path);
        nvrhi::TextureHandle CreateRenderTexture(uint32_t width, uint32_t height, nvrhi::Format format,
            bool withMips = false, const char* debugName = nullptr);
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
        void RenderGrid();
        void RenderTransparent(Scene& scene);
        void RenderBloom();
        void RenderTonemap();

        bool CreateUiTarget();
        void DestroyUiTarget();
        void FillCapabilities();

        VulkanContext m_Context;
        GraphicsCapabilities m_Capabilities;
        Scope<Data> m_Data;
        Scope<ImGuiRenderer> m_Ui;
        nvrhi::CommandListHandle m_CommandList;
        nvrhi::FramebufferHandle m_SwapchainFramebuffer;
        nvrhi::GraphicsPipelineHandle m_CompositePipeline;
        nvrhi::Format m_CompositeFormat = nvrhi::Format::UNKNOWN;
        nvrhi::TextureHandle m_UiTexture;
        nvrhi::FramebufferHandle m_UiFramebuffer;
        nvrhi::TextureHandle m_UiCaptureTexture;
        uint32_t m_DisplayWidth = 0;
        uint32_t m_DisplayHeight = 0;
        uint32_t m_ViewportWidth = 0;
        uint32_t m_ViewportHeight = 0;
        RendererStats m_Stats;
        bool m_Initialized = false;
        bool m_UiReady = false;
        bool m_CompositePending = false;
        bool m_CompositeToSwapchain = true;
        float m_ElapsedSeconds = 0.0f;
    };
}
