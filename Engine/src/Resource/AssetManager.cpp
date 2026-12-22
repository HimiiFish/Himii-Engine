#include "Resource/AssetManager.h"
#include "EngineCore/Core/FileSystem.h"
#include "EngineCore/Core/Log.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "Project/Project.h"
#include "Module/Render/RenderCore/Texture.h"
#include "Module/Render/Mesh/MaterialAsset.h"
#include "Module/Render/Mesh/StaticMeshImportSettings.h"
#include "Module/Render/Shader/ShaderAsset.h"
#include "Module/Render/Shader/ShaderCompilationService.h"
#include "Resource/AssetSerializerRegistry.h"
#include "Resource/TextureImportSerializer.h"
#include "Resource/SpriteSheetUtility.h"
#include "yaml-cpp/yaml.h"
#include <fstream>
#include <algorithm>
#include <cctype>

namespace Himii
{

    namespace
    {
        std::string NormalizePathExtensionString(const std::filesystem::path &path)
        {
            std::string extension = path.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return extension;
        }
    }

    AssetManager::AssetManager()
    {
    }

    bool AssetManager::HasCachedAssetLoadFailure(AssetHandle handle) const
    {
        return m_FailedAssetLoadHandles.find(handle) != m_FailedAssetLoadHandles.end();
    }

    void AssetManager::ClearCachedAssetLoadFailure(AssetHandle handle)
    {
        m_FailedAssetLoadHandles.erase(handle);
    }

    Ref<Asset> AssetManager::GetAsset(AssetHandle handle)
    {
        if (IsAssetLoaded(handle))
            return m_LoadedAssets.at(handle);

        if (HasCachedAssetLoadFailure(handle))
            return nullptr;

        const auto metadataIterator = m_AssetRegistry.find(handle);
        if (metadataIterator == m_AssetRegistry.end() || !metadataIterator->second)
            return nullptr;

        const AssetMetadata &metadataForLoad = metadataIterator->second;
        const std::string extension = NormalizePathExtensionString(metadataForLoad.FilePath);

        if (metadataForLoad.Type == AssetType::Mesh)
        {
            if (!IsStaticMeshProductExtension(extension))
            {
                HIMII_CORE_ERROR(
                        "Mesh registry entry must point to a baked .hmesh file, not a source model: {0}. "
                        "Remove the registry entry or reimport from Content Browser.",
                        metadataForLoad.FilePath.generic_string());
                m_FailedAssetLoadHandles.insert(handle);
                return nullptr;
            }
        }

        Ref<Asset> asset = nullptr;
        std::filesystem::path filesystemPath = Project::GetAssetFileSystemPath(metadataForLoad.FilePath);

        if (FileSystem::HasGamePackage() && !FileSystem::ProjectFileExists(filesystemPath))
            return nullptr;
        if (AssetSerializerRegistry::HasSerializer(metadataForLoad.Type))
        {
            asset = AssetSerializerRegistry::Deserialize(metadataForLoad.Type, filesystemPath);
            if (asset && metadataForLoad.Type == AssetType::Texture2D && !FileSystem::HasGamePackage())
                EnsureDefaultTextureMeta(handle);
        }

        if (asset)
        {
            m_FailedAssetLoadHandles.erase(handle);
            asset->Handle = handle;
            if (metadataForLoad.Type == AssetType::Material)
            {
                Ref<MaterialAsset> materialAsset = std::static_pointer_cast<MaterialAsset>(asset);
                ResolveMaterialAlbedoTextureReference(*materialAsset);
            }
            else if (metadataForLoad.Type == AssetType::Shader)
            {
                Ref<ShaderAsset> shaderAsset = std::static_pointer_cast<ShaderAsset>(asset);
                ShaderCompilationService::GetOrCompileShader(shaderAsset);
            }
            m_LoadedAssets[handle] = asset;
            m_AssetRegistry[handle].IsLoaded = true;
        }
        else if (metadataForLoad.Type == AssetType::Mesh)
        {
            m_FailedAssetLoadHandles.insert(handle);
        }

        return asset;
    }

