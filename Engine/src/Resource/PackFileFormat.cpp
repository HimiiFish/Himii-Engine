#include "Resource/PackFileFormat.h"

#include <istream>
#include <limits>
#include <ostream>
#include <string_view>

namespace Himii::PackFileFormat
{
    namespace
    {
        template<typename Integer>
        bool ReadInteger(std::istream& input, Integer& value)
        {
            unsigned char bytes[sizeof(Integer)];
            if (!input.read(reinterpret_cast<char*>(bytes), sizeof(bytes)))
                return false;
            uint64_t result = 0;
            for (size_t index = 0; index < sizeof(bytes); ++index)
                result |= static_cast<uint64_t>(bytes[index]) << (8 * index);
            value = static_cast<Integer>(result);
            return true;
        }

        template<typename Integer>
        bool WriteInteger(std::ostream& output, Integer value)
        {
            unsigned char bytes[sizeof(Integer)];
            for (size_t index = 0; index < sizeof(bytes); ++index)
                bytes[index] = static_cast<unsigned char>(value >> (8 * index));
            return static_cast<bool>(output.write(reinterpret_cast<const char*>(bytes), sizeof(bytes)));
        }

        bool IsValidUtf8(std::string_view text)
        {
            while (!text.empty())
            {
                const auto first = static_cast<uint8_t>(text.front());
                text.remove_prefix(1);
                if (first < 0x80)
                    continue;
                if (first < 0xc2 || first > 0xf4)
                    return false;
                const size_t count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
                if (text.size() < count)
                    return false;
                // 排除过长编码、代理码点和超出 Unicode 范围的码点。
                const auto second = static_cast<uint8_t>(text.front());
                if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0)
                    || (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90))
                    return false;
                for (size_t index = 0; index < count; ++index)
                    if ((static_cast<uint8_t>(text[index]) & 0xc0) != 0x80)
                        return false;
                text.remove_prefix(count);
            }
            return true;
        }
    }

    bool IsValidPath(const std::string& path)
    {
        if (path.empty() || path.size() > std::numeric_limits<uint16_t>::max()
            || path.find_first_of("\\:") != std::string::npos || path.find('\0') != std::string::npos
            || !IsValidUtf8(path))
            return false;
        std::string_view remaining(path);
        for (;;)
        {
            const auto separator = remaining.find('/');
            const auto segment = remaining.substr(0, separator);
            if (segment.empty() || segment == "." || segment == "..")
                return false;
            if (separator == std::string_view::npos)
                return true;
            remaining.remove_prefix(separator + 1);
        }
    }

    bool ReadHeader(std::istream& input, Header& header)
    {
        std::array<char, 4> magic{};
        uint32_t version = 0;
        return input.read(magic.data(), magic.size()) && magic == Magic
            && ReadInteger(input, version) && version == Version
            && ReadInteger(input, header.EntryCount) && ReadInteger(input, header.IndexOffset)
            && ReadInteger(input, header.DataOffset);
    }

    bool WriteHeader(std::ostream& output, const Header& header)
    {
        return output.write(Magic.data(), Magic.size()) && WriteInteger(output, Version)
            && WriteInteger(output, header.EntryCount) && WriteInteger(output, header.IndexOffset)
            && WriteInteger(output, header.DataOffset);
    }

    bool ReadEntry(std::istream& input, uint64_t remaining, std::string& path, Entry& entry)
    {
        uint16_t length = 0;
        uint8_t method = 0;
        if (remaining < FixedEntrySize || !ReadInteger(input, length) || length == 0
            || length > remaining - FixedEntrySize)
            return false;
        path.resize(length);
        if (!input.read(path.data(), length) || !IsValidPath(path)
            || !ReadInteger(input, entry.DataOffset) || !ReadInteger(input, entry.StoredSize)
            || !ReadInteger(input, entry.OriginalSize) || !ReadInteger(input, method)
            || !ReadInteger(input, entry.Flags))
            return false;
        entry.Method = static_cast<Compression>(method);
        return entry.Method == Compression::None && entry.Flags == 0 && entry.StoredSize == entry.OriginalSize;
    }

    bool WriteEntry(std::ostream& output, const std::string& path, const Entry& entry)
    {
        return IsValidPath(path) && WriteInteger(output, static_cast<uint16_t>(path.size()))
            && output.write(path.data(), path.size()) && WriteInteger(output, entry.DataOffset)
            && WriteInteger(output, entry.StoredSize) && WriteInteger(output, entry.OriginalSize)
            && WriteInteger(output, static_cast<uint8_t>(entry.Method)) && WriteInteger(output, entry.Flags);
    }
}
