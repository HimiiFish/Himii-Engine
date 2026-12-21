#pragma once

#include "EngineCore/Core/Core.h"
#include "EditorLayoutDefaults.h"
#include "Resource/Asset.h"
#include "Module/Render/Renderer/OrthographicCamera.h"
#include "Module/Render/RenderCore/Framebuffer.h"
#include "Module/Particle/ParticleEmitterAsset.h"
#include "Module/Particle/ParticleSystem.h"

#include <glm/glm.hpp>

namespace Himii
{
    class ParticleEmitterEditorPanel
    {
    public:
        static constexpr float MinPropertiesPanelWidth = EditorLayoutDefaults::MinimumInspectorWidth;
        static constexpr float MinPreviewWidth = EditorLayoutDefaults::MinimumPreviewWidth;

        ParticleEmitterEditorPanel();

        void OnImGuiRender(bool& isOpen);
        void Open(AssetHandle emitterHandle);

    private:
        void LoadAsset();
        void UpdatePreview(float deltaTime);
        void RenderPreview();
        void UI_Properties();
        void SaveAsset();

        Ref<Framebuffer> m_Framebuffer;
        OrthographicCamera m_Camera;
        glm::vec2 m_PreviewSize{ 320.0f, 240.0f };

        AssetHandle m_EmitterHandle = 0;
        Ref<ParticleEmitterAsset> m_Asset;

        ParticleSystem m_PreviewParticleSystem{ 5000 };
        bool m_PreviewPlaying = true;
        float m_PreviewAccumulator = 0.0f;

        // 可拖拽分割：右侧属性面板宽度，用于调整预览与属性区比例
        float m_PropertiesPanelWidth = MinPropertiesPanelWidth;
    };
}
