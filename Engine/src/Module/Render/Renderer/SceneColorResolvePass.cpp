#include "Hepch.h"
#include "Module/Render/Renderer/SceneColorResolvePass.h"
#include "Module/Render/RenderCore/Framebuffer.h"
#include "Module/Render/RenderCore/Shader.h"
#include "Module/Render/RenderCore/Texture.h"
#include "Module/Render/RenderCore/UniformBuffer.h"
#include "Module/Render/RenderCore/VertexArray.h"
#include "Module/Render/RHI/RenderCommand.h"
#include "Module/Render/RHI/RHI.h"

#include <algorithm>
#include <glm/glm.hpp>

namespace Himii
{
    namespace
    {
        struct SceneColorResolveUniformsData
        {
            glm::vec4 ExposureParameters{1.0f, 0.0f, 0.0f, 0.0f};
            glm::uvec4 SelectionParameters{};
        };

        struct SceneColorResolvePassData
        {
            Ref<Shader> ResolveShader;
            Ref<VertexArray> FullscreenVertexArray;
            Ref<UniformBuffer> ResolveUniformBuffer;
            Ref<Texture2D> SelectionTexture;
            std::vector<uint32_t> CachedSelection;
            bool Initialized = false;
        };

        SceneColorResolvePassData &GetSceneColorResolvePassData()
        {
            static SceneColorResolvePassData data;
            return data;
        }

        void BindSelection(SceneColorResolvePassData &data, const std::vector<uint32_t> &selection,
                           SceneColorResolveUniformsData &uniforms)
        {
            uniforms.SelectionParameters.x = static_cast<uint32_t>(selection.size());
            uniforms.SelectionParameters.y = selection.back();
            if (selection.size() == 1)
                return;

            // 只在选择变化时上传排序后的标识，避免按实体编号分配稀疏纹理。
            if (data.CachedSelection != selection)
            {
                auto identifiers = selection;
                std::sort(identifiers.begin(), identifiers.end());
                const uint32_t width = std::min(1024u, uniforms.SelectionParameters.x);
                const uint32_t height = (uniforms.SelectionParameters.x + width - 1) / width;
                if (!data.SelectionTexture || data.SelectionTexture->GetWidth() != width
                    || data.SelectionTexture->GetHeight() != height)
                {
                    TextureSpecification specification;
                    specification.Width = width;
                    specification.Height = height;
                    specification.UseLinearFiltering = false;
                    data.SelectionTexture = Texture2D::Create(specification);
                }
                std::vector<uint8_t> bytes(width * height * 4);
                for (size_t index = 0; index < identifiers.size(); ++index)
                    for (unsigned channel = 0; channel < 4; ++channel)
                        bytes[index * 4 + channel] = static_cast<uint8_t>(identifiers[index] >> (8 * channel));
                data.SelectionTexture->SetData(bytes.data(), static_cast<uint32_t>(bytes.size()));
                data.CachedSelection = selection;
            }
            data.SelectionTexture->Bind(2);
        }
    }

    SceneColorResolveEncoding SceneColorResolvePass::SelectEncoding(bool projectIsTwoDimensional,
                                                                    bool cameraIsOrthographic)
    {
        if (projectIsTwoDimensional || cameraIsOrthographic)
            return SceneColorResolveEncoding::DisplayReferred;
        return SceneColorResolveEncoding::SceneReferredFilmic;
    }

    float SceneColorResolvePass::ClampExposure(float exposure)
    {
        return std::max(exposure, 0.001f);
    }

    void SceneColorResolvePass::Init()
    {
        SceneColorResolvePassData &data = GetSceneColorResolvePassData();
        if (data.Initialized)
            return;

        data.ResolveShader = Shader::Create("assets/shaders/SceneColorResolve.glsl");
        data.FullscreenVertexArray = VertexArray::Create();
        data.ResolveUniformBuffer =
                UniformBuffer::Create(sizeof(SceneColorResolveUniformsData), 5);
        data.Initialized = true;
    }

    void SceneColorResolvePass::Shutdown()
    {
        SceneColorResolvePassData &data = GetSceneColorResolvePassData();
        data.ResolveShader.reset();
        data.FullscreenVertexArray.reset();
        data.ResolveUniformBuffer.reset();
        data.SelectionTexture.reset();
        data.CachedSelection.clear();
        data.Initialized = false;
    }

    void SceneColorResolvePass::Resolve(const Ref<Framebuffer> &sourceFramebuffer, float exposure,
                                       SceneColorResolveEncoding encoding, const std::vector<uint32_t> &selection)
    {
        if (!sourceFramebuffer)
            return;

        SceneColorResolvePassData &data = GetSceneColorResolvePassData();
        if (!data.Initialized)
            Init();
        if (!data.ResolveShader || !data.ResolveShader->IsValid() || !data.FullscreenVertexArray
            || !data.ResolveUniformBuffer)
            return;

        RenderCommand::SetDepthTest(false);
        RenderCommand::SetDepthMask(false);
        RenderCommand::SetCullMode(RHI::CullMode::None);

        SceneColorResolveUniformsData uniforms{};
        uniforms.ExposureParameters.x = ClampExposure(exposure);
        uniforms.ExposureParameters.y =
                encoding == SceneColorResolveEncoding::SceneReferredFilmic ? 1.0f : 0.0f;
        if (!selection.empty())
        {
            sourceFramebuffer->BindColorAttachment(1, 1);
            BindSelection(data, selection, uniforms);
        }
        data.ResolveUniformBuffer->SetData(&uniforms, sizeof(SceneColorResolveUniformsData));
        data.ResolveUniformBuffer->Bind();

        data.ResolveShader->Bind();
        sourceFramebuffer->BindColorAttachment(0, 0);

        data.FullscreenVertexArray->Bind();
        RenderCommand::DrawArrays(data.FullscreenVertexArray, 3);

        RenderCommand::SetCullMode(RHI::CullMode::Back);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthTest(true);
    }
}
