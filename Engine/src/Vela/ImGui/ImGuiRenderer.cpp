#include "VelaPch.h"

#include "Vela/ImGui/ImGuiRenderer.h"

#include "Vela/Core/Log.h"

#include "imgui_impl_glfw.h"

#include <GLFW/glfw3.h>

namespace Vela
{
    struct ImGuiRenderer::Data
    {
        nvrhi::BindingLayoutHandle TextureLayout;
        nvrhi::BindingLayoutHandle PipelineLayout;
        nvrhi::InputLayoutHandle InputLayout;
        nvrhi::SamplerHandle LinearSampler;
        nvrhi::GraphicsPipelineHandle Pipeline;
        nvrhi::Format PipelineFormat = nvrhi::Format::UNKNOWN;

        nvrhi::BindingSetHandle WhiteBindingSet;
        std::unordered_map<ImTextureData*, nvrhi::TextureHandle> AtlasTextures;

        nvrhi::BufferHandle VertexBuffer;
        nvrhi::BufferHandle IndexBuffer;
        uint32_t VertexCapacity = 0;
        uint32_t IndexCapacity = 0;

        std::unordered_map<const nvrhi::ITexture*, nvrhi::BindingSetHandle> TextureBindingSets;

        ImDrawData* DrawData = nullptr;
        uint32_t DisplayWidth = 0;
        uint32_t DisplayHeight = 0;
    };

    ImGuiRenderer::ImGuiRenderer() = default;

    ImGuiRenderer::~ImGuiRenderer()
    {
        Shutdown();
    }

