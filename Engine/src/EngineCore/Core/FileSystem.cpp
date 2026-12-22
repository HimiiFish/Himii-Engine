#include "Hepch.h"
#include "EngineCore/Core/FileSystem.h"

#include "Resource/PackFileReader.h"
#include "EngineCore/Core/Log.h"

#include <fstream>
#include <mutex>
#include <random>
#include "Project/GamePackageLayout.h"

namespace Himii
{
    namespace
    {
        std::filesystem::path s_EngineContentRoot;
        std::filesystem::path s_ExecutableDirectory;
        bool s_PreferLooseFiles = true;
        PackFileReader s_PackFileReader;
        PackFileReader s_GamePackage;
        std::filesystem::path s_GameTemporaryDirectory;
        std::mutex s_MaterializationMutex;

        std::string GameEntryPath(const std::filesystem::path& path)
        {
            const auto relative = path.is_absolute() ? path.lexically_relative(s_ExecutableDirectory) : path;
            const auto name = relative.generic_u8string();
            if (!PackFileFormat::IsValidPath(name))
                return {};
            if (name != GamePackageLayout::Registry && *relative.begin() != GamePackageLayout::Assets)
                return {};
            return name;
        }

        // 字节数组与流同寿命，二进制模型可直接从条目内存顺序读取。
        class PackageInputStream final : private std::streambuf, public std::istream
        {
        public:
            explicit PackageInputStream(std::vector<uint8_t> bytes)
                : std::istream(static_cast<std::streambuf*>(this)), m_Bytes(std::move(bytes))
            {
                if (!m_Bytes.empty())
                {
                    auto* begin = reinterpret_cast<char*>(m_Bytes.data());
                    setg(begin, begin, begin + m_Bytes.size());
                }
            }

        private:
            std::vector<uint8_t> m_Bytes;
        };
    }

    void FileSystem::Init(const std::filesystem::path &engineContentRoot,
                          const std::filesystem::path &executableDirectory, bool preferLooseFiles)
    {
        Shutdown();

        s_EngineContentRoot = engineContentRoot;
        s_ExecutableDirectory = executableDirectory;
        s_PreferLooseFiles = preferLooseFiles;

        const std::filesystem::path packFilePath = s_EngineContentRoot / "engine.hpck";
        if (std::filesystem::exists(packFilePath))
        {
            if (!s_PackFileReader.Open(packFilePath))
                HIMII_CORE_WARNING("FileSystem: failed to open pack file '{0}'", packFilePath.string());
        }
        else if (!s_PreferLooseFiles)
        {
            HIMII_CORE_WARNING("FileSystem: pack file not found at '{0}'", packFilePath.string());
        }
    }

    void FileSystem::Shutdown()
    {
        s_GamePackage.Close();
        if (!s_GameTemporaryDirectory.empty())
        {
            std::error_code error;
            std::filesystem::remove_all(s_GameTemporaryDirectory, error);
            if (error)
                HIMII_CORE_WARNING("Cannot remove temporary game files: {0}", error.message());
            s_GameTemporaryDirectory.clear();
        }
        s_PackFileReader.Close();
        s_EngineContentRoot.clear();
        s_ExecutableDirectory.clear();
        s_PreferLooseFiles = true;
    }

    const std::filesystem::path &FileSystem::GetEngineContentRoot()
    {
        return s_EngineContentRoot;
    }

    const std::filesystem::path &FileSystem::GetExecutableDirectory()
    {
        return s_ExecutableDirectory;
    }

    std::filesystem::path FileSystem::GetWritableCacheRoot()
    {
#if defined(HIMII_DEBUG)
        return s_EngineContentRoot / "assets" / "cache";
#else
        return s_ExecutableDirectory / "shader_cache";
#endif
    }

    std::string FileSystem::NormalizeRelativePath(std::string relativePath)
    {
        relativePath = PackFileReader::NormalizeRelativePath(std::move(relativePath));
        relativePath.erase(0, relativePath.find_first_not_of('/'));
        return relativePath;
    }

    std::optional<std::vector<uint8_t>> FileSystem::ReadLooseBytes(const std::string &relativePath)
    {
        const std::filesystem::path loosePath = s_EngineContentRoot / relativePath;
        if (!std::filesystem::exists(loosePath))
            return std::nullopt;

        std::ifstream inputStream(loosePath, std::ios::binary);
        if (!inputStream)
            return std::nullopt;

        inputStream.seekg(0, std::ios::end);
        const std::streamsize fileSize = inputStream.tellg();
        inputStream.seekg(0, std::ios::beg);

        std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
        inputStream.read(reinterpret_cast<char *>(bytes.data()), fileSize);
        if (!inputStream)
            return std::nullopt;

        return bytes;
    }

    bool FileSystem::MountGamePackage()
    {
        if (s_GamePackage.IsOpen() || s_ExecutableDirectory.empty())
            return false;
        if (!s_GamePackage.Open(s_ExecutableDirectory / GamePackageLayout::Package)
            || !s_GamePackage.HasEntry(GamePackageLayout::Registry))
        {
            s_GamePackage.Close();
            return false;
        }
        return true;
    }

    bool FileSystem::HasGamePackage()
    {
        return s_GamePackage.IsOpen();
    }

