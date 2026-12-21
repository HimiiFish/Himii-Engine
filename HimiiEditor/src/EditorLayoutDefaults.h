#pragma once

#include "imgui.h"

#include <filesystem>

namespace Himii
{
    /// 编辑器首次启动（无本地 editor_layout.ini）时，用 DockBuilder 建立默认停靠布局。
    namespace EditorLayoutDefaults
    {
        /// 与主编辑器 Properties 停靠区域共用的属性栏宽度下限。
        inline constexpr float MinimumInspectorWidth = 370.0f;
        inline constexpr float MinimumPreviewWidth = 120.0f;

        /// 限制独立属性窗口的宽度，保留原有高度限制。
        void ConstrainInspectorWindow();

        /// 在 Begin 之前为带预览的双栏编辑器预留属性栏、分隔线和窗口内边距。
        void ConstrainSplitEditor();

        /// 开始可调整列宽的属性和预览表格，成功后由调用方调用 EndTable。
        bool BeginInspectorSplit(const char* identifier, float initialWidth);

        std::filesystem::path GetEditorLayoutIniPath();

        /// 在 ImGui::DockSpace 之后调用；若用户已有含 [Docking] 的 layout ini 则不做任何事。
        void ApplyDefaultDockLayoutIfNeeded(ImGuiID dockspace_id);
    }
}