    void AssetManager::ResolveMaterialAlbedoTextureReference(MaterialAsset &materialAsset)
    {
        auto resolveTextureParameter = [this](MaterialAsset &targetMaterial, const char *parameterName)
        {
            AssetHandle textureHandle = 0;
            std::string textureRelativePath;
            if (!targetMaterial.TryGetTextureParameter(parameterName, textureHandle, textureRelativePath))
                return;

            if (!IsAssetHandleValid(textureHandle) && !textureRelativePath.empty())
            {
                const std::filesystem::path relativePath(textureRelativePath);
                const std::filesystem::path absolutePath = Project::GetAssetFileSystemPath(relativePath);
                if (!FileSystem::ProjectFileExists(absolutePath))
                {
                    targetMaterial.SetTextureParameter(parameterName, 0, {});
                    return;
                }

                textureHandle = ImportAsset(relativePath);
            }

            if (textureHandle != 0 && IsAssetHandleValid(textureHandle))
            {
                const AssetMetadata &metadata = m_AssetRegistry.at(textureHandle);
                targetMaterial.SetTextureParameter(parameterName, textureHandle,
                                                   metadata.FilePath.generic_string());
            }
        };

        resolveTextureParameter(materialAsset, "u_AlbedoTexture");
        resolveTextureParameter(materialAsset, "u_MetallicTexture");
        resolveTextureParameter(materialAsset, "u_RoughnessTexture");
        resolveTextureParameter(materialAsset, "u_NormalTexture");
    }

    AssetHandle AssetManager::FindAssetHandleByFilePath(const std::filesystem::path &filepath) const
    {
        const std::string relativePathKey =
                std::filesystem::path(filepath.generic_string()).generic_string();
        for (const auto &[handle, metadata] : m_AssetRegistry)
        {
            if (metadata.FilePath.generic_string() == relativePathKey)
                return handle;
        }
        return 0;
    }

    AssetHandle AssetManager::ImportAsset(const std::filesystem::path &filepath)
    {
        const std::filesystem::path relativePath = std::filesystem::path(filepath.generic_string());
        const std::string relativePathKey = relativePath.generic_string();
        const std::string extension = NormalizePathExtensionString(relativePath);

        if (IsStaticMeshSourceExtension(extension))
        {
            HIMII_CORE_WARNING(
                    "Static mesh sources must be imported through the Editor import dialog: {0}",
                    relativePathKey);
            return 0;
        }

        for (auto &[handle, metadata] : m_AssetRegistry)
        {
            if (metadata.FilePath.generic_string() != relativePathKey)
                continue;

            if (metadata.Type == AssetType::Texture2D)
                EnsureDefaultTextureMeta(handle);

            return handle;
        }

        if (FileSystem::HasGamePackage())
            return 0;

        HIMII_CORE_INFO("Importing NEW Asset: {0}", relativePathKey);

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = relativePath;
        metadata.Type = GetAssetTypeFromExtension(relativePath.extension().string());

        if (metadata.Type != AssetType::None)
        {
            m_AssetRegistry[metadata.Handle] = metadata;

            if (metadata.Type == AssetType::Texture2D)
                EnsureDefaultTextureMeta(metadata.Handle);

            return metadata.Handle;
        }

        return 0;
    }

