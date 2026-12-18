#pragma once

#include "EngineCore/Core/Log.h"

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace Himii
{
    struct ConsoleLogEntry
    {
        LogLevel Level = LogLevel::Info;
        std::string Message;
        std::string Source;
        float Timestamp = 0.0f;
        uint64_t Sequence = 0;
        std::string Category;
        std::string File;
        int Line = 0;
    };

    class ConsoleLog
    {
    public:
        static constexpr size_t MaxEntries = 2000;

        /// 文件位置可省略。序号在写入时分配，清空后仍保持递增。
        static void Push(LogLevel level, const std::string& message, const std::string& source,
                         const std::string& category = "General", const std::string& file = {}, int line = 0);
        static std::vector<ConsoleLogEntry> GetEntries();
        /// 同步调用方持有的只读副本，仅复制新增记录并移除过期记录，返回内容是否变化。
        static bool Synchronize(std::deque<ConsoleLogEntry>& entries);
        static void Clear();

    private:
        static std::deque<ConsoleLogEntry> s_Entries;
        static uint64_t s_NextSequence;
        static std::mutex s_Mutex;
    };
}
