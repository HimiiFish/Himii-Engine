#pragma once

#include "IEditorCommand.h"
#include "EngineCore/Core/Core.h"
#include <vector>

namespace Himii
{
    class EditorCommandHistory
    {
    public:
        explicit EditorCommandHistory(size_t maximumDepth = 50);

        void Execute(Scope<IEditorCommand> command);
        bool Undo();
        bool Redo();
        void Clear();

        /// 游标表示当前已执行的操作数，后续条目按重做顺序排列。
        size_t GetCursor() const { return m_UndoStack.size(); }
        size_t GetCount() const { return GetCursor() + m_RedoStack.size(); }
        /// 返回指定操作的名称，仅在历史内容未变化时有效。
        const std::string& GetDescription(size_t index) const;

        bool CanUndo() const { return !m_UndoStack.empty(); }
        bool CanRedo() const { return !m_RedoStack.empty(); }

    private:
        size_t m_MaximumDepth;
        std::vector<Scope<IEditorCommand>> m_UndoStack;
        std::vector<Scope<IEditorCommand>> m_RedoStack;
    };
}
