#pragma once
#include "Resource/Asset.h"
#include "Module/Render/RenderCore/Texture.h"
#include "panel/StaticMeshImportDialog.h"

#include <array>
#include <filesystem>
#include <functional>
#include <unordered_map>
#include <set>
#include <vector>
#include "Module/Particle/ParticleSystem.h"

namespace Himii
{
    class ContentBrowserPanel {
    public:
        ContentBrowserPanel();

        void OnImGuiRender();

        /// 使用当前资源目录打开脚本创建对话框，成功后通知发起方绑定新类型。
        void RequestScriptCreation(std::function<void(const std::string&)> onCreated);
        void Refresh();
        /// 将浏览器切换到指定资源所在的目录并选中该文件，不打开资源编辑器。
        void RevealAsset(const std::filesystem::path& path);
        /// 浏览器获得焦点时，编辑器应将资源快捷键交给此面板。
        bool HasFocus() const { return m_HasFocus; }
        /// 文件操作成功后传递原路径和新路径，均为项目资源目录内的绝对路径。
        void SetOnAssetRenamed(std::function<void(const std::filesystem::path&, const std::filesystem::path&)> callback)
        {
            m_OnAssetRenamed = std::move(callback);
        }
        /// 仅在文件和类声明都已改名时通知当前场景更新绑定。
        void SetOnScriptRenamed(std::function<void(const std::string&, const std::string&)> callback)
        {
            m_OnScriptRenamed = std::move(callback);
        }
        /// 通知编辑器已移入回收站的文件或目录，路径为项目内的绝对路径。
        void SetOnAssetDeleted(std::function<void(const std::filesystem::path&)> callback)
        {
            m_OnAssetDeleted = std::move(callback);
        }
        void SetOnScriptChanged(std::function<void()> callback) { m_OnScriptChanged = std::move(callback); }
        void SetPrefabDropEnabled(bool enabled) { m_PrefabDropEnabled = enabled; }

        std::filesystem::path GetSceneOpenRequest()
        {
            std::filesystem::path path = m_SceneOpenRequest;
            m_SceneOpenRequest.clear();
            return path;
        }

        bool ConsumePrefabSaveRequest(UUID& entityIdentifier, std::filesystem::path& directory)
        {
            if (static_cast<uint64_t>(m_PrefabSaveEntityIdentifier) == 0)
                return false;

            entityIdentifier = m_PrefabSaveEntityIdentifier;
            directory = m_PrefabSaveDirectory;
            m_PrefabSaveEntityIdentifier = UUID(0);
            m_PrefabSaveDirectory.clear();
            return true;
        }

        /// 从操作系统拖入或文件对话框导入资源到当前目录
        void ImportFilesFromPaths(const std::vector<std::filesystem::path>& sourcePaths);

        AssetHandle GetTextureInspectorRequest()
        {
            AssetHandle handle = m_TextureInspectorRequest;
            m_TextureInspectorRequest = 0;
            return handle;
        }

        /// 取出本帧双击的界面资产，打开后按资源标识跟随重命名。
        AssetHandle ConsumeUserInterfaceRequest()
        {
            AssetHandle handle = m_UserInterfaceRequest;
            m_UserInterfaceRequest = 0;
            return handle;
        }

        AssetHandle GetMaterialEditorRequest()
        {
            AssetHandle handle = m_MaterialEditorRequest;
            m_MaterialEditorRequest = 0;
            return handle;
        }

        std::filesystem::path GetAnimationEditorRequest()
        {
            std::filesystem::path path = m_AnimationEditorRequest;
            m_AnimationEditorRequest.clear();
            return path;
        }

    private:
        enum class CreationType
        {
            None = 0,
            Folder,
            CSharpScript,
            Scene,
            Screen,
            Widget,
            Material,
            Shader,
            ParticleEmitter,
            SpriteAnimation,
            TileMap,
            TileSet
        };

        void DrawCreateMenu(const std::filesystem::path &targetDirectory, bool nested = true);
        void BeginCreation(CreationType creationType, const std::filesystem::path &targetDirectory,
                           const char *defaultName);
        void DrawCreationModal();
        bool CreatePendingItem();
        bool ValidateCreationName(const std::string &name, std::string &errorMessage) const;
        bool IsPathInsideAssetsDirectory(const std::filesystem::path &path) const;
        bool CreateFolder(const std::filesystem::path &directory, const std::string &folderName);
        bool CreateCSharpScript(const std::filesystem::path& directory, const std::string& className);
        bool CreateSceneAsset(const std::filesystem::path &directory, const std::string &sceneName);
        bool CreateMaterialAsset(const std::filesystem::path &directory, const std::string &materialName,
                                 AssetHandle shaderHandle = 0);
        bool CreateShaderAsset(const std::filesystem::path &directory, const std::string &shaderName);
        void OpenShaderAssetInIde(const std::filesystem::path &absoluteShaderPath);
        void BeginMaterialCreationWithDefaultShader(const std::filesystem::path &targetDirectory);
        void BeginMaterialCreationFromShader(const std::filesystem::path &relativeShaderPath);
        bool CreateParticleEmitterAsset(const std::filesystem::path &directory,
                                        const std::string &emitterName);
        bool CreateSpriteAnimationAsset(const std::filesystem::path &directory,
                                        const std::string &animationName);
        bool CreateTileSetAsset(const std::filesystem::path &directory,
                                const std::string &tileSetName);
        bool CreateTileMapAssetPair(const std::filesystem::path &directory,
                                    const std::string &tileMapName);
        AssetHandle RegisterCreatedAsset(const std::filesystem::path &absolutePath,
                                         bool persistRegistry = true);
        void ImportSingleFile(const std::filesystem::path& sourcePath,const std::filesystem::path& assetsDirectory);
        std::filesystem::path ResolveUniqueDestination(const std::filesystem::path& destinationDirectory,  const std::filesystem::path& fileName) const;
        std::filesystem::path m_BaseDirectory;
        std::filesystem::path m_CurrentDirectory;

