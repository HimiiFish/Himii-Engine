#pragma once

#include "Resource/PackFileFormat.h"
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace Himii
{
    /// 打开时仅加载索引。读取期间调用方须保持包文件不变，不得同时关闭或重新打开。
    class PackFileReader
    {
    public:
        /// 打开失败时清空索引，拒绝不支持的版本、编码方式和越界条目。
        bool Open(const std::filesystem::path& packFilePath);
        void Close();
        bool IsOpen() const { return !m_PackFilePath.empty(); }
        bool HasEntry(const std::string& relativePath) const;
        /// 按需读取单个条目，失败时输出为空。
        bool ReadEntry(const std::string& relativePath, std::vector<uint8_t>& output) const;
        static std::string NormalizeRelativePath(std::string relativePath);

    private:
        std::filesystem::path m_PackFilePath;
        uint64_t m_DataSectionBase = 0;
        std::unordered_map<std::string, PackFileFormat::Entry> m_Entries;
    };
}
