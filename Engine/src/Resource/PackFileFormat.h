#pragma once

#include <array>
#include <cstdint>
#include <iosfwd>
#include <string>

namespace Himii
{
    namespace PackFileFormat
    {
        inline constexpr std::array<char, 4> Magic{'H', 'P', 'K', '2'};
        inline constexpr uint32_t Version = 2;
        // 文件头和索引整数按小端序逐字段编码，索引长度不含路径正文。
        inline constexpr uint64_t HeaderSize = 4 + 4 + 4 + 8 + 8;
        inline constexpr uint64_t FixedEntrySize = 2 + 8 + 8 + 8 + 1 + 4;

        enum class Compression : uint8_t { None = 0 };

        struct Header
        {
            uint32_t EntryCount = 0;
            uint64_t IndexOffset = HeaderSize;
            uint64_t DataOffset = HeaderSize;
        };

        struct Entry
        {
            uint64_t DataOffset = 0;
            uint64_t StoredSize = 0;
            uint64_t OriginalSize = 0;
            Compression Method = Compression::None;
            uint32_t Flags = 0;
        };

        /// 包内路径使用 UTF-8、正斜杠和相对路径，禁止空段及目录跳转。
        bool IsValidPath(const std::string& path);
        bool ReadHeader(std::istream& input, Header& header);
        bool WriteHeader(std::ostream& output, const Header& header);
        /// remaining 为索引区剩余字节数，读取路径前先检查边界。
        bool ReadEntry(std::istream& input, uint64_t remaining, std::string& path, Entry& entry);
        bool WriteEntry(std::ostream& output, const std::string& path, const Entry& entry);
    }
}
