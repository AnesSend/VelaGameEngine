#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"
#include "Vela/Renderer/OpenGL/GLShader.h"
#include "Vela/Renderer/RendererBackend.h"
#include "Vela/Renderer/RendererTypes.h"
#include "Vela/Scene/Components.h"
#include "Vela/Scene/Entity.h"

#include <glad/gl.h>

#include <array>
#include <chrono>
#include <unordered_map>

struct GLFWwindow;

namespace Vela
{
    class Scene;
    class Camera;
    class Mesh;
    class Material;
    class Texture2D;
    class OpenGLImGuiRenderer;

    // Forward PBR renderer on OpenGL 4.0 core.
    //
    // Target hardware is anything from Intel HD Graphics 4000 (the newest OpenGL
    // version Intel's Windows driver exposes for Ivy Bridge) upwards, see
    // docs/OpenGLBackend.md. That means no compute shaders, no MSAA resolve of an
    // HDR target and no bloom: the lighting is a single forward pass with one
    // shadow cascade, IBL from the scene HDRI and ACES tonemapping.
    //
    // The scene image is rendered into an HDR target, tonemapped into an LDR texture
    // stored top-down (so Dear ImGui and PNG rows need no flip) and then either
    // drawn into the swapchain by Composite or sampled by the editor viewport.
    class OpenGLRenderer : public RendererBackend
    {
    public:
        OpenGLRenderer();
        ~OpenGLRenderer() override;

        OpenGLRenderer(const OpenGLRenderer&) = delete;
        OpenGLRenderer& operator=(const OpenGLRenderer&) = delete;

        BackendKind GetKind() const override { return BackendKind::OpenGL; }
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
        uint32_t GetDisplayWidth() const override { return m_DisplayWidth; }
        uint32_t GetDisplayHeight() const override { return m_DisplayHeight; }
        uint32_t GetViewportWidth() const override { return m_ViewportWidth; }
        uint32_t GetViewportHeight() const override { return m_ViewportHeight; }
        bool IsHeadless() const override { return m_Headless; }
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

        // Backend internals, for tests and for the OpenGL Dear ImGui bindings.
        GLFWwindow* GetWindow() const { return m_Window; }
        GLuint GetDisplayTextureName() const { return m_DisplayTexture; }
        GLuint GetShadowMapName() const { return m_ShadowMap; }

    private:
        struct MeshResources
        {
            GLuint Vao = 0;
            GLuint VertexBuffer = 0;
            GLuint IndexBuffer = 0;
            GLsizei IndexCount = 0;

            MeshResources() = default;
            MeshResources(const MeshResources&) = delete;
            MeshResources& operator=(const MeshResources&) = delete;
            ~MeshResources()
            {
                if (Vao != 0)
                    glDeleteVertexArrays(1, &Vao);
                if (VertexBuffer != 0)
                    glDeleteBuffers(1, &VertexBuffer);
                if (IndexBuffer != 0)
                    glDeleteBuffers(1, &IndexBuffer);
            }
        };

        struct MaterialResources
        {
            GLuint UniformBuffer = 0;
            std::array<GLuint, 5> Textures{};  // albedo, normal, metallicRoughness, occlusion, emissive
        };

        struct EnvironmentResources
        {
            GLuint Environment = 0;
            GLuint Irradiance = 0;
            GLuint Prefiltered = 0;
            GLuint BRDFLut = 0;
        };

        struct DrawItem
        {
            Entity Source;
            Ref<Mesh> MeshAsset;
            Ref<Material> MaterialAsset;
            Matrix4 Model{1.0f};
            uint32_t PrimitiveIndex = 0;
            float Distance = 0.0f;
            bool CastShadows = false;
            bool Transparent = false;
        };

        bool CreateTargets();
        void DestroyTargets();
        void CreateShadowTarget();
        bool CreateShaders();
        void CreateSamplers();
        void CreateDefaultTextures();
        void CreateFrameUniformBuffer();

        void UpdateFrameConstants(Scene& scene, const RenderView& view);
        void CollectDrawItems(Scene& scene, const RenderView& view);
        void EnsureEnvironment(Scene& scene);
        EnvironmentResources BuildEnvironment(const Ref<Texture2D>& hdr);
        EnvironmentResources CreateFallbackEnvironment();