    bool FileSystem::ProjectFileExists(const std::filesystem::path& path)
    {
        if (HasGamePackage())
            return s_GamePackage.HasEntry(GameEntryPath(path));
        return std::filesystem::is_regular_file(path);
    }

    std::optional<std::vector<uint8_t>> FileSystem::ReadProjectBytes(const std::filesystem::path& path)
    {
        std::vector<uint8_t> bytes;
        if (HasGamePackage())
        {
            if (!s_GamePackage.ReadEntry(GameEntryPath(path), bytes))
                return std::nullopt;
        }
        else
        {
            std::ifstream input(path, std::ios::binary | std::ios::ate);
            const auto size = static_cast<std::streamoff>(input.tellg());
            if (size < 0 || !input.seekg(0))
                return std::nullopt;
            bytes.resize(static_cast<size_t>(size));
            if (size && !input.read(reinterpret_cast<char*>(bytes.data()), size))
                return std::nullopt;
        }
        return bytes;
    }

    Scope<std::istream> FileSystem::OpenProjectFile(const std::filesystem::path& path)
    {
        if (!HasGamePackage())
        {
            auto input = CreateScope<std::ifstream>(path, std::ios::binary);
            if (!*input)
                return nullptr;
            return input;
        }
        auto bytes = ReadProjectBytes(path);
        if (!bytes)
            return nullptr;
        return CreateScope<PackageInputStream>(std::move(*bytes));
    }

    std::filesystem::path FileSystem::MaterializeProjectFile(const std::filesystem::path& path)
    {
        if (!HasGamePackage())
            return path;
        std::scoped_lock lock(s_MaterializationMutex);
        const auto name = GameEntryPath(path);
        if (!s_GamePackage.HasEntry(name))
            return {};
        try
        {
            if (s_GameTemporaryDirectory.empty())
            {
                const auto candidate = std::filesystem::temp_directory_path()
                    / (GamePackageLayout::TemporaryDirectoryPrefix + std::to_string(std::random_device{}()));
                if (!std::filesystem::create_directory(candidate))
                    return {};
                s_GameTemporaryDirectory = candidate;
                std::filesystem::permissions(candidate, std::filesystem::perms::owner_all,
                                             std::filesystem::perm_options::replace);
            }
            const auto destination = s_GameTemporaryDirectory / std::filesystem::u8path(name);
            if (std::filesystem::is_regular_file(destination))
                return destination;
            auto bytes = ReadProjectBytes(path);
            if (!bytes)
                return {};
            std::filesystem::create_directories(destination.parent_path());
            std::ofstream output(destination, std::ios::binary);
            output.write(reinterpret_cast<const char*>(bytes->data()), bytes->size());
            output.close();
            if (output)
                return destination;
            std::filesystem::remove(destination);
        }
        catch (const std::exception& exception)
        {
            HIMII_CORE_ERROR("Cannot materialize game resource: {0}", exception.what());
        }
        return {};
    }

    bool FileSystem::Exists(const std::string &relativePath)
    {
        const std::string normalizedPath = NormalizeRelativePath(relativePath);

        if (s_PreferLooseFiles)
        {
            const std::filesystem::path loosePath = s_EngineContentRoot / normalizedPath;
            if (std::filesystem::exists(loosePath))
                return true;
        }

        return s_PackFileReader.IsOpen() && s_PackFileReader.HasEntry(normalizedPath);
    }

    std::optional<std::vector<uint8_t>> FileSystem::ReadBytes(const std::string &relativePath)
    {
        if (HasGamePackage() && std::filesystem::path(relativePath).is_absolute())
            return ReadProjectBytes(relativePath);
        const std::string normalizedPath = NormalizeRelativePath(relativePath);

        if (s_PreferLooseFiles)
        {
            if (auto looseBytes = ReadLooseBytes(normalizedPath))
                return looseBytes;
        }

        if (s_PackFileReader.IsOpen())
        {
            std::vector<uint8_t> packedBytes;
            if (s_PackFileReader.ReadEntry(normalizedPath, packedBytes))
                return packedBytes;
        }

        if (!s_PreferLooseFiles)
            return ReadLooseBytes(normalizedPath);

        return std::nullopt;
    }

    std::string FileSystem::ReadText(const std::string &relativePath)
    {
        const auto bytes = ReadBytes(relativePath);
        if (!bytes)
        {
            HIMII_CORE_ERROR("FileSystem: could not read '{0}'", relativePath);
            return {};
        }

        return std::string(reinterpret_cast<const char *>(bytes->data()), bytes->size());
    }

    std::filesystem::path FileSystem::MaterializeLooseFile(const std::string &relativePath)
    {
        const std::string normalizedPath = NormalizeRelativePath(relativePath);
        const std::filesystem::path loosePath = s_EngineContentRoot / normalizedPath;
        if (std::filesystem::exists(loosePath))
            return loosePath;

        const auto bytes = ReadBytes(normalizedPath);
        if (!bytes)
            return loosePath;

        const std::filesystem::path tempDirectory = std::filesystem::temp_directory_path() / "HimiiEngine" / "materialized";
        std::filesystem::create_directories(tempDirectory);
        const std::filesystem::path tempPath = tempDirectory / std::filesystem::path(normalizedPath).filename();

        std::ofstream outputStream(tempPath, std::ios::binary | std::ios::trunc);
        outputStream.write(reinterpret_cast<const char *>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        return tempPath;
    }
}
