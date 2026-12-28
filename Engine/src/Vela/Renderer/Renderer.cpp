#include "VelaPch.h"

#include "Vela/Renderer/Renderer.h"

#include "Vela/Core/Log.h"
#include "Vela/Core/Version.h"
#include "Vela/Renderer/OpenGLRenderer.h"
#include "Vela/Renderer/VulkanRenderer.h"

#include <GLFW/glfw3.h>

#include <cstdlib>
#include <cstring>

namespace Vela
{
    namespace
    {
        BackendKind ParseBackendName(std::string_view name)
        {
            if (name == "vulkan")
                return BackendKind::Vulkan;
            if (name == "opengl" || name == "gl")
                return BackendKind::OpenGL;
            return BackendKind::Auto;
        }

        // VELA_BACKEND lets a user force a backend without a command line flag, which
        // is how a bug report from a machine with a broken driver is reproduced.
        BackendKind BackendFromEnvironment()
        {
            if (const char* value = std::getenv("VELA_BACKEND"))
                return ParseBackendName(value);
            return BackendKind::Auto;
        }

        Scope<RendererBackend> CreateBackend(BackendKind kind)
        {
            switch (kind)
            {
                case BackendKind::Vulkan:
                    return CreateScope<VulkanRenderer>();
                case BackendKind::OpenGL:
                    return CreateScope<OpenGLRenderer>();
                case BackendKind::Auto:
                    break;
            }

            return nullptr;
        }

        // OpenGL needs a context even when nothing is presented, so a headless run
        // gets a hidden window; Vulkan can render offscreen without one.
        bool BackendNeedsWindow(BackendKind kind, const RendererSpec& spec)
        {
            return !spec.Headless || kind == BackendKind::OpenGL;
        }
    }

    Renderer::Renderer() = default;

    Renderer::~Renderer()
    {
        Shutdown();
    }

    bool Renderer::Init(const RendererSpec& spec)
    {
        if (m_Backend)
            return true;

        m_Headless = spec.Headless;
        m_Width = std::max(spec.Width, 1u);
        m_Height = std::max(spec.Height, 1u);

        BackendKind requested = spec.Backend;
        if (requested == BackendKind::Auto)
            requested = BackendFromEnvironment();

        if (requested != BackendKind::Auto)
            return InitBackend(requested, spec);

        if (InitBackend(BackendKind::Vulkan, spec))
            return true;

        VELA_CORE_WARN("Vulkan is not available on this machine; trying the OpenGL backend");
        if (InitBackend(BackendKind::OpenGL, spec))
            return true;

        VELA_CORE_ERROR("No graphics backend could be initialized (tried Vulkan and OpenGL)");
        return false;
    }

    bool Renderer::InitBackend(BackendKind kind, const RendererSpec& spec)
    {
        Scope<RendererBackend> backend = CreateBackend(kind);
        if (!backend)
        {
            VELA_CORE_ERROR("The %s backend is not available in this build", ToString(kind));
            return false;
        }

        if (!spec.Window && BackendNeedsWindow(kind, spec) && !m_Window)
        {
            if (!CreateNativeWindow(kind, spec, !spec.Headless))
            {
                VELA_CORE_ERROR("Failed to create the %s window", ToString(kind));
                return false;
            }
        }

        RendererSpec backendSpec = spec;
        backendSpec.Backend = kind;
        backendSpec.Window = m_Window;

        if (!backend->Init(backendSpec))
        {
            VELA_CORE_ERROR("Failed to initialize the %s backend", ToString(kind));
            backend->Shutdown();
            DestroyNativeWindow();
            return false;
        }

        m_Backend = std::move(backend);
        return true;
    }

    bool Renderer::CreateNativeWindow(BackendKind kind, const RendererSpec& spec, bool visible)
    {
        if (m_Window)
            return true;

        if (!m_OwnsGlfw)
        {
            if (!glfwInit())
            {
                VELA_CORE_ERROR("Failed to initialize GLFW");
                return false;
            }

            m_OwnsGlfw = true;
        }

        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);

        if (kind == BackendKind::OpenGL)
        {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
            // Required on macOS, harmless everywhere else: no deprecated entry points.
            glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
        }
        else
        {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        }

        const std::string title = spec.Title.empty() ? std::string(EngineName) : spec.Title;
        m_Window = glfwCreateWindow(static_cast<int>(m_Width), static_cast<int>(m_Height), title.c_str(), nullptr,
            nullptr);
        if (!m_Window)
        {
            VELA_CORE_ERROR("glfwCreateWindow failed for the %s backend", ToString(kind));
            return false;
        }

