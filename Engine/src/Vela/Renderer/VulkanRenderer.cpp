#include "VelaPch.h"

#include "Vela/Renderer/VulkanRenderer.h"

#include "Vela/Asset/AssetManager.h"
#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Half.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/IBLBuilder.h"
#include "Vela/Renderer/RendererTypes.h"
#include "Vela/ImGui/ImGuiRenderer.h"
#include "Vela/Renderer/ShaderLibrary.h"
#include "Vela/Scene/Scene.h"

#include <stb_image_write.h>

namespace Vela
{
    namespace
    {
        struct MeshResources
        {
            nvrhi::BufferHandle VertexBuffer;
            nvrhi::BufferHandle IndexBuffer;
        };

        struct MaterialResources
        {
            nvrhi::BufferHandle ConstantBuffer;
            nvrhi::BindingSetHandle BindingSet;
        };

        struct IBLBundle
        {
            IBLTextures Textures;
            nvrhi::BindingSetHandle BindingSet;
        };

        struct DrawItem
        {
            Entity Source;
            Ref<Mesh> MeshAsset;
            Ref<Material> MaterialAsset;
            Matrix4 Model{1.0f};
            uint32_t PrimitiveIndex = 0;
            float Distance = 0.0f;
            bool CastShadows = true;
            bool Transparent = false;
        };

        struct Frustum
        {
            Vector4 Planes[6];

            static Frustum FromViewProjection(const Matrix4& viewProjection)
            {
                Frustum frustum;
                const Vector4 row0(viewProjection[0][0], viewProjection[1][0], viewProjection[2][0], viewProjection[3][0]);
                const Vector4 row1(viewProjection[0][1], viewProjection[1][1], viewProjection[2][1], viewProjection[3][1]);
                const Vector4 row2(viewProjection[0][2], viewProjection[1][2], viewProjection[2][2], viewProjection[3][2]);
                const Vector4 row3(viewProjection[0][3], viewProjection[1][3], viewProjection[2][3], viewProjection[3][3]);

                frustum.Planes[0] = row3 + row0; // left
                frustum.Planes[1] = row3 - row0; // right
                frustum.Planes[2] = row3 + row1; // bottom
                frustum.Planes[3] = row3 - row1; // top
                frustum.Planes[4] = row2;        // near (zero to one depth)
                frustum.Planes[5] = row3 - row2; // far

                for (Vector4& plane : frustum.Planes)
                {
                    const float length = glm::length(Vector3(plane));
                    if (length > Epsilon)
                        plane /= length;
                }
                return frustum;
            }

            bool Intersects(const Bounds& bounds) const
            {
                if (!bounds.IsValid())
                    return true;

                for (const Vector4& plane : Planes)
                {
                    const Vector3 positive(
                        plane.x >= 0.0f ? bounds.Max.x : bounds.Min.x,
                        plane.y >= 0.0f ? bounds.Max.y : bounds.Min.y,
                        plane.z >= 0.0f ? bounds.Max.z : bounds.Min.z);

                    if (plane.x * positive.x + plane.y * positive.y + plane.z * positive.z + plane.w < 0.0f)
                        return false;
                }
                return true;
            }
        };

        struct CascadeMatrices
        {
            Matrix4 Matrices[ShadowCascadeCount]{};
            Vector4 Splits{0.0f};
        };

        CascadeMatrices ComputeCascades(const RenderView& view, const Vector3& lightDirection, uint32_t resolution,
            float shadowDistance)
        {
            CascadeMatrices result;

            const float nearClip = std::max(view.NearClip, 0.01f);
            const float farClip = std::max(std::min(view.FarClip, shadowDistance), nearClip + 1.0f);
            constexpr float lambda = 0.5f;

            float splits[ShadowCascadeCount]{};
            for (uint32_t i = 0; i < ShadowCascadeCount; ++i)
            {
                const float p = static_cast<float>(i + 1) / static_cast<float>(ShadowCascadeCount);
                const float logarithmic = nearClip * std::pow(farClip / nearClip, p);
                const float uniform = nearClip + (farClip - nearClip) * p;
                splits[i] = lambda * logarithmic + (1.0f - lambda) * uniform;
                result.Splits[i] = splits[i];
            }
            result.Splits.w = static_cast<float>(ShadowCascadeCount);

            const Matrix4 inverseViewProjection = glm::inverse(view.GetViewProjection());
            Vector3 frustumCorners[8];
            int cornerIndex = 0;
            for (int z = 0; z < 2; ++z)
            {
                for (int y = -1; y <= 1; y += 2)
                {
                    for (int x = -1; x <= 1; x += 2)
                    {
                        const Vector4 point =
                            inverseViewProjection * Vector4(static_cast<float>(x), static_cast<float>(y),
                                z == 0 ? 0.0f : 1.0f, 1.0f);
                        frustumCorners[cornerIndex++] = Vector3(point / point.w);
                    }
                }
            }

            const Vector3 cameraPosition = view.Position;
            const Vector3 up = std::abs(lightDirection.y) > 0.99f ? Vector3(1.0f, 0.0f, 0.0f) : Vector3(0.0f, 1.0f, 0.0f);
            float previousSplit = nearClip;

            for (uint32_t cascade = 0; cascade < ShadowCascadeCount; ++cascade)
            {
                const float split = splits[cascade];

                Vector3 sliceCorners[8];
                for (int i = 0; i < 4; ++i)
                {
                    const Vector3 nearDirection = glm::normalize(frustumCorners[i] - cameraPosition);
                    const Vector3 farDirection = glm::normalize(frustumCorners[i + 4] - cameraPosition);
                    sliceCorners[i] = cameraPosition + nearDirection * previousSplit;
                    sliceCorners[i + 4] = cameraPosition + farDirection * split;
                }

                Vector3 center(0.0f);
                for (const Vector3& corner : sliceCorners)
                    center += corner;
                center /= 8.0f;

                float radius = 0.0f;
                for (const Vector3& corner : sliceCorners)
                    radius = std::max(radius, glm::length(corner - center));
                radius = std::ceil(radius * 16.0f) / 16.0f;

                const Matrix4 lightView = glm::lookAt(center - lightDirection * radius, center, up);

                const float texelSize = (radius * 2.0f) / static_cast<float>(resolution);
                const Vector3 centerLightSpace = Vector3(lightView * Vector4(center, 1.0f));
                const float offsetX = std::floor(centerLightSpace.x / texelSize) * texelSize - centerLightSpace.x;
                const float offsetY = std::floor(centerLightSpace.y / texelSize) * texelSize - centerLightSpace.y;

                const Matrix4 lightProjection = glm::ortho(-radius + offsetX, radius + offsetX, -radius + offsetY,
                    radius + offsetY, 0.0f, radius * 2.0f);

                result.Matrices[cascade] = lightProjection * lightView;
                previousSplit = split;
            }

            return result;
        }

        nvrhi::FramebufferInfo MakeFramebufferInfo(std::initializer_list<nvrhi::Format> colorFormats,
            nvrhi::Format depthFormat)
        {
            nvrhi::FramebufferInfo info;
            for (const nvrhi::Format format : colorFormats)
                info.colorFormats.push_back(format);
            info.depthFormat = depthFormat;
            return info;
        }

        nvrhi::TextureHandle CreateTexture2D(nvrhi::IDevice* device, uint32_t width, uint32_t height,
            nvrhi::Format format, const char* debugName)
        {
            nvrhi::TextureDesc desc;
            desc.width = std::max(width, 1u);
            desc.height = std::max(height, 1u);
            desc.format = format;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.mipLevels = 1;
            desc.initialState = nvrhi::ResourceStates::RenderTarget;
            desc.keepInitialState = true;
            desc.debugName = debugName;
            return device->createTexture(desc);
        }
    }

    namespace
    {
        void DrawPrimitive(nvrhi::ICommandList* commandList, const DrawItem& item, const MeshResources& mesh)
        {
            (void)mesh;
            const MeshPrimitive& primitive = item.MeshAsset->Primitives[item.PrimitiveIndex];
            ObjectConstants constants;
            constants.Model = item.Model;
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->drawIndexed(nvrhi::DrawArguments()
                    .setVertexCount(primitive.IndexCount)
                    .setStartIndexLocation(primitive.FirstIndex));
        }
    }

    struct VulkanRenderer::Data
    {
        Scope<ShaderLibrary> Shaders;
        Scope<IBLBuilder> IBL;

        nvrhi::BindingLayoutHandle FrameLayout;
        nvrhi::BindingLayoutHandle IBLLayout;
        nvrhi::BindingLayoutHandle MaterialLayout;
        nvrhi::BindingLayoutHandle PrepassLayout;
        nvrhi::BindingLayoutHandle SSAOLayout;
        nvrhi::BindingLayoutHandle PostTextureLayout;
        nvrhi::BindingLayoutHandle TonemapLayout;
        nvrhi::BindingLayoutHandle ShadowLayout;

        nvrhi::SamplerHandle ClampSampler;
        nvrhi::SamplerHandle RepeatSampler;

        nvrhi::InputLayoutHandle GeometryInputLayout;
        nvrhi::InputLayoutHandle ShadowInputLayout;
        nvrhi::InputLayoutHandle PrepassInputLayout;

        nvrhi::GraphicsPipelineHandle PBRPipeline;
        nvrhi::GraphicsPipelineHandle PBRTransparentPipeline;
        nvrhi::GraphicsPipelineHandle ShadowPipeline;
        nvrhi::GraphicsPipelineHandle PrepassPipeline;
        nvrhi::GraphicsPipelineHandle SkyPipeline;
        nvrhi::GraphicsPipelineHandle SSAOPipeline;
        nvrhi::GraphicsPipelineHandle SSAOBlurPipeline;
        nvrhi::GraphicsPipelineHandle BloomDownPipeline;
        nvrhi::GraphicsPipelineHandle BloomUpPipeline;
        nvrhi::GraphicsPipelineHandle TonemapPipeline;
        nvrhi::GraphicsPipelineHandle CompositePipeline;

        nvrhi::TextureHandle SceneColor;
        nvrhi::TextureHandle SceneDepth;
        nvrhi::TextureHandle ViewNormals;
        nvrhi::TextureHandle SSAORaw;
        nvrhi::TextureHandle SSAOBlurred;
        nvrhi::TextureHandle ShadowMaps;
        nvrhi::TextureHandle BloomMips[BloomMipCount];
        nvrhi::TextureHandle Ldr;

        nvrhi::FramebufferHandle SceneFramebuffer;
        nvrhi::FramebufferHandle PrepassFramebuffer;
        nvrhi::FramebufferHandle SSAOFramebuffer;
        nvrhi::FramebufferHandle SSAOBlurFramebuffer;
        nvrhi::FramebufferHandle BloomFramebuffers[BloomMipCount];
        nvrhi::FramebufferHandle TonemapFramebuffer;
        nvrhi::FramebufferHandle ShadowFramebuffers[ShadowCascadeCount];

