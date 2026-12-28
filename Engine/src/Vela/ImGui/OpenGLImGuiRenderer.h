#pragma once

#include "Vela/Core/Base.h"

struct GLFWwindow;

namespace Vela
{
    // Dear ImGui on OpenGL 4.0 core, used by the OpenGL backend. The UI is drawn
    // straight into the bound framebuffer, so the editor composites its panels over
    // the scene with the same blend state ImGui expects.
    class OpenGLImGuiRenderer
    {
    public:
        OpenGLImGuiRenderer();
        ~OpenGLImGuiRenderer();

        OpenGLImGuiRenderer(const OpenGLImGuiRenderer&) = delete;
        OpenGLImGuiRenderer& operator=(const OpenGLImGuiRenderer&) = delete;

        bool Init(GLFWwindow* window);
        void Shutdown();
        bool IsInitialized() const { return m_Initialized; }

        void BeginFrame();
        void EndFrame();
        // Replays the draw data into whatever framebuffer is currently bound.
        void Render();

    private:
        bool m_Initialized = false;
        bool m_HasPlatformBackend = false;
    };
}
