#pragma once

#include "ProjectBuildPipeline.h"
#include <functional>

namespace Himii
{
    /// 配置按项目独立保存。构建前由编辑器负责保存当前场景和资产。
    class BuildSettingsPanel
    {
    public:
        void Open();
        void Reset();
        void OnImGuiRender(const std::function<bool(const std::filesystem::path&, std::string&)>& saveProject);
        /// 每帧调用，任务结束时返回可写入控制台的消息。
        std::string Update();

    private:
        void Load();
        bool Save();
        void DrawProfile(BuildProfile& profile);
        void DrawBuildProgress();
        void AddProfile(bool duplicate);

        bool m_Open = false;
        bool m_RequestFocus = false;
        bool m_Loaded = false;
        bool m_RunAfterBuild = false;
        std::string m_PendingBuildMessage;
        BuildTarget m_CheckedTarget = BuildTarget::Windows;
        double m_NextTemplateCheck = 0.0;
        std::string m_TemplateError;
        size_t m_Selected = 0;
        std::vector<BuildProfile> m_Profiles;
        std::vector<std::string> m_Scenes;
        std::string m_Status;
        ProjectBuildPipelineProgress m_Progress;
    };
}
