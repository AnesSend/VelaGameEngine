#include "VelaPch.h"

#include "Vela/Renderer/OpenGLRenderer.h"

#include "Vela/Asset/AssetManager.h"
#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"
#include "Vela/ImGui/OpenGLImGuiRenderer.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Frustum.h"
#include "Vela/Scene/Components.h"
#include "Vela/Scene/Scene.h"

#include "stb_image_write.h"

#include <GLFW/glfw3.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cstring>

namespace Vela
{
    namespace
    {
        constexpr GLuint FrameUniformBinding = 0;
        constexpr GLuint MaterialUniformBinding = 1;

        // Texture units, in the order the shaders declare their samplers: every
        // sampler2D first, then the two cube samplers. Drivers such as llvmpipe
        // resolve a sampler to the unit of its declaration index instead of the value
        // assigned with glUniform1i, so the two orders have to agree.
        constexpr GLuint UnitAlbedo = 0;
        constexpr GLuint UnitNormal = 1;
        constexpr GLuint UnitMetallicRoughness = 2;
        constexpr GLuint UnitOcclusion = 3;
        constexpr GLuint UnitEmissive = 4;
        constexpr GLuint UnitBRDFLut = 5;
        constexpr GLuint UnitShadowMap = 6;
        constexpr GLuint UnitIrradiance = 7;
        constexpr GLuint UnitPrefiltered = 8;
        // Sacrificial: llvmpipe drops the unit of the last declared sampler.
        constexpr GLuint UnitReserved = 9;
        // The sky, irradiance and prefilter programs each declare a single sampler, so
        // they take the first unit instead of aliasing the sacrificial one.
        constexpr GLuint UnitSingleSampler = 0;

        // The engine builds projections for [0, 1] clip depth (Vulkan). OpenGL clips
        // at -1, so every projection the GL backend uses goes through this bias.
        Matrix4 ToClipSpaceProjection(const Matrix4& projection)
        {
            static const Matrix4 bias(1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f,
                0.0f, 0.0f, -1.0f, 1.0f);
            return bias * projection;
        }

        GLuint MakeHandle(TextureHandle handle)
        {
            return static_cast<GLuint>(reinterpret_cast<uintptr_t>(handle.Native));
        }

        TextureHandle MakeTextureHandle(GLuint name)
        {
            return TextureHandle{reinterpret_cast<void*>(static_cast<uintptr_t>(name))};
        }

        bool CheckFramebuffer(const char* name)
        {
            const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
            if (status != GL_FRAMEBUFFER_COMPLETE)
            {
                VELA_CORE_ERROR("OpenGL framebuffer '%s' is incomplete (0x%04x)", name, status);
                return false;
            }
            return true;
        }