    ImTextureID ImGuiRenderer::ToTextureID(nvrhi::ITexture* texture)
    {
        return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(texture));
    }

    nvrhi::ITexture* ImGuiRenderer::FromTextureID(ImTextureID textureID)
    {
        return reinterpret_cast<nvrhi::ITexture*>(static_cast<uintptr_t>(textureID));
    }

    bool ImGuiRenderer::Init(GLFWwindow* window, Renderer& renderer)
    {
        if (m_Initialized)
            return true;

        m_Device = renderer.GetDevice();
        if (!m_Device)
        {
            VELA_CORE_ERROR("ImGui requires an initialized renderer");
            return false;
        }

        m_Window = window;
        m_Renderer = &renderer;
        m_Data = CreateScope<Data>();
        m_Shaders = CreateScope<ShaderLibrary>(m_Device);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.BackendRendererName = "nvrhi";

        ImGui::StyleColorsDark();
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowPadding = ImVec2(12.0f, 10.0f);
        style.FramePadding = ImVec2(8.0f, 5.0f);
        style.ItemSpacing = ImVec2(8.0f, 7.0f);
        style.ItemInnerSpacing = ImVec2(6.0f, 5.0f);
        style.IndentSpacing = 16.0f;
        style.ScrollbarSize = 12.0f;
        style.WindowRounding = 3.0f;
        style.FrameRounding = 2.0f;
        style.GrabRounding = 2.0f;
        style.WindowBorderSize = 1.0f;
        style.Colors[ImGuiCol_Text] = ImVec4(0.87f, 0.89f, 0.92f, 1.0f);
        style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.48f, 0.52f, 0.58f, 1.0f);
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.075f, 0.085f, 0.105f, 1.0f);
        style.Colors[ImGuiCol_ChildBg] = ImVec4(0.065f, 0.075f, 0.092f, 1.0f);
        style.Colors[ImGuiCol_PopupBg] = ImVec4(0.09f, 0.102f, 0.125f, 0.98f);
        style.Colors[ImGuiCol_Border] = ImVec4(0.18f, 0.20f, 0.24f, 1.0f);
        style.Colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.135f, 0.16f, 1.0f);
        style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.16f, 0.19f, 0.23f, 1.0f);
        style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.18f, 0.22f, 0.27f, 1.0f);
        style.Colors[ImGuiCol_TitleBg] = ImVec4(0.07f, 0.08f, 0.10f, 1.0f);
        style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.095f, 0.11f, 0.14f, 1.0f);
        style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.085f, 0.095f, 0.115f, 1.0f);
        style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.06f, 0.07f, 0.085f, 1.0f);
        style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.24f, 0.27f, 0.32f, 1.0f);
        style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.31f, 0.36f, 0.42f, 1.0f);
        style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.37f, 0.43f, 0.50f, 1.0f);
        style.Colors[ImGuiCol_CheckMark] = ImVec4(0.35f, 0.72f, 0.68f, 1.0f);
        style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.29f, 0.64f, 0.60f, 1.0f);
        style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.38f, 0.78f, 0.73f, 1.0f);
        style.Colors[ImGuiCol_Button] = ImVec4(0.14f, 0.17f, 0.21f, 1.0f);
        style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.20f, 0.25f, 0.30f, 1.0f);
        style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.23f, 0.39f, 0.39f, 1.0f);
        style.Colors[ImGuiCol_Header] = ImVec4(0.15f, 0.22f, 0.25f, 1.0f);
        style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.19f, 0.29f, 0.31f, 1.0f);
        style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.22f, 0.35f, 0.36f, 1.0f);
        style.Colors[ImGuiCol_Separator] = ImVec4(0.18f, 0.20f, 0.24f, 1.0f);
        style.Colors[ImGuiCol_SeparatorHovered] = ImVec4(0.30f, 0.52f, 0.51f, 1.0f);
        style.Colors[ImGuiCol_SeparatorActive] = ImVec4(0.35f, 0.72f, 0.68f, 1.0f);
        style.Colors[ImGuiCol_Tab] = ImVec4(0.10f, 0.12f, 0.15f, 1.0f);
        style.Colors[ImGuiCol_TabHovered] = ImVec4(0.19f, 0.29f, 0.31f, 1.0f);
        style.Colors[ImGuiCol_TabSelected] = ImVec4(0.15f, 0.22f, 0.25f, 1.0f);

        if (window)
        {
            if (!ImGui_ImplGlfw_InitForVulkan(window, true))
            {
                VELA_CORE_ERROR("Failed to initialize the ImGui GLFW backend");
                return false;
            }

            m_HasPlatformBackend = true;
        }

        nvrhi::BindingLayoutDesc textureLayoutDesc;
        textureLayoutDesc.visibility = nvrhi::ShaderType::All;
        textureLayoutDesc.bindings = {
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Sampler(1),
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Matrix4)),
        };
        m_Data->TextureLayout = m_Device->createBindingLayout(textureLayoutDesc);
        if (!m_Data->TextureLayout)
        {
            VELA_CORE_ERROR("Failed to create the ImGui binding layout");
            return false;
        }

        m_Data->LinearSampler = m_Device->createSampler(
            nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));

        const nvrhi::VertexAttributeDesc attributes[] = {
            nvrhi::VertexAttributeDesc()
                .setName("POSITION")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setOffset(offsetof(ImDrawVert, pos))
                .setElementStride(sizeof(ImDrawVert))
                .setBufferIndex(0),
            nvrhi::VertexAttributeDesc()
                .setName("TEXCOORD")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setOffset(offsetof(ImDrawVert, uv))
                .setElementStride(sizeof(ImDrawVert))
                .setBufferIndex(0),
            nvrhi::VertexAttributeDesc()
                .setName("COLOR")
                .setFormat(nvrhi::Format::RGBA8_UNORM)
                .setOffset(offsetof(ImDrawVert, col))
                .setElementStride(sizeof(ImDrawVert))
                .setBufferIndex(0),
        };
        m_Data->InputLayout = m_Device->createInputLayout(attributes, static_cast<uint32_t>(std::size(attributes)));

        m_Initialized = true;
        VELA_CORE_INFO("ImGui %s ready", ImGui::GetVersion());
        return true;
    }

    void ImGuiRenderer::Shutdown()
    {
        if (!m_Initialized)
            return;

        DestroyTextures();
        m_Data->Pipeline = nullptr;
        m_Data->InputLayout = nullptr;
        m_Data->TextureLayout = nullptr;
        m_Data->VertexBuffer = nullptr;
        m_Data->IndexBuffer = nullptr;
        m_Data->PipelineFormat = nvrhi::Format::UNKNOWN;
        m_Data->DrawData = nullptr;
        if (m_Shaders)
            m_Shaders->Clear();

        if (m_HasPlatformBackend)
        {
            ImGui_ImplGlfw_Shutdown();
            m_HasPlatformBackend = false;
        }

        ImGui::DestroyContext();
        m_Data.reset();
        m_Initialized = false;
    }

    void ImGuiRenderer::UpdateTextures(const ImVector<ImTextureData*>& textures, nvrhi::ICommandList* commandList)
    {
        if (!commandList)
            return;

        bool uploaded = false;
        for (ImTextureData* texture : textures)
        {
            if (texture->Status == ImTextureStatus_WantCreate || texture->Status == ImTextureStatus_WantUpdates)
            {
                nvrhi::TextureHandle& handle = m_Data->AtlasTextures[texture];
                if (!handle)
                {
                    nvrhi::TextureDesc desc;
                    desc.width = static_cast<uint32_t>(texture->Width);
                    desc.height = static_cast<uint32_t>(texture->Height);
                    desc.format = texture->Format == ImTextureFormat_Alpha8 ? nvrhi::Format::R8_UNORM
                                                                           : nvrhi::Format::RGBA8_UNORM;
                    desc.debugName = "ImGuiAtlas";
                    desc.initialState = nvrhi::ResourceStates::ShaderResource;
                    desc.keepInitialState = true;
                    handle = m_Device->createTexture(desc);
                    if (!handle)
                    {
                        VELA_CORE_ERROR("Failed to create an ImGui atlas texture");
                        continue;
                    }
                }

                commandList->beginTrackingTextureState(handle, nvrhi::AllSubresources, nvrhi::ResourceStates::Common);
                commandList->writeTexture(handle, 0, 0, texture->GetPixels(), static_cast<size_t>(texture->GetPitch()));
                commandList->setTextureState(handle, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                texture->SetTexID(ToTextureID(handle));
                texture->SetStatus(ImTextureStatus_OK);
                uploaded = true;
            }
            else if (texture->Status == ImTextureStatus_WantDestroy)
            {
                texture->SetTexID(ImTextureID_Invalid);
                texture->SetStatus(ImTextureStatus_Destroyed);
                m_Data->AtlasTextures.erase(texture);
                uploaded = true;
            }
        }

        if (uploaded)
            ClearTextureCache();
    }

    void ImGuiRenderer::DestroyTextures()
    {
        if (!m_Data)
            return;

        m_Data->AtlasTextures.clear();
        m_Data->WhiteBindingSet = nullptr;
        m_Data->TextureBindingSets.clear();
    }

    nvrhi::IBindingSet* ImGuiRenderer::GetTextureBindingSet(nvrhi::ITexture* texture)
    {
        if (!texture)
            return nullptr;

        const auto existing = m_Data->TextureBindingSets.find(texture);
        if (existing != m_Data->TextureBindingSets.end())
            return existing->second;

        nvrhi::BindingSetDesc desc;
        desc.bindings = {
            nvrhi::BindingSetItem::Texture_SRV(0, texture),
            nvrhi::BindingSetItem::Sampler(1, m_Data->LinearSampler),
        };
        nvrhi::BindingSetHandle bindingSet = m_Device->createBindingSet(desc, m_Data->TextureLayout);
        m_Data->TextureBindingSets.emplace(texture, bindingSet);
        return bindingSet;
    }

    void ImGuiRenderer::ClearTextureCache()
    {
        if (!m_Data)
            return;

        m_Data->TextureBindingSets.clear();
    }

    void ImGuiRenderer::CreatePipeline(nvrhi::Format colorFormat)
    {
        nvrhi::GraphicsPipelineDesc desc;
        desc.VS = m_Shaders->Get("ImGui", nvrhi::ShaderType::Vertex);
        desc.PS = m_Shaders->Get("ImGui", nvrhi::ShaderType::Pixel);
        desc.inputLayout = m_Data->InputLayout;
        desc.bindingLayouts = {m_Data->TextureLayout};
        desc.primType = nvrhi::PrimitiveType::TriangleList;

        desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
        desc.renderState.rasterState.scissorEnable = true;
        desc.renderState.depthStencilState.depthTestEnable = false;
        desc.renderState.depthStencilState.depthWriteEnable = false;

        nvrhi::BlendState::RenderTarget& target = desc.renderState.blendState.targets[0];
        target.blendEnable = true;
        target.srcBlend = nvrhi::BlendFactor::SrcAlpha;
        target.destBlend = nvrhi::BlendFactor::OneMinusSrcAlpha;
        target.blendOp = nvrhi::BlendOp::Add;
        target.srcBlendAlpha = nvrhi::BlendFactor::One;
        target.destBlendAlpha = nvrhi::BlendFactor::OneMinusSrcAlpha;
        target.blendOpAlpha = nvrhi::BlendOp::Add;

        nvrhi::FramebufferInfo framebufferInfo;
        framebufferInfo.colorFormats.push_back(colorFormat);

        m_Data->Pipeline = m_Device->createGraphicsPipeline(desc, framebufferInfo);
        m_Data->PipelineFormat = colorFormat;
    }

    void ImGuiRenderer::EnsureBuffers(uint32_t vertexCount, uint32_t indexCount)
    {
        const uint32_t vertexBytes = std::max(vertexCount, 1u) * static_cast<uint32_t>(sizeof(ImDrawVert));
        if (!m_Data->VertexBuffer || m_Data->VertexCapacity < vertexBytes)
        {
            const uint32_t capacity = std::max(vertexBytes, 64u * 1024u);
            nvrhi::BufferDesc desc;
            desc.byteSize = capacity;
            desc.isVertexBuffer = true;
            desc.initialState = nvrhi::ResourceStates::VertexBuffer;
            desc.keepInitialState = true;
            desc.debugName = "ImGuiVertices";
            m_Data->VertexBuffer = m_Device->createBuffer(desc);
            m_Data->VertexCapacity = capacity;
        }

        const uint32_t indexBytes = std::max(indexCount, 1u) * static_cast<uint32_t>(sizeof(ImDrawIdx));
        if (!m_Data->IndexBuffer || m_Data->IndexCapacity < indexBytes)
        {
            const uint32_t capacity = std::max(indexBytes, 32u * 1024u);
            nvrhi::BufferDesc desc;
            desc.byteSize = capacity;
            desc.isIndexBuffer = true;
            desc.initialState = nvrhi::ResourceStates::IndexBuffer;
            desc.keepInitialState = true;
            desc.debugName = "ImGuiIndices";
            m_Data->IndexBuffer = m_Device->createBuffer(desc);
            m_Data->IndexCapacity = capacity;
        }
    }

    void ImGuiRenderer::BeginFrame()
    {
        if (!m_Initialized)
            return;

        if (m_HasPlatformBackend)
            ImGui_ImplGlfw_NewFrame();

        ImGui::NewFrame();
        m_FrameOpen = true;
    }

    void ImGuiRenderer::EndFrame()
    {
        if (!m_Initialized || !m_FrameOpen)
            return;

        ImGui::Render();
        m_Data->DrawData = ImGui::GetDrawData();
        m_FrameOpen = false;
    }

    void ImGuiRenderer::Render(nvrhi::ICommandList* commandList, nvrhi::IFramebuffer* framebuffer)
    {
        if (!m_Initialized || !commandList || !framebuffer)
            return;

        ImDrawData* drawData = m_Data->DrawData ? m_Data->DrawData : ImGui::GetDrawData();
        if (!drawData || drawData->TotalVtxCount == 0)
            return;

        // The atlas hands over new or updated textures as part of the draw data.
        if (drawData->Textures)
            UpdateTextures(*drawData->Textures, commandList);

        const nvrhi::Format colorFormat = framebuffer->getDesc().colorAttachments[0].texture->getDesc().format;
        if (!m_Data->Pipeline || m_Data->PipelineFormat != colorFormat)
            CreatePipeline(colorFormat);

        if (!m_Data->Pipeline)
            return;

        EnsureBuffers(static_cast<uint32_t>(drawData->TotalVtxCount),
            static_cast<uint32_t>(drawData->TotalIdxCount));

        std::vector<ImDrawVert> vertices;
        std::vector<ImDrawIdx> indices;
        vertices.reserve(static_cast<size_t>(drawData->TotalVtxCount));
        indices.reserve(static_cast<size_t>(drawData->TotalIdxCount));

        for (const ImDrawList* list : drawData->CmdLists)
        {
            vertices.insert(vertices.end(), list->VtxBuffer.begin(), list->VtxBuffer.end());
            indices.insert(indices.end(), list->IdxBuffer.begin(), list->IdxBuffer.end());
        }

        commandList->writeBuffer(m_Data->VertexBuffer, vertices.data(), vertices.size() * sizeof(ImDrawVert));
        commandList->writeBuffer(m_Data->IndexBuffer, indices.data(), indices.size() * sizeof(ImDrawIdx));

        const ImVec2 displayPosition = drawData->DisplayPos;
        const ImVec2 displaySize = drawData->DisplaySize;
        const float left = displayPosition.x;
        const float right = left + displaySize.x;
        const float top = displayPosition.y;
        const float bottom = top + displaySize.y;

        // ImGui works in top-left origin, y-down pixels. Vulkan clip space has y up,
        // so the y axis is negated to keep the UI the right way up.
        Matrix4 projection(1.0f);
        projection[0][0] = 2.0f / (right - left);
        projection[1][1] = 2.0f / (top - bottom);
        projection[3][0] = (right + left) / (left - right);
        projection[3][1] = (bottom + top) / (bottom - top);

        commandList->beginMarker("ImGui");

        uint32_t vertexOffset = 0;
        uint32_t indexOffset = 0;

        for (const ImDrawList* list : drawData->CmdLists)
        {
            for (const ImDrawCmd& command : list->CmdBuffer)
            {
                if (command.UserCallback)
                {
                    // Reset commands are handled by rebuilding the state below.
                    if (command.UserCallback != ImDrawCallback_ResetRenderState)
                        command.UserCallback(list, &command);
                    continue;
                }

                if (command.ElemCount == 0)
                    continue;

                const float clipLeft = std::max(command.ClipRect.x - displayPosition.x, 0.0f);
                const float clipTop = std::max(command.ClipRect.y - displayPosition.y, 0.0f);
                const float clipRight = std::min(command.ClipRect.z - displayPosition.x, displaySize.x);
                const float clipBottom = std::min(command.ClipRect.w - displayPosition.y, displaySize.y);
                if (clipRight <= clipLeft || clipBottom <= clipTop)
                    continue;

                nvrhi::IBindingSet* textureSet = GetTextureBindingSet(FromTextureID(command.GetTexID()));
                if (!textureSet)
                {
                    VELA_CORE_WARN("ImGui draw skipped: unknown texture %llu",
                        static_cast<unsigned long long>(command.GetTexID()));
                    continue;
                }

                nvrhi::GraphicsState state;
                state.pipeline = m_Data->Pipeline;
                state.framebuffer = framebuffer;
                state.bindings = {textureSet};
                const nvrhi::Format indexFormat =
                    sizeof(ImDrawIdx) == 2 ? nvrhi::Format::R16_UINT : nvrhi::Format::R32_UINT;
                state.indexBuffer = {m_Data->IndexBuffer, indexFormat,
                    static_cast<uint32_t>((indexOffset + command.IdxOffset) * sizeof(ImDrawIdx))};
                state.vertexBuffers = {{m_Data->VertexBuffer, 0, 0}};
                // The projection maps the whole display, so the viewport stays full
                // screen and only the scissor follows the ImGui clip rect.
                state.viewport.viewports.push_back(
                    nvrhi::Viewport(0.0f, displaySize.x, 0.0f, displaySize.y, 0.0f, 1.0f));
                state.viewport.scissorRects.push_back(nvrhi::Rect(
                    static_cast<int>(clipLeft), static_cast<int>(clipRight),
                    static_cast<int>(clipTop), static_cast<int>(clipBottom)));
                commandList->setGraphicsState(state);
                commandList->setPushConstants(&projection, sizeof(projection));
                commandList->drawIndexed(nvrhi::DrawArguments()
                    .setVertexCount(command.ElemCount)
                    .setStartIndexLocation(0)
                    .setStartVertexLocation(vertexOffset + command.VtxOffset));
            }

            vertexOffset += static_cast<uint32_t>(list->VtxBuffer.Size);
            indexOffset += static_cast<uint32_t>(list->IdxBuffer.Size);
        }

        commandList->endMarker();
    }
}