        nvrhi::BufferHandle FrameConstantBuffer;
        nvrhi::BufferHandle PrepassConstantBuffer;
        nvrhi::BufferHandle SSAOConstantBuffer;

        // Volatile buffers hand out one version per command list, so the renderer
        // has to bound how many frames are in flight before reusing a version.
        // Three slots keep the CPU ahead without outrunning the GPU.
        static constexpr uint32_t FramesInFlight = 3;
        nvrhi::EventQueryHandle FrameQueries[FramesInFlight];
        bool FrameQueryPending[FramesInFlight] = {};
        uint32_t FrameQueryIndex = 0;

        nvrhi::BindingSetHandle FrameBindingSet;
        nvrhi::BindingSetHandle PrepassBindingSet;
        nvrhi::BindingSetHandle SSAOBindingSet;
        nvrhi::BindingSetHandle BloomDownBindingSets[BloomMipCount];
        nvrhi::BindingSetHandle BloomUpBindingSets[BloomMipCount];
        nvrhi::BindingSetHandle TonemapBindingSet;
        nvrhi::BindingSetHandle CompositeBindingSet;

        nvrhi::TextureHandle WhiteTexture;
        nvrhi::TextureHandle FlatNormalTexture;
        nvrhi::TextureHandle BlackTexture;

        std::unordered_map<const Mesh*, Scope<MeshResources>> Meshes;
        std::unordered_map<const Texture2D*, nvrhi::TextureHandle> Textures;
        std::unordered_map<const Material*, Scope<MaterialResources>> Materials;
        std::unordered_map<std::string, Scope<IBLBundle>> IBLBundles;
        std::unordered_map<nvrhi::ITexture*, nvrhi::FramebufferHandle> SwapchainFramebuffers;

        IBLBundle* ActiveIBL = nullptr;
        std::string ActiveIBLPath;

        std::vector<DrawItem> OpaqueItems;
        std::vector<DrawItem> TransparentItems;
        std::vector<DrawItem> ShadowItems;

        FrameConstants Frame;
        CascadeMatrices Cascades;
        Vector3 LightDirection{0.35f, -1.0f, 0.4f};

        SceneEnvironment Environment;
        Stopwatch Timer;

        uint32_t ViewportWidth = 0;
        uint32_t ViewportHeight = 0;
        bool TargetsCreated = false;
    };

    VulkanRenderer::VulkanRenderer() = default;

    VulkanRenderer::~VulkanRenderer()
    {
        Shutdown();
    }

    nvrhi::ICommandList* VulkanRenderer::GetCommandList() const
    {
        return m_CommandList;
    }

    nvrhi::ITexture* VulkanRenderer::GetDisplayTexturePointer() const
    {
        return m_Data ? m_Data->Ldr.Get() : nullptr;
    }

    nvrhi::ITexture* VulkanRenderer::GetHDRTexture() const
    {
        return m_Data ? m_Data->SceneColor.Get() : nullptr;
    }

    nvrhi::IFramebuffer* VulkanRenderer::GetSwapchainFramebuffer() const
    {
        return m_SwapchainFramebuffer.Get();
    }

    RenderView RenderView::FromCamera(const Camera& camera)
    {
        RenderView view;
        view.View = camera.GetViewMatrix();
        view.Projection = camera.GetProjectionMatrix();
        view.Position = camera.GetPosition();
        view.NearClip = camera.GetNearClip();
        view.FarClip = camera.GetFarClip();
        view.Width = camera.GetViewportWidth();
        view.Height = camera.GetViewportHeight();
        return view;
    }

    bool VulkanRenderer::Init(const RendererSpec& spec)
    {
        VulkanContextSpec contextSpec;
        contextSpec.Window = spec.Window;
        contextSpec.Headless = spec.Headless;
        contextSpec.EnableValidation = spec.EnableValidation;
        contextSpec.VSync = spec.VSync;
        contextSpec.HeadlessWidth = spec.Width;
        contextSpec.HeadlessHeight = spec.Height;

        if (!m_Context.Init(contextSpec))
        {
            VELA_CORE_ERROR("Failed to initialize the Vulkan context");
            return false;
        }

        m_Data = CreateScope<Data>();
        m_Data->Shaders = CreateScope<ShaderLibrary>(m_Context.GetNvrhiDevice());
        m_Data->IBL = CreateScope<IBLBuilder>(m_Context.GetNvrhiDevice(), *m_Data->Shaders);

        if (!m_Data->IBL->Initialize())
        {
            VELA_CORE_ERROR("Failed to initialize the IBL builder");
            Shutdown();
            return false;
        }

        CreateSamplers();
        CreateBindingLayouts();
        CreateDefaultTextures();
        CreatePipelines();

        m_DisplayWidth = spec.Headless ? std::max(spec.Width, 1u) : m_Context.GetSwapchainExtent().width;
        m_DisplayHeight = spec.Headless ? std::max(spec.Height, 1u) : m_Context.GetSwapchainExtent().height;

        m_ViewportWidth = std::max(m_DisplayWidth, 1u);
        m_ViewportHeight = std::max(m_DisplayHeight, 1u);

        FillCapabilities();

        m_Initialized = true;
        VELA_CORE_INFO("VulkanRenderer initialized: %ux%u (%s)", m_DisplayWidth, m_DisplayHeight,
            spec.Headless ? "headless" : "windowed");
        VELA_CORE_INFO("%s", DescribeCapabilities(m_Capabilities).c_str());
        return true;
    }

    void VulkanRenderer::Shutdown()
    {
        if (!m_Initialized && !m_Data)
            return;

        m_Context.WaitIdle();

        ShutdownUi();
        m_SwapchainFramebuffer = nullptr;
        m_CommandList = nullptr;

        if (m_Data)
        {
            m_Data->IBL->Shutdown();
            m_Data->Materials.clear();
            m_Data->Meshes.clear();
            m_Data->IBLBundles.clear();
            m_Data->Shaders->Clear();
            m_Data->IBL = nullptr;
            m_Data->Shaders = nullptr;
            m_Data = nullptr;
        }

        m_Context.Shutdown();
        m_Initialized = false;
    }

    bool VulkanRenderer::BeginFrame()
    {
        m_Stats = {};

        if (!m_Context.BeginFrame())
            return false;

        // Wait for the frame that owned this slot to finish so its volatile
        // constant buffer versions can be handed out again.
        if (m_Data && m_Data->FrameQueryPending[m_Data->FrameQueryIndex])
        {
            m_Context.GetNvrhiDevice()->waitEventQuery(m_Data->FrameQueries[m_Data->FrameQueryIndex]);
            m_Data->FrameQueryPending[m_Data->FrameQueryIndex] = false;
        }

        if (!m_CommandList)
            m_CommandList = m_Context.GetNvrhiDevice()->createCommandList();

        m_CommandList->open();
        m_CompositePending = false;
        EnsureTargets();
        EnsureSwapchainFramebuffer();
        return true;
    }

    void VulkanRenderer::EndFrame()
    {
        if (!m_CommandList)
            return;

        if (m_CompositePending && m_CompositeToSwapchain)
            Composite();
        m_CompositePending = false;

        m_CommandList->close();
        m_Context.PreparePresent();

        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
        device->executeCommandList(m_CommandList, nvrhi::CommandQueue::Graphics);

        if (m_Data)
        {
            const uint32_t slot = m_Data->FrameQueryIndex;
            device->setEventQuery(m_Data->FrameQueries[slot], nvrhi::CommandQueue::Graphics);
            m_Data->FrameQueryPending[slot] = true;
            m_Data->FrameQueryIndex = (slot + 1) % VulkanRenderer::Data::FramesInFlight;
        }

        m_Context.EndFrame();
        m_Context.GetNvrhiDevice()->runGarbageCollection();

        if (m_Context.IsSwapchainOutOfDate())
        {
            m_Context.ClearSwapchainOutOfDate();
            m_Context.RecreateSwapchain(m_DisplayWidth, m_DisplayHeight);
            m_SwapchainFramebuffer = nullptr;
            if (m_Data)
                m_Data->SwapchainFramebuffers.clear();
        }
    }

    void VulkanRenderer::WaitIdle()
    {
        m_Context.WaitIdle();
    }

    void VulkanRenderer::OnWindowResize(uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
            return;

        m_DisplayWidth = width;
        m_DisplayHeight = height;

        if (m_Data)
            m_Data->SwapchainFramebuffers.clear();
        m_SwapchainFramebuffer = nullptr;

        if (!m_Context.IsHeadless())
            m_Context.RecreateSwapchain(width, height);

        SetViewportSize(width, height);
    }

    void VulkanRenderer::SetViewportSize(uint32_t width, uint32_t height)
    {
        const uint32_t clampedWidth = std::clamp(width, 1u, 8192u);
        const uint32_t clampedHeight = std::clamp(height, 1u, 8192u);

        if (m_Data && m_Data->TargetsCreated && clampedWidth == m_ViewportWidth && clampedHeight == m_ViewportHeight)
            return;

        m_ViewportWidth = clampedWidth;
        m_ViewportHeight = clampedHeight;

        if (m_Data)
        {
            m_Data->ViewportWidth = clampedWidth;
            m_Data->ViewportHeight = clampedHeight;
            m_Data->TargetsCreated = false;
        }
    }

    void VulkanRenderer::EnsureTargets()
    {
        if (!m_Data)
            return;

        if (!m_Data->TargetsCreated)
            CreateTargets();
    }

    void VulkanRenderer::DestroyTargets()
    {
        if (!m_Data)
            return;

        m_Data->FrameBindingSet = nullptr;
        m_Data->PrepassBindingSet = nullptr;
        m_Data->SSAOBindingSet = nullptr;
        m_Data->TonemapBindingSet = nullptr;
        m_Data->CompositeBindingSet = nullptr;

        for (uint32_t i = 0; i < BloomMipCount; ++i)
        {
            m_Data->BloomDownBindingSets[i] = nullptr;
            m_Data->BloomUpBindingSets[i] = nullptr;
            m_Data->BloomFramebuffers[i] = nullptr;
            m_Data->BloomMips[i] = nullptr;
        }

        for (auto& framebuffer : m_Data->ShadowFramebuffers)
            framebuffer = nullptr;

        m_Data->SceneFramebuffer = nullptr;
        m_Data->PrepassFramebuffer = nullptr;
        m_Data->SSAOFramebuffer = nullptr;
        m_Data->SSAOBlurFramebuffer = nullptr;
        m_Data->TonemapFramebuffer = nullptr;

        m_Data->SceneColor = nullptr;
        m_Data->SceneDepth = nullptr;
        m_Data->ViewNormals = nullptr;
        m_Data->SSAORaw = nullptr;
        m_Data->SSAOBlurred = nullptr;
        m_Data->ShadowMaps = nullptr;
        m_Data->Ldr = nullptr;
    }

