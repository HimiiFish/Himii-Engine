#pragma once

#include "EngineCore/Core/ConsoleLog.h"

#include <array>
#include <map>
#include <vector>

namespace Himii
{
    class ConsolePanel
    {
    public:
        void OnImGuiRender(bool *open);

        /// 编辑器在实际启动相应操作前调用，关闭面板时仍遵循清空选项。
        void OnPlayStarted();
        void OnBuildStarted();
        void OnRecompileStarted();
        /// 记录当前项目构建阶段，供 Build Output 查看。
        void RecordBuildStage(const std::string& stage);

    private:
        struct Row
        {
            size_t Index;
            size_t Count;
        };

        void DrawToolbar();
        void DrawMessages();
        void DrawDetails();
        void DrawBuildOutput();
        void UpdateRows();
        void Clear();
        void CopyVisible() const;

        std::deque<ConsoleLogEntry> m_Entries;
        std::vector<Row> m_Rows;
        std::map<std::string, bool> m_Sources;
        std::map<std::string, bool> m_Categories;
        std::array<bool, 3> m_Levels{true, true, true};
        std::array<size_t, 3> m_Counts{};
        std::array<char, 256> m_Search{};
        uint64_t m_Selected = 0;
        uint64_t m_BuildRevision = 0;
        int m_ExitCode = -1;
        std::string m_Output;
        std::vector<size_t> m_OutputLines;
        std::string m_ProjectStages;
        std::string m_LastStage;
        float m_DetailHeight = 110.0f;
        bool m_ClearOnPlay = true;
        bool m_ClearOnBuild = false;
        bool m_ClearOnRecompile = false;
        bool m_Collapse = false;
        bool m_AutoScroll = true;
        bool m_ShowTime = true;
        bool m_ShowSource = false;
        bool m_ShowEngineDetails = false;
        bool m_NewMessages = false;
        bool m_OpenOutput = false;
        bool m_Dirty = true;
    };
}
