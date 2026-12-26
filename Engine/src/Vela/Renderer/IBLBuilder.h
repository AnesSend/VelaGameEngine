#pragma once

#include "Vela/Asset/Asset.h"
#include "Vela/Renderer/ShaderLibrary.h"

#include <nvrhi/nvrhi.h>

namespace Vela
{
    struct IBLTextures
    {
        nvrhi::TextureHandle Environment;   // prefiltered source, full resolution
        nvrhi::TextureHandle Irradiance;    // diffuse convolution
        nvrhi::TextureHandle Prefiltered;   // specular convolution, one mip per roughness
        nvrhi::TextureHandle BRDFLut;       // split-sum integration LUT
    };

    // Generates the image based lighting resources from an equirectangular HDR
    // texture. Every pass uses a fullscreen triangle and writes one cube face at
    // a time so no compute shaders are required.
    class IBLBuilder
    {
    public:
        IBLBuilder(nvrhi::IDevice* device, ShaderLibrary& shaders);

        bool Initialize();
        void Shutdown();

        IBLTextures Build(nvrhi::ICommandList* commandList, const Ref<Texture2D>& equirectangular);
        void ResetCachedPipelines();

    private:
        nvrhi::TextureHandle UploadEquirectangular(nvrhi::ICommandList* commandList,
            const Ref<Texture2D>& equirectangular);

        nvrhi::IDevice* m_Device = nullptr;
        ShaderLibrary* m_Shaders = nullptr;

        nvrhi::BindingLayoutHandle m_TextureLayout;
        nvrhi::BindingLayoutHandle m_CubeLayout;
        nvrhi::BindingLayoutHandle m_PushOnlyLayout;
        nvrhi::SamplerHandle m_Sampler;

        nvrhi::GraphicsPipelineHandle m_EquirectPipeline;
        nvrhi::GraphicsPipelineHandle m_IrradiancePipeline;
        nvrhi::GraphicsPipelineHandle m_PrefilterPipeline;
        nvrhi::GraphicsPipelineHandle m_BRDFPipeline;
    };
}
