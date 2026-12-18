#include "Hepch.h"
#include "ConsoleLog.h"

#include <chrono>

namespace Himii
{
    std::deque<ConsoleLogEntry> ConsoleLog::s_Entries;
    uint64_t ConsoleLog::s_NextSequence = 1;
    std::mutex ConsoleLog::s_Mutex;

    static float GetTimestamp()
    {
        using clock = std::chrono::steady_clock;
        static const auto start = clock::now();
        const auto now = clock::now();
        return std::chrono::duration<float>(now - start).count();
    }

    void ConsoleLog::Push(LogLevel level, const std::string& message, const std::string& source,
                          const std::string& category, const std::string& file, int line)
    {
        std::lock_guard<std::mutex> lock(s_Mutex);

        if (s_Entries.size() >= MaxEntries)
            s_Entries.pop_front();

        s_Entries.push_back({level, message, source, GetTimestamp(), s_NextSequence++, category, file, line});
    }

    std::vector<ConsoleLogEntry> ConsoleLog::GetEntries()
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        return {s_Entries.begin(), s_Entries.end()};
    }

    bool ConsoleLog::Synchronize(std::deque<ConsoleLogEntry>& entries)
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        if (s_Entries.empty())
        {
            const bool changed = !entries.empty();
            entries.clear();
            return changed;
        }
        if (!entries.empty() && entries.back().Sequence == s_Entries.back().Sequence)
            return false;

        while (!entries.empty() && entries.front().Sequence < s_Entries.front().Sequence)
            entries.pop_front();
        entries.insert(entries.end(), s_Entries.begin() + entries.size(), s_Entries.end());
        return true;
    }

    void ConsoleLog::Clear()
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        s_Entries.clear();
    }
}