    namespace
    {
        bool ValidateAssetDestination(const std::filesystem::path& source, const std::filesystem::path& destination,
                                      std::string& errorMessage)
        {
            errorMessage.clear();
            if (!Project::GetActive() || source.has_root_path() || destination.has_root_path()
                || source.lexically_normal() != source || destination.lexically_normal() != destination
                || std::find(source.begin(), source.end(), "..") != source.end()
                || source.parent_path() != destination.parent_path() || !source.has_filename()
                || !destination.has_filename() || destination.filename() == "." || destination.filename() == ".."
                || source.filename() == "." || source.filename() == ".."
                || destination.filename().string().find_first_of("<>:\"|?*") != std::string::npos)
            {
                errorMessage = "Choose a valid name in the same asset folder.";
                return false;
            }
            const auto root = std::filesystem::canonical(Project::GetAssetDirectory());
            const auto original = Project::GetAssetFileSystemPath(source);
            const auto target = Project::GetAssetFileSystemPath(destination);
            const auto relative = std::filesystem::canonical(original).lexically_relative(root);
            if (relative.empty() || relative == "." || *relative.begin() == ".."
                || std::filesystem::is_symlink(original)
                || (!std::filesystem::is_directory(original) && (!std::filesystem::is_regular_file(original)
                    || source.extension() != destination.extension())))
            {
                errorMessage = "Select an asset inside this project and keep its file type.";
                return false;
            }
            if (std::filesystem::exists(std::filesystem::symlink_status(target))
                || std::filesystem::exists(std::filesystem::symlink_status(TextureImportSerializer::GetMetaPath(target))))
            {
                errorMessage = "The destination or its metadata already exists.";
                return false;
            }
            return true;
        }
    }

    bool AssetManager::RenameAsset(const std::filesystem::path& source, const std::filesystem::path& destination,
                                   std::string& errorMessage)
    {
        std::filesystem::path original, target, originalMetadata, targetMetadata;
        bool moved = false;
        bool movedMetadata = false;
        bool updatedRegistry = false;
        std::vector<std::pair<AssetHandle, std::filesystem::path>> changes;
        try
        {
            if (!ValidateAssetDestination(source, destination, errorMessage))
                return false;
            original = Project::GetAssetFileSystemPath(source);
            target = Project::GetAssetFileSystemPath(destination);
            originalMetadata = TextureImportSerializer::GetMetaPath(original);
            targetMetadata = TextureImportSerializer::GetMetaPath(target);
            const bool directory = std::filesystem::is_directory(original);
            for (const auto& [handle, metadata] : m_AssetRegistry)
            {
                const auto suffix = metadata.FilePath.lexically_relative(source);
                if (suffix.empty() || *suffix.begin() == ".." || (!directory && suffix != "."))
                    continue;
                const auto replacement = directory ? destination / suffix : destination;
                if (FindAssetHandleByFilePath(replacement) != 0)
                    throw std::runtime_error("The destination is already registered.");
                changes.emplace_back(handle, replacement);
            }
            std::filesystem::rename(original, target);
            moved = true;
            if (!directory && std::filesystem::exists(originalMetadata))
            {
                std::filesystem::rename(originalMetadata, targetMetadata);
                movedMetadata = true;
            }
            for (auto& [handle, replacement] : changes)
                m_AssetRegistry.at(handle).FilePath.swap(replacement);
            updatedRegistry = true;
            if (!changes.empty() && !WriteAssetRegistry())
                throw std::runtime_error("Could not save the asset registry.");
            return true;
        }
        catch (const std::exception& exception)
        {
            errorMessage = exception.what();
            if (updatedRegistry)
                for (auto& [handle, previous] : changes)
                    m_AssetRegistry.at(handle).FilePath.swap(previous);
            std::error_code metadataError, fileError;
            if (movedMetadata)
                std::filesystem::rename(targetMetadata, originalMetadata, metadataError);
            if (moved)
                std::filesystem::rename(target, original, fileError);
            if (metadataError || fileError)
                errorMessage += " Could not restore the original paths.";
            return false;
        }
    }