        GLuint CreateColorTexture(uint32_t width, uint32_t height, GLenum internalFormat, GLenum format,
            GLenum type, const void* pixels, bool mipmaps)
        {
            GLuint texture = 0;
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat), static_cast<GLint>(width),
                static_cast<GLint>(height), 0, format, type, pixels);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (mipmaps)
                glGenerateMipmap(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, 0);
            return texture;
        }

        GLuint CreateCubeTexture(uint32_t size, uint32_t mipLevels)
        {
            GLuint texture = 0;
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
            for (uint32_t mip = 0; mip < mipLevels; ++mip)
            {
                const uint32_t mipSize = std::max(size >> mip, 1u);
                for (int face = 0; face < 6; ++face)
                {
                    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, static_cast<GLint>(mip), GL_RGBA16F,
                        static_cast<GLsizei>(mipSize), static_cast<GLsizei>(mipSize), 0, GL_RGBA, GL_HALF_FLOAT,
                        nullptr);
                }
            }
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, mipLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR
                : GL_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
            return texture;
        }
    }

    OpenGLRenderer::OpenGLRenderer() = default;

    OpenGLRenderer::~OpenGLRenderer()
    {
        Shutdown();
    }

    bool OpenGLRenderer::Init(const RendererSpec& spec)
    {
        if (m_Initialized)
            return true;

        m_Headless = spec.Headless;
        m_Window = spec.Window;
        if (!m_Window)
        {
            VELA_CORE_ERROR("The OpenGL backend needs a window, even when it renders headless");
            return false;
        }

        glfwMakeContextCurrent(m_Window);
        const int version = gladLoadGL(reinterpret_cast<GLADloadfunc>(glfwGetProcAddress));
        if (version == 0)
        {
            VELA_CORE_ERROR("Failed to load the OpenGL function pointers");
            return false;
        }

        if (GLAD_VERSION_MAJOR(version) < 4)
        {
            VELA_CORE_ERROR("Vela needs OpenGL 4.0, this driver offers %d.%d", GLAD_VERSION_MAJOR(version),
                GLAD_VERSION_MINOR(version));
            return false;
        }

        m_ContextReady = true;
        glfwSwapInterval(spec.VSync ? 1 : 0);

        // Cube filtering at the seams and a fixed front face keep the GL and Vulkan
        // images identical: glTF assets are wound counter-clockwise.
        glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
        glFrontFace(GL_CCW);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDisable(GL_BLEND);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        m_ViewportWidth = std::max(spec.Width, 1u);
        m_ViewportHeight = std::max(spec.Height, 1u);

        CreateSamplers();
        CreateDefaultTextures();
        CreateFrameUniformBuffer();
        glGenVertexArrays(1, &m_EmptyVertexArray);

        if (!CreateShaders())
            return false;

        if (!CreateTargets())
            return false;

        CreateShadowTarget();
        FillCapabilities();

        m_StartTime = std::chrono::steady_clock::now();
        m_Initialized = true;

        VELA_CORE_INFO("OpenGL renderer initialized: %ux%u (%s)", m_ViewportWidth, m_ViewportHeight,
            m_Headless ? "headless" : "windowed");
        VELA_CORE_INFO("%s", DescribeCapabilities(m_Capabilities).c_str());
        return true;
    }

    void OpenGLRenderer::Shutdown()
    {
        if (!m_ContextReady)
        {
            m_Initialized = false;
            return;
        }

        // The frame that owned this context may have moved on (the tests create
        // several renderers), so take it back before deleting anything.
        if (m_Window != nullptr)
            glfwMakeContextCurrent(m_Window);

        ShutdownUi();

        m_Meshes.clear();

        for (auto& [material, resources] : m_Materials)
        {
            if (resources->UniformBuffer != 0)
                glDeleteBuffers(1, &resources->UniformBuffer);
            for (GLuint texture : resources->Textures)
            {
                if (texture != 0 && texture != m_WhiteTexture && texture != m_BlackTexture &&
                    texture != m_FlatNormalTexture)
                {
                    glDeleteTextures(1, &texture);
                }
            }
        }
        m_Materials.clear();

        for (auto& [texture, name] : m_Textures)
        {
            if (name != 0)
                glDeleteTextures(1, &name);
        }
        m_Textures.clear();

        for (auto& [path, environment] : m_Environments)
        {
            glDeleteTextures(1, &environment.Environment);
            glDeleteTextures(1, &environment.Irradiance);
            glDeleteTextures(1, &environment.Prefiltered);
            glDeleteTextures(1, &environment.BRDFLut);
        }
        m_Environments.clear();
        m_ActiveEnvironment = nullptr;

        if (m_WhiteTexture != 0)
            glDeleteTextures(1, &m_WhiteTexture);
        if (m_BlackTexture != 0)
            glDeleteTextures(1, &m_BlackTexture);
        if (m_FlatNormalTexture != 0)
            glDeleteTextures(1, &m_FlatNormalTexture);
        m_WhiteTexture = 0;
        m_BlackTexture = 0;
        m_FlatNormalTexture = 0;

        if (m_MaterialSampler != 0)
            glDeleteSamplers(1, &m_MaterialSampler);
        if (m_ClampSampler != 0)
            glDeleteSamplers(1, &m_ClampSampler);
        if (m_ShadowSampler != 0)
            glDeleteSamplers(1, &m_ShadowSampler);
        m_MaterialSampler = 0;
        m_ClampSampler = 0;
        m_ShadowSampler = 0;

        DestroyTargets();

        if (m_ShadowFramebuffer != 0)
            glDeleteFramebuffers(1, &m_ShadowFramebuffer);
        if (m_ShadowMap != 0)
            glDeleteTextures(1, &m_ShadowMap);
        if (m_ShadowDepthBuffer != 0)
            glDeleteRenderbuffers(1, &m_ShadowDepthBuffer);
        m_ShadowFramebuffer = 0;
        m_ShadowMap = 0;
        m_ShadowDepthBuffer = 0;

        if (m_FrameUniformBuffer != 0)
            glDeleteBuffers(1, &m_FrameUniformBuffer);
        m_FrameUniformBuffer = 0;

        if (m_EmptyVertexArray != 0)
            glDeleteVertexArrays(1, &m_EmptyVertexArray);
        m_EmptyVertexArray = 0;

        m_PbrShader.Destroy();
        m_ShadowShader.Destroy();
        m_SkyShader.Destroy();
        m_TonemapShader.Destroy();
        m_EquirectShader.Destroy();
        m_IrradianceShader.Destroy();
        m_PrefilterShader.Destroy();
        m_BrdfLutShader.Destroy();

        m_ContextReady = false;
        m_Initialized = false;
    }

    void OpenGLRenderer::FillCapabilities()
    {
        const auto* renderer = glGetString(GL_RENDERER);
        const auto* version = glGetString(GL_VERSION);

        m_Capabilities = {};
        m_Capabilities.Backend = BackendKind::OpenGL;
        m_Capabilities.DeviceName = renderer != nullptr ? reinterpret_cast<const char*>(renderer) : "Unknown";
        m_Capabilities.ApiVersion = version != nullptr ? reinterpret_cast<const char*>(version) : "Unknown";
        m_Capabilities.ComputeShaders = false;
        m_Capabilities.ScreenSpaceAmbientOcclusion = false;
        m_Capabilities.Bloom = false;
        m_Capabilities.CascadedShadows = false;
        m_Capabilities.MultiSampling = false;
        m_Capabilities.AnisotropicFiltering =
            GLAD_GL_ARB_texture_filter_anisotropic || GLAD_GL_EXT_texture_filter_anisotropic;
        m_Capabilities.ShadowMapResolution = m_ShadowResolution;
        m_Capabilities.MaxSamples = 1;
    }

    void OpenGLRenderer::CreateSamplers()
    {
        glGenSamplers(1, &m_MaterialSampler);
        glSamplerParameteri(m_MaterialSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glSamplerParameteri(m_MaterialSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(m_MaterialSampler, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glSamplerParameteri(m_MaterialSampler, GL_TEXTURE_WRAP_T, GL_REPEAT);

        if (GLAD_GL_ARB_texture_filter_anisotropic || GLAD_GL_EXT_texture_filter_anisotropic)
        {
            GLfloat maximum = 1.0f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maximum);
            glSamplerParameterf(m_MaterialSampler, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(maximum, 8.0f));
        }

        glGenSamplers(1, &m_ClampSampler);
        glSamplerParameteri(m_ClampSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glSamplerParameteri(m_ClampSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(m_ClampSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(m_ClampSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(m_ClampSampler, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

        // Nearest filtering, because PCF compares exact per-texel depths.
        glGenSamplers(1, &m_ShadowSampler);
        glSamplerParameteri(m_ShadowSampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(m_ShadowSampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(m_ShadowSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(m_ShadowSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    void OpenGLRenderer::CreateDefaultTextures()
    {
        const uint8_t white[4] = {255, 255, 255, 255};
        const uint8_t black[4] = {0, 0, 0, 255};
        const uint8_t flatNormal[4] = {128, 128, 255, 255};

        // Mip levels, because the material sampler uses GL_LINEAR_MIPMAP_LINEAR: a
        // texture without them is incomplete and samples as zero.
        m_WhiteTexture = CreateColorTexture(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, white, true);
        m_BlackTexture = CreateColorTexture(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, black, true);
        m_FlatNormalTexture = CreateColorTexture(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, flatNormal, true);
    }

    void OpenGLRenderer::CreateFrameUniformBuffer()
    {
        glGenBuffers(1, &m_FrameUniformBuffer);
        glBindBuffer(GL_UNIFORM_BUFFER, m_FrameUniformBuffer);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(FrameConstants), nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    bool OpenGLRenderer::CreateShaders()
    {
        struct Program
        {
            GLShader* Shader;
            const char* Vertex;
            const char* Fragment;
        };

        const Program programs[] = {
            {&m_PbrShader, "Shaders/GL/PBR.vert", "Shaders/GL/PBR.frag"},
            {&m_ShadowShader, "Shaders/GL/Shadow.vert", "Shaders/GL/Depth.frag"},
            {&m_SkyShader, "Shaders/GL/Skybox.vert", "Shaders/GL/Skybox.frag"},
            {&m_GridShader, "Shaders/GL/Grid.vert", "Shaders/GL/Grid.frag"},
            {&m_TonemapShader, "Shaders/GL/Tonemap.vert", "Shaders/GL/Tonemap.frag"},
            {&m_EquirectShader, "Shaders/GL/Fullscreen.vert", "Shaders/GL/EquirectToCube.frag"},
            {&m_IrradianceShader, "Shaders/GL/Fullscreen.vert", "Shaders/GL/Irradiance.frag"},
            {&m_PrefilterShader, "Shaders/GL/Fullscreen.vert", "Shaders/GL/Prefilter.frag"},
            {&m_BrdfLutShader, "Shaders/GL/Fullscreen.vert", "Shaders/GL/BRDFLut.frag"},
        };

        for (const Program& program : programs)
        {
            if (!program.Shader->LoadFromFiles(program.Vertex, program.Fragment))
            {
                VELA_CORE_ERROR("The OpenGL backend could not build '%s'", program.Fragment);
                return false;
            }

            const GLuint id = program.Shader->GetProgram();
            const GLuint frameBlock = glGetUniformBlockIndex(id, "FrameConstants");
            if (frameBlock != GL_INVALID_INDEX)
                glUniformBlockBinding(id, frameBlock, FrameUniformBinding);

            const GLuint materialBlock = glGetUniformBlockIndex(id, "MaterialConstants");
            if (materialBlock != GL_INVALID_INDEX)
                glUniformBlockBinding(id, materialBlock, MaterialUniformBinding);
        }

        // The texture units are fixed for every draw, so the samplers are assigned once.
        struct SamplerBinding
        {
            GLShader* Shader;
            const char* Name;
            int Unit;
        };

        const SamplerBinding samplers[] = {
            {&m_PbrShader, "u_AlbedoMap", static_cast<int>(UnitAlbedo)},
            {&m_PbrShader, "u_NormalMap", static_cast<int>(UnitNormal)},
            {&m_PbrShader, "u_MetallicRoughnessMap", static_cast<int>(UnitMetallicRoughness)},
            {&m_PbrShader, "u_OcclusionMap", static_cast<int>(UnitOcclusion)},
            {&m_PbrShader, "u_EmissiveMap", static_cast<int>(UnitEmissive)},
            {&m_PbrShader, "u_Irradiance", static_cast<int>(UnitIrradiance)},
            {&m_PbrShader, "u_Prefiltered", static_cast<int>(UnitPrefiltered)},
            {&m_PbrShader, "u_BRDFLut", static_cast<int>(UnitBRDFLut)},
            {&m_PbrShader, "u_ShadowMap", static_cast<int>(UnitShadowMap)},
            {&m_PbrShader, "u_Reserved", static_cast<int>(UnitReserved)},
            {&m_SkyShader, "u_Environment", static_cast<int>(UnitSingleSampler)},
            {&m_TonemapShader, "u_HDR", static_cast<int>(UnitSingleSampler)},
            {&m_EquirectShader, "u_Equirect", static_cast<int>(UnitSingleSampler)},
            {&m_IrradianceShader, "u_Environment", static_cast<int>(UnitSingleSampler)},
            {&m_PrefilterShader, "u_Environment", static_cast<int>(UnitSingleSampler)},
        };

        for (const SamplerBinding& binding : samplers)
        {
            binding.Shader->Bind();
            binding.Shader->SetInt(binding.Name, binding.Unit);
        }
        glUseProgram(0);

        return true;
    }
    bool OpenGLRenderer::CreateTargets()
    {
        DestroyTargets();

        m_DisplayWidth = m_ViewportWidth;
        m_DisplayHeight = m_ViewportHeight;

        m_HdrTexture = CreateColorTexture(m_ViewportWidth, m_ViewportHeight, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT,
            nullptr, false);

        glGenTextures(1, &m_HdrDepth);
        glBindTexture(GL_TEXTURE_2D, m_HdrDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(m_ViewportWidth),
            static_cast<GLsizei>(m_ViewportHeight), 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);

        glGenFramebuffers(1, &m_HdrFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, m_HdrFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_HdrTexture, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_HdrDepth, 0);
        if (!CheckFramebuffer("HDR"))
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return false;
        }

        m_DisplayTexture = CreateColorTexture(m_ViewportWidth, m_ViewportHeight, GL_RGBA8, GL_RGBA,
            GL_UNSIGNED_BYTE, nullptr, false);

        glGenFramebuffers(1, &m_LdrFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, m_LdrFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_DisplayTexture, 0);
        const bool complete = CheckFramebuffer("LDR");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        return complete;
    }

    void OpenGLRenderer::DestroyTargets()
    {
        if (m_HdrFramebuffer != 0)
            glDeleteFramebuffers(1, &m_HdrFramebuffer);
        if (m_LdrFramebuffer != 0)
            glDeleteFramebuffers(1, &m_LdrFramebuffer);
        if (m_HdrTexture != 0)
            glDeleteTextures(1, &m_HdrTexture);
        if (m_HdrDepth != 0)
            glDeleteTextures(1, &m_HdrDepth);
        if (m_DisplayTexture != 0)
            glDeleteTextures(1, &m_DisplayTexture);

        m_HdrFramebuffer = 0;
        m_LdrFramebuffer = 0;
        m_HdrTexture = 0;
        m_HdrDepth = 0;
        m_DisplayTexture = 0;
        m_DisplayWidth = 0;
        m_DisplayHeight = 0;
    }

    void OpenGLRenderer::CreateShadowTarget()
    {
        if (m_ShadowMap != 0)
            glDeleteTextures(1, &m_ShadowMap);
        if (m_ShadowFramebuffer != 0)
            glDeleteFramebuffers(1, &m_ShadowFramebuffer);

        // The caster depth lives in an R32F colour texture instead of a depth texture:
        // sampling a depth attachment is the one path every driver disagrees on, and a
        // colour attachment keeps the map readable on all of them. A depth renderbuffer
        // still does the depth test while the pass runs.
        glGenTextures(1, &m_ShadowMap);
        glBindTexture(GL_TEXTURE_2D, m_ShadowMap);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, static_cast<GLsizei>(m_ShadowResolution),
            static_cast<GLsizei>(m_ShadowResolution), 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);

        if (m_ShadowDepthBuffer != 0)
            glDeleteRenderbuffers(1, &m_ShadowDepthBuffer);
        glGenRenderbuffers(1, &m_ShadowDepthBuffer);
        glBindRenderbuffer(GL_RENDERBUFFER, m_ShadowDepthBuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(m_ShadowResolution),
            static_cast<GLsizei>(m_ShadowResolution));
        glBindRenderbuffer(GL_RENDERBUFFER, 0);

        glGenFramebuffers(1, &m_ShadowFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ShadowMap, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_ShadowDepthBuffer);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        const bool complete = CheckFramebuffer("Shadow");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        if (!complete)
            m_ShadowResolution = 0;
    }

    void OpenGLRenderer::SetViewportSize(uint32_t width, uint32_t height)
    {
        const uint32_t clampedWidth = std::clamp(width, 1u, 8192u);
        const uint32_t clampedHeight = std::clamp(height, 1u, 8192u);
        if (clampedWidth == m_ViewportWidth && clampedHeight == m_ViewportHeight && m_HdrFramebuffer != 0)
            return;

        m_ViewportWidth = clampedWidth;
        m_ViewportHeight = clampedHeight;
        if (m_Initialized)
            CreateTargets();
    }

    void OpenGLRenderer::OnWindowResize(uint32_t width, uint32_t height)
    {
        SetViewportSize(width, height);
    }

    bool OpenGLRenderer::BeginFrame()
    {
        m_Stats = {};
        if (!m_Initialized || m_HdrFramebuffer == 0)
            return false;

        if (!m_Headless)
        {
            int width = 0;
            int height = 0;
            glfwGetFramebufferSize(m_Window, &width, &height);
            if (width <= 0 || height <= 0)
                return false;
        }

        m_SceneRendered = false;
        return true;
    }

    void OpenGLRenderer::EndFrame()
    {
        if (!m_Initialized)
            return;

        if (m_CompositeToSwapchain && m_SceneRendered && !m_Headless)
            Composite();

        if (!m_Headless)
            glfwSwapBuffers(m_Window);
    }

    void OpenGLRenderer::WaitIdle()
    {
        glFinish();
    }

    void OpenGLRenderer::ClearSwapchain(const Vector4& color)
    {
        if (m_Headless)
            return;

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(m_Window, &width, &height);
        glViewport(0, 0, std::max(width, 1), std::max(height, 1));
        glDisable(GL_SCISSOR_TEST);
        glClearColor(color.x, color.y, color.z, color.w);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    void OpenGLRenderer::ClearToColor(const Vector4& color)
    {
        if (m_LdrFramebuffer == 0)
            return;

        glBindFramebuffer(GL_FRAMEBUFFER, m_LdrFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_DisplayWidth), static_cast<GLsizei>(m_DisplayHeight));
        glClearColor(color.x, color.y, color.z, color.w);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        m_SceneRendered = true;
    }
    void OpenGLRenderer::UpdateFrameConstants(Scene& scene, const RenderView& view)
    {
        FrameConstants& frame = m_Frame;
        frame.View = view.View;
        frame.Projection = ToClipSpaceProjection(view.Projection);
        frame.ViewProjection = frame.Projection * frame.View;
        frame.InverseViewProjection = glm::inverse(frame.ViewProjection);
        frame.CameraPosition = Vector4(view.Position, 1.0f);
        frame.ScreenParams = Vector4(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight),
            1.0f / static_cast<float>(m_ViewportWidth), 1.0f / static_cast<float>(m_ViewportHeight));

        const SceneEnvironment& environment = scene.GetEnvironment();

        Vector3 lightDirection(0.35f, -1.0f, 0.4f);
        Vector3 lightColor(1.0f);
        float lightIntensity = 3.0f;
        bool lightCastsShadows = false;
        float shadowBias = environment.ShadowBias;
        bool foundDirectional = false;

        scene.Each<DirectionalLightComponent>([&](Entity entity, DirectionalLightComponent& light)
        {
            if (foundDirectional)
                return;

            const Matrix4 world = scene.GetWorldTransform(entity);
            const Vector3 direction = Vector3(world * Vector4(0.0f, 0.0f, -1.0f, 0.0f));
            if (glm::length2(direction) > Epsilon)
                lightDirection = glm::normalize(direction);

            lightColor = light.Color;
            lightIntensity = light.Intensity;
            lightCastsShadows = light.CastShadows;
            shadowBias = light.ShadowBias;
            foundDirectional = true;
        });

        frame.DirectionalDirection = Vector4(lightDirection, 0.0f);
        frame.DirectionalColor = Vector4(lightColor * lightIntensity,
            (lightCastsShadows && environment.EnableShadows && m_ShadowResolution > 0) ? 1.0f : 0.0f);

        // One cascade on purpose: three cascades cost a 2048px depth target and a
        // 3x3 PCF fetch per cascade, which the Intel GPUs this backend targets cannot
        // afford. The single map is fitted to the shadow distance instead.
        if (environment.EnableShadows && lightCastsShadows && m_ShadowResolution > 0)
        {
            m_ShadowDistance = std::clamp(environment.ShadowDistance, 1.0f, 500.0f);
            frame.ShadowMatrices[0] = ComputeShadowMatrix(view, lightDirection);
            frame.CascadeSplits = Vector4(m_ShadowDistance, 0.0f, 0.0f, 1.0f);
            frame.ShadowParams = Vector4(1.0f / static_cast<float>(m_ShadowResolution),
                std::max(shadowBias, 0.0002f), m_ShadowDistance, 0.015f);
        }
        else
        {
            frame.CascadeSplits = Vector4(0.0f);
            frame.ShadowParams = Vector4(0.0f);
        }

        frame.SSAOParams = Vector4(environment.SSAORadius, environment.SSAOBias, environment.SSAOIntensity, 0.0f);
        frame.FogParams = environment.EnableFog ? Vector4(environment.FogColor, environment.FogDensity)
            : Vector4(0.0f);

        uint32_t pointLightCount = 0;
        scene.Each<PointLightComponent>([&](Entity entity, PointLightComponent& light)
        {
            if (pointLightCount >= MaxPointLights)
                return;

            const Vector3 position = scene.GetWorldTranslation(entity);
            PointLightData& data = frame.PointLights[pointLightCount++];
            data.PositionRadius = Vector4(position, std::max(light.Radius, 0.01f));
            data.ColorIntensity = Vector4(light.Color * light.Intensity, 1.0f);
        });

        m_Stats.PointLights = pointLightCount;
        frame.SkyParams = Vector4(environment.SkyIntensity, 0.0f, static_cast<float>(pointLightCount),
            m_ElapsedSeconds);

        glBindBuffer(GL_UNIFORM_BUFFER, m_FrameUniformBuffer);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(FrameConstants), &m_Frame);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    Matrix4 OpenGLRenderer::ComputeShadowMatrix(const RenderView& view, const Vector3& lightDirection) const
    {
        // A sphere around the middle of the shadowed range always contains the visible
        // frustum slice, so the light box does not need the corner fit of a cascade.
        const Vector3 forward(-view.View[0][2], -view.View[1][2], -view.View[2][2]);
        const Vector3 center = view.Position + forward * (m_ShadowDistance * 0.5f);
        const float radius = m_ShadowDistance * 0.55f;

        Vector3 up(0.0f, 1.0f, 0.0f);
        if (std::abs(glm::dot(lightDirection, up)) > 0.99f)
            up = Vector3(0.0f, 0.0f, 1.0f);

        const Matrix4 lightView = glm::lookAt(center - lightDirection * (radius * 2.0f), center, up);
        // glm::ortho already produces OpenGL clip depth, so no clip-space bias here:
        // applying one would push the near half of the light volume outside the clip
        // volume and drop casters from the map.
        const Matrix4 lightProjection = glm::ortho(-radius, radius, -radius, radius, 0.05f, radius * 4.0f);
        return lightProjection * lightView;
    }

    GLuint OpenGLRenderer::GetTexture(const Ref<Texture2D>& texture, GLuint fallback)
    {
        if (!texture || texture->Pixels8.empty())
            return fallback;

        const auto cached = m_Textures.find(texture.get());
        if (cached != m_Textures.end())
            return cached->second;

        const GLenum internalFormat = texture->IsSRGB ? GL_SRGB8_ALPHA8 : GL_RGBA8;
        const GLuint name = CreateColorTexture(texture->Width, texture->Height, internalFormat, GL_RGBA,
            GL_UNSIGNED_BYTE, texture->Pixels8.data(), true);

        m_Textures.emplace(texture.get(), name);
        return name;
    }

    OpenGLRenderer::MeshResources* OpenGLRenderer::GetMeshResources(const Ref<Mesh>& mesh)
    {
        const auto cached = m_Meshes.find(mesh.get());
        if (cached != m_Meshes.end())
            return cached->second.get();

        Scope<MeshResources> resources = CreateScope<MeshResources>();
        resources->IndexCount = static_cast<GLsizei>(mesh->Indices.size());

        glGenVertexArrays(1, &resources->Vao);
        glGenBuffers(1, &resources->VertexBuffer);
        glGenBuffers(1, &resources->IndexBuffer);

        glBindVertexArray(resources->Vao);

        glBindBuffer(GL_ARRAY_BUFFER, resources->VertexBuffer);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh->Vertices.size() * sizeof(Vertex)),
            mesh->Vertices.data(), GL_STATIC_DRAW);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, resources->IndexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh->Indices.size() * sizeof(uint32_t)),
            mesh->Indices.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
            reinterpret_cast<const void*>(offsetof(Vertex, Position)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
            reinterpret_cast<const void*>(offsetof(Vertex, Normal)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
            reinterpret_cast<const void*>(offsetof(Vertex, TexCoord)));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
            reinterpret_cast<const void*>(offsetof(Vertex, Tangent)));

        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

        MeshResources* result = resources.get();
        m_Meshes.emplace(mesh.get(), std::move(resources));
        return result;
    }

    OpenGLRenderer::MaterialResources* OpenGLRenderer::GetMaterialResources(const Ref<Material>& material)
    {
        const auto cached = m_Materials.find(material.get());
        if (cached != m_Materials.end())
            return cached->second.get();

        Scope<MaterialResources> resources = CreateScope<MaterialResources>();

        MaterialConstants constants;
        constants.Albedo = material->Albedo;
        constants.Emissive = Vector4(material->Emissive, 1.0f);
        constants.Params = Vector4(material->Metallic, material->Roughness, material->NormalStrength,
            material->Opacity);
        constants.Tiling = Vector4(material->Tiling.x, material->Tiling.y, 0.0f, 0.0f);

        uint32_t flags = 0;
        if (material->AlbedoMap)
            flags |= MaterialFlagAlbedoMap;
        if (material->NormalMap)
            flags |= MaterialFlagNormalMap;
        if (material->MetallicRoughnessMap)
            flags |= MaterialFlagMetallicRoughnessMap;
        if (material->OcclusionMap)
            flags |= MaterialFlagOcclusionMap;
        if (material->EmissiveMap)
            flags |= MaterialFlagEmissiveMap;
        constants.Tiling.z = static_cast<float>(flags);

        glGenBuffers(1, &resources->UniformBuffer);
        glBindBuffer(GL_UNIFORM_BUFFER, resources->UniformBuffer);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(MaterialConstants), &constants, GL_STATIC_DRAW);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);

        resources->Textures[0] = GetTexture(material->AlbedoMap, m_WhiteTexture);
        resources->Textures[1] = GetTexture(material->NormalMap, m_FlatNormalTexture);
        resources->Textures[2] = GetTexture(material->MetallicRoughnessMap, m_WhiteTexture);
        resources->Textures[3] = GetTexture(material->OcclusionMap, m_WhiteTexture);
        resources->Textures[4] = GetTexture(material->EmissiveMap, m_BlackTexture);

        MaterialResources* result = resources.get();
        m_Materials.emplace(material.get(), std::move(resources));
        return result;
    }
    void OpenGLRenderer::CollectDrawItems(Scene& scene, const RenderView& view)
    {
        m_OpaqueItems.clear();
        m_TransparentItems.clear();
        m_ShadowItems.clear();

        const Frustum frustum = Frustum::FromViewProjection(view.GetViewProjection());

        scene.EachEntity([&](Entity entity)
        {
            MeshRendererComponent* renderer = entity.TryGetComponent<MeshRendererComponent>();
            if (!renderer || !renderer->Visible || renderer->MeshPath.empty())
                return;

            const Ref<Mesh> mesh = AssetManager::LoadMesh(renderer->MeshPath);
            if (!mesh || mesh->Primitives.empty())
                return;

            const Matrix4 model = scene.GetWorldTransform(entity);
            const Bounds worldBounds = mesh->LocalBounds.Transformed(model);
            if (!frustum.Intersects(worldBounds))
            {
                m_Stats.CulledObjects++;
                return;
            }

            Ref<Material> overrideMaterial;
            if (!renderer->MaterialPath.empty())
                overrideMaterial = AssetManager::LoadMaterial(renderer->MaterialPath);

            std::vector<Ref<Material>> meshMaterials;
            if (!overrideMaterial)
                meshMaterials = AssetManager::GetMaterialsForMesh(renderer->MeshPath);

            const float distance = glm::length(worldBounds.Center() - view.Position);

            for (uint32_t primitiveIndex = 0; primitiveIndex < static_cast<uint32_t>(mesh->Primitives.size());
                ++primitiveIndex)
            {
                if (renderer->PrimitiveIndex != 0 && primitiveIndex != renderer->PrimitiveIndex)
                    continue;

                const MeshPrimitive& primitive = mesh->Primitives[primitiveIndex];

                Ref<Material> material = overrideMaterial;
                if (!material)
                {
                    if (!meshMaterials.empty())
                    {
                        const uint32_t materialIndex = std::min(primitive.MaterialIndex,
                            static_cast<uint32_t>(meshMaterials.size() - 1));
                        material = meshMaterials[materialIndex];
                    }
                    else
                    {
                        material = AssetManager::CreateDefaultMaterial();
                    }
                }

                DrawItem item;
                item.Source = entity;
                item.MeshAsset = mesh;
                item.MaterialAsset = material;
                item.Model = model;
                item.PrimitiveIndex = primitiveIndex;
                item.Distance = distance;
                item.CastShadows = renderer->CastShadows;
                item.Transparent = material->Opacity < 0.999f || material->Albedo.a < 0.999f;

                m_Stats.VisibleObjects++;
                if (item.CastShadows)
                    m_ShadowItems.push_back(item);

                if (item.Transparent)
                    m_TransparentItems.push_back(item);
                else
                    m_OpaqueItems.push_back(item);
            }
        });

        std::sort(m_TransparentItems.begin(), m_TransparentItems.end(),
            [](const DrawItem& left, const DrawItem& right) { return left.Distance > right.Distance; });
    }

    void OpenGLRenderer::EnsureEnvironment(Scene& scene)
    {
        const std::string& path = scene.GetEnvironment().HDRIPath;
        if (m_ActiveEnvironment != nullptr && m_ActiveEnvironmentPath == path)
            return;

        const auto cached = m_Environments.find(path);
        if (cached != m_Environments.end())
        {
            m_ActiveEnvironment = &cached->second;
            m_ActiveEnvironmentPath = path;
            return;
        }

        EnvironmentResources resources;
        if (!path.empty())
        {
            const Ref<Texture2D> hdr = AssetManager::LoadTexture(path, false);
            if (hdr && hdr->IsHDR && !hdr->Pixels32F.empty())
                resources = BuildEnvironment(hdr);
        }

        if (resources.Environment == 0 || resources.Irradiance == 0 || resources.Prefiltered == 0 ||
            resources.BRDFLut == 0)
        {
            VELA_CORE_WARN("Falling back to a neutral environment (HDR path '%s')", path.c_str());
            resources = CreateFallbackEnvironment();
        }

        EnvironmentResources& stored = m_Environments[path];
        stored = resources;
        m_ActiveEnvironment = &stored;
        m_ActiveEnvironmentPath = path;
    }

    OpenGLRenderer::EnvironmentResources OpenGLRenderer::CreateFallbackEnvironment()
    {
        EnvironmentResources resources;
        const float sky[4] = {0.05f, 0.06f, 0.08f, 1.0f};
        const float white[4] = {1.0f, 0.0f, 0.0f, 1.0f};

        auto createCube = [&](const float* texel)
        {
            GLuint cube = 0;
            glGenTextures(1, &cube);
            glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
            for (int face = 0; face < 6; ++face)
            {
                glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA16F, 1, 1, 0, GL_RGBA, GL_FLOAT,
                    texel);
            }
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
            return cube;
        };

        resources.Environment = createCube(sky);
        resources.Irradiance = createCube(sky);
        resources.Prefiltered = createCube(sky);
        resources.BRDFLut = CreateColorTexture(1, 1, GL_RGBA16F, GL_RGBA, GL_FLOAT, white, false);
        return resources;
    }
    OpenGLRenderer::EnvironmentResources OpenGLRenderer::BuildEnvironment(const Ref<Texture2D>& hdr)
    {
        EnvironmentResources resources;

        const GLuint equirect = CreateColorTexture(hdr->Width, hdr->Height, GL_RGBA16F, GL_RGBA, GL_FLOAT,
            hdr->Pixels32F.data(), false);
        resources.Environment = CreateCubeTexture(EnvironmentCubeSize, 1);
        resources.Irradiance = CreateCubeTexture(IrradianceCubeSize, 1);
        resources.Prefiltered = CreateCubeTexture(PrefilteredCubeSize, PrefilteredMipCount);

        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glBindVertexArray(m_EmptyVertexArray);

        // 1. Equirectangular HDRI into a cube.
        m_EquirectShader.Bind();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, equirect);
        glBindSampler(0, m_ClampSampler);
        glViewport(0, 0, static_cast<GLsizei>(EnvironmentCubeSize), static_cast<GLsizei>(EnvironmentCubeSize));
        for (int face = 0; face < 6; ++face)
        {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                resources.Environment, 0);
            m_EquirectShader.SetInt("u_Face", face);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }

        glActiveTexture(GL_TEXTURE0 + UnitSingleSampler);
        glBindTexture(GL_TEXTURE_CUBE_MAP, resources.Environment);
        glBindSampler(UnitSingleSampler, m_ClampSampler);

        // 2. Diffuse irradiance.
        m_IrradianceShader.Bind();
        glViewport(0, 0, static_cast<GLsizei>(IrradianceCubeSize), static_cast<GLsizei>(IrradianceCubeSize));
        for (int face = 0; face < 6; ++face)
        {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                resources.Irradiance, 0);
            m_IrradianceShader.SetInt("u_Face", face);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }

        // 3. Prefiltered specular chain, one roughness per mip.
        m_PrefilterShader.Bind();
        for (uint32_t mip = 0; mip < PrefilteredMipCount; ++mip)
        {
            const uint32_t mipSize = std::max(PrefilteredCubeSize >> mip, 1u);
            const float roughness = static_cast<float>(mip) / static_cast<float>(PrefilteredMipCount - 1);
            glViewport(0, 0, static_cast<GLsizei>(mipSize), static_cast<GLsizei>(mipSize));
            m_PrefilterShader.SetFloat("u_Roughness", roughness);
            for (int face = 0; face < 6; ++face)
            {
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                    GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, resources.Prefiltered, static_cast<GLint>(mip));
                m_PrefilterShader.SetInt("u_Face", face);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
        }

        // 4. Split-sum BRDF lookup table.
        resources.BRDFLut = CreateColorTexture(BRDFLutSize, BRDFLutSize, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT,
            nullptr, false);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resources.BRDFLut, 0);
        glViewport(0, 0, static_cast<GLsizei>(BRDFLutSize), static_cast<GLsizei>(BRDFLutSize));
        m_BrdfLutShader.Bind();
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &equirect);

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
        glUseProgram(0);

        VELA_CORE_INFO("Generated OpenGL IBL resources from a %ux%u HDR environment", hdr->Width, hdr->Height);
        return resources;
    }

    void OpenGLRenderer::RenderScene(Scene& scene, const RenderView& view)
    {
        if (!m_Initialized || m_HdrFramebuffer == 0)
            return;

        m_ElapsedSeconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_StartTime).count();
        SetViewportSize(view.Width, view.Height);

        m_Environment = scene.GetEnvironment();
        EnsureEnvironment(scene);
        UpdateFrameConstants(scene, view);
        CollectDrawItems(scene, view);

        glBindFramebuffer(GL_FRAMEBUFFER, m_HdrFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_ViewportWidth), static_cast<GLsizei>(m_ViewportHeight));
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        RenderShadowPass();

        glBindFramebuffer(GL_FRAMEBUFFER, m_HdrFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_ViewportWidth), static_cast<GLsizei>(m_ViewportHeight));

        RenderSkyPass();
        if (view.ShowGrid)
            RenderGridPass();
        DrawItems(m_OpaqueItems, false);
        DrawItems(m_TransparentItems, true);
        RenderTonemapPass();

        m_Stats.ShadowCasters = static_cast<uint32_t>(m_ShadowItems.size());
        m_SceneRendered = true;

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glBindVertexArray(0);
    }

    void OpenGLRenderer::RenderScene(Scene& scene)
    {
        const Entity cameraEntity = scene.GetPrimaryCamera();
        Camera camera;
        if (cameraEntity)
            camera = Camera::FromEntity(scene, cameraEntity);

        camera.SetViewportSize(m_ViewportWidth, m_ViewportHeight);
        RenderScene(scene, RenderView::FromCamera(camera));
    }

    void OpenGLRenderer::RenderShadowPass()
    {
        if (m_ShadowFramebuffer == 0)
            return;

        glBindFramebuffer(GL_FRAMEBUFFER, m_ShadowFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_ShadowResolution), static_cast<GLsizei>(m_ShadowResolution));
        // 1.0 means "nothing here", which the comparison reads as lit.
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        if (m_ShadowItems.empty() || m_Frame.ShadowParams.z <= 0.0f)
            return;

        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        glDisable(GL_BLEND);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);

        m_ShadowShader.Bind();
        m_ShadowShader.SetMatrix4("u_LightViewProjection", m_Frame.ShadowMatrices[0]);

        for (const DrawItem& item : m_ShadowItems)
        {
            MeshResources* mesh = GetMeshResources(item.MeshAsset);
            if (!mesh)
                continue;

            m_ShadowShader.SetMatrix4("u_Model", item.Model);
            DrawMesh(*mesh, item, false);
        }
    }

    void OpenGLRenderer::RenderSkyPass()
    {
        if (m_ActiveEnvironment == nullptr)
            return;

        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);

        m_SkyShader.Bind();
        glBindBufferBase(GL_UNIFORM_BUFFER, FrameUniformBinding, m_FrameUniformBuffer);

        glActiveTexture(GL_TEXTURE0 + UnitSingleSampler);
        glBindTexture(GL_TEXTURE_CUBE_MAP, m_ActiveEnvironment->Environment);
        glBindSampler(UnitSingleSampler, m_ClampSampler);

        glBindVertexArray(m_EmptyVertexArray);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
    }

    void OpenGLRenderer::RenderGridPass()
    {
        // Same idea as the Vulkan pass: a fullscreen triangle that reconstructs the
        // ground plane per pixel, blended over the sky before any geometry is drawn.
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        m_GridShader.Bind();
        glBindBufferBase(GL_UNIFORM_BUFFER, FrameUniformBinding, m_FrameUniformBuffer);
        glBindVertexArray(m_EmptyVertexArray);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
    }

    void OpenGLRenderer::DrawItems(const std::vector<DrawItem>& items, bool transparent)
    {
        if (items.empty() || m_ActiveEnvironment == nullptr)
            return;

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(transparent ? GL_FALSE : GL_TRUE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        if (transparent)
        {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        else
        {
            glDisable(GL_BLEND);
        }

        m_PbrShader.Bind();
        glBindBufferBase(GL_UNIFORM_BUFFER, FrameUniformBinding, m_FrameUniformBuffer);

        glActiveTexture(GL_TEXTURE0 + UnitIrradiance);
        glBindTexture(GL_TEXTURE_CUBE_MAP, m_ActiveEnvironment->Irradiance);
        glBindSampler(UnitIrradiance, m_ClampSampler);

        glActiveTexture(GL_TEXTURE0 + UnitPrefiltered);
        glBindTexture(GL_TEXTURE_CUBE_MAP, m_ActiveEnvironment->Prefiltered);
        glBindSampler(UnitPrefiltered, m_ClampSampler);

        glActiveTexture(GL_TEXTURE0 + UnitBRDFLut);
        glBindTexture(GL_TEXTURE_2D, m_ActiveEnvironment->BRDFLut);
        glBindSampler(UnitBRDFLut, m_ClampSampler);

        glActiveTexture(GL_TEXTURE0 + UnitShadowMap);
        glBindTexture(GL_TEXTURE_2D, m_ShadowMap);
        glBindSampler(UnitShadowMap, m_ShadowSampler);

        glActiveTexture(GL_TEXTURE0 + UnitReserved);
        glBindTexture(GL_TEXTURE_2D, m_WhiteTexture);
        glBindSampler(UnitReserved, m_ClampSampler);

        m_PbrShader.SetMatrix4("u_ViewProjection", m_Frame.ViewProjection);

        for (const DrawItem& item : items)
        {
            MeshResources* mesh = GetMeshResources(item.MeshAsset);
            MaterialResources* material = GetMaterialResources(item.MaterialAsset);
            if (!mesh || !material)
                continue;

            m_PbrShader.SetMatrix4("u_Model", item.Model);
            m_PbrShader.SetMatrix3("u_NormalMatrix", Matrix3(glm::transpose(glm::inverse(item.Model))));

            BindMaterial(*material);
            DrawMesh(*mesh, item);
        }

        glDepthMask(GL_TRUE);
        if (transparent)
            glDisable(GL_BLEND);
    }

    void OpenGLRenderer::BindMaterial(const MaterialResources& material)
    {
        glBindBufferBase(GL_UNIFORM_BUFFER, MaterialUniformBinding, material.UniformBuffer);

        const GLuint units[] = {UnitAlbedo, UnitNormal, UnitMetallicRoughness, UnitOcclusion, UnitEmissive};
        for (size_t index = 0; index < material.Textures.size(); ++index)
        {
            glActiveTexture(GL_TEXTURE0 + units[index]);
            glBindTexture(GL_TEXTURE_2D, material.Textures[index]);
            glBindSampler(units[index], m_MaterialSampler);
        }
    }

    void OpenGLRenderer::DrawMesh(const MeshResources& mesh, const DrawItem& item, bool countStats)
    {
        const MeshPrimitive* primitive = nullptr;
        if (item.MeshAsset && item.PrimitiveIndex < item.MeshAsset->Primitives.size())
            primitive = &item.MeshAsset->Primitives[item.PrimitiveIndex];

        const GLsizei indexCount = primitive != nullptr ? static_cast<GLsizei>(primitive->IndexCount) : mesh.IndexCount;
        const uint32_t firstIndex = primitive != nullptr ? primitive->FirstIndex : 0;
        if (indexCount <= 0)
            return;

        glBindVertexArray(mesh.Vao);
        glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT,
            reinterpret_cast<const void*>(static_cast<uintptr_t>(firstIndex) * sizeof(uint32_t)));

        if (countStats)
        {
            m_Stats.DrawCalls++;
            m_Stats.Triangles += static_cast<uint32_t>(indexCount / 3);
        }
    }

    void OpenGLRenderer::RenderTonemapPass()
    {
        if (m_LdrFramebuffer == 0)
            return;

        glBindFramebuffer(GL_FRAMEBUFFER, m_LdrFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_DisplayWidth), static_cast<GLsizei>(m_DisplayHeight));
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);

        m_TonemapShader.Bind();
        const Vector4 params(std::max(m_Environment.Exposure, 0.0f), 0.0f,
            static_cast<float>(m_Environment.ToneMapping), 2.2f);
        m_TonemapShader.SetVector4("u_Params", params);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_HdrTexture);
        glBindSampler(0, m_ClampSampler);

        glBindVertexArray(m_EmptyVertexArray);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
    }

    void OpenGLRenderer::Composite()
    {
        if (m_Headless || m_LdrFramebuffer == 0)
            return;

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(m_Window, &width, &height);
        if (width <= 0 || height <= 0)
            return;

        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_LdrFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glDisable(GL_SCISSOR_TEST);
        glBlitFramebuffer(0, 0, static_cast<GLint>(m_DisplayWidth), static_cast<GLint>(m_DisplayHeight), 0, 0, width,
            height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    TextureHandle OpenGLRenderer::GetDisplayTexture() const
    {
        return MakeTextureHandle(m_DisplayTexture);
    }

    bool OpenGLRenderer::ReadbackFramebuffer(GLuint framebuffer, uint32_t width, uint32_t height,
        std::vector<uint8_t>& outPixels)
    {
        if (framebuffer == 0 || width == 0 || height == 0)
            return false;

        outPixels.assign(static_cast<size_t>(width) * height * 4, 0);

        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_RGBA, GL_UNSIGNED_BYTE,
            outPixels.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        return true;
    }

    bool OpenGLRenderer::ReadbackTexture(TextureHandle texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
        uint32_t& outHeight)
    {
        const GLuint name = MakeHandle(texture);
        if (name == 0 || m_ContextReady == false)
            return false;

        if (name == m_DisplayTexture)
            return ReadbackFramebuffer(m_LdrFramebuffer, m_DisplayWidth, m_DisplayHeight, outPixels) &&
                (outWidth = m_DisplayWidth, outHeight = m_DisplayHeight, true);

        if (name == m_HdrTexture)
            return ReadbackFramebuffer(m_HdrFramebuffer, m_ViewportWidth, m_ViewportHeight, outPixels) &&
                (outWidth = m_ViewportWidth, outHeight = m_ViewportHeight, true);

        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, name, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &framebuffer);
            return false;
        }

        GLint width = 0;
        GLint height = 0;
        glBindTexture(GL_TEXTURE_2D, name);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);

        const bool read = width > 0 && height > 0 &&
            ReadbackFramebuffer(framebuffer, static_cast<uint32_t>(width), static_cast<uint32_t>(height), outPixels);
        glDeleteFramebuffers(1, &framebuffer);

        if (!read)
            return false;

        outWidth = static_cast<uint32_t>(width);
        outHeight = static_cast<uint32_t>(height);
        return true;
    }

    bool OpenGLRenderer::SaveTextureToPNG(TextureHandle texture, const std::filesystem::path& path)
    {
        std::vector<uint8_t> pixels;
        uint32_t width = 0;
        uint32_t height = 0;
        if (!ReadbackTexture(texture, pixels, width, height))
            return false;

        if (path.has_parent_path())
            FileSystem::CreateDirectories(path.parent_path());

        return stbi_write_png(path.string().c_str(), static_cast<int>(width), static_cast<int>(height), 4,
                   pixels.data(), static_cast<int>(width) * 4) != 0;
    }

    bool OpenGLRenderer::InitUi(GLFWwindow* window)
    {
        if (!m_Initialized)
            return false;

        if (!m_Ui)
            m_Ui = CreateScope<OpenGLImGuiRenderer>();

        if (!m_Ui->Init(window))
        {
            VELA_CORE_ERROR("Failed to initialize the editor UI");
            m_Ui = nullptr;
            return false;
        }

        m_UiInitialized = true;
        return true;
    }

    void OpenGLRenderer::ShutdownUi()
    {
        if (m_Ui && m_UiInitialized)
            m_Ui->Shutdown();

        m_UiInitialized = false;
        m_Ui = nullptr;

        if (m_UiFramebuffer != 0)
            glDeleteFramebuffers(1, &m_UiFramebuffer);
        if (m_UiCaptureFramebuffer != 0)
            glDeleteFramebuffers(1, &m_UiCaptureFramebuffer);
        if (m_UiTexture != 0)
            glDeleteTextures(1, &m_UiTexture);
        if (m_UiCaptureTexture != 0)
            glDeleteTextures(1, &m_UiCaptureTexture);

        m_UiFramebuffer = 0;
        m_UiCaptureFramebuffer = 0;
        m_UiTexture = 0;
        m_UiWidth = 0;
        m_UiHeight = 0;
        m_UiCaptureTexture = 0;
        m_UiCaptureWidth = 0;
        m_UiCaptureHeight = 0;
    }

    void OpenGLRenderer::BeginUiFrame()
    {
        if (m_UiInitialized)
            m_Ui->BeginFrame();
    }

    void OpenGLRenderer::EndUiFrame()
    {
        if (m_UiInitialized)
            m_Ui->EndFrame();
    }

    void OpenGLRenderer::RenderUi(bool capture)
    {
        if (!m_UiInitialized || !m_Ui)
            return;

        const Vector4 background(0.055f, 0.06f, 0.075f, 1.0f);

        if (m_Headless)
        {
            // Dear ImGui lays out in window space, not in the scene viewport, so the UI
            // target has to match the framebuffer of the window.
            int windowWidth = 0;
            int windowHeight = 0;
            if (m_Window != nullptr)
                glfwGetFramebufferSize(m_Window, &windowWidth, &windowHeight);
            const uint32_t width = windowWidth > 0 ? static_cast<uint32_t>(windowWidth)
                                                   : std::max(m_DisplayWidth, 1u);
            const uint32_t height = windowHeight > 0 ? static_cast<uint32_t>(windowHeight)
                                                     : std::max(m_DisplayHeight, 1u);
            if (m_UiTexture == 0 || m_UiWidth != width || m_UiHeight != height)
            {
                if (m_UiFramebuffer != 0)
                    glDeleteFramebuffers(1, &m_UiFramebuffer);
                if (m_UiTexture != 0)
                    glDeleteTextures(1, &m_UiTexture);

                m_UiFramebuffer = 0;
                m_UiTexture = CreateColorTexture(width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, false);
                glGenFramebuffers(1, &m_UiFramebuffer);
                glBindFramebuffer(GL_FRAMEBUFFER, m_UiFramebuffer);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_UiTexture, 0);
                m_UiWidth = width;
                m_UiHeight = height;
            }

            if (m_UiCaptureTexture == 0 || m_UiCaptureWidth != width || m_UiCaptureHeight != height)
            {
                if (m_UiCaptureFramebuffer != 0)
                    glDeleteFramebuffers(1, &m_UiCaptureFramebuffer);
                if (m_UiCaptureTexture != 0)
                    glDeleteTextures(1, &m_UiCaptureTexture);

                m_UiCaptureTexture = CreateColorTexture(width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE,
                    nullptr, false);
                glGenFramebuffers(1, &m_UiCaptureFramebuffer);
                glBindFramebuffer(GL_FRAMEBUFFER, m_UiCaptureFramebuffer);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_UiCaptureTexture, 0);
                m_UiCaptureWidth = width;
                m_UiCaptureHeight = height;
            }

            glBindFramebuffer(GL_FRAMEBUFFER, m_UiFramebuffer);
            glViewport(0, 0, static_cast<GLsizei>(m_UiWidth), static_cast<GLsizei>(m_UiHeight));
            glDisable(GL_SCISSOR_TEST);
            glClearColor(background.x, background.y, background.z, background.w);
            glClear(GL_COLOR_BUFFER_BIT);
            m_Ui->Render();

            // ImGui writes rows bottom-up like any GL target, while capture consumers
            // (PNG rows, the inspector preview) expect the top row first.
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_UiFramebuffer);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_UiCaptureFramebuffer);
            glBlitFramebuffer(0, 0, static_cast<GLint>(m_UiWidth), static_cast<GLint>(m_UiHeight), 0,
                static_cast<GLint>(m_UiHeight), static_cast<GLint>(m_UiWidth), 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return;
        }

        ClearSwapchain(background);
        m_Ui->Render();

        if (!capture)
            return;

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(m_Window, &width, &height);
        if (width <= 0 || height <= 0)
            return;

        if (m_UiCaptureTexture == 0 || m_UiCaptureWidth != static_cast<uint32_t>(width) ||
            m_UiCaptureHeight != static_cast<uint32_t>(height))
        {
            if (m_UiCaptureTexture != 0)
                glDeleteTextures(1, &m_UiCaptureTexture);
            if (m_UiFramebuffer != 0)
                glDeleteFramebuffers(1, &m_UiFramebuffer);

            m_UiCaptureTexture = CreateColorTexture(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, false);
            m_UiCaptureWidth = static_cast<uint32_t>(width);
            m_UiCaptureHeight = static_cast<uint32_t>(height);

            glGenFramebuffers(1, &m_UiCaptureFramebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, m_UiCaptureFramebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_UiCaptureTexture, 0);
        }

        // The default framebuffer is not readable once the window presents, so the
        // capture happens inside the frame.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_UiCaptureFramebuffer);
        glBlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    uint64_t OpenGLRenderer::GetUiTextureId(TextureHandle texture)
    {
        return static_cast<uint64_t>(MakeHandle(texture));
    }

    void OpenGLRenderer::InvalidateUiTextureCache() {}

    TextureHandle OpenGLRenderer::GetUiCaptureTexture() const
    {
        return MakeTextureHandle(m_UiCaptureTexture);
    }
}
