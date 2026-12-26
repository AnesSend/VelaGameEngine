#include "VelaPch.h"

#include "Vela/Renderer/IBLBuilder.h"

#include "Vela/Core/Half.h"
#include "Vela/Renderer/RendererTypes.h"

namespace Vela
{
    namespace
    {
        nvrhi::TextureHandle CreateCubeTexture(nvrhi::IDevice* device, uint32_t size, uint32_t mipLevels,
            nvrhi::Format format, const char* debugName)
        {
            nvrhi::TextureDesc desc;
            desc.width = size;
            desc.height = size;
            desc.dimension = nvrhi::TextureDimension::TextureCube;
            desc.arraySize = 6;
            desc.mipLevels = mipLevels;
            desc.format = format;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.initialState = nvrhi::ResourceStates::RenderTarget;
            desc.keepInitialState = true;
            desc.debugName = debugName;
            return device->createTexture(desc);
        }

        nvrhi::GraphicsPipelineHandle CreateFullscreenPipeline(nvrhi::IDevice* device, ShaderLibrary& shaders,
            const char* fragmentShader, nvrhi::IBindingLayout* bindingLayout, nvrhi::IFramebuffer* framebuffer,
            nvrhi::Format colorFormat)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = shaders.Get("Fullscreen", nvrhi::ShaderType::Vertex);
            desc.PS = shaders.Get(fragmentShader, nvrhi::ShaderType::Pixel);
            desc.bindingLayouts.push_back(bindingLayout);
            desc.renderState.depthStencilState.depthTestEnable = false;
            desc.renderState.depthStencilState.depthWriteEnable = false;
            desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;

            nvrhi::FramebufferInfo framebufferInfo;
            framebufferInfo.colorFormats.push_back(colorFormat);

            return device->createGraphicsPipeline(desc, framebufferInfo);
        }

