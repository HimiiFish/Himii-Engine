#pragma once

#include <string>

namespace Himii
{
    class IEditorCommand
    {
    public:
        virtual ~IEditorCommand() = default;

        /// 历史面板显示的操作名称，组合命令可在提交前指定具体用途。
        std::string Description;

        virtual void Execute() = 0;
        virtual void Undo() = 0;

        /// 连续同类操作可合并（例如拖拽 Transform）
        virtual bool TryMerge(const IEditorCommand& other)
        {
            (void)other;
            return false;
        }
    };
}
