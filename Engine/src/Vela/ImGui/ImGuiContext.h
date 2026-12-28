#pragma once

#include "Vela/Core/Base.h"

struct GLFWwindow;

namespace Vela
{
    // The parts of Dear ImGui that do not depend on the graphics API: the context,
    // the engine style and the GLFW input backend. Both renderer backends build on
    // this so the editor looks the same whichever API draws it.
    enum class ImGuiPlatform
    {
        Vulkan,
        OpenGL,
    };

    bool CreateImGuiContext(GLFWwindow* window, ImGuiPlatform platform);
    void DestroyImGuiContext();
}