    bool AssetManager::DuplicateAsset(const std::filesystem::path& source, const std::filesystem::path& destination,
                                      std::string& errorMessage)
    {
        std::filesystem::path target, targetMetadata;
        bool created = false;
        bool createdMetadata = false;
        AssetHandle handle = 0;
        try
        {
            if (!ValidateAssetDestination(source, destination, errorMessage))
                return false;
            const auto original = Project::GetAssetFileSystemPath(source);
            target = Project::GetAssetFileSystemPath(destination);
            targetMetadata = TextureImportSerializer::GetMetaPath(target);
            if (!std::filesystem::is_regular_file(original) || FindAssetHandleByFilePath(destination) != 0)
                throw std::runtime_error("Choose a file and an unused asset name.");
            const auto type = GetAssetTypeFromExtension(source.extension().string());
            const auto originalMetadata = TextureImportSerializer::GetMetaPath(original);
            if (std::filesystem::is_symlink(originalMetadata))
                throw std::runtime_error("Linked metadata cannot be duplicated.");
            TextureImportData textureSettings;
            const bool hasMetadata = std::filesystem::exists(originalMetadata);
            if (type == AssetType::Texture2D && hasMetadata
                && !TextureImportSerializer::Deserialize(original, textureSettings))
                throw std::runtime_error("Could not read texture import settings.");
            if (!std::filesystem::copy_file(original, target))
                throw std::runtime_error("Could not copy the asset.");
            created = true;
            if (type == AssetType::Texture2D)
                createdMetadata = true;
            if (type != AssetType::None)
            {
                handle = ImportAsset(destination);
                if (handle == 0)
                    throw std::runtime_error("Could not register the copy.");
            }
            if (type == AssetType::Texture2D)
            {
                if (hasMetadata)
                {
                    textureSettings.TextureHandle = handle;
                    for (auto& sprite : textureSettings.Sprites)
                        sprite.Handle = AssetHandle();
                    m_TextureImportData[handle] = std::move(textureSettings);
                }
                if (!SaveTextureImportData(handle))
                    throw std::runtime_error("Could not save the copied texture settings.");
            }
            else if (type == AssetType::Mesh && hasMetadata)
                createdMetadata = std::filesystem::copy_file(originalMetadata, targetMetadata);
            else if (type == AssetType::Material || type == AssetType::Shader || type == AssetType::SpriteAnimation
                     || type == AssetType::ParticleEmitter || type == AssetType::TileMap || type == AssetType::TileSet)
            {
                // 仅替换文件自身的标识，保留材质参数、动画帧等引用。
                YAML::Node data = YAML::LoadFile(original.string());
                if (!data.IsMap())
                    throw std::runtime_error("Invalid asset document.");
                data["Handle"] = static_cast<uint64_t>(handle);
                std::ofstream output(target);
                output << data;
                output.close();
                if (!output)
                    throw std::runtime_error("Could not save the copied asset.");
            }
            if (handle != 0 && !WriteAssetRegistry())
                throw std::runtime_error("Could not save the asset registry.");
            return true;
        }
        catch (const std::exception& exception)
        {
            errorMessage = exception.what();
            if (handle != 0)
            {
                UnregisterSpritesForTexture(handle);
                m_TextureImportData.erase(handle);
                m_AssetRegistry.erase(handle);
            }
            std::error_code cleanupError;
            if (createdMetadata)
                std::filesystem::remove(targetMetadata, cleanupError);
            if (created)
                std::filesystem::remove(target, cleanupError);
            return false;
        }
    }

