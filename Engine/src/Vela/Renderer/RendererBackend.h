#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"
#include "Vela/Renderer/GraphicsTypes.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct GLFWwindow;

namespace Vela
{
    class Scene;
    class Camera;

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
        // Ground plane grid. The editor turns it on for its viewport; the runtime and
        // any exported game leave it off, so a shipped build never draws it.
        bool ShowGrid = false;

        Matrix4 GetViewProjection() const { return Projection * View; }
        static RenderView FromCamera(const Camera& camera);
    };

    // One graphics API. Renderer (the facade) owns exactly one backend and the
    // editor, the runtime and the tests only talk to the facade, so a second API
    // can be added without touching scene code, panels or gameplay.
    //
    // Backends own their device, their swapchain and their Dear ImGui bindings;
    // nothing above this interface sees a Vulkan or OpenGL type.
    class RendererBackend
    {
    public:
        virtual ~RendererBackend() = default;

        virtual BackendKind GetKind() const = 0;
        virtual const GraphicsCapabilities& GetCapabilities() const = 0;

        virtual bool Init(const RendererSpec& spec) = 0;
        virtual void Shutdown() = 0;

        // Starts recording the frame. Returns false if the swapchain needs to be
        // recreated (the caller should resize and try again next frame).
        virtual bool BeginFrame() = 0;
        virtual void EndFrame() = 0;

        virtual void OnWindowResize(uint32_t width, uint32_t height) = 0;

        // Resizes the internal scene targets. The editor calls this with the
        // viewport size, the runtime with the window size.
        virtual void SetViewportSize(uint32_t width, uint32_t height) = 0;

        virtual void RenderScene(Scene& scene, const RenderView& view) = 0;
        virtual void RenderScene(Scene& scene) = 0;

        // Copies the tonemapped scene image into the swapchain. The runtime lets
        // EndFrame do this; the editor turns it off and draws the scene texture
        // plus its UI itself.
        virtual void Composite() = 0;
        virtual void SetCompositeToSwapchain(bool enable) = 0;
        virtual bool GetCompositeToSwapchain() const = 0;

        // Fills the current swapchain image, used by the editor as a UI backdrop.
        virtual void ClearSwapchain(const Vector4& color) = 0;
        virtual void ClearToColor(const Vector4& color) = 0;
        virtual void WaitIdle() = 0;

        // Tonemapped, display referred image of the last rendered scene.
        virtual TextureHandle GetDisplayTexture() const = 0;
        virtual uint32_t GetDisplayWidth() const = 0;
        virtual uint32_t GetDisplayHeight() const = 0;
        virtual uint32_t GetViewportWidth() const = 0;
        virtual uint32_t GetViewportHeight() const = 0;
        virtual bool IsHeadless() const = 0;
        virtual const RendererStats& GetStats() const = 0;

        // Copies a texture into RGBA8 pixels, row 0 first. Used by screenshots and
        // by the pixel assertions in the renderer tests.
        virtual bool ReadbackTexture(TextureHandle texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
            uint32_t& outHeight) = 0;
        virtual bool SaveTextureToPNG(TextureHandle texture, const std::filesystem::path& path) = 0;

        // Dear ImGui. The backend owns the platform and renderer bindings, the
        // editor only opens and closes a frame and asks for a texture id.
        virtual bool InitUi(GLFWwindow* window) = 0;
        virtual void ShutdownUi() = 0;
        virtual void BeginUiFrame() = 0;
        virtual void EndUiFrame() = 0;

        // Clears the UI target, replays the ImGui draw data into it and presents
        // it. With capture the frame is kept so the caller can save a screenshot
        // of the UI composited over the scene.
        virtual void RenderUi(bool capture) = 0;
        virtual uint64_t GetUiTextureId(TextureHandle texture) = 0;
        virtual void InvalidateUiTextureCache() = 0;
        // Texture holding the last captured UI frame, or the UI target itself when
        // the backend renders the UI offscreen.
        virtual TextureHandle GetUiCaptureTexture() const = 0;
    };
}
