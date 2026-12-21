#include "Hepch.h"
#include "FileWatcher.h"

namespace Himii
{
    void FileWatcher::Watch(const std::filesystem::path& directory, ChangeCallback onChanged, float debounceSeconds)
    {
        m_WatchPath = directory;
        m_WatchSingleFile = false;
        m_Callback = std::move(onChanged);
        m_DebounceSeconds = debounceSeconds;
        m_FileTimes.clear();
        m_Dirty = false;
        m_PendingChange = false;
        m_DebounceTimer = 0.0f;
        m_ScanAccumulator = s_ScanInterval;
        m_Initialized = false;

        ScanDirectory();
    }

    void FileWatcher::WatchFile(const std::filesystem::path& filePath, ChangeCallback onChanged, float debounceSeconds)
    {
        m_WatchPath = filePath;
        m_WatchSingleFile = true;
        m_Callback = std::move(onChanged);
        m_DebounceSeconds = debounceSeconds;
        m_FileTimes.clear();
        m_Dirty = false;
        m_PendingChange = false;
        m_DebounceTimer = 0.0f;
        m_ScanAccumulator = s_ScanInterval;
        m_Initialized = false;

        ScanDirectory();
    }

    void FileWatcher::Clear()
    {
        m_WatchPath.clear();
        m_WatchSingleFile = false;
        m_Callback = nullptr;
        m_FileTimes.clear();
        m_Dirty = false;
        m_PendingChange = false;
        m_Initialized = false;
    }

    void FileWatcher::Update(float deltaSeconds)
    {
        if (m_WatchPath.empty())
            return;

        m_ScanAccumulator += deltaSeconds;
        if (m_ScanAccumulator >= s_ScanInterval)
        {
            m_ScanAccumulator = 0.0f;
            ScanDirectory();
        }

        if (m_Dirty)
        {
            m_DebounceTimer += deltaSeconds;
            if (m_DebounceTimer >= m_DebounceSeconds)
            {
                m_Dirty = false;
                m_DebounceTimer = 0.0f;
                m_PendingChange = true;
                if (m_Callback)
                    m_Callback();
            }
        }
    }

    void FileWatcher::ScanDirectory()
    {
        std::unordered_map<std::string, std::filesystem::file_time_type> current;
        std::error_code error;
        auto record = [&](const std::filesystem::path& path)
        {
            auto time = std::filesystem::last_write_time(path, error);
            if (!error)
                current.emplace(path.u8string(), time);
        };
        if (std::filesystem::exists(m_WatchPath, error))
        {
            if (m_WatchSingleFile)
                record(m_WatchPath);
            else
            {
                std::filesystem::recursive_directory_iterator iterator(m_WatchPath, error), end;
                for (; !error && iterator != end; iterator.increment(error))
                {
                    if (iterator->path().extension() != ".cs")
                        continue;
                    if (iterator->is_regular_file(error))
                        record(iterator->path());
                    if (error)
                        break;
                }
            }
        }
        // 保存时编辑器可能先写临时文件再替换原文件。遍历中断时保留完整的上一次记录。
        if (error)
            return;
        const bool changed = m_Initialized && current != m_FileTimes;
        m_FileTimes = std::move(current);
        m_Initialized = true;

        if (changed)
        {
            m_Dirty = true;
            m_DebounceTimer = 0.0f;
        }
    }
}
