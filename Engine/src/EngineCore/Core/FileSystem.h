#pragma once

#include "EngineCore/Core/Core.h"
#include <istream>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Himii
{
    class FileSystem
    {
    public:
        static void Init(const std::filesystem::path &engineContentRoot, const std::filesystem::path &executableDirectory,
                         bool preferLooseFiles);
        static void Shutdown();

        static const std::filesystem::path &GetEngineContentRoot();
        static const std::filesystem::path &GetExecutableDirectory();
        static std::filesystem::path GetWritableCacheRoot();

        /// Runtime 在加载项目之前挂载。挂载后项目读取仅接受发布目录内的逻辑路径。
        static bool MountGamePackage();
        static bool HasGamePackage();
        static bool ProjectFileExists(const std::filesystem::path& path);
        /// 返回独立的顺序读取流，失败时返回空指针。编辑器直接打开源文件。
        static Scope<std::istream> OpenProjectFile(const std::filesystem::path& path);
        static std::optional<std::vector<uint8_t>> ReadProjectBytes(const std::filesystem::path& path);
        /// 仅供依赖磁盘路径的加载器使用，返回路径有效期至 Shutdown。
        static std::filesystem::path MaterializeProjectFile(const std::filesystem::path& path);

        static bool Exists(const std::string &relativePath);
        static std::optional<std::vector<uint8_t>> ReadBytes(const std::string &relativePath);
        static std::string ReadText(const std::string &relativePath);

        /// Returns a path on disk for APIs that require a filesystem path (fonts, icons).
        /// Writes pack entries to a temp file when needed.
        static std::filesystem::path MaterializeLooseFile(const std::string &relativePath);

    private:
        static std::string NormalizeRelativePath(std::string relativePath);
        static std::optional<std::vector<uint8_t>> ReadLooseBytes(const std::string &relativePath);
    };
}
