#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace Himii
{
    class ProjectSettingsPanel
    {
    public:
        /// 修改当前项目配置，保存时使用打开该项目的工程文件路径。
        void OnImGuiRender(bool* open, const std::filesystem::path& projectFile);
        /// 切换项目时清除页面状态。
        void Reset() { m_Page = 0; m_Search[0] = 0; m_Status.clear(); m_Scenes.clear(); m_Icons.clear(); m_SearchNames.clear(); }

    private:
        int m_Page = 0;
        char m_Search[128]{};
        std::string m_Status;
        std::vector<std::filesystem::path> m_Scenes;
        std::vector<std::string> m_Icons;
        std::vector<std::string> m_SearchNames;
        void DrawGeneral();
    };
}