    void VulkanRenderer::CreateTargets()
    {
        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
        EnsureConstantBuffers();
        DestroyTargets();

        const uint32_t width = m_ViewportWidth;
        const uint32_t height = m_ViewportHeight;

        m_Data->SceneColor = CreateTexture2D(device, width, height, nvrhi::Format::RGBA16_FLOAT, "SceneColorHDR");
        // Depth targets start in a depth layout: a colour attachment layout on a depth
        // image is invalid and drivers reject or corrupt the transition.
        m_Data->SceneDepth = CreateDepthTexture(width, height, "SceneDepth");
        m_Data->ViewNormals = CreateTexture2D(device, width, height, nvrhi::Format::RGBA16_FLOAT, "ViewNormals");
        m_Data->SSAORaw = CreateTexture2D(device, std::max(width / 2, 1u), std::max(height / 2, 1u),
            nvrhi::Format::R8_UNORM, "SSAO");
        m_Data->SSAOBlurred = CreateTexture2D(device, std::max(width / 2, 1u), std::max(height / 2, 1u),
            nvrhi::Format::R8_UNORM, "SSAOBlurred");
        m_Data->Ldr = CreateTexture2D(device, width, height, nvrhi::Format::RGBA8_UNORM, "SceneLDR");

        nvrhi::TextureDesc shadowDesc;
        shadowDesc.width = ShadowMapResolution;
        shadowDesc.height = ShadowMapResolution;
        shadowDesc.dimension = nvrhi::TextureDimension::Texture2DArray;
        shadowDesc.arraySize = ShadowCascadeCount;
        shadowDesc.format = nvrhi::Format::D32;
        shadowDesc.isRenderTarget = true;
        shadowDesc.isShaderResource = true;
        shadowDesc.initialState = nvrhi::ResourceStates::DepthWrite;
        shadowDesc.keepInitialState = true;
        shadowDesc.debugName = "ShadowCascades";
        m_Data->ShadowMaps = device->createTexture(shadowDesc);

        uint32_t bloomWidth = std::max(width / 2, 1u);
        uint32_t bloomHeight = std::max(height / 2, 1u);
        for (uint32_t i = 0; i < BloomMipCount; ++i)
        {
            m_Data->BloomMips[i] = CreateTexture2D(device, bloomWidth, bloomHeight, nvrhi::Format::RGBA16_FLOAT,
                "BloomMip");
            bloomWidth = std::max(bloomWidth / 2, 1u);
            bloomHeight = std::max(bloomHeight / 2, 1u);
        }

        m_Data->SceneFramebuffer = device->createFramebuffer(nvrhi::FramebufferDesc()
                .addColorAttachment(m_Data->SceneColor)
                .setDepthAttachment(m_Data->SceneDepth));
        m_Data->PrepassFramebuffer = device->createFramebuffer(nvrhi::FramebufferDesc()
                .addColorAttachment(m_Data->ViewNormals)
                .setDepthAttachment(m_Data->SceneDepth));
        m_Data->SSAOFramebuffer = device->createFramebuffer(
            nvrhi::FramebufferDesc().addColorAttachment(m_Data->SSAORaw));
        m_Data->SSAOBlurFramebuffer = device->createFramebuffer(
            nvrhi::FramebufferDesc().addColorAttachment(m_Data->SSAOBlurred));
        m_Data->TonemapFramebuffer = device->createFramebuffer(
            nvrhi::FramebufferDesc().addColorAttachment(m_Data->Ldr));

        for (uint32_t i = 0; i < BloomMipCount; ++i)
        {
            m_Data->BloomFramebuffers[i] = device->createFramebuffer(
                nvrhi::FramebufferDesc().addColorAttachment(m_Data->BloomMips[i]));
        }

        for (uint32_t cascade = 0; cascade < ShadowCascadeCount; ++cascade)
        {
            m_Data->ShadowFramebuffers[cascade] = device->createFramebuffer(nvrhi::FramebufferDesc()
                    .setDepthAttachment(m_Data->ShadowMaps, nvrhi::TextureSubresourceSet(0, 1, cascade, 1)));
        }

        RebuildFrameBindingSet();

        nvrhi::BindingSetDesc prepassSetDesc;
        prepassSetDesc.bindings = {
            nvrhi::BindingSetItem::ConstantBuffer(0, m_Data->PrepassConstantBuffer),
        };
        m_Data->PrepassBindingSet = device->createBindingSet(prepassSetDesc, m_Data->PrepassLayout);

        nvrhi::BindingSetDesc ssaoSetDesc;
        ssaoSetDesc.bindings = {
            nvrhi::BindingSetItem::ConstantBuffer(0, m_Data->SSAOConstantBuffer),
            nvrhi::BindingSetItem::Texture_SRV(1, m_Data->SceneDepth),
            nvrhi::BindingSetItem::Texture_SRV(2, m_Data->ViewNormals),
            nvrhi::BindingSetItem::Sampler(3, m_Data->ClampSampler),
        };
        m_Data->SSAOBindingSet = device->createBindingSet(ssaoSetDesc, m_Data->SSAOLayout);

        for (uint32_t i = 0; i < BloomMipCount; ++i)
        {
            nvrhi::ITexture* downSource = i == 0 ? m_Data->SceneColor.Get() : m_Data->BloomMips[i - 1].Get();
            nvrhi::BindingSetDesc downDesc;
            downDesc.bindings = {
                nvrhi::BindingSetItem::Texture_SRV(0, downSource),
                nvrhi::BindingSetItem::Sampler(1, m_Data->ClampSampler),
            };
            m_Data->BloomDownBindingSets[i] = device->createBindingSet(downDesc, m_Data->PostTextureLayout);

            nvrhi::ITexture* upSource =
                i + 1 < BloomMipCount ? m_Data->BloomMips[i + 1].Get() : m_Data->BloomMips[i].Get();
            nvrhi::BindingSetDesc upDesc;
            upDesc.bindings = {
                nvrhi::BindingSetItem::Texture_SRV(0, upSource),
                nvrhi::BindingSetItem::Sampler(1, m_Data->ClampSampler),
            };
            m_Data->BloomUpBindingSets[i] = device->createBindingSet(upDesc, m_Data->PostTextureLayout);
        }

        nvrhi::BindingSetDesc tonemapDesc;
        tonemapDesc.bindings = {
            nvrhi::BindingSetItem::Texture_SRV(0, m_Data->SceneColor),
            nvrhi::BindingSetItem::Texture_SRV(1, m_Data->BloomMips[0]),
            nvrhi::BindingSetItem::Sampler(2, m_Data->ClampSampler),
        };
        m_Data->TonemapBindingSet = device->createBindingSet(tonemapDesc, m_Data->TonemapLayout);

        nvrhi::BindingSetDesc compositeDesc;
        compositeDesc.bindings = {
            nvrhi::BindingSetItem::Texture_SRV(0, m_Data->Ldr),
            nvrhi::BindingSetItem::Sampler(1, m_Data->ClampSampler),
        };
        m_Data->CompositeBindingSet = device->createBindingSet(compositeDesc, m_Data->PostTextureLayout);

        m_Data->TargetsCreated = true;
    }

    void VulkanRenderer::RebuildFrameBindingSet()
    {
        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();

        nvrhi::BindingSetDesc frameSetDesc;
        frameSetDesc.bindings = {
            nvrhi::BindingSetItem::ConstantBuffer(0, m_Data->FrameConstantBuffer),
            nvrhi::BindingSetItem::Texture_SRV(1, m_Data->ShadowMaps),
            nvrhi::BindingSetItem::Texture_SRV(2, m_Data->SSAOBlurred),
            nvrhi::BindingSetItem::Sampler(3, m_Data->ClampSampler),
        };
        m_Data->FrameBindingSet = device->createBindingSet(frameSetDesc, m_Data->FrameLayout);
    }

    void VulkanRenderer::CreateSamplers()
    {
        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();

        nvrhi::SamplerDesc clampDesc;
        clampDesc.setAllFilters(true);
        clampDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        clampDesc.setMaxAnisotropy(8.0f);
        m_Data->ClampSampler = device->createSampler(clampDesc);

        nvrhi::SamplerDesc repeatDesc;
        repeatDesc.setAllFilters(true);
        repeatDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        repeatDesc.setMaxAnisotropy(8.0f);
        m_Data->RepeatSampler = device->createSampler(repeatDesc);
    }

    void VulkanRenderer::CreateBindingLayouts()
    {
        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();

        // GLSL declares bindings explicitly, so disable NVRHI's HLSL style
        // register-space offsets (samplers at 128, constant buffers at 256, ...).
        const nvrhi::VulkanBindingOffsets directOffsets =
            nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0)
                .setConstantBufferOffset(0).setUnorderedAccessViewOffset(0);

