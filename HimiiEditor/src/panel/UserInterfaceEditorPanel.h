#pragma once

#include "EngineCore/Core/Core.h"
#include "Resource/Asset.h"
#include <vector>

namespace Himii
{
    class ContentBrowserPanel;

    /// 每份界面文档拥有独立的实体树、选择、撤销历史和停靠区域。
    class UserInterfaceEditorPanel
    {
    public:
        /// 已打开的资产只切换焦点，不覆盖未保存的编辑。
        void Open(AssetHandle handle);
        void OnImGuiRender(ContentBrowserPanel& browser);
        /// 包含内部面板获得键盘焦点的情况。
        bool HasFocus() const { return m_Focused; }
        bool HasChanges() const;
        /// 任意文档写入失败时保留未保存状态并阻止继续关闭。
        bool SaveAll();
        void Reset();

    private:
        struct Document;
        std::vector<Ref<Document>> m_Documents;
        bool m_Focused = false;
        bool m_LoadFailed = false;
    };
}