        void RenderFace(nvrhi::ICommandList* commandList, nvrhi::ITexture* target, uint32_t mip, uint32_t face,
            uint32_t size, nvrhi::IGraphicsPipeline* pipeline, nvrhi::IBindingSet* bindingSet, const Vector4& params)
        {
            nvrhi::FramebufferDesc framebufferDesc;
            framebufferDesc.addColorAttachment(target, nvrhi::TextureSubresourceSet(mip, 1, face, 1));

            nvrhi::FramebufferHandle framebuffer = commandList->getDevice()->createFramebuffer(framebufferDesc);
            if (!framebuffer)
                return;

            nvrhi::GraphicsState state;
            state.pipeline = pipeline;
            state.framebuffer = framebuffer;
            state.viewport = nvrhi::ViewportState().addViewportAndScissorRect(nvrhi::Viewport(
                static_cast<float>(size), static_cast<float>(size)));
            state.bindings.push_back(bindingSet);

            commandList->setGraphicsState(state);

            PostConstants constants;
            constants.Params = params;
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->draw(nvrhi::DrawArguments().setVertexCount(3));
        }
    }

    IBLBuilder::IBLBuilder(nvrhi::IDevice* device, ShaderLibrary& shaders)
        : m_Device(device), m_Shaders(&shaders)
    {
    }

    bool IBLBuilder::Initialize()
    {
        const nvrhi::VulkanBindingOffsets directOffsets =
            nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0)
                .setConstantBufferOffset(0).setUnorderedAccessViewOffset(0);

        nvrhi::BindingLayoutDesc textureLayoutDesc;
        textureLayoutDesc.visibility = nvrhi::ShaderType::All;
        textureLayoutDesc.setBindingOffsets(directOffsets);
        textureLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
        textureLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));
        textureLayoutDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PostConstants)));
        m_TextureLayout = m_Device->createBindingLayout(textureLayoutDesc);

        nvrhi::BindingLayoutDesc cubeLayoutDesc = textureLayoutDesc;
        cubeLayoutDesc.setBindingOffsets(directOffsets);
        m_CubeLayout = m_Device->createBindingLayout(cubeLayoutDesc);

        nvrhi::BindingLayoutDesc pushOnlyDesc;
        pushOnlyDesc.visibility = nvrhi::ShaderType::All;
        pushOnlyDesc.setBindingOffsets(directOffsets);
        pushOnlyDesc.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PostConstants)));
        m_PushOnlyLayout = m_Device->createBindingLayout(pushOnlyDesc);

        nvrhi::SamplerDesc samplerDesc;
        samplerDesc.addressU = nvrhi::SamplerAddressMode::Clamp;
        samplerDesc.addressV = nvrhi::SamplerAddressMode::Clamp;
        samplerDesc.addressW = nvrhi::SamplerAddressMode::Clamp;
        samplerDesc.setAllFilters(true);
        m_Sampler = m_Device->createSampler(samplerDesc);

        return m_TextureLayout && m_CubeLayout && m_PushOnlyLayout && m_Sampler;
    }

    void IBLBuilder::ResetCachedPipelines()
    {
        m_EquirectPipeline = nullptr;
        m_IrradiancePipeline = nullptr;
        m_PrefilterPipeline = nullptr;
        m_BRDFPipeline = nullptr;
    }

    void IBLBuilder::Shutdown()
    {
        ResetCachedPipelines();
        m_Sampler = nullptr;
        m_TextureLayout = nullptr;
        m_CubeLayout = nullptr;
        m_PushOnlyLayout = nullptr;
    }

    nvrhi::TextureHandle IBLBuilder::UploadEquirectangular(nvrhi::ICommandList* commandList,
        const Ref<Texture2D>& equirectangular)
    {
        if (!equirectangular || !equirectangular->IsHDR || equirectangular->Pixels32F.empty())
            return nullptr;

        nvrhi::TextureDesc desc;
        desc.width = equirectangular->Width;
        desc.height = equirectangular->Height;
        desc.format = nvrhi::Format::RGBA16_FLOAT;
        desc.mipLevels = 1;
        desc.isShaderResource = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "EquirectangularHDR";

        nvrhi::TextureHandle texture = m_Device->createTexture(desc);
        if (!texture)
            return nullptr;

        std::vector<uint16_t> halfPixels(equirectangular->Pixels32F.size());
        for (size_t i = 0; i < halfPixels.size(); ++i)
            halfPixels[i] = FloatToHalf(equirectangular->Pixels32F[i]);

        const size_t rowPitch = static_cast<size_t>(equirectangular->Width) * 4 * sizeof(uint16_t);
        commandList->writeTexture(texture, 0, 0, halfPixels.data(), rowPitch);

        return texture;
    }

    IBLTextures IBLBuilder::Build(nvrhi::ICommandList* commandList, const Ref<Texture2D>& equirectangular)
    {
        IBLTextures result;
        if (!commandList || !equirectangular)
            return result;

        nvrhi::TextureHandle source = UploadEquirectangular(commandList, equirectangular);
        if (!source)
        {
            VELA_CORE_ERROR("Failed to upload the equirectangular HDR texture");
            return result;
        }

        result.Environment = CreateCubeTexture(m_Device, EnvironmentCubeSize, 1, nvrhi::Format::RGBA16_FLOAT,
            "EnvironmentCube");
        result.Irradiance = CreateCubeTexture(m_Device, IrradianceCubeSize, 1, nvrhi::Format::RGBA16_FLOAT,
            "IrradianceCube");
        result.Prefiltered = CreateCubeTexture(m_Device, PrefilteredCubeSize, PrefilteredMipCount,
            nvrhi::Format::RGBA16_FLOAT, "PrefilteredCube");

        nvrhi::TextureDesc lutDesc;
        lutDesc.width = BRDFLutSize;
        lutDesc.height = BRDFLutSize;
        lutDesc.format = nvrhi::Format::RGBA16_FLOAT;
        lutDesc.isRenderTarget = true;
        lutDesc.isShaderResource = true;
        lutDesc.initialState = nvrhi::ResourceStates::RenderTarget;
        lutDesc.keepInitialState = true;
        lutDesc.debugName = "BRDFLut";
        result.BRDFLut = m_Device->createTexture(lutDesc);

        if (!result.Environment || !result.Irradiance || !result.Prefiltered || !result.BRDFLut)
            return {};

        nvrhi::BindingSetDesc sourceSetDesc;
        sourceSetDesc.bindings = {
            nvrhi::BindingSetItem::Texture_SRV(0, source),
            nvrhi::BindingSetItem::Sampler(1, m_Sampler),
        };

        nvrhi::FramebufferDesc probeFramebufferDesc;
        probeFramebufferDesc.addColorAttachment(result.Environment, nvrhi::TextureSubresourceSet(0, 1, 0, 1));
        nvrhi::FramebufferHandle probeFramebuffer = m_Device->createFramebuffer(probeFramebufferDesc);

        if (!m_EquirectPipeline)
        {
            m_EquirectPipeline = CreateFullscreenPipeline(m_Device, *m_Shaders, "EquirectToCube", m_TextureLayout,
                probeFramebuffer, nvrhi::Format::RGBA16_FLOAT);
            m_IrradiancePipeline = CreateFullscreenPipeline(m_Device, *m_Shaders, "Irradiance", m_CubeLayout,
                probeFramebuffer, nvrhi::Format::RGBA16_FLOAT);
            m_PrefilterPipeline = CreateFullscreenPipeline(m_Device, *m_Shaders, "Prefilter", m_CubeLayout,
                probeFramebuffer, nvrhi::Format::RGBA16_FLOAT);

            nvrhi::FramebufferDesc lutFramebufferDesc;
            lutFramebufferDesc.addColorAttachment(result.BRDFLut);
            nvrhi::FramebufferHandle lutFramebuffer = m_Device->createFramebuffer(lutFramebufferDesc);
            m_BRDFPipeline = CreateFullscreenPipeline(m_Device, *m_Shaders, "BRDFLut", m_PushOnlyLayout,
                lutFramebuffer, nvrhi::Format::RGBA16_FLOAT);
        }

        if (!m_EquirectPipeline || !m_IrradiancePipeline || !m_PrefilterPipeline || !m_BRDFPipeline)
        {
            VELA_CORE_ERROR("Failed to create the IBL pipelines");
            return {};
        }

        nvrhi::BindingSetHandle equirectSet = m_Device->createBindingSet(sourceSetDesc, m_TextureLayout);

        commandList->beginMarker("IBL Generation");

        // Equirectangular -> environment cube.
        for (uint32_t face = 0; face < 6; ++face)
        {
            RenderFace(commandList, result.Environment, 0, face, EnvironmentCubeSize, m_EquirectPipeline,
                equirectSet, Vector4(static_cast<float>(face), static_cast<float>(EnvironmentCubeSize), 0.0f, 0.0f));
        }

        commandList->setTextureState(result.Environment, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);

        nvrhi::BindingSetDesc environmentSetDesc;
        environmentSetDesc.bindings = {
            nvrhi::BindingSetItem::Texture_SRV(0, result.Environment).setDimension(nvrhi::TextureDimension::TextureCube),
            nvrhi::BindingSetItem::Sampler(1, m_Sampler),
        };
        nvrhi::BindingSetHandle environmentSet = m_Device->createBindingSet(environmentSetDesc, m_CubeLayout);

        // Diffuse irradiance.
        for (uint32_t face = 0; face < 6; ++face)
        {
            RenderFace(commandList, result.Irradiance, 0, face, IrradianceCubeSize, m_IrradiancePipeline,
                environmentSet, Vector4(static_cast<float>(face), static_cast<float>(IrradianceCubeSize), 0.0f, 0.0f));
        }

        commandList->setTextureState(result.Irradiance, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);

        // Specular prefilter, one mip per roughness level.
        for (uint32_t mip = 0; mip < PrefilteredMipCount; ++mip)
        {
            const uint32_t mipSize = std::max(1u, PrefilteredCubeSize >> mip);
            const float roughness = static_cast<float>(mip) / static_cast<float>(PrefilteredMipCount - 1);

            for (uint32_t face = 0; face < 6; ++face)
            {
                RenderFace(commandList, result.Prefiltered, mip, face, mipSize, m_PrefilterPipeline, environmentSet,
                    Vector4(static_cast<float>(face), static_cast<float>(mipSize), roughness, 0.0f));
            }
        }

        commandList->setTextureState(result.Prefiltered, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);

        // BRDF integration LUT.
        nvrhi::FramebufferDesc lutFramebufferDesc;
        lutFramebufferDesc.addColorAttachment(result.BRDFLut);
        nvrhi::FramebufferHandle lutFramebuffer = m_Device->createFramebuffer(lutFramebufferDesc);

        nvrhi::GraphicsState lutState;
        lutState.pipeline = m_BRDFPipeline;
        lutState.framebuffer = lutFramebuffer;
        lutState.viewport = nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(BRDFLutSize), static_cast<float>(BRDFLutSize)));
        commandList->setGraphicsState(lutState);
        PostConstants lutConstants;
        lutConstants.Params = Vector4(static_cast<float>(BRDFLutSize), 0.0f, 0.0f, 0.0f);
        commandList->setPushConstants(&lutConstants, sizeof(lutConstants));
        commandList->draw(nvrhi::DrawArguments().setVertexCount(3));
        commandList->setTextureState(result.BRDFLut, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);

        commandList->endMarker();

        VELA_CORE_INFO("Generated IBL resources from a %ux%u HDR environment", equirectangular->Width,
            equirectangular->Height);
        return result;
    }
}