        nvrhi::BindingLayoutDesc frameLayoutDesc;
        frameLayoutDesc.visibility = nvrhi::ShaderType::All;
        frameLayoutDesc.setBindingOffsets(directOffsets);
        frameLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
        frameLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
        frameLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
        frameLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(3));
        frameLayoutDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(ObjectConstants)));
        m_Data->FrameLayout = device->createBindingLayout(frameLayoutDesc);

        nvrhi::BindingLayoutDesc iblLayoutDesc;
        iblLayoutDesc.visibility = nvrhi::ShaderType::All;
        iblLayoutDesc.setBindingOffsets(directOffsets);
        for (uint32_t slot = 0; slot < 4; ++slot)
            iblLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(slot));
        iblLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(4));
        m_Data->IBLLayout = device->createBindingLayout(iblLayoutDesc);

        nvrhi::BindingLayoutDesc materialLayoutDesc;
        materialLayoutDesc.visibility = nvrhi::ShaderType::All;
        materialLayoutDesc.setBindingOffsets(directOffsets);
        materialLayoutDesc.addItem(nvrhi::BindingLayoutItem::ConstantBuffer(0));
        for (uint32_t slot = 1; slot < 6; ++slot)
            materialLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(slot));
        materialLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(6));
        m_Data->MaterialLayout = device->createBindingLayout(materialLayoutDesc);

        nvrhi::BindingLayoutDesc prepassLayoutDesc;
        prepassLayoutDesc.visibility = nvrhi::ShaderType::All;
        prepassLayoutDesc.setBindingOffsets(directOffsets);
        prepassLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
        prepassLayoutDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(ObjectConstants)));
        m_Data->PrepassLayout = device->createBindingLayout(prepassLayoutDesc);

        nvrhi::BindingLayoutDesc ssaoLayoutDesc;
        ssaoLayoutDesc.visibility = nvrhi::ShaderType::All;
        ssaoLayoutDesc.setBindingOffsets(directOffsets);
        ssaoLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
        ssaoLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
        ssaoLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
        ssaoLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(3));
        m_Data->SSAOLayout = device->createBindingLayout(ssaoLayoutDesc);

        nvrhi::BindingLayoutDesc postTextureLayoutDesc;
        postTextureLayoutDesc.visibility = nvrhi::ShaderType::All;
        postTextureLayoutDesc.setBindingOffsets(directOffsets);
        postTextureLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
        postTextureLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));
        postTextureLayoutDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PostConstants)));
        m_Data->PostTextureLayout = device->createBindingLayout(postTextureLayoutDesc);

        nvrhi::BindingLayoutDesc tonemapLayoutDesc;
        tonemapLayoutDesc.visibility = nvrhi::ShaderType::All;
        tonemapLayoutDesc.setBindingOffsets(directOffsets);
        tonemapLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
        tonemapLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
        tonemapLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(2));
        tonemapLayoutDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PostConstants)));
        m_Data->TonemapLayout = device->createBindingLayout(tonemapLayoutDesc);

        nvrhi::BindingLayoutDesc shadowLayoutDesc;
        shadowLayoutDesc.visibility = nvrhi::ShaderType::All;
        shadowLayoutDesc.setBindingOffsets(directOffsets);
        shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(ShadowConstants)));
        m_Data->ShadowLayout = device->createBindingLayout(shadowLayoutDesc);
    }

    void VulkanRenderer::CreateDefaultTextures()
    {
        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();

        nvrhi::CommandListHandle uploads = device->createCommandList();
        uploads->open();

        auto createSolid = [&](const uint8_t rgba[4], const char* name)
        {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.isShaderResource = true;
            desc.mipLevels = 1;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = name;

            nvrhi::TextureHandle texture = device->createTexture(desc);
            if (texture)
                uploads->writeTexture(texture, 0, 0, rgba, 4);
            return texture;
        };

        const uint8_t white[4] = {255, 255, 255, 255};
        const uint8_t flatNormal[4] = {128, 128, 255, 255};
        const uint8_t black[4] = {0, 0, 0, 255};

        m_Data->WhiteTexture = createSolid(white, "White1x1");
        m_Data->FlatNormalTexture = createSolid(flatNormal, "FlatNormal1x1");
        m_Data->BlackTexture = createSolid(black, "Black1x1");

        uploads->close();
        device->executeCommandList(uploads);
        device->waitForIdle();
    }

    void VulkanRenderer::CreatePipelines()
    {
        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
        ShaderLibrary& shaders = *m_Data->Shaders;

        const nvrhi::VertexAttributeDesc positionAttribute =
            nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(
                offsetof(Vertex, Position)).setElementStride(sizeof(Vertex));
        const nvrhi::VertexAttributeDesc normalAttribute =
            nvrhi::VertexAttributeDesc().setName("NORMAL").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(
                offsetof(Vertex, Normal)).setElementStride(sizeof(Vertex));
        const nvrhi::VertexAttributeDesc texCoordAttribute =
            nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(
                offsetof(Vertex, TexCoord)).setElementStride(sizeof(Vertex));
        const nvrhi::VertexAttributeDesc tangentAttribute =
            nvrhi::VertexAttributeDesc().setName("TANGENT").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(
                offsetof(Vertex, Tangent)).setElementStride(sizeof(Vertex));

        // Each pipeline declares only the attributes its vertex shader reads: an unused
        // attribute is a validation warning and an attribute fetch the GPU never needs.
        const nvrhi::VertexAttributeDesc geometryAttributes[] = {
            positionAttribute, normalAttribute, texCoordAttribute, tangentAttribute};
        const nvrhi::VertexAttributeDesc shadowAttributes[] = {positionAttribute};
        const nvrhi::VertexAttributeDesc prepassAttributes[] = {positionAttribute, normalAttribute};
        m_Data->GeometryInputLayout = device->createInputLayout(geometryAttributes, 4);
        m_Data->ShadowInputLayout = device->createInputLayout(shadowAttributes, 1);
        m_Data->PrepassInputLayout = device->createInputLayout(prepassAttributes, 2);

        auto createGeometryPipeline = [&](bool transparent)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = shaders.Get("PBR", nvrhi::ShaderType::Vertex);
            desc.PS = shaders.Get("PBR", nvrhi::ShaderType::Pixel);
            desc.inputLayout = m_Data->GeometryInputLayout;
            desc.bindingLayouts = {m_Data->FrameLayout, m_Data->IBLLayout, m_Data->MaterialLayout};
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Back;
            desc.renderState.rasterState.frontCounterClockwise = true;
            desc.renderState.depthStencilState.depthTestEnable = true;
            desc.renderState.depthStencilState.depthWriteEnable = false;
            desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::LessOrEqual;

            if (transparent)
            {
                nvrhi::BlendState::RenderTarget& target = desc.renderState.blendState.targets[0];
                target.blendEnable = true;
                target.srcBlend = nvrhi::BlendFactor::SrcAlpha;
                target.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
                target.srcBlendAlpha = nvrhi::BlendFactor::One;
                target.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
            }

            return device->createGraphicsPipeline(desc,
                MakeFramebufferInfo({nvrhi::Format::RGBA16_FLOAT}, nvrhi::Format::D32S8));
        };

        m_Data->PBRPipeline = createGeometryPipeline(false);
        m_Data->PBRTransparentPipeline = createGeometryPipeline(true);

        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = shaders.Get("Shadow", nvrhi::ShaderType::Vertex);
            desc.inputLayout = m_Data->ShadowInputLayout;
            desc.bindingLayouts = {m_Data->ShadowLayout};
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Back;
            desc.renderState.rasterState.frontCounterClockwise = true;
            desc.renderState.rasterState.depthBias = 200;
            desc.renderState.rasterState.slopeScaledDepthBias = 1.5f;
            desc.renderState.depthStencilState.depthTestEnable = true;
            desc.renderState.depthStencilState.depthWriteEnable = true;
            desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Less;
            m_Data->ShadowPipeline = device->createGraphicsPipeline(desc,
                MakeFramebufferInfo({}, nvrhi::Format::D32));
        }

        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = shaders.Get("Prepass", nvrhi::ShaderType::Vertex);
            desc.PS = shaders.Get("Prepass", nvrhi::ShaderType::Pixel);
            desc.inputLayout = m_Data->PrepassInputLayout;
            desc.bindingLayouts = {m_Data->PrepassLayout};
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Back;
            desc.renderState.rasterState.frontCounterClockwise = true;
            desc.renderState.depthStencilState.depthTestEnable = true;
            desc.renderState.depthStencilState.depthWriteEnable = true;
            desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Less;
            m_Data->PrepassPipeline = device->createGraphicsPipeline(desc,
                MakeFramebufferInfo({nvrhi::Format::RGBA16_FLOAT}, nvrhi::Format::D32S8));
        }

        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = shaders.Get("Fullscreen", nvrhi::ShaderType::Vertex);
            desc.PS = shaders.Get("Skybox", nvrhi::ShaderType::Pixel);
            desc.bindingLayouts = {m_Data->FrameLayout, m_Data->IBLLayout};
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
            desc.renderState.depthStencilState.depthTestEnable = true;
            desc.renderState.depthStencilState.depthWriteEnable = false;
            desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::LessOrEqual;
            m_Data->SkyPipeline = device->createGraphicsPipeline(desc,
                MakeFramebufferInfo({nvrhi::Format::RGBA16_FLOAT}, nvrhi::Format::D32S8));
        }

        auto createFullscreenPipeline = [&](const char* fragmentShader, nvrhi::IBindingLayout* layout,
            nvrhi::Format format, bool blend)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = shaders.Get("Fullscreen", nvrhi::ShaderType::Vertex);
            desc.PS = shaders.Get(fragmentShader, nvrhi::ShaderType::Pixel);
            desc.bindingLayouts = {layout};
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
            desc.renderState.depthStencilState.depthTestEnable = false;
            desc.renderState.depthStencilState.depthWriteEnable = false;

            if (blend)
            {
                nvrhi::BlendState::RenderTarget& target = desc.renderState.blendState.targets[0];
                target.blendEnable = true;
                target.srcBlend = nvrhi::BlendFactor::One;
                target.destBlend = nvrhi::BlendFactor::One;
            }

            return device->createGraphicsPipeline(desc, MakeFramebufferInfo({format}, nvrhi::Format::UNKNOWN));
        };

        m_Data->SSAOPipeline = createFullscreenPipeline("SSAO", m_Data->SSAOLayout, nvrhi::Format::R8_UNORM, false);
        m_Data->SSAOBlurPipeline = createFullscreenPipeline("SSAOBlur", m_Data->PostTextureLayout,
            nvrhi::Format::R8_UNORM, false);
        m_Data->BloomDownPipeline = createFullscreenPipeline("BloomDownsample", m_Data->PostTextureLayout,
            nvrhi::Format::RGBA16_FLOAT, false);
        m_Data->BloomUpPipeline = createFullscreenPipeline("BloomUpsample", m_Data->PostTextureLayout,
            nvrhi::Format::RGBA16_FLOAT, true);
        m_Data->TonemapPipeline = createFullscreenPipeline("Tonemap", m_Data->TonemapLayout,
            nvrhi::Format::RGBA8_UNORM, false);

        const std::pair<const char*, nvrhi::IGraphicsPipeline*> pipelines[] = {
            {"PBR", m_Data->PBRPipeline}, {"PBRTransparent", m_Data->PBRTransparentPipeline},
            {"Shadow", m_Data->ShadowPipeline}, {"Prepass", m_Data->PrepassPipeline},
            {"Skybox", m_Data->SkyPipeline}, {"SSAO", m_Data->SSAOPipeline},
            {"SSAOBlur", m_Data->SSAOBlurPipeline}, {"BloomDown", m_Data->BloomDownPipeline},
            {"BloomUp", m_Data->BloomUpPipeline}, {"Tonemap", m_Data->TonemapPipeline},
        };
        for (const auto& [name, pipeline] : pipelines)
        {
            if (!pipeline)
                VELA_CORE_ERROR("Failed to create the '%s' pipeline", name);
        }
        if (!m_Data->GeometryInputLayout || !m_Data->ShadowInputLayout || !m_Data->PrepassInputLayout)
            VELA_CORE_ERROR("Failed to create a vertex input layout");
    }

    void VulkanRenderer::EnsureConstantBuffers()
    {
        if (m_Data->FrameConstantBuffer)
            return;

        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();

        auto createVolatile = [&](size_t size, const char* name)
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = size;
            desc.isConstantBuffer = true;
            desc.isVolatile = true;
            desc.maxVersions = 16;
            desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
            desc.keepInitialState = true;
            desc.debugName = name;
            return device->createBuffer(desc);
        };

        for (nvrhi::EventQueryHandle& query : m_Data->FrameQueries)
            query = device->createEventQuery();

        m_Data->FrameConstantBuffer = createVolatile(sizeof(FrameConstants), "FrameConstants");
        m_Data->PrepassConstantBuffer = createVolatile(sizeof(PrepassConstants), "PrepassConstants");
        m_Data->SSAOConstantBuffer = createVolatile(sizeof(SSAOConstants), "SSAOConstants");
    }

    void VulkanRenderer::UpdateFrameConstants(Scene& scene, const RenderView& view)
    {
        FrameConstants& frame = m_Data->Frame;
        frame.View = view.View;
        frame.Projection = view.Projection;
        frame.ViewProjection = view.GetViewProjection();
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

        m_Data->LightDirection = lightDirection;
        frame.DirectionalDirection = Vector4(lightDirection, 0.0f);
        frame.DirectionalColor = Vector4(lightColor * lightIntensity,
            (lightCastsShadows && environment.EnableShadows) ? 1.0f : 0.0f);

        const uint32_t cascadeCount = std::clamp(environment.ShadowCascades, 1u, ShadowCascadeCount);
        if (environment.EnableShadows && lightCastsShadows)
        {
            m_Data->Cascades = ComputeCascades(view, lightDirection, environment.ShadowResolution,
                environment.ShadowDistance);
            for (uint32_t i = 0; i < ShadowCascadeCount; ++i)
                frame.ShadowMatrices[i] = m_Data->Cascades.Matrices[i];

            frame.CascadeSplits = m_Data->Cascades.Splits;
            frame.CascadeSplits.w = static_cast<float>(cascadeCount);
            frame.ShadowParams = Vector4(1.0f / static_cast<float>(environment.ShadowResolution),
                std::max(shadowBias, 0.0002f), environment.ShadowDistance, 0.015f);
        }
        else
        {
            frame.CascadeSplits = Vector4(0.0f);
            frame.ShadowParams = Vector4(0.0f);
        }

        frame.SSAOParams = Vector4(environment.SSAORadius, environment.SSAOBias, environment.SSAOIntensity,
            environment.EnableSSAO ? 1.0f : 0.0f);
        frame.FogParams = environment.EnableFog ? Vector4(environment.FogColor, environment.FogDensity) : Vector4(0.0f);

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
        frame.SkyParams = Vector4(environment.SkyIntensity, 0.0f, static_cast<float>(pointLightCount), m_ElapsedSeconds);
    }

    void VulkanRenderer::CollectDrawItems(Scene& scene, const RenderView& view)
    {
        m_Data->OpaqueItems.clear();
        m_Data->TransparentItems.clear();
        m_Data->ShadowItems.clear();

        const Frustum frustum = Frustum::FromViewProjection(view.GetViewProjection());

        auto getMeshResources = [&](const Ref<Mesh>& mesh) -> MeshResources*
        {
            const auto it = m_Data->Meshes.find(mesh.get());
            if (it != m_Data->Meshes.end())
                return it->second.get();

            nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
            Scope<MeshResources> resources = CreateScope<MeshResources>();

            nvrhi::BufferDesc vertexDesc;
            vertexDesc.byteSize = mesh->Vertices.size() * sizeof(Vertex);
            vertexDesc.isVertexBuffer = true;
            vertexDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
            vertexDesc.keepInitialState = true;
            vertexDesc.debugName = "MeshVertices";
            resources->VertexBuffer = device->createBuffer(vertexDesc);

            nvrhi::BufferDesc indexDesc;
            indexDesc.byteSize = mesh->Indices.size() * sizeof(uint32_t);
            indexDesc.isIndexBuffer = true;
            indexDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
            indexDesc.keepInitialState = true;
            indexDesc.debugName = "MeshIndices";
            resources->IndexBuffer = device->createBuffer(indexDesc);

            if (m_CommandList && resources->VertexBuffer && resources->IndexBuffer)
            {
                m_CommandList->writeBuffer(resources->VertexBuffer, mesh->Vertices.data(), vertexDesc.byteSize);
                m_CommandList->writeBuffer(resources->IndexBuffer, mesh->Indices.data(), indexDesc.byteSize);
            }

            MeshResources* result = resources.get();
            m_Data->Meshes.emplace(mesh.get(), std::move(resources));
            return result;
        };

        auto getTexture = [&](const Ref<Texture2D>& texture, nvrhi::ITexture* fallback) -> nvrhi::ITexture*
        {
            if (!texture || texture->IsHDR || texture->Pixels8.empty())
                return fallback;

            const auto it = m_Data->Textures.find(texture.get());
            if (it != m_Data->Textures.end())
                return it->second.Get();

            nvrhi::TextureDesc desc;
            desc.width = texture->Width;
            desc.height = texture->Height;
            desc.format = texture->IsSRGB ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
            desc.isShaderResource = true;
            desc.mipLevels = 1;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "MaterialTexture";

            nvrhi::TextureHandle handle = m_Context.GetNvrhiDevice()->createTexture(desc);
            if (handle && m_CommandList)
                m_CommandList->writeTexture(handle, 0, 0, texture->Pixels8.data(),
                    static_cast<size_t>(texture->Width) * 4);

            m_Data->Textures[texture.get()] = handle;
            return handle.Get();
        };

        auto getMaterialResources = [&](const Ref<Material>& material) -> MaterialResources*
        {
            const auto it = m_Data->Materials.find(material.get());
            if (it != m_Data->Materials.end())
                return it->second.get();

            nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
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

            nvrhi::BufferDesc bufferDesc;
            bufferDesc.byteSize = sizeof(MaterialConstants);
            bufferDesc.isConstantBuffer = true;
            bufferDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
            bufferDesc.keepInitialState = true;
            bufferDesc.debugName = "MaterialConstants";
            resources->ConstantBuffer = device->createBuffer(bufferDesc);

            if (m_CommandList && resources->ConstantBuffer)
                m_CommandList->writeBuffer(resources->ConstantBuffer, &constants, sizeof(constants));

            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, resources->ConstantBuffer),
                nvrhi::BindingSetItem::Texture_SRV(1, getTexture(material->AlbedoMap, m_Data->WhiteTexture)),
                nvrhi::BindingSetItem::Texture_SRV(2, getTexture(material->NormalMap, m_Data->FlatNormalTexture)),
                nvrhi::BindingSetItem::Texture_SRV(3,
                    getTexture(material->MetallicRoughnessMap, m_Data->WhiteTexture)),
                nvrhi::BindingSetItem::Texture_SRV(4, getTexture(material->OcclusionMap, m_Data->WhiteTexture)),
                nvrhi::BindingSetItem::Texture_SRV(5, getTexture(material->EmissiveMap, m_Data->BlackTexture)),
                nvrhi::BindingSetItem::Sampler(6, m_Data->RepeatSampler),
            };
            resources->BindingSet = device->createBindingSet(setDesc, m_Data->MaterialLayout);

            MaterialResources* result = resources.get();
            m_Data->Materials.emplace(material.get(), std::move(resources));
            return result;
        };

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

            const Vector3 worldCenter = worldBounds.Center();
            const float distance = glm::length(worldCenter - view.Position);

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
                        const uint32_t materialIndex =
                            std::min(primitive.MaterialIndex, static_cast<uint32_t>(meshMaterials.size() - 1));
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

                getMeshResources(mesh);
                getMaterialResources(material);

                m_Stats.VisibleObjects++;
                if (item.CastShadows)
                    m_Data->ShadowItems.push_back(item);

                if (item.Transparent)
                    m_Data->TransparentItems.push_back(item);
                else
                    m_Data->OpaqueItems.push_back(item);
            }
        });

        std::sort(m_Data->TransparentItems.begin(), m_Data->TransparentItems.end(),
            [](const DrawItem& left, const DrawItem& right) { return left.Distance > right.Distance; });
    }

    void VulkanRenderer::EnsureEnvironment(Scene& scene)
    {
        const std::string& path = scene.GetEnvironment().HDRIPath;
        if (!path.empty() && m_Data->ActiveIBL && m_Data->ActiveIBLPath == path)
            return;

        auto createFallback = [&]()
        {
            nvrhi::IDevice* device = m_Context.GetNvrhiDevice();

            auto createCube = [&](const char* name)
            {
                nvrhi::TextureDesc desc;
                desc.width = 1;
                desc.height = 1;
                desc.dimension = nvrhi::TextureDimension::TextureCube;
                desc.arraySize = 6;
                desc.format = nvrhi::Format::RGBA16_FLOAT;
                desc.isRenderTarget = true;
                desc.isShaderResource = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = name;
                return device->createTexture(desc);
            };

            IBLTextures textures;
            textures.Environment = createCube("FallbackEnvironment");
            textures.Irradiance = createCube("FallbackIrradiance");
            textures.Prefiltered = createCube("FallbackPrefiltered");

            nvrhi::TextureDesc lutDesc;
            lutDesc.width = 1;
            lutDesc.height = 1;
            lutDesc.format = nvrhi::Format::RGBA16_FLOAT;
            lutDesc.isShaderResource = true;
            lutDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            lutDesc.keepInitialState = true;
            lutDesc.debugName = "FallbackBRDFLut";
            textures.BRDFLut = device->createTexture(lutDesc);

            if (m_CommandList)
            {
                const nvrhi::Color sky(0.05f, 0.06f, 0.08f, 1.0f);
                m_CommandList->clearTextureFloat(textures.Environment, nvrhi::AllSubresources, sky);
                m_CommandList->clearTextureFloat(textures.Irradiance, nvrhi::AllSubresources, sky);
                m_CommandList->clearTextureFloat(textures.Prefiltered, nvrhi::AllSubresources, sky);
                m_CommandList->clearTextureFloat(textures.BRDFLut, nvrhi::AllSubresources,
                    nvrhi::Color(1.0f, 0.0f, 0.0f, 1.0f));
            }
            return textures;
        };

        const auto cached = m_Data->IBLBundles.find(path);
        if (cached != m_Data->IBLBundles.end())
        {
            m_Data->ActiveIBL = cached->second.get();
            m_Data->ActiveIBLPath = path;
            return;
        }

        IBLTextures textures;
        if (!path.empty())
        {
            const Ref<Texture2D> hdr = AssetManager::LoadTexture(path, false);
            if (hdr && hdr->IsHDR)
                textures = m_Data->IBL->Build(m_CommandList, hdr);
        }

        if (!textures.Environment || !textures.Irradiance || !textures.Prefiltered || !textures.BRDFLut)
        {
            VELA_CORE_WARN("Falling back to a neutral environment (HDR path '%s')", path.c_str());
            textures = createFallback();
        }

        Scope<IBLBundle> bundle = CreateScope<IBLBundle>();
        bundle->Textures = textures;

        nvrhi::BindingSetDesc setDesc;
        setDesc.bindings = {
            nvrhi::BindingSetItem::Texture_SRV(0, textures.Irradiance).setDimension(
                nvrhi::TextureDimension::TextureCube),
            nvrhi::BindingSetItem::Texture_SRV(1, textures.Prefiltered).setDimension(
                nvrhi::TextureDimension::TextureCube),
            nvrhi::BindingSetItem::Texture_SRV(2, textures.BRDFLut),
            nvrhi::BindingSetItem::Texture_SRV(3, textures.Environment).setDimension(
                nvrhi::TextureDimension::TextureCube),
            nvrhi::BindingSetItem::Sampler(4, m_Data->ClampSampler),
        };
        bundle->BindingSet = m_Context.GetNvrhiDevice()->createBindingSet(setDesc, m_Data->IBLLayout);

        IBLBundle* raw = bundle.get();
        m_Data->IBLBundles.emplace(path, std::move(bundle));
        m_Data->ActiveIBL = raw;
        m_Data->ActiveIBLPath = path;
    }

    void VulkanRenderer::PrepareSceneResources(Scene& scene)
    {
        EnsureConstantBuffers();
        EnsureEnvironment(scene);

        if (!m_Data->FrameBindingSet)
            RebuildFrameBindingSet();

        m_CommandList->writeBuffer(m_Data->FrameConstantBuffer, &m_Data->Frame, sizeof(FrameConstants));

        PrepassConstants prepass;
        prepass.View = m_Data->Frame.View;
        prepass.ViewProjection = m_Data->Frame.ViewProjection;
        m_CommandList->writeBuffer(m_Data->PrepassConstantBuffer, &prepass, sizeof(prepass));

        SSAOConstants ssao;
        ssao.Projection = m_Data->Frame.Projection;
        ssao.InverseProjection = glm::inverse(m_Data->Frame.Projection);
        ssao.View = m_Data->Frame.View;
        ssao.Params = m_Data->Frame.SSAOParams;
        ssao.ScreenSize = Vector4(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight),
            1.0f / static_cast<float>(m_ViewportWidth), 1.0f / static_cast<float>(m_ViewportHeight));
        m_CommandList->writeBuffer(m_Data->SSAOConstantBuffer, &ssao, sizeof(ssao));
    }

    void VulkanRenderer::RenderScene(Scene& scene, const RenderView& view)
    {
        if (!m_Data || !m_CommandList)
            return;

        m_ElapsedSeconds = m_Data->Timer.GetTotalSeconds();
        SetViewportSize(view.Width, view.Height);
        EnsureTargets();

        m_Data->Environment = scene.GetEnvironment();
        UpdateFrameConstants(scene, view);
        CollectDrawItems(scene, view);
        PrepareSceneResources(scene);

        m_CommandList->clearTextureFloat(m_Data->SceneColor, nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
        m_CommandList->beginMarker("Scene");
        RenderShadowMaps(scene);
        RenderPrepass(scene);
        RenderAmbientOcclusion();
        RenderSky();
        RenderOpaque(scene);
        RenderTransparent(scene);
        RenderBloom();
        RenderTonemap();
        m_CommandList->endMarker();

        m_CommandList->setTextureState(m_Data->Ldr, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        m_CompositePending = true;
    }

    void VulkanRenderer::RenderScene(Scene& scene)
    {
        const Entity cameraEntity = scene.GetPrimaryCamera();
        Camera camera;
        if (cameraEntity)
            camera = Camera::FromEntity(scene, cameraEntity);

        camera.SetViewportSize(m_ViewportWidth, m_ViewportHeight);
        RenderScene(scene, RenderView::FromCamera(camera));
    }

    void VulkanRenderer::RenderShadowMaps(Scene& scene)
    {
        (void)scene;

        if (m_Data->Frame.CascadeSplits.w < 0.5f || m_Data->Frame.DirectionalColor.w < 0.5f)
            return;

        m_CommandList->beginMarker("ShadowMaps");

        nvrhi::GraphicsState state;
        state.pipeline = m_Data->ShadowPipeline;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(ShadowMapResolution), static_cast<float>(ShadowMapResolution)));

        for (uint32_t cascade = 0; cascade < ShadowCascadeCount; ++cascade)
        {
            if (static_cast<float>(cascade) >= m_Data->Frame.CascadeSplits.w)
                break;

            const nvrhi::TextureSubresourceSet subresources(0, 1, cascade, 1);
            m_CommandList->clearDepthStencilTexture(m_Data->ShadowMaps, subresources, true, 1.0f, false, 0);

            state.framebuffer = m_Data->ShadowFramebuffers[cascade];

            for (const DrawItem& item : m_Data->ShadowItems)
            {
                const auto meshIt = m_Data->Meshes.find(item.MeshAsset.get());
                if (meshIt == m_Data->Meshes.end())
                    continue;

                const MeshResources* mesh = meshIt->second.get();
                state.vertexBuffers = {nvrhi::VertexBufferBinding().setBuffer(mesh->VertexBuffer).setSlot(0)};
                state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(mesh->IndexBuffer).setFormat(
                    nvrhi::Format::R32_UINT);
                m_CommandList->setGraphicsState(state);

                ShadowConstants constants;
                constants.Model = item.Model;
                constants.LightViewProjection = m_Data->Frame.ShadowMatrices[cascade];
                m_CommandList->setPushConstants(&constants, sizeof(constants));

                const MeshPrimitive& primitive = item.MeshAsset->Primitives[item.PrimitiveIndex];
                m_CommandList->drawIndexed(nvrhi::DrawArguments()
                        .setVertexCount(primitive.IndexCount)
                        .setStartIndexLocation(primitive.FirstIndex));

                m_Stats.ShadowCasters++;
            }
        }

        m_CommandList->setTextureState(m_Data->ShadowMaps, nvrhi::AllSubresources,
            nvrhi::ResourceStates::ShaderResource);
        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderPrepass(Scene& scene)
    {
        (void)scene;

        m_CommandList->beginMarker("Prepass");
        m_CommandList->clearTextureFloat(m_Data->ViewNormals, nvrhi::AllSubresources,
            nvrhi::Color(0.5f, 0.5f, 1.0f, 1.0f));
        m_CommandList->clearDepthStencilTexture(m_Data->SceneDepth, nvrhi::AllSubresources, true, 1.0f, false, 0);

        nvrhi::GraphicsState state;
        state.pipeline = m_Data->PrepassPipeline;
        state.framebuffer = m_Data->PrepassFramebuffer;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight)));
        state.bindings = {m_Data->PrepassBindingSet};

        for (const DrawItem& item : m_Data->OpaqueItems)
        {
            const auto meshIt = m_Data->Meshes.find(item.MeshAsset.get());
            if (meshIt == m_Data->Meshes.end())
                continue;

            const MeshResources* mesh = meshIt->second.get();
            state.vertexBuffers = {nvrhi::VertexBufferBinding().setBuffer(mesh->VertexBuffer).setSlot(0)};
            state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(mesh->IndexBuffer).setFormat(
                nvrhi::Format::R32_UINT);
            m_CommandList->setGraphicsState(state);
            DrawPrimitive(m_CommandList, item, *mesh);
        }

        m_CommandList->setTextureState(m_Data->SceneDepth, nvrhi::AllSubresources,
            nvrhi::ResourceStates::ShaderResource);
        m_CommandList->setTextureState(m_Data->ViewNormals, nvrhi::AllSubresources,
            nvrhi::ResourceStates::ShaderResource);
        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderAmbientOcclusion()
    {
        const uint32_t aoWidth = std::max(m_ViewportWidth / 2, 1u);
        const uint32_t aoHeight = std::max(m_ViewportHeight / 2, 1u);

        if (m_Data->Frame.SSAOParams.w < 0.5f)
        {
            m_CommandList->clearTextureFloat(m_Data->SSAOBlurred, nvrhi::AllSubresources,
                nvrhi::Color(1.0f, 1.0f, 1.0f, 1.0f));
            m_CommandList->setTextureState(m_Data->SSAOBlurred, nvrhi::AllSubresources,
                nvrhi::ResourceStates::ShaderResource);
            return;
        }

        m_CommandList->beginMarker("SSAO");

        {
            nvrhi::GraphicsState state;
            state.pipeline = m_Data->SSAOPipeline;
            state.framebuffer = m_Data->SSAOFramebuffer;
            state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(static_cast<float>(aoWidth), static_cast<float>(aoHeight)));
            state.bindings = {m_Data->SSAOBindingSet};
            m_CommandList->setGraphicsState(state);
            m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));
        }

        m_CommandList->setTextureState(m_Data->SSAORaw, nvrhi::AllSubresources,
            nvrhi::ResourceStates::ShaderResource);

        {
            nvrhi::BindingSetDesc setDesc;
            setDesc.bindings = {
                nvrhi::BindingSetItem::Texture_SRV(0, m_Data->SSAORaw),
                nvrhi::BindingSetItem::Sampler(1, m_Data->ClampSampler),
            };
            nvrhi::BindingSetHandle blurSet = m_Context.GetNvrhiDevice()->createBindingSet(setDesc,
                m_Data->PostTextureLayout);

            nvrhi::GraphicsState state;
            state.pipeline = m_Data->SSAOBlurPipeline;
            state.framebuffer = m_Data->SSAOBlurFramebuffer;
            state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(static_cast<float>(aoWidth), static_cast<float>(aoHeight)));
            state.bindings = {blurSet};
            m_CommandList->setGraphicsState(state);

            PostConstants constants;
            constants.Params = Vector4(1.0f / static_cast<float>(aoWidth), 1.0f / static_cast<float>(aoHeight), 0.0f,
                0.0f);
            m_CommandList->setPushConstants(&constants, sizeof(constants));
            m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));
        }

        m_CommandList->setTextureState(m_Data->SSAOBlurred, nvrhi::AllSubresources,
            nvrhi::ResourceStates::ShaderResource);
        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderSky()
    {
        if (!m_Data->ActiveIBL)
            return;

        m_CommandList->beginMarker("Sky");

        nvrhi::GraphicsState state;
        state.pipeline = m_Data->SkyPipeline;
        state.framebuffer = m_Data->SceneFramebuffer;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight)));
        state.bindings = {m_Data->FrameBindingSet, m_Data->ActiveIBL->BindingSet};
        m_CommandList->setGraphicsState(state);
        m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));

        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderOpaque(Scene& scene)
    {
        (void)scene;

        if (m_Data->OpaqueItems.empty() || !m_Data->ActiveIBL)
            return;

        m_CommandList->beginMarker("Opaque");

        nvrhi::GraphicsState state;
        state.pipeline = m_Data->PBRPipeline;
        state.framebuffer = m_Data->SceneFramebuffer;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight)));

        for (const DrawItem& item : m_Data->OpaqueItems)
        {
            const auto meshIt = m_Data->Meshes.find(item.MeshAsset.get());
            const auto materialIt = m_Data->Materials.find(item.MaterialAsset.get());
            if (meshIt == m_Data->Meshes.end() || materialIt == m_Data->Materials.end())
                continue;

            const MeshResources* mesh = meshIt->second.get();
            const MaterialResources* material = materialIt->second.get();

            state.bindings = {m_Data->FrameBindingSet, m_Data->ActiveIBL->BindingSet, material->BindingSet};
            state.vertexBuffers = {nvrhi::VertexBufferBinding().setBuffer(mesh->VertexBuffer).setSlot(0)};
            state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(mesh->IndexBuffer).setFormat(
                nvrhi::Format::R32_UINT);
            m_CommandList->setGraphicsState(state);
            DrawPrimitive(m_CommandList, item, *mesh);

            m_Stats.DrawCalls++;
            m_Stats.Triangles += item.MeshAsset->Primitives[item.PrimitiveIndex].IndexCount / 3;
        }

        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderTransparent(Scene& scene)
    {
        (void)scene;

        if (m_Data->TransparentItems.empty() || !m_Data->ActiveIBL)
            return;

        m_CommandList->beginMarker("Transparent");

        nvrhi::GraphicsState state;
        state.pipeline = m_Data->PBRTransparentPipeline;
        state.framebuffer = m_Data->SceneFramebuffer;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight)));

        for (const DrawItem& item : m_Data->TransparentItems)
        {
            const auto meshIt = m_Data->Meshes.find(item.MeshAsset.get());
            const auto materialIt = m_Data->Materials.find(item.MaterialAsset.get());
            if (meshIt == m_Data->Meshes.end() || materialIt == m_Data->Materials.end())
                continue;

            const MeshResources* mesh = meshIt->second.get();
            const MaterialResources* material = materialIt->second.get();

            state.bindings = {m_Data->FrameBindingSet, m_Data->ActiveIBL->BindingSet, material->BindingSet};
            state.vertexBuffers = {nvrhi::VertexBufferBinding().setBuffer(mesh->VertexBuffer).setSlot(0)};
            state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(mesh->IndexBuffer).setFormat(
                nvrhi::Format::R32_UINT);
            m_CommandList->setGraphicsState(state);
            DrawPrimitive(m_CommandList, item, *mesh);

            m_Stats.DrawCalls++;
            m_Stats.Triangles += item.MeshAsset->Primitives[item.PrimitiveIndex].IndexCount / 3;
        }

        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderBloom()
    {
        m_CommandList->beginMarker("Bloom");

        const SceneEnvironment& environment = m_Data->Environment;

        if (!environment.EnableBloom)
        {
            m_CommandList->clearTextureFloat(m_Data->BloomMips[0], nvrhi::AllSubresources,
                nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
            m_CommandList->setTextureState(m_Data->BloomMips[0], nvrhi::AllSubresources,
                nvrhi::ResourceStates::ShaderResource);
            m_CommandList->endMarker();
            return;
        }

        for (uint32_t mip = 0; mip < BloomMipCount; ++mip)
        {
            const uint32_t targetWidth = std::max(m_ViewportWidth >> (mip + 1), 1u);
            const uint32_t targetHeight = std::max(m_ViewportHeight >> (mip + 1), 1u);
            const uint32_t sourceWidth = mip == 0 ? m_ViewportWidth : std::max(m_ViewportWidth >> mip, 1u);
            const uint32_t sourceHeight = mip == 0 ? m_ViewportHeight : std::max(m_ViewportHeight >> mip, 1u);

            nvrhi::GraphicsState state;
            state.pipeline = m_Data->BloomDownPipeline;
            state.framebuffer = m_Data->BloomFramebuffers[mip];
            state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(static_cast<float>(targetWidth), static_cast<float>(targetHeight)));
            state.bindings = {m_Data->BloomDownBindingSets[mip]};
            m_CommandList->setGraphicsState(state);

            PostConstants constants;
            constants.Params = Vector4(1.0f / static_cast<float>(sourceWidth), 1.0f / static_cast<float>(sourceHeight),
                environment.BloomThreshold, mip == 0 ? 1.0f : 0.0f);
            m_CommandList->setPushConstants(&constants, sizeof(constants));
            m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));

            m_CommandList->setTextureState(m_Data->BloomMips[mip], nvrhi::AllSubresources,
                nvrhi::ResourceStates::ShaderResource);
        }

        for (int32_t mip = static_cast<int32_t>(BloomMipCount) - 2; mip >= 0; --mip)
        {
            const uint32_t targetWidth = std::max(m_ViewportWidth >> (mip + 1), 1u);
            const uint32_t targetHeight = std::max(m_ViewportHeight >> (mip + 1), 1u);
            const uint32_t sourceWidth = std::max(m_ViewportWidth >> (mip + 2), 1u);
            const uint32_t sourceHeight = std::max(m_ViewportHeight >> (mip + 2), 1u);

            nvrhi::GraphicsState state;
            state.pipeline = m_Data->BloomUpPipeline;
            state.framebuffer = m_Data->BloomFramebuffers[mip];
            state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(static_cast<float>(targetWidth), static_cast<float>(targetHeight)));
            state.bindings = {m_Data->BloomUpBindingSets[mip]};
            m_CommandList->setGraphicsState(state);

            PostConstants constants;
            constants.Params = Vector4(1.0f / static_cast<float>(sourceWidth), 1.0f / static_cast<float>(sourceHeight),
                1.0f, 0.0f);
            m_CommandList->setPushConstants(&constants, sizeof(constants));
            m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));

            m_CommandList->setTextureState(m_Data->BloomMips[mip], nvrhi::AllSubresources,
                nvrhi::ResourceStates::ShaderResource);
        }

        m_CommandList->endMarker();
    }

    void VulkanRenderer::RenderTonemap()
    {
        m_CommandList->beginMarker("Tonemap");

        nvrhi::GraphicsState state;
        state.pipeline = m_Data->TonemapPipeline;
        state.framebuffer = m_Data->TonemapFramebuffer;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(m_ViewportWidth), static_cast<float>(m_ViewportHeight)));
        state.bindings = {m_Data->TonemapBindingSet};
        m_CommandList->setGraphicsState(state);

        const SceneEnvironment& environment = m_Data->Environment;
        PostConstants constants;
        constants.Params = Vector4(std::max(environment.Exposure, 0.0f),
            environment.EnableBloom ? environment.BloomIntensity : 0.0f,
            static_cast<float>(environment.ToneMapping), 2.2f);
        m_CommandList->setPushConstants(&constants, sizeof(constants));
        m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));

        m_CommandList->setTextureState(m_Data->Ldr, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        m_CommandList->endMarker();
    }

    void VulkanRenderer::Composite()
    {
        m_CompositePending = false;

        if (!m_CommandList || !m_Data || m_Context.IsHeadless())
            return;

        nvrhi::ITexture* swapchain = m_Context.GetCurrentSwapchainTexture();
        if (!swapchain)
            return;

        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
        const nvrhi::Format format = swapchain->getDesc().format;

        if (!m_CompositePipeline || m_CompositeFormat != format)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = m_Data->Shaders->Get("Fullscreen", nvrhi::ShaderType::Vertex);
            desc.PS = m_Data->Shaders->Get("Composite", nvrhi::ShaderType::Pixel);
            desc.bindingLayouts = {m_Data->PostTextureLayout};
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
            desc.renderState.depthStencilState.depthTestEnable = false;
            desc.renderState.depthStencilState.depthWriteEnable = false;

            m_CompositePipeline = device->createGraphicsPipeline(desc,
                MakeFramebufferInfo({format}, nvrhi::Format::UNKNOWN));
            m_CompositeFormat = format;
            m_SwapchainFramebuffer = nullptr;
            m_Data->SwapchainFramebuffers.clear();
        }

        EnsureSwapchainFramebuffer();

        nvrhi::GraphicsState state;
        state.pipeline = m_CompositePipeline;
        state.framebuffer = m_SwapchainFramebuffer;
        state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(m_DisplayWidth), static_cast<float>(m_DisplayHeight)));
        state.bindings = {m_Data->CompositeBindingSet};
        m_CommandList->setGraphicsState(state);

        const bool srgbTarget = format == nvrhi::Format::SRGBA8_UNORM || format == nvrhi::Format::SBGRA8_UNORM;
        PostConstants constants;
        constants.Params = Vector4(0.0f, 0.0f, 0.0f, srgbTarget ? 1.0f : 0.0f);
        m_CommandList->setPushConstants(&constants, sizeof(constants));
        m_CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));
    }

    void VulkanRenderer::EnsureSwapchainFramebuffer()
    {
        if (!m_Data || m_Context.IsHeadless())
            return;

        nvrhi::ITexture* swapchain = m_Context.GetCurrentSwapchainTexture();
        if (!swapchain)
            return;

        auto it = m_Data->SwapchainFramebuffers.find(swapchain);
        if (it == m_Data->SwapchainFramebuffers.end())
        {
            nvrhi::FramebufferHandle framebuffer = m_Context.GetNvrhiDevice()->createFramebuffer(
                nvrhi::FramebufferDesc().addColorAttachment(swapchain));
            it = m_Data->SwapchainFramebuffers.emplace(swapchain, framebuffer).first;
        }
        m_SwapchainFramebuffer = it->second;
    }

    void VulkanRenderer::ClearSwapchain(const Vector4& color)
    {
        if (!m_CommandList || m_Context.IsHeadless())
            return;

        nvrhi::ITexture* swapchain = m_Context.GetCurrentSwapchainTexture();
        if (!swapchain)
            return;

        m_CommandList->clearTextureFloat(swapchain, nvrhi::AllSubresources,
            nvrhi::Color(color.r, color.g, color.b, color.a));
    }

    void VulkanRenderer::ClearToColor(const Vector4& color)
    {
        if (!m_CommandList || !m_Data || !m_Data->Ldr)
            return;

        m_CommandList->clearTextureFloat(m_Data->Ldr, nvrhi::AllSubresources,
            nvrhi::Color(color.r, color.g, color.b, color.a));
        m_CommandList->setTextureState(m_Data->Ldr, nvrhi::AllSubresources,
            nvrhi::ResourceStates::ShaderResource);
        m_CompositePending = true;
    }

    nvrhi::TextureHandle VulkanRenderer::CreateRenderTexture(uint32_t width, uint32_t height, nvrhi::Format format,
        bool withMips, const char* debugName)
    {
        nvrhi::TextureDesc desc;
        desc.width = std::max(width, 1u);
        desc.height = std::max(height, 1u);
        desc.format = format;
        desc.isRenderTarget = true;
        desc.isShaderResource = true;
        desc.isUAV = withMips;
        desc.mipLevels = withMips ? std::max(1u, static_cast<uint32_t>(std::log2(std::max(width, height))) + 1) : 1;
        desc.initialState = nvrhi::ResourceStates::RenderTarget;
        desc.keepInitialState = true;
        if (debugName)
            desc.debugName = debugName;
        return m_Context.GetNvrhiDevice()->createTexture(desc);
    }

    nvrhi::TextureHandle VulkanRenderer::CreateDepthTexture(uint32_t width, uint32_t height, const char* debugName)
    {
        nvrhi::TextureDesc desc;
        desc.width = std::max(width, 1u);
        desc.height = std::max(height, 1u);
        desc.format = nvrhi::Format::D32S8;
        desc.isRenderTarget = true;
        desc.isShaderResource = true;
        desc.depth = 1;
        desc.mipLevels = 1;
        desc.debugName = debugName ? debugName : "Depth";
        desc.initialState = nvrhi::ResourceStates::DepthWrite;
        desc.keepInitialState = true;
        return m_Context.GetNvrhiDevice()->createTexture(desc);
    }

    bool VulkanRenderer::ReadbackTexture(nvrhi::ITexture* texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
        uint32_t& outHeight)
    {
        if (!texture)
            return false;

        nvrhi::IDevice* device = m_Context.GetNvrhiDevice();
        const nvrhi::TextureDesc sourceDesc = texture->getDesc();

        nvrhi::TextureDesc stagingDesc = sourceDesc;
        stagingDesc.isRenderTarget = false;
        stagingDesc.isShaderResource = false;
        stagingDesc.isUAV = false;
        stagingDesc.mipLevels = 1;
        stagingDesc.initialState = nvrhi::ResourceStates::CopyDest;
        stagingDesc.keepInitialState = true;
        stagingDesc.debugName = "ReadbackStaging";

        nvrhi::StagingTextureHandle staging = device->createStagingTexture(stagingDesc, nvrhi::CpuAccessMode::Read);
        if (!staging)
        {
            VELA_CORE_ERROR("Failed to create a staging texture for readback");
            return false;
        }

        nvrhi::CommandListHandle commandList = device->createCommandList();
        commandList->open();
        commandList->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopySource);
        commandList->copyTexture(staging, nvrhi::TextureSlice(), texture, nvrhi::TextureSlice());
        commandList->setTextureState(texture, nvrhi::AllSubresources, sourceDesc.initialState);
        commandList->close();
        device->executeCommandList(commandList);
        device->waitForIdle();

        size_t rowPitch = 0;
        const void* mapped = device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read,
            &rowPitch);
        if (!mapped)
        {
            VELA_CORE_ERROR("Failed to map the readback staging texture");
            return false;
        }

        outWidth = sourceDesc.width;
        outHeight = sourceDesc.height;
        outPixels.resize(static_cast<size_t>(outWidth) * outHeight * 4);

        for (uint32_t y = 0; y < outHeight; ++y)
        {
            const uint8_t* sourceRow = static_cast<const uint8_t*>(mapped) + rowPitch * y;
            uint8_t* destinationRow = outPixels.data() + static_cast<size_t>(y) * outWidth * 4;

            for (uint32_t x = 0; x < outWidth; ++x)
            {
                float r = 0.0f;
                float g = 0.0f;
                float b = 0.0f;
                float a = 1.0f;

                switch (sourceDesc.format)
                {
                    case nvrhi::Format::RGBA8_UNORM:
                    case nvrhi::Format::SRGBA8_UNORM:
                    case nvrhi::Format::BGRA8_UNORM:
                    case nvrhi::Format::SBGRA8_UNORM:
                    {
                        const uint8_t* pixel = sourceRow + static_cast<size_t>(x) * 4;
                        const bool bgra = sourceDesc.format == nvrhi::Format::BGRA8_UNORM ||
                            sourceDesc.format == nvrhi::Format::SBGRA8_UNORM;
                        r = (bgra ? pixel[2] : pixel[0]) / 255.0f;
                        g = pixel[1] / 255.0f;
                        b = (bgra ? pixel[0] : pixel[2]) / 255.0f;
                        a = pixel[3] / 255.0f;

                        if (sourceDesc.format == nvrhi::Format::SRGBA8_UNORM ||
                            sourceDesc.format == nvrhi::Format::SBGRA8_UNORM)
                        {
                            r = std::pow(r, 1.0f / 2.2f);
                            g = std::pow(g, 1.0f / 2.2f);
                            b = std::pow(b, 1.0f / 2.2f);
                        }
                        break;
                    }
                    case nvrhi::Format::RGBA16_FLOAT:
                    {
                        const uint16_t* pixel =
                            reinterpret_cast<const uint16_t*>(sourceRow) + static_cast<size_t>(x) * 4;
                        r = HalfToFloat(pixel[0]);
                        g = HalfToFloat(pixel[1]);
                        b = HalfToFloat(pixel[2]);
                        a = HalfToFloat(pixel[3]);
                        break;
                    }
                    case nvrhi::Format::R8_UNORM:
                    {
                        r = g = b = sourceRow[x] / 255.0f;
                        a = 1.0f;
                        break;
                    }
                    default:
                        break;
                }

                destinationRow[x * 4 + 0] = static_cast<uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f);
                destinationRow[x * 4 + 1] = static_cast<uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f);
                destinationRow[x * 4 + 2] = static_cast<uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f);
                destinationRow[x * 4 + 3] = static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }

        device->unmapStagingTexture(staging);
        return true;
    }

    bool VulkanRenderer::SaveTextureToPNG(nvrhi::ITexture* texture, const std::filesystem::path& path)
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

    void VulkanRenderer::FillCapabilities()
    {
        const VkPhysicalDeviceProperties& properties = m_Context.GetDeviceProperties();

        m_Capabilities = {};
        m_Capabilities.Backend = BackendKind::Vulkan;
        m_Capabilities.DeviceName = m_Context.GetDeviceName();
        m_Capabilities.ApiVersion = "Vulkan " + std::to_string(VK_API_VERSION_MAJOR(properties.apiVersion)) + "." +
            std::to_string(VK_API_VERSION_MINOR(properties.apiVersion)) + "." +
            std::to_string(VK_API_VERSION_PATCH(properties.apiVersion));
        m_Capabilities.ComputeShaders = true;
        m_Capabilities.ScreenSpaceAmbientOcclusion = true;
        m_Capabilities.Bloom = true;
        m_Capabilities.CascadedShadows = true;
        m_Capabilities.AnisotropicFiltering = properties.limits.maxSamplerAnisotropy > 1.0f;
        m_Capabilities.ShadowMapResolution = ShadowMapResolution;
        m_Capabilities.MaxSamples = 1;
    }

    namespace
    {
        nvrhi::ITexture* AsTexture(TextureHandle handle)
        {
            return static_cast<nvrhi::ITexture*>(handle.Native);
        }

        TextureHandle MakeHandle(nvrhi::ITexture* texture)
        {
            return TextureHandle{texture};
        }
    }

    TextureHandle VulkanRenderer::GetDisplayTexture() const
    {
        return MakeHandle(GetDisplayTexturePointer());
    }

    uint32_t VulkanRenderer::GetDisplayWidth() const
    {
        nvrhi::ITexture* display = GetDisplayTexturePointer();
        return display ? display->getDesc().width : m_DisplayWidth;
    }

    uint32_t VulkanRenderer::GetDisplayHeight() const
    {
        nvrhi::ITexture* display = GetDisplayTexturePointer();
        return display ? display->getDesc().height : m_DisplayHeight;
    }

    bool VulkanRenderer::ReadbackTexture(TextureHandle texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth,
        uint32_t& outHeight)
    {
        return ReadbackTexture(AsTexture(texture), outPixels, outWidth, outHeight);
    }

    bool VulkanRenderer::SaveTextureToPNG(TextureHandle texture, const std::filesystem::path& path)
    {
        return SaveTextureToPNG(AsTexture(texture), path);
    }

    bool VulkanRenderer::InitUi(GLFWwindow* window)
    {
        if (!m_Initialized)
            return false;

        if (!m_Ui)
            m_Ui = CreateScope<ImGuiRenderer>();

        if (!m_Ui->Init(window, *this))
        {
            VELA_CORE_ERROR("Failed to initialize the editor UI");
            m_Ui = nullptr;
            return false;
        }

        if (IsHeadless() && !CreateUiTarget())
        {
            VELA_CORE_ERROR("Failed to create the offscreen editor target");
            return false;
        }

        m_UiReady = true;
        return true;
    }

    void VulkanRenderer::ShutdownUi()
    {
        if (m_Ui && m_UiReady)
            m_Ui->Shutdown();

        m_UiReady = false;
        m_UiCaptureTexture = nullptr;
        DestroyUiTarget();
        m_Ui = nullptr;
    }

    void VulkanRenderer::BeginUiFrame()
    {
        if (m_UiReady)
            m_Ui->BeginFrame();
    }

    void VulkanRenderer::EndUiFrame()
    {
        if (m_UiReady)
            m_Ui->EndFrame();
    }

    void VulkanRenderer::RenderUi(bool capture)
    {
        if (!m_UiReady || !m_CommandList)
            return;

        nvrhi::ITexture* target = nullptr;
        nvrhi::IFramebuffer* framebuffer = nullptr;
        if (IsHeadless())
        {
            target = m_UiTexture;
            framebuffer = m_UiFramebuffer;
        }
        else
        {
            target = m_Context.GetCurrentSwapchainTexture();
            framebuffer = GetSwapchainFramebuffer();
        }

        if (!target || !framebuffer)
            return;

        const nvrhi::Color background(0.055f, 0.06f, 0.075f, 1.0f);
        if (IsHeadless())
            m_CommandList->clearTextureFloat(target, nvrhi::AllSubresources, background);
        else
            ClearSwapchain(Vector4(background.r, background.g, background.b, background.a));

        m_Ui->Render(m_CommandList, framebuffer);

        if (!capture || IsHeadless())
            return;

        // The swapchain image is not readable after present, so copy it inside the frame.
        const nvrhi::TextureDesc desc = target->getDesc();
        if (m_UiCaptureTexture && (m_UiCaptureTexture->getDesc().width != desc.width ||
                                      m_UiCaptureTexture->getDesc().height != desc.height))
        {
            m_UiCaptureTexture = nullptr;
            m_Ui->ClearTextureCache();
        }

        if (!m_UiCaptureTexture)
        {
            m_UiCaptureTexture = CreateRenderTexture(desc.width, desc.height, desc.format, false, "EditorCapture");
            if (m_UiCaptureTexture)
                m_Ui->ClearTextureCache();
        }

        if (!m_UiCaptureTexture)
            return;

        m_CommandList->setTextureState(m_UiCaptureTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest);
        m_CommandList->copyTexture(m_UiCaptureTexture, nvrhi::TextureSlice(), target, nvrhi::TextureSlice());
    }

    uint64_t VulkanRenderer::GetUiTextureId(TextureHandle texture)
    {
        return static_cast<uint64_t>(ImGuiRenderer::ToTextureID(AsTexture(texture)));
    }

    void VulkanRenderer::InvalidateUiTextureCache()
    {
        if (m_Ui)
            m_Ui->ClearTextureCache();
    }

    TextureHandle VulkanRenderer::GetUiCaptureTexture() const
    {
        if (IsHeadless())
            return MakeHandle(m_UiTexture);

        return MakeHandle(m_UiCaptureTexture);
    }

    bool VulkanRenderer::CreateUiTarget()
    {
        nvrhi::TextureDesc desc;
        desc.width = m_DisplayWidth;
        desc.height = m_DisplayHeight;
        desc.format = nvrhi::Format::RGBA8_UNORM;
        desc.isRenderTarget = true;
        desc.isShaderResource = true;
        desc.initialState = nvrhi::ResourceStates::RenderTarget;
        desc.keepInitialState = true;
        desc.debugName = "EditorUiTarget";

        m_UiTexture = GetDevice()->createTexture(desc);
        if (!m_UiTexture)
            return false;

        m_UiFramebuffer = GetDevice()->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_UiTexture));
        return m_UiFramebuffer != nullptr;
    }

    void VulkanRenderer::DestroyUiTarget()
    {
        m_UiFramebuffer = nullptr;
        m_UiTexture = nullptr;
    }
}
