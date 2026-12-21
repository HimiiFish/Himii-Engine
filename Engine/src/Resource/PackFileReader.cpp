#include "Resource/PackFileReader.h"

#include <algorithm>
#include <fstream>
#include <limits>

namespace Himii
{
    std::string PackFileReader::NormalizeRelativePath(std::string relativePath)
    {
        std::replace(relativePath.begin(), relativePath.end(), '\\', '/');
        return relativePath;
    }

    bool PackFileReader::Open(const std::filesystem::path& packFilePath)
    {
        Close();
        std::ifstream input(packFilePath, std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(input.tellg());
        if (length < 0 || !input.seekg(0))
            return false;
        const auto fileSize = static_cast<uint64_t>(length);
        PackFileFormat::Header header;
        if (!PackFileFormat::ReadHeader(input, header) || header.EntryCount == 0
            || header.IndexOffset != PackFileFormat::HeaderSize || header.DataOffset < header.IndexOffset
            || header.DataOffset > fileSize)
            return false;

        uint64_t remaining = header.DataOffset - header.IndexOffset;
        if (header.EntryCount > remaining / (PackFileFormat::FixedEntrySize + 1))
            return false;
        const uint64_t dataSize = fileSize - header.DataOffset;
        uint64_t nextOffset = 0;
        decltype(m_Entries) entries;
        for (uint32_t index = 0; index < header.EntryCount; ++index)
        {
            std::string path;
            PackFileFormat::Entry entry;
            // 索引顺序与连续数据区一致，允许空文件共享下一条目的起点。
            if (!PackFileFormat::ReadEntry(input, remaining, path, entry)
                || entry.DataOffset != nextOffset || entry.StoredSize > dataSize - nextOffset)
                return false;
            remaining -= PackFileFormat::FixedEntrySize + path.size();
            nextOffset += entry.StoredSize;
            if (!entries.emplace(std::move(path), entry).second)
                return false;
        }
        if (remaining != 0 || nextOffset != dataSize)
            return false;
        m_PackFilePath = packFilePath;
        m_DataSectionBase = header.DataOffset;
        m_Entries = std::move(entries);
        return true;
    }

    void PackFileReader::Close()
    {
        m_PackFilePath.clear();
        m_DataSectionBase = 0;
        m_Entries.clear();
    }

    bool PackFileReader::HasEntry(const std::string& relativePath) const
    {
        return m_Entries.count(NormalizeRelativePath(relativePath)) != 0;
    }

    bool PackFileReader::ReadEntry(const std::string& relativePath, std::vector<uint8_t>& output) const
    {
        output.clear();
        const auto iterator = m_Entries.find(NormalizeRelativePath(relativePath));
        if (iterator == m_Entries.end())
            return false;
        const auto& entry = iterator->second;
        if (entry.StoredSize > output.max_size()
            || entry.StoredSize > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max()))
            return false;
        std::ifstream input(m_PackFilePath, std::ios::binary);
        if (!input.seekg(static_cast<std::streamoff>(m_DataSectionBase + entry.DataOffset)))
            return false;
        output.resize(static_cast<size_t>(entry.StoredSize));
        if (!output.empty() && !input.read(reinterpret_cast<char*>(output.data()),
                                           static_cast<std::streamsize>(output.size())))
        {
            output.clear();
            return false;
        }
        return true;
    }
}