    bool AssetManager::DeleteAssets(const std::vector<std::filesystem::path>& paths, std::string& errorMessage)
    {
        errorMessage.clear();
        if (!Project::GetActive() || paths.empty())
        {
            errorMessage = "Select files or folders in the active project.";
            return false;
        }

        struct TrashItem
        {
            std::filesystem::path RelativePath;
            std::filesystem::path AbsolutePath;
            std::filesystem::path MetadataPath;
        };
        bool registryChanged = false;
        try
        {
            const auto root = std::filesystem::canonical(Project::GetAssetDirectory());
            std::vector<TrashItem> items;
            auto sorted = paths;
            std::sort(sorted.begin(), sorted.end());
            for (const auto& path : sorted)
            {
                if (path.has_root_path() || !path.has_filename() || path != path.lexically_normal()
                    || path == "." || std::find(path.begin(), path.end(), "..") != path.end()
                    || NormalizePathExtensionString(path) == ".meta")
                    throw std::runtime_error("Invalid asset selection: " + path.u8string());

                const auto absolute = root / path;
                if (std::filesystem::is_symlink(absolute) || std::filesystem::canonical(absolute) != absolute
                    || (!std::filesystem::is_regular_file(absolute) && !std::filesystem::is_directory(absolute)))
                    throw std::runtime_error("Choose a file or folder inside Assets: " + path.u8string());

                // 递归搜索结果可能同时选中父目录和其中的资源，父目录只回收一次。
                if (!items.empty())
                {
                    const auto suffix = path.lexically_relative(items.back().RelativePath);
                    if (!suffix.empty() && *suffix.begin() != "..")
                        continue;
                }
                TrashItem item{path, absolute, {}};
                if (std::filesystem::is_regular_file(absolute))
                {
                    const auto metadata = TextureImportSerializer::GetMetaPath(absolute);
                    const auto status = std::filesystem::symlink_status(metadata);
                    if (std::filesystem::exists(status))
                    {
                        if (!std::filesystem::is_regular_file(status))
                            throw std::runtime_error("Invalid metadata file: " + metadata.u8string());
                        item.MetadataPath = metadata;
                    }
                }
                items.push_back(std::move(item));
            }

            for (const auto& item : items)
            {
                std::string failure;
                const bool moved = PlatformProcess::MoveToTrash(item.AbsolutePath, failure);
                if (std::filesystem::exists(std::filesystem::symlink_status(item.AbsolutePath)))
                {
                    errorMessage = item.RelativePath.u8string() + ": " +
                        (failure.empty() ? "The item is still on disk." : failure);
                    break;
                }

                // 系统回收站不提供跨文件事务，按实际移走的路径更新登记表。
                for (auto iterator = m_AssetRegistry.begin(); iterator != m_AssetRegistry.end();)
                {
                    const auto suffix = iterator->second.FilePath.lexically_relative(item.RelativePath);
                    if (suffix.empty() || *suffix.begin() == "..")
                    {
                        ++iterator;
                        continue;
                    }
                    const auto handle = iterator->first;
                    UnregisterSpritesForTexture(handle);
                    m_TextureImportData.erase(handle);
                    m_LoadedAssets.erase(handle);
                    m_FailedAssetLoadHandles.erase(handle);
                    iterator = m_AssetRegistry.erase(iterator);
                    registryChanged = true;
                }
                if (!moved)
                {
                    errorMessage = item.RelativePath.u8string() + ": " + failure;
                    break;
                }
                if (!item.MetadataPath.empty()
                    && (!PlatformProcess::MoveToTrash(item.MetadataPath, failure)
                        || std::filesystem::exists(item.MetadataPath)))
                {
                    errorMessage = "Asset moved, but its metadata could not be recycled: "
                        + item.MetadataPath.u8string() + " " + failure;
                    break;
                }
            }
        }
        catch (const std::exception& exception)
        {
            errorMessage = exception.what();
        }
        if (registryChanged && !WriteAssetRegistry())
            errorMessage += "\nCould not save the updated asset registry. Save the project again.";
        return errorMessage.empty();
    }

    bool AssetManager::IsAssetHandleValid(AssetHandle handle) const
    {
        return handle != 0 && m_AssetRegistry.find(handle) != m_AssetRegistry.end();
    }

    bool AssetManager::IsAssetLoaded(AssetHandle handle) const
    {
        return m_LoadedAssets.find(handle) != m_LoadedAssets.end();
    }

    bool AssetManager::IsSpriteHandle(AssetHandle handle) const
    {
        return m_SpriteRegistry.find(handle) != m_SpriteRegistry.end();
    }

    void AssetManager::UnloadAsset(AssetHandle handle)
    {
        m_LoadedAssets.erase(handle);
        m_FailedAssetLoadHandles.erase(handle);
        auto iterator = m_AssetRegistry.find(handle);
        if (iterator != m_AssetRegistry.end())
            iterator->second.IsLoaded = false;
    }

    AssetType AssetManager::GetAssetTypeFromExtension(const std::string &extension)
    {
        return AssetSerializerRegistry::GetAssetTypeFromExtension(extension);
    }

