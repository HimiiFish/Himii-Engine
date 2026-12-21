#pragma once

#include "Module/Script/ScriptIDE.h"
#include <future>

namespace Himii
{
    class EditorPreferencesPanel
    {
    public:
        /// 从脚本菜单或启动失败提示进入外部工具页。
        void ShowExternalTools() { m_Page = 1; m_Search[0] = 0; }
        void OnImGuiRender(bool* pOpen);

    private:
        std::future<std::string> m_EnvironmentQuery;
        std::string m_Environment;
        std::string m_Status;
        bool m_ProjectScope = false;
        int m_Page = 0;
        char m_Search[128]{};
        void DrawExternalTools();
        void DrawEnvironment();
        void RefreshEnvironment();
    };
}