        Ref<Texture2D> m_DirectoryIcon;
        Ref<Texture2D> m_FileIcon;
        Ref<Texture2D> m_ScriptIcon;
        Ref<Texture2D> m_SceneIcon;
        
        void DrawTree(const std::filesystem::path& path, const std::filesystem::path& assetsPath);
        void RequestOpenScene(const std::filesystem::path& relativePath);
        bool TryAcceptPrefabDrop(const std::filesystem::path& directory);
        void DrawNavigation();
        void DrawContentDetailBar();
        void DrawAssetGrid();
        void DrawAssetItem(size_t index, float width);
        void DrawPreview(const std::filesystem::path& relativePath, AssetType type, bool directory,
                         float left, float top, float size, bool hovered);
        void Navigate(const std::filesystem::path& directory);
        void RebuildEntries();
        void OpenItem(const std::filesystem::path& path);
        void RequestDeletion();
        void DrawDeletionConfirmation();
        void DeleteSelection();
        void DuplicateSelection(bool includeScripts = false);
        void BeginRename(const std::filesystem::path& path);
        void FinishRename();
        void Remember(const std::filesystem::path& path);
        void DrawShortcuts();
        bool IsOnPathToCurrentDirectory(const std::filesystem::path& path) const;
        static std::string TruncateTextToWidth(const char* text, float maxWidth);
        static bool ShouldHideFromContentBrowser(const std::filesystem::path& path);
        Ref<Texture2D> GetOrLoadImageThumbnail(const std::filesystem::path& relativePath);
        void BeginStaticMeshSourceImport(const std::filesystem::path &relativeSourcePath);
        void BeginStaticMeshReimport(const std::filesystem::path &relativeHmeshPath);
        void DrawStaticMeshImportDialogIfNeeded();

        std::unordered_map<std::string, Ref<Texture2D>> m_ImageThumbnailCache;
        StaticMeshImportDialogState m_StaticMeshImportDialogState{};

        std::function<void()> m_OnScriptChanged;
        struct BrowserEntry
        {
            std::filesystem::path Path;
            AssetType Type;
            bool Directory;
        };

        std::function<void(const std::filesystem::path&, const std::filesystem::path&)> m_OnAssetRenamed;
        std::vector<BrowserEntry> m_Entries;
        std::function<void(const std::filesystem::path&)> m_OnAssetDeleted;
        std::vector<std::filesystem::path> m_Recent;
        std::set<std::filesystem::path> m_Favorites, m_Selection;
        std::filesystem::path m_SelectionAnchor, m_RenamePath, m_PendingDirectory;
        std::array<char, 256> m_Search{};
        std::array<char, 512> m_RenameText{};
        std::string m_OperationError;
        int m_TypeFilter = 0;
        float m_ThumbnailSize = 80.0f;
        bool m_ListView = false;
        bool m_HasFocus = false;
        bool m_FocusRename = false;
        bool m_ConfirmScriptCopy = false;
        bool m_ConfirmDeletion = false;
        std::vector<std::filesystem::path> m_PendingDeletion;
        bool m_RefreshEntries = true;
        bool m_RefreshPreviews = false;
        std::filesystem::path m_PendingReveal;
        std::function<void(const std::string&)> m_OnScriptCreated;
        std::function<void(const std::string&, const std::string&)> m_OnScriptRenamed;
        bool m_ScrollToTop = false;
        double m_NextRefresh = 0;
        std::unordered_map<uint64_t, std::array<float, 64>> m_Waveforms;
        std::unordered_map<uint64_t, ParticleSystem> m_ParticlePreviews;
        std::unordered_map<uint64_t, float> m_EmissionRemainders;
        bool m_ScrollToSelectedItem = false;

        AssetHandle m_TextureInspectorRequest = 0;
        AssetHandle m_UserInterfaceRequest = 0;
        AssetHandle m_MaterialEditorRequest = 0;
        std::filesystem::path m_AnimationEditorRequest;
        std::filesystem::path m_SceneOpenRequest;
        UUID m_PrefabSaveEntityIdentifier = UUID(0);
        std::filesystem::path m_PrefabSaveDirectory;
        bool m_PrefabDropEnabled = true;
        CreationType m_PendingCreationType = CreationType::None;
        AssetHandle m_PendingCreationShaderHandle = 0;
        std::filesystem::path m_CreationTargetDirectory;
        std::array<char, 128> m_CreationNameBuffer{};
        std::string m_CreationErrorMessage;
        bool m_OpenCreationModal = false;
    };
}