    void AssetManager::SerializeAssetRegistry()
    {
        if (!WriteAssetRegistry())
            HIMII_CORE_ERROR("Failed to save asset registry.");
    }

    bool AssetManager::WriteAssetRegistry() const
    {
        if (FileSystem::HasGamePackage())
            return false;
        auto path = Project::GetAssetRegistryPath();

        HIMII_CORE_INFO("Serializing AssetRegistry to: {0}, Count: {1}", path.string(), m_AssetRegistry.size());

        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "AssetRegistry" << YAML::Value << YAML::BeginSeq;

        for (const auto &[handle, metadata]: m_AssetRegistry)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "Handle" << YAML::Value << (uint64_t)handle;
            out << YAML::Key << "FilePath" << YAML::Value << std::string(metadata.FilePath.generic_string());
            out << YAML::Key << "Type" << YAML::Value << Asset::AssetTypeToString(metadata.Type);
            out << YAML::EndMap;
        }

        out << YAML::EndSeq;
        out << YAML::EndMap;

        // 完整写入同目录的临时文件后再替换登记表，避免磁盘写入失败时截断现有内容。
        if (!out.good())
            return false;
        const auto temporary = path.parent_path() / std::to_string(static_cast<uint64_t>(UUID()));
        std::error_code error;
        if (std::filesystem::exists(temporary, error) || error)
            return false;
        std::ofstream outputFile(temporary);
        if (!outputFile)
            return false;
        outputFile << out.c_str();
        outputFile.close();
        if (outputFile.good())
        {
            std::filesystem::rename(temporary, path, error);
            if (!error)
                return true;
        }
        std::filesystem::remove(temporary, error);
        return false;
    }

    bool AssetManager::DeserializeAssetRegistry()
    {
        auto path = Project::GetAssetRegistryPath();

        HIMII_CORE_INFO("Deserializing AssetRegistry from: {0}", path.string());

        auto registryInput = FileSystem::OpenProjectFile(path);
        if (!registryInput)
        {
            HIMII_CORE_WARNING("Asset Registry file does not exist!");
            return false;
        }

        YAML::Node data;
        try
        {
            data = YAML::Load(*registryInput);
        }
        catch (std::exception &exception)
        {
            HIMII_CORE_ERROR("Failed to load asset registry: {0}", exception.what());
            return false;
        }

        auto registryNode = data["AssetRegistry"];
        if (!registryNode || !registryNode.IsSequence())
        {
            HIMII_CORE_WARNING("AssetRegistry node missing in yaml!");
            return false;
        }

        m_AssetRegistry.clear();
        m_LoadedAssets.clear();
        m_TextureImportData.clear();
        m_SpriteRegistry.clear();
        m_FailedAssetLoadHandles.clear();

        for (auto node: registryNode)
        {
            AssetHandle handle = node["Handle"].as<uint64_t>();
            auto &metadata = m_AssetRegistry[handle];
            metadata.Handle = handle;
            metadata.FilePath = node["FilePath"].as<std::string>();
            metadata.Type = Asset::AssetTypeFromString(node["Type"].as<std::string>());
        }

        for (auto &[handle, metadata] : m_AssetRegistry)
        {
            if (metadata.Type == AssetType::Texture2D && !LoadTextureImportData(handle)
                && FileSystem::HasGamePackage())
            {
                HIMII_CORE_ERROR("Missing or invalid texture metadata in game package: {0}", metadata.FilePath.u8string());
                return false;
            }
        }

        HIMII_CORE_INFO("Loaded AssetRegistry. Total assets: {0}", m_AssetRegistry.size());
        return true;
    }

    void AssetManager::RegisterSpritesFromImportData(const TextureImportData& importData)
    {
        UnregisterSpritesForTexture(importData.TextureHandle);

        for (uint32_t spriteIndex = 0; spriteIndex < importData.Sprites.size(); ++spriteIndex)
        {
            const SpriteDefinition& sprite = importData.Sprites[spriteIndex];
            if (sprite.Handle == 0)
                continue;

            SpriteRegistryEntry entry;
            entry.TextureHandle = importData.TextureHandle;
            entry.SpriteIndex = spriteIndex;
            m_SpriteRegistry[sprite.Handle] = entry;
        }
    }

    void AssetManager::UnregisterSpritesForTexture(AssetHandle textureHandle)
    {
        for (auto iterator = m_SpriteRegistry.begin(); iterator != m_SpriteRegistry.end();)
        {
            if (iterator->second.TextureHandle == textureHandle)
                iterator = m_SpriteRegistry.erase(iterator);
            else
                ++iterator;
        }
    }

    TextureImportData& AssetManager::GetOrCreateTextureImportData(AssetHandle textureHandle)
    {
        auto iterator = m_TextureImportData.find(textureHandle);
        if (iterator != m_TextureImportData.end())
            return iterator->second;

        EnsureDefaultTextureMeta(textureHandle);
        return m_TextureImportData.at(textureHandle);
    }

    const TextureImportData* AssetManager::GetTextureImportData(AssetHandle textureHandle) const
    {
        auto iterator = m_TextureImportData.find(textureHandle);
        if (iterator == m_TextureImportData.end())
            return nullptr;
        return &iterator->second;
    }

    bool AssetManager::LoadTextureImportData(AssetHandle textureHandle)
    {
        if (!IsAssetHandleValid(textureHandle))
            return false;

        const AssetMetadata& metadata = m_AssetRegistry.at(textureHandle);
        std::filesystem::path filesystemPath = Project::GetAssetFileSystemPath(metadata.FilePath);

        TextureImportData importData;
        if (TextureImportSerializer::Deserialize(filesystemPath, importData))
        {
            importData.TextureHandle = textureHandle;
            m_TextureImportData[textureHandle] = importData;
            RegisterSpritesFromImportData(importData);
            return true;
        }

        return false;
    }

    bool AssetManager::SaveTextureImportData(AssetHandle textureHandle)
    {
        if (FileSystem::HasGamePackage())
            return false;
        auto iterator = m_TextureImportData.find(textureHandle);
        if (iterator == m_TextureImportData.end())
            return false;

        if (!IsAssetHandleValid(textureHandle))
            return false;

        const AssetMetadata& metadata = m_AssetRegistry.at(textureHandle);
        std::filesystem::path filesystemPath = Project::GetAssetFileSystemPath(metadata.FilePath);

        iterator->second.TextureHandle = textureHandle;
        RegisterSpritesFromImportData(iterator->second);
        return TextureImportSerializer::Serialize(filesystemPath, iterator->second);
    }

    void AssetManager::EnsureDefaultTextureMeta(AssetHandle textureHandle)
    {
        if (FileSystem::HasGamePackage())
            return;
        if (m_TextureImportData.find(textureHandle) != m_TextureImportData.end())
            return;

        if (LoadTextureImportData(textureHandle))
            return;

        if (!IsAssetHandleValid(textureHandle))
            return;

        const AssetMetadata& metadata = m_AssetRegistry.at(textureHandle);
        std::filesystem::path filesystemPath = Project::GetAssetFileSystemPath(metadata.FilePath);

        uint32_t textureWidth = 1;
        uint32_t textureHeight = 1;
        if (IsAssetLoaded(textureHandle))
        {
            Ref<Texture2D> texture = std::static_pointer_cast<Texture2D>(m_LoadedAssets.at(textureHandle));
            textureWidth = texture->GetWidth();
            textureHeight = texture->GetHeight();
        }
        else if (std::filesystem::exists(filesystemPath))
        {
            Ref<Texture2D> texture = Texture2D::Create(filesystemPath.string());
            if (texture)
            {
                textureWidth = texture->GetWidth();
                textureHeight = texture->GetHeight();
            }
        }

        TextureImportData importData = SpriteSheetUtility::CreateDefaultSingleSprite(
            textureHandle, textureWidth, textureHeight);
        m_TextureImportData[textureHandle] = importData;
        RegisterSpritesFromImportData(importData);
        TextureImportSerializer::Serialize(filesystemPath, importData);
    }

    void AssetManager::ApplyGridSliceToTexture(AssetHandle textureHandle)
    {
        TextureImportData& importData = GetOrCreateTextureImportData(textureHandle);

        uint32_t textureWidth = 1;
        uint32_t textureHeight = 1;
        Ref<Asset> asset = GetAsset(textureHandle);
        if (asset)
        {
            Ref<Texture2D> texture = std::static_pointer_cast<Texture2D>(asset);
            textureWidth = texture->GetWidth();
            textureHeight = texture->GetHeight();
        }

        SpriteSheetUtility::ApplyGridSlice(importData, textureWidth, textureHeight);
        SaveTextureImportData(textureHandle);
    }

    const SpriteDefinition* AssetManager::GetSpriteDefinition(AssetHandle spriteHandle) const
    {
        auto registryIterator = m_SpriteRegistry.find(spriteHandle);
        if (registryIterator == m_SpriteRegistry.end())
            return nullptr;

        const SpriteRegistryEntry& entry = registryIterator->second;
        auto importIterator = m_TextureImportData.find(entry.TextureHandle);
        if (importIterator == m_TextureImportData.end())
            return nullptr;

        if (entry.SpriteIndex >= importIterator->second.Sprites.size())
            return nullptr;

        return &importIterator->second.Sprites[entry.SpriteIndex];
    }

    SpriteResolved AssetManager::ResolveSprite(AssetHandle spriteHandle)
    {
        SpriteResolved resolved;
        auto registryIterator = m_SpriteRegistry.find(spriteHandle);
        if (registryIterator == m_SpriteRegistry.end())
            return resolved;

        return ResolveSpriteFromTexture(registryIterator->second.TextureHandle,
                                      registryIterator->second.SpriteIndex);
    }

    SpriteResolved AssetManager::ResolveSpriteFromTexture(AssetHandle textureHandle, uint32_t spriteIndex)
    {
        SpriteResolved resolved;

        if (!IsAssetHandleValid(textureHandle))
            return resolved;

        EnsureDefaultTextureMeta(textureHandle);

        const TextureImportData& importData = m_TextureImportData.at(textureHandle);
        if (spriteIndex >= importData.Sprites.size())
            return resolved;

        Ref<Asset> asset = GetAsset(textureHandle);
        if (!asset)
            return resolved;

        Ref<Texture2D> texture = std::static_pointer_cast<Texture2D>(asset);
        const SpriteDefinition& sprite = importData.Sprites[spriteIndex];

        resolved.Texture = texture;
        resolved.UVs = SpriteSheetUtility::PixelRectToWorldQuadUVs(
            sprite.PixelRect, texture->GetWidth(), texture->GetHeight());
        resolved.Pivot = sprite.Pivot;
        resolved.PixelSize = {sprite.PixelRect.z, sprite.PixelRect.w};
        resolved.PixelsPerUnit = importData.PixelsPerUnit > 0 ? importData.PixelsPerUnit : 100;
        resolved.IsValid = true;
        return resolved;
    }

    const std::vector<SpriteDefinition>& AssetManager::GetSpritesForTexture(AssetHandle textureHandle)
    {
        EnsureDefaultTextureMeta(textureHandle);
        return m_TextureImportData.at(textureHandle).Sprites;
    }

    AssetHandle AssetManager::GetDefaultSpriteHandleForTexture(AssetHandle textureHandle)
    {
        EnsureDefaultTextureMeta(textureHandle);
        const auto& sprites = m_TextureImportData.at(textureHandle).Sprites;
        if (sprites.empty())
            return 0;
        return sprites[0].Handle;
    }

    AssetHandle AssetManager::GetTextureHandleForSprite(AssetHandle spriteAssetHandle) const
    {
        auto registryIterator = m_SpriteRegistry.find(spriteAssetHandle);
        if (registryIterator == m_SpriteRegistry.end())
            return 0;
        return registryIterator->second.TextureHandle;
    }

} // namespace Himii
