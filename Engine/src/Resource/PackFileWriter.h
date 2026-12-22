#pragma once

#include <filesystem>
#include <functional>
#include <cstdint>
#include <string>
#include <vector>

namespace Himii
{
    class PackFileWriter
    {
    public:
        struct PackInputEntry
        {
            std::string RelativePath;
            std::filesystem::path SourcePath;
        };

        /// 在写入线程中报告已写入和总数据字节数，不含索引。
        using ProgressCallback = std::function<void(uint64_t, uint64_t)>;

        /// 按包内路径排序后分块读取源文件。调用方须在写入期间保持源文件不变。
        /// 失败时返回错误说明，输出文件仅在写入完成后替换。
        static bool Write(const std::filesystem::path& outputPath,
                          const std::vector<PackInputEntry>& entries, std::string& errorMessage,
                          const ProgressCallback& progress = {});
    };
}