        m_OwnsWindow = true;
        VELA_CORE_INFO("Created the %s window (%ux%u)", ToString(kind), m_Width, m_Height);
        return true;
    }

    void Renderer::DestroyNativeWindow()
    {
        if (m_Window && m_OwnsWindow)
            glfwDestroyWindow(m_Window);

        m_Window = nullptr;
        m_OwnsWindow = false;
    }

    void Renderer::Shutdown()
    {
        if (m_Backend)
        {
            m_Backend->Shutdown();
            m_Backend = nullptr;
        }

        DestroyNativeWindow();

        if (m_OwnsGlfw)
        {
            glfwTerminate();
            m_OwnsGlfw = false;
        }
    }

    bool Renderer::BeginFrame()
    {
        return m_Backend && m_Backend->BeginFrame();
    }

    void Renderer::EndFrame()
    {
        if (m_Backend)
            m_Backend->EndFrame();
    }

    void Renderer::OnWindowResize(uint32_t width, uint32_t height)
    {
        m_Width = std::max(width, 1u);
        m_Height = std::max(height, 1u);
        if (m_Backend)
            m_Backend->OnWindowResize(m_Width, m_Height);
    }

    void Renderer::SetViewportSize(uint32_t width, uint32_t height)
    {
        if (m_Backend)
            m_Backend->SetViewportSize(width, height);
    }

    void Renderer::RenderScene(Scene& scene, const RenderView& view)
    {
        if (m_Backend)
            m_Backend->RenderScene(scene, view);
    }

    void Renderer::RenderScene(Scene& scene)
    {
        if (m_Backend)
            m_Backend->RenderScene(scene);
    }

    void Renderer::Composite()
    {
        if (m_Backend)
            m_Backend->Composite();
    }

    void Renderer::SetCompositeToSwapchain(bool enable)
    {
        if (m_Backend)
            m_Backend->SetCompositeToSwapchain(enable);
    }

    bool Renderer::GetCompositeToSwapchain() const
    {
        return m_Backend && m_Backend->GetCompositeToSwapchain();
    }

    void Renderer::ClearSwapchain(const Vector4& color)
    {
        if (m_Backend)
            m_Backend->ClearSwapchain(color);
    }

    void Renderer::ClearToColor(const Vector4& color)
    {
        if (m_Backend)
            m_Backend->ClearToColor(color);
    }

    void Renderer::WaitIdle()
    {
        if (m_Backend)
            m_Backend->WaitIdle();
    }

    TextureHandle Renderer::GetDisplayTexture() const
    {
        return m_Backend ? m_Backend->GetDisplayTexture() : TextureHandle{};
    }

    uint32_t Renderer::GetDisplayWidth() const
    {
        return m_Backend ? m_Backend->GetDisplayWidth() : 0;
    }

    uint32_t Renderer::GetDisplayHeight() const
    {
        return m_Backend ? m_Backend->GetDisplayHeight() : 0;
    }

    uint32_t Renderer::GetViewportWidth() const
    {
        return m_Backend ? m_Backend->GetViewportWidth() : 0;
    }

    uint32_t Renderer::GetViewportHeight() const
    {
        return m_Backend ? m_Backend->GetViewportHeight() : 0;
    }

    bool Renderer::IsHeadless() const
    {
        return m_Backend ? m_Backend->IsHeadless() : m_Headless;
    }

    const RendererStats& Renderer::GetStats() const
    {
        return m_Backend ? m_Backend->GetStats() : m_NoStats;
    }

    const GraphicsCapabilities& Renderer::GetCapabilities() const
    {
        return m_Backend ? m_Backend->GetCapabilities() : m_NoCapabilities;
    }

    BackendKind Renderer::GetBackendKind() const
    {
        return m_Backend ? m_Backend->GetKind() : BackendKind::Auto;
    }

    bool Renderer::ReadbackTexture(TextureHandle texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
        uint32_t& outHeight)
    {
        return m_Backend && m_Backend->ReadbackTexture(texture, outPixels, outWidth, outHeight);
    }

    bool Renderer::SaveTextureToPNG(TextureHandle texture, const std::filesystem::path& path)
    {
        return m_Backend && m_Backend->SaveTextureToPNG(texture, path);
    }

    bool Renderer::InitUi(GLFWwindow* window)
    {
        return m_Backend && m_Backend->InitUi(window);
    }

    void Renderer::ShutdownUi()
    {
        if (m_Backend)
            m_Backend->ShutdownUi();
    }

    void Renderer::BeginUiFrame()
    {
        if (m_Backend)
            m_Backend->BeginUiFrame();
    }

    void Renderer::EndUiFrame()
    {
        if (m_Backend)
            m_Backend->EndUiFrame();
    }

    void Renderer::RenderUi(bool capture)
    {
        if (m_Backend)
            m_Backend->RenderUi(capture);
    }

    uint64_t Renderer::GetUiTextureId(TextureHandle texture)
    {
        return m_Backend ? m_Backend->GetUiTextureId(texture) : 0;
    }

    void Renderer::InvalidateUiTextureCache()
    {
        if (m_Backend)
            m_Backend->InvalidateUiTextureCache();
    }

    TextureHandle Renderer::GetUiCaptureTexture() const
    {
        return m_Backend ? m_Backend->GetUiCaptureTexture() : TextureHandle{};
    }
}