        MeshResources* GetMeshResources(const Ref<Mesh>& mesh);
        MaterialResources* GetMaterialResources(const Ref<Material>& material);
        GLuint GetTexture(const Ref<Texture2D>& texture, GLuint fallback);

        void RenderShadowPass();
        void RenderSkyPass();
        void RenderGridPass();
        void DrawItems(const std::vector<DrawItem>& items, bool transparent);
        void RenderTonemapPass();
        void BindMaterial(const MaterialResources& material);
        void DrawMesh(const MeshResources& mesh, const DrawItem& item, bool countStats = true);

        Matrix4 ComputeShadowMatrix(const RenderView& view, const Vector3& lightDirection) const;
        void FillCapabilities();

        bool ReadbackFramebuffer(GLuint framebuffer, uint32_t width, uint32_t height, std::vector<uint8_t>& outPixels);

        GLFWwindow* m_Window = nullptr;
        bool m_Headless = true;
        bool m_Initialized = false;
        // False until glad resolved the entry points, so Shutdown() can run safely
        // after a failed Init without calling into a null dispatch table.
        bool m_ContextReady = false;
        bool m_CompositeToSwapchain = true;
        bool m_UiInitialized = false;

        GraphicsCapabilities m_Capabilities;
        RendererStats m_Stats;

        uint32_t m_ViewportWidth = 1;
        uint32_t m_ViewportHeight = 1;
        uint32_t m_DisplayWidth = 0;
        uint32_t m_DisplayHeight = 0;
        uint32_t m_ShadowResolution = 1024;
        float m_ShadowDistance = 60.0f;
        float m_ElapsedSeconds = 0.0f;
        std::chrono::steady_clock::time_point m_StartTime{};
        bool m_SceneRendered = false;

        // Frame data
        GLuint m_FrameUniformBuffer = 0;
        FrameConstants m_Frame{};
        SceneEnvironment m_Environment;

        // Scene targets
        GLuint m_HdrFramebuffer = 0;
        GLuint m_HdrTexture = 0;
        GLuint m_HdrDepth = 0;
        GLuint m_LdrFramebuffer = 0;
        GLuint m_DisplayTexture = 0;
        GLuint m_ShadowFramebuffer = 0;
        GLuint m_ShadowMap = 0;

        // Programs
        GLShader m_PbrShader;
        GLShader m_ShadowShader;
        GLShader m_SkyShader;
        GLShader m_GridShader;
        GLShader m_TonemapShader;
        GLShader m_EquirectShader;
        GLShader m_IrradianceShader;
        GLShader m_PrefilterShader;
        GLShader m_BrdfLutShader;

        // Samplers
        GLuint m_MaterialSampler = 0;
        GLuint m_ClampSampler = 0;
        GLuint m_ShadowSampler = 0;
        GLuint m_ShadowDepthBuffer = 0;

        // Defaults bound when a material has no map
        GLuint m_WhiteTexture = 0;
        GLuint m_BlackTexture = 0;
        GLuint m_FlatNormalTexture = 0;
        GLuint m_FallbackEnvironment = 0;

        GLuint m_EmptyVertexArray = 0;

        std::unordered_map<const Mesh*, Scope<MeshResources>> m_Meshes;
        std::unordered_map<const Material*, Scope<MaterialResources>> m_Materials;
        std::unordered_map<const Texture2D*, GLuint> m_Textures;
        std::unordered_map<std::string, EnvironmentResources> m_Environments;
        EnvironmentResources* m_ActiveEnvironment = nullptr;
        std::string m_ActiveEnvironmentPath;

        std::vector<DrawItem> m_OpaqueItems;
        std::vector<DrawItem> m_TransparentItems;
        std::vector<DrawItem> m_ShadowItems;

        // UI
        Scope<OpenGLImGuiRenderer> m_Ui;
        GLuint m_UiFramebuffer = 0;
        GLuint m_UiTexture = 0;
        uint32_t m_UiWidth = 0;
        uint32_t m_UiHeight = 0;
        GLuint m_UiCaptureTexture = 0;
        GLuint m_UiCaptureFramebuffer = 0;
        uint32_t m_UiCaptureWidth = 0;
        uint32_t m_UiCaptureHeight = 0;
    };
}
