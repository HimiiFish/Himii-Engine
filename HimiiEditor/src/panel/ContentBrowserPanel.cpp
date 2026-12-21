#include "Hepch.h"
#include "ContentBrowserPanel.h"
#include "Module/UserInterface/UserInterfaceAsset.h"
#include "panel/SceneHierarchyPanel.h"
#include "EditorExternalFileDrop.h"
#include "Project/Project.h"
#include "Resource/ResourceSystem.h"
#include "Resource/AssetManager.h"
#include "Resource/SpriteSheetUtility.h"
#include "Module/Render/Mesh/MaterialAsset.h"
#include "Module/Render/Mesh/MaterialAssetSerializer.h"
#include "Module/Render/Shader/BuiltinShaderRegistry.h"
#include "Module/Render/Shader/ShaderAsset.h"
#include "Module/Render/Shader/ShaderAssetSerializer.h"
#include "Module/Script/ScriptIDELauncher.h"
#include "ScriptSource.h"
#include "panel/MaterialThumbnailUtility.h"
#include "Module/Render/Mesh/MeshAssetSerializer.h"
#include "Module/Render/Mesh/StaticMeshImporter.h"
#include "Module/Render/Mesh/MeshCompanionImport.h"
#include "Module/Render/Mesh/StaticMeshImportSettings.h"
#include "Module/Particle/ParticleEmitterAssetSerializer.h"
#include "Module/Animation/SpriteAnimationSerializer.h"
#include "Module/Tilemap/TileMapDataSerializer.h"
#include "Module/Tilemap/TileSetSerializer.h"
#include "World/Scene/Entity.h"
#include "World/Scene/Scene.h"
#include "World/Scene/SceneSerializer.h"
#include "World/Scene/Components.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "EngineCore/Core/Log.h"

#include <fstream>
#include <cmath>
#include <type_traits>
#include "Module/Animation/SpriteAnimation.h"
#include "Module/Audio/SoundAsset.h"
#include "Module/Particle/ParticleEmitterAsset.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <unordered_set>
#include <imgui.h>
#include <imgui_internal.h>

namespace Himii
{

    static bool IsImageFileExtension(const std::filesystem::path& filePath)
    {
        std::string extension = filePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp"
               || extension == ".tga";
    }

    bool ContentBrowserPanel::ShouldHideFromContentBrowser(const std::filesystem::path& path)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension == ".meta" || extension == ".ienv")
            return true;

        for (const auto &pathPart : path)
        {
            if (pathPart == "Saved" || pathPart == "EnvironmentBake")
                return true;
        }

        return IsStaticMeshSourceExtension(extension);
    }

    Ref<Texture2D> ContentBrowserPanel::GetOrLoadImageThumbnail(
            const std::filesystem::path& relativePath)
    {
        const std::string cacheKey = relativePath.generic_string();
        const auto cacheIterator = m_ImageThumbnailCache.find(cacheKey);
        if (cacheIterator != m_ImageThumbnailCache.end())
            return cacheIterator->second;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return nullptr;

        const AssetHandle textureHandle = assetManager->ImportAsset(relativePath);
        if (textureHandle == 0)
            return nullptr;

        Ref<Asset> asset = assetManager->GetAsset(textureHandle);
        if (!asset)
            return nullptr;

        Ref<Texture2D> texture = std::static_pointer_cast<Texture2D>(asset);
        m_ImageThumbnailCache.emplace(cacheKey, texture);
        return texture;
    }

    static void DrawAspectFitThumbnail(const Ref<Texture2D>& texture, const ImVec2& boxMin, float boxSize)
    {
        if (!texture)
            return;

        const uint32_t textureWidth = texture->GetWidth();
        const uint32_t textureHeight = texture->GetHeight();
        if (textureWidth == 0 || textureHeight == 0)
            return;

        const float sourceWidth = static_cast<float>(textureWidth);
        const float sourceHeight = static_cast<float>(textureHeight);
        const float scale = std::min(boxSize / sourceWidth, boxSize / sourceHeight);
        const float displayWidth = sourceWidth * scale;
        const float displayHeight = sourceHeight * scale;

        const ImVec2 imageMin(boxMin.x + (boxSize - displayWidth) * 0.5f,
                              boxMin.y + (boxSize - displayHeight) * 0.5f);
        const ImVec2 imageMax(imageMin.x + displayWidth, imageMin.y + displayHeight);

        const auto& textureUvCorners = SpriteSheetUtility::FullTextureImGuiUvCorners;
        ImGui::GetWindowDrawList()->AddImage(
                (ImTextureID)(intptr_t)texture->GetRendererID(), imageMin, imageMax,
                ImVec2(textureUvCorners.TopLeft.x, textureUvCorners.TopLeft.y),
                ImVec2(textureUvCorners.BottomRight.x, textureUvCorners.BottomRight.y));
    }

    static std::filesystem::path NormalizePath(const std::filesystem::path& path)
    {
        std::error_code errorCode;
        std::filesystem::path normalizedPath = std::filesystem::weakly_canonical(path, errorCode);
        if (errorCode)
            normalizedPath = path.lexically_normal();
        return normalizedPath;
    }

    std::string ContentBrowserPanel::TruncateTextToWidth(const char* text, float maxWidth)
    {
        if (!text || text[0] == '\0')
            return {};

        const ImVec2 fullTextSize = ImGui::CalcTextSize(text);
        if (fullTextSize.x <= maxWidth)
            return text;

        constexpr const char* ellipsis = "...";
        const float ellipsisWidth = ImGui::CalcTextSize(ellipsis).x;
        const float maximumTextWidth = maxWidth - ellipsisWidth;
        if (maximumTextWidth <= 0.0f)
            return ellipsis;

        const size_t textLength = std::strlen(text);
        size_t lowIndex = 0;
        size_t highIndex = textLength;
        size_t bestFitIndex = 0;

        while (lowIndex <= highIndex)
        {
            const size_t middleIndex = lowIndex + (highIndex - lowIndex) / 2;
            const ImVec2 partialTextSize = ImGui::CalcTextSize(text, text + middleIndex);
            if (partialTextSize.x <= maximumTextWidth)
            {
                bestFitIndex = middleIndex;
                lowIndex = middleIndex + 1;
            }
            else
            {
                if (middleIndex == 0)
                    break;
                highIndex = middleIndex - 1;
            }
        }

        while (bestFitIndex > 0 && (static_cast<unsigned char>(text[bestFitIndex]) & 0xc0) == 0x80)
            --bestFitIndex;
        std::string truncatedText(text, bestFitIndex);
        truncatedText += ellipsis;
        return truncatedText;
    }

    bool ContentBrowserPanel::IsOnPathToCurrentDirectory(const std::filesystem::path& path) const
    {
        const std::filesystem::path normalizedPath = NormalizePath(path);
        const std::filesystem::path normalizedCurrentDirectory = NormalizePath(m_CurrentDirectory);

        if (normalizedPath == normalizedCurrentDirectory)
            return true;

        std::error_code errorCode;
        const std::filesystem::path relativePath =
                std::filesystem::relative(normalizedCurrentDirectory, normalizedPath, errorCode);
        if (errorCode || relativePath.empty())
            return false;

        const std::string relativeString = relativePath.generic_string();
        return relativeString.rfind("..", 0) != 0;
    }

    namespace
    {
        struct AssetCategory
        {
            const char* Label;
            AssetType Type;
            ImU32 Color;
        };

        constexpr AssetCategory Categories[] = {
            {"All types", AssetType::None, IM_COL32(145, 150, 158, 255)},
            {"Texture", AssetType::Texture2D, IM_COL32(97, 159, 211, 255)},
            {"Material", AssetType::Material, IM_COL32(110, 184, 134, 255)},
            {"User Interface", AssetType::UserInterface, IM_COL32(95, 175, 192, 255)},
            {"Prefab", AssetType::Prefab, IM_COL32(175, 142, 211, 255)},
            {"Animation", AssetType::SpriteAnimation, IM_COL32(226, 151, 93, 255)},
            {"Audio", AssetType::SoundAsset, IM_COL32(219, 192, 102, 255)},
            {"Particle", AssetType::ParticleEmitter, IM_COL32(213, 110, 110, 255)},
            {"Mesh", AssetType::Mesh, IM_COL32(108, 182, 182, 255)},
            {"Scene", AssetType::Scene, IM_COL32(118, 145, 209, 255)},
            {"Shader", AssetType::Shader, IM_COL32(144, 174, 122, 255)},
            {"Tilemap", AssetType::TileMap, IM_COL32(133, 170, 147, 255)},
            {"Tile Set", AssetType::TileSet, IM_COL32(147, 187, 160, 255)},
            {"Font", AssetType::Font, IM_COL32(193, 154, 176, 255)},
            {"Environment", AssetType::EnvironmentMap, IM_COL32(143, 193, 219, 255)},
            {"Script", AssetType::None, IM_COL32(139, 163, 220, 255)}
        };

        std::string Lowercase(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return text;
        }

        int CategoryIndex(const std::filesystem::path& path, AssetType type)
        {
            if (type == AssetType::None)
                return Lowercase(path.extension().string()) == ".cs" ? IM_ARRAYSIZE(Categories) - 1 : 0;
            for (int index = 1; index < IM_ARRAYSIZE(Categories); ++index)
                if (Categories[index].Type == type)
                    return index;
            return 0;
        }
    }

    void ContentBrowserPanel::Navigate(const std::filesystem::path& directory)
    {
        std::error_code error;
        if (!std::filesystem::is_directory(directory, error) || !IsPathInsideAssetsDirectory(directory))
            return;
        m_CurrentDirectory = directory;
        m_ScrollToTop = true;
        m_FocusRename = false;
        m_Search.fill(0);
        m_TypeFilter = 0;
        m_RenamePath.clear();
        m_Selection.clear();
        m_SelectionAnchor.clear();
        m_ScrollToSelectedItem = false;
        m_RefreshEntries = true;
    }

    void ContentBrowserPanel::DrawNavigation()
    {
        if (ImGui::Button("+ Create"))
            ImGui::OpenPopup("CreateAsset");
        if (ImGui::BeginPopup("CreateAsset"))
        {
            DrawCreateMenu(m_CurrentDirectory, false);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_CurrentDirectory == m_BaseDirectory);
        if (ImGui::ArrowButton("##Parent", ImGuiDir_Up))
            Navigate(m_CurrentDirectory.parent_path());
        ImGui::EndDisabled();
        ImGui::SameLine();
        const bool favorite = m_Favorites.count(m_CurrentDirectory) != 0;
        if (ImGui::Button(favorite ? "Unpin" : "Pin"))
        {
            if (favorite)
                m_Favorites.erase(m_CurrentDirectory);
            else
                m_Favorites.insert(m_CurrentDirectory);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Toggle current folder in Favorites");
        if (ImGui::GetContentRegionAvail().x > 340)
            ImGui::SameLine();
        const float filterWidth = ImGui::GetFontSize() * 8;
        ImGui::SetNextItemWidth(std::max(70.0f, ImGui::GetContentRegionAvail().x - filterWidth - ImGui::GetStyle().ItemSpacing.x));
        bool changed = ImGui::InputTextWithHint("##ProjectSearch", "Search all assets...", m_Search.data(),
                                                m_Search.size(), ImGuiInputTextFlags_EscapeClearsAll);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(filterWidth);
        if (ImGui::BeginCombo("##AssetType", Categories[m_TypeFilter].Label))
        {
            for (int index = 0; index < IM_ARRAYSIZE(Categories); ++index)
                if (ImGui::Selectable(Categories[index].Label, m_TypeFilter == index))
                {
                    m_TypeFilter = index;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        if (changed)
        {
            m_ScrollToTop = true;
            m_FocusRename = false;
            m_ScrollToSelectedItem = false;
            m_Selection.clear();
            m_RenamePath.clear();
            m_SelectionAnchor.clear();
            m_RefreshEntries = true;
        }
    }

    void ContentBrowserPanel::RebuildEntries()
    {
        m_Entries.clear();
        const std::string query = Lowercase(m_Search.data());
        const bool recursive = !query.empty() || m_TypeFilter != 0;
        std::error_code error;
        auto collect = [&](auto iterator)
        {
            using Iterator = decltype(iterator);
            for (; iterator != Iterator{} && !error; iterator.increment(error))
            {
                const auto& path = iterator->path();
                const auto relative = path.lexically_relative(m_BaseDirectory);
                if (ShouldHideFromContentBrowser(relative) || iterator->is_symlink(error))
                {
                    if constexpr (std::is_same_v<Iterator, std::filesystem::recursive_directory_iterator>)
                        iterator.disable_recursion_pending();
                    continue;
                }
                if (!query.empty() && Lowercase(path.filename().u8string()).find(query) == std::string::npos)
                    continue;
                const bool directory = iterator->is_directory(error);
                const AssetType type = directory ? AssetType::None :
                        AssetManager::GetAssetTypeFromExtension(path.extension().string());
                if (m_TypeFilter && (directory || CategoryIndex(path, type) != m_TypeFilter))
                    continue;
                m_Entries.push_back({path, type, directory});
            }
        };
        const auto options = std::filesystem::directory_options::skip_permission_denied;
        if (recursive)
            collect(std::filesystem::recursive_directory_iterator(m_BaseDirectory, options, error));
        else
            collect(std::filesystem::directory_iterator(m_CurrentDirectory, options, error));
        if (error)
            m_OperationError = error.message();
        std::sort(m_Entries.begin(), m_Entries.end(), [](const BrowserEntry& left, const BrowserEntry& right)
        {
            return left.Directory != right.Directory ? left.Directory : left.Path < right.Path;
        });
        for (auto iterator = m_Selection.begin(); iterator != m_Selection.end();)
        {
            if (!std::filesystem::exists(*iterator, error))
                iterator = m_Selection.erase(iterator);
            else
                ++iterator;
        }
        if (!m_RenamePath.empty() && !m_Selection.count(m_RenamePath))
        {
            m_RenamePath.clear();
            m_FocusRename = false;
        }
        m_RefreshEntries = false;
        m_NextRefresh = ImGui::GetTime() + (recursive ? 3.0 : 1.0);
    }

    void ContentBrowserPanel::Remember(const std::filesystem::path& path)
    {
        m_Recent.erase(std::remove(m_Recent.begin(), m_Recent.end(), path), m_Recent.end());
        m_Recent.insert(m_Recent.begin(), path);
        if (m_Recent.size() > 12)
            m_Recent.pop_back();
    }

    void ContentBrowserPanel::DrawShortcuts()
    {
        auto drawSection = [&](const char* name, const auto& paths)
        {
            if (paths.empty() || !ImGui::CollapsingHeader(name, ImGuiTreeNodeFlags_DefaultOpen))
                return;
            std::filesystem::path chosen;
            for (const auto& path : paths)
            {
                std::error_code error;
                if (!std::filesystem::exists(path, error))
                    continue;
                ImGui::PushID(path.u8string().c_str());
                if (ImGui::Selectable(path.filename().u8string().c_str(), m_CurrentDirectory == path))
                    chosen = path;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", path.lexically_relative(m_BaseDirectory).u8string().c_str());
                ImGui::PopID();
            }
            if (!chosen.empty())
            {
                if (std::filesystem::is_directory(chosen))
                    Navigate(chosen);
                else
                {
                    Navigate(chosen.parent_path());
                    m_Selection = {chosen};
                    m_ScrollToSelectedItem = true;
                    OpenItem(chosen);
                }
            }
        };
        ImGui::PushID("Favorites");
        drawSection("Favorites", m_Favorites);
        ImGui::PopID();
        ImGui::PushID("Recent");
        drawSection("Recent", m_Recent);
        ImGui::PopID();
    }

    void ContentBrowserPanel::DrawContentDetailBar()
    {
        ImGui::TextDisabled("%zu items  /  %zu selected", m_Entries.size(), m_Selection.size());
        const float remaining = ImGui::GetContentRegionAvail().x;
        if (remaining > 350)
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(), remaining - 210.0f));
        if (ImGui::SmallButton(m_ListView ? "Grid" : "List"))
            m_ListView = !m_ListView;
        if (!m_ListView)
        {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(std::min(150.0f, ImGui::GetContentRegionAvail().x));
            ImGui::SliderFloat("##ThumbnailSize", &m_ThumbnailSize, 40, 160, "%.0f px");
        }
    }

    ContentBrowserPanel::ContentBrowserPanel() : m_CurrentDirectory("")
    {
        m_DirectoryIcon = Texture2D::Create("resources/icons/Folder.png");
        m_FileIcon = Texture2D::Create("resources/icons/doc.png");
        m_ScriptIcon = Texture2D::Create("resources/icons/Script.png");
        m_SceneIcon = Texture2D::Create("resources/icons/Scene.png");
    }

    void ContentBrowserPanel::BeginRename(const std::filesystem::path& path)
    {
        m_RenamePath = path;
        const auto name = std::filesystem::is_directory(path) ? path.filename() : path.stem();
        std::snprintf(m_RenameText.data(), m_RenameText.size(), "%s", name.u8string().c_str());
        m_FocusRename = true;
        m_ScrollToSelectedItem = true;
    }

    void ContentBrowserPanel::FinishRename()
    {
        const auto source = m_RenamePath;
        const std::string name = m_RenameText.data();
        const bool valid = ValidateCreationName(name, m_OperationError);
        m_RenamePath.clear();
        if (!valid)
            return;
        auto destination = source.parent_path() / std::filesystem::u8path(name);
        if (!std::filesystem::is_directory(source))
            destination += source.extension();
        if (source == destination)
            return;
        ScriptSource::RenamePlan plan;
        if (source.extension() == ".cs" && !std::filesystem::is_directory(source)
            && !ScriptSource::PrepareRename(source, name, plan, m_OperationError))
            return;
        auto manager = ResourceSystem::GetAssetManager();
        if (!manager || !manager->RenameAsset(source.lexically_relative(m_BaseDirectory),
                                             destination.lexically_relative(m_BaseDirectory), m_OperationError))
            return;

        if (!plan.Updated.empty())
        {
            if (!ScriptSource::CommitRename(source, destination, plan))
            {
                std::string rollback;
                if (manager->RenameAsset(destination.lexically_relative(m_BaseDirectory),
                                         source.lexically_relative(m_BaseDirectory), rollback))
                    m_OperationError = "Could not update the class. The original script was restored.";
                else
                    m_OperationError = "Could not update the class or restore the filename. " + rollback;
                return;
            }
            if (m_OnScriptRenamed)
                m_OnScriptRenamed(plan.OldClass, plan.NewClass);
        }

        auto remap = [&](std::filesystem::path& path)
        {
            const auto suffix = path.lexically_relative(source);
            if (suffix == ".")
                path = destination;
            else if (!suffix.empty() && *suffix.begin() != "..")
                path = destination / suffix;
        };
        remap(m_CurrentDirectory);
        for (auto& path : m_Recent) remap(path);
        std::set<std::filesystem::path> favorites;
        for (auto path : m_Favorites)
        {
            remap(path);
            favorites.insert(path);
        }
        m_Favorites.swap(favorites);
        m_Selection = {destination};
        m_SelectionAnchor = destination;
        m_ImageThumbnailCache.clear();
        m_RefreshEntries = true;
        m_ScrollToSelectedItem = true;
        if (m_OnAssetRenamed)
            m_OnAssetRenamed(source, destination);
        if ((destination.extension() == ".cs" || std::filesystem::is_directory(destination)) && m_OnScriptChanged)
            m_OnScriptChanged();
    }

    void ContentBrowserPanel::RequestDeletion()
    {
        if (m_Selection.empty() || !m_RenamePath.empty())
            return;
        m_PendingDeletion.assign(m_Selection.begin(), m_Selection.end());
        m_ConfirmDeletion = true;
    }

    void ContentBrowserPanel::DrawDeletionConfirmation()
    {
        if (m_ConfirmDeletion)
        {
            ImGui::OpenPopup("Delete");
            m_ConfirmDeletion = false;
        }
        if (!ImGui::BeginPopupModal("Delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            return;
        const float unit = ImGui::GetFontSize();
        const float width = 21 * unit;
        ImGui::TextUnformatted("确认删除资源？");

        ImGui::Spacing();
        const bool scroll = m_PendingDeletion.size() > 5;
        if (scroll)
            ImGui::BeginChild("Selected assets", {width, 5 * ImGui::GetTextLineHeightWithSpacing()});
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + (scroll ? ImGui::GetContentRegionAvail().x : width));
        for (const auto& path : m_PendingDeletion)
            ImGui::TextUnformatted(path.lexically_relative(m_BaseDirectory).generic_u8string().c_str());
        ImGui::PopTextWrapPos();
        if (scroll)
            ImGui::EndChild();

        ImGui::Spacing();
        ImGui::Spacing();
        const float buttonWidth = 5 * unit;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + width - 2 * buttonWidth - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::Button("OK", {buttonWidth, 0}))
        {
            DeleteSelection();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", {buttonWidth, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            m_PendingDeletion.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::EndPopup();
    }

    void ContentBrowserPanel::DeleteSelection()
    {
        auto manager = ResourceSystem::GetAssetManager();
        if (!manager || m_PendingDeletion.empty())
            return;
        std::vector<std::filesystem::path> relativePaths;
        std::set<std::filesystem::path> scriptSources;
        for (const auto& path : m_PendingDeletion)
        {
            relativePaths.push_back(path.lexically_relative(m_BaseDirectory));
            std::error_code error;
            if (std::filesystem::is_directory(path, error) || Lowercase(path.extension().u8string()) == ".cs")
                scriptSources.insert(path);
        }
        manager->DeleteAssets(relativePaths, m_OperationError);
        bool scriptsChanged = false;
        for (const auto& path : m_PendingDeletion)
        {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(path, error);
            if (status.type() != std::filesystem::file_type::not_found)
                continue;
            m_Selection.erase(path);
            auto removed = [&](const std::filesystem::path& candidate)
            {
                const auto suffix = candidate.lexically_relative(path);
                return !suffix.empty() && *suffix.begin() != "..";
            };
            m_Recent.erase(std::remove_if(m_Recent.begin(), m_Recent.end(), removed), m_Recent.end());
            for (auto iterator = m_Favorites.begin(); iterator != m_Favorites.end();)
            {
                if (removed(*iterator))
                    iterator = m_Favorites.erase(iterator);
                else
                    ++iterator;
            }
            if (m_OnAssetDeleted)
                m_OnAssetDeleted(path);
            scriptsChanged |= scriptSources.count(path) != 0;
        }
        m_SelectionAnchor.clear();
        m_PendingDeletion.clear();
        Refresh();
        if (scriptsChanged && m_OnScriptChanged)
            m_OnScriptChanged();
    }

    void ContentBrowserPanel::DuplicateSelection(bool includeScripts)
    {
        auto manager = ResourceSystem::GetAssetManager();
        if (!manager)
            return;
        std::set<std::filesystem::path> copies;
        for (const auto& source : m_Selection)
        {
            std::error_code error;
            if (!std::filesystem::is_regular_file(source, error))
            {
                m_OperationError = "Duplicate supports individual files. Select files only.";
                return;
            }
            if (!includeScripts && Lowercase(source.extension().string()) == ".cs")
            {
                m_ConfirmScriptCopy = true;
                return;
            }
        }
        for (const auto& source : m_Selection)
        {
            const auto target = ResolveUniqueDestination(source.parent_path(), source.filename());
            if (!manager->DuplicateAsset(source.lexically_relative(m_BaseDirectory),
                                         target.lexically_relative(m_BaseDirectory), m_OperationError))
                break;
            copies.insert(target);
            if (target.extension() == ".cs" && m_OnScriptChanged)
                m_OnScriptChanged();
        }
        if (!copies.empty())
        {
            m_Selection.swap(copies);
            m_SelectionAnchor = *m_Selection.begin();
            m_ScrollToSelectedItem = true;
            m_RefreshEntries = true;
        }
    }

    void ContentBrowserPanel::OpenItem(const std::filesystem::path& path)
    {
        if (std::filesystem::is_directory(path))
        {
            m_PendingDirectory = path;
            return;
        }
        Remember(path);
        const auto relative = path.lexically_relative(m_BaseDirectory);
        const auto extension = Lowercase(path.extension().string());
        if (extension == ".anim")
            m_AnimationEditorRequest = path;
        else if (extension == ".himii")
            RequestOpenScene(relative);
        else if (extension == ".cs")
            ScriptIDELauncher::OpenScript(Project::GetProjectDirectory(), Project::GetConfig().Name, path);
        else if (extension == ".hshader")
            OpenShaderAssetInIde(path);
        else if (auto manager = ResourceSystem::GetAssetManager())
        {
            if (extension == UserInterfaceAsset::Extension)
                m_UserInterfaceRequest = manager->ImportAsset(relative);
            else if (IsImageFileExtension(path))
                m_TextureInspectorRequest = manager->ImportAsset(relative);
            else if (extension == ".hmaterial")
                m_MaterialEditorRequest = manager->ImportAsset(relative);
        }
    }

    void ContentBrowserPanel::DrawPreview(const std::filesystem::path& relativePath, AssetType type, bool directory,
                                          float left, float top, float size, bool hovered)
    {
        const ImVec2 origin(left, top);
        if (directory)
        {
            DrawAspectFitThumbnail(m_DirectoryIcon, origin, size);
            return;
        }
        if (type == AssetType::UserInterface)
        {
            auto* drawing = ImGui::GetWindowDrawList();
            const auto point = [=](float horizontal, float vertical)
            {
                return ImVec2(left + size * horizontal, top + size * vertical);
            };
            const auto color = IM_COL32(129, 196, 210, 255);
            const float line = std::max(1.0f, size * 0.035f);
            drawing->AddRect(point(0.08f, 0.16f), point(0.92f, 0.84f), color, line, 0, line);
            drawing->AddLine(point(0.08f, 0.32f), point(0.92f, 0.32f), color, line);
            drawing->AddRectFilled(point(0.17f, 0.42f), point(0.39f, 0.74f), color, line * 0.5f);
            drawing->AddLine(point(0.48f, 0.46f), point(0.82f, 0.46f), color, line);
            drawing->AddLine(point(0.48f, 0.59f), point(0.72f, 0.59f), color, line);
            return;
        }

        auto manager = ResourceSystem::GetAssetManager();
        Ref<Texture2D> preview;
        glm::ivec4 rectangle(0);
        auto drawSprite = [&](AssetHandle sprite)
        {
            if (const auto* definition = manager->GetSpriteDefinition(sprite))
            {
                rectangle = definition->PixelRect;
                preview = manager->ResolveSprite(sprite).Texture;
            }
        };
        if (manager && type == AssetType::Texture2D)
        {
            preview = GetOrLoadImageThumbnail(relativePath);
            if (hovered && preview)
            {
                const auto& sprites = manager->GetSpritesForTexture(preview->Handle);
                if (!sprites.empty())
                {
                    const float position = std::clamp((ImGui::GetMousePos().x - left) / size, 0.0f, 1.0f);
                    const size_t index = std::min(sprites.size() - 1, static_cast<size_t>(position * sprites.size()));
                    rectangle = sprites[index].PixelRect;
                }
            }
        }
        else if (manager && (type == AssetType::Scene || type == AssetType::Prefab || type == AssetType::Mesh
                             || type == AssetType::Material || type == AssetType::SoundAsset
                             || type == AssetType::ParticleEmitter || type == AssetType::SpriteAnimation))
        {
            auto handle = manager->FindAssetHandleByFilePath(relativePath);
            if (handle == 0)
                handle = manager->ImportAsset(relativePath);
            if (type == AssetType::SpriteAnimation)
            {
                auto animation = std::dynamic_pointer_cast<SpriteAnimation>(manager->GetAsset(handle));
                const auto* clip = animation ? animation->GetPrimaryClip() : nullptr;
                const AssetHandle atlas = animation ? animation->GetAtlasTextureHandle() : AssetHandle(0);
                const size_t count = clip ? clip->GetFrameCount(atlas) : 0;
                if (count)
                {
                    const int frame = hovered ? static_cast<int>(std::fmod(ImGui::GetTime() *
                            std::max(0.0f, clip->FrameRate), static_cast<double>(count))) : 0;
                    if (clip->UsesAtlasFrames(atlas))
                    {
                        preview = std::dynamic_pointer_cast<Texture2D>(manager->GetAsset(atlas));
                        rectangle = SpriteSheetUtility::AtlasGridCoordsToPixelRect(
                                clip->GetAtlasFrameCoordinates(frame), animation->GetAtlasGridCellSize());
                    }
                    else
                    {
                        const auto frameHandle = clip->GetFrame(frame, atlas);
                        if (manager->IsSpriteHandle(frameHandle))
                            drawSprite(frameHandle);
                        else
                            preview = std::dynamic_pointer_cast<Texture2D>(manager->GetAsset(frameHandle));
                    }
                }
            }
            else if (type == AssetType::SoundAsset)
            {
                auto sound = std::dynamic_pointer_cast<SoundAsset>(manager->GetAsset(handle));
                if (sound && sound->IsValid())
                {
                    auto [iterator, inserted] = m_Waveforms.try_emplace(handle);
                    auto& peaks = iterator->second;
                    if (inserted)
                    {
                        const auto& samples = sound->GetPulseCodeModulationSamples();
                        for (size_t index = 0; index < peaks.size(); ++index)
                        {
                            const size_t end = samples.size() * (index + 1) / peaks.size();
                            for (size_t sample = samples.size() * index / peaks.size(); sample < end; ++sample)
                                peaks[index] = std::max(peaks[index], std::abs(samples[sample]));
                        }
                    }
                    const float step = size / static_cast<float>(peaks.size());
                    for (size_t index = 0; index < peaks.size(); ++index)
                    {
                        const float x = left + (index + 0.5f) * step;
                        const float half = std::max(0.6f, std::min(1.0f, peaks[index]) * size * 0.46f);
                        ImGui::GetWindowDrawList()->AddLine(ImVec2(x, top + size * 0.5f - half),
                                ImVec2(x, top + size * 0.5f + half), IM_COL32(232, 201, 116, 255), std::max(1.0f, step * 0.8f));
                    }
                    return;
                }
            }
            else if (type == AssetType::ParticleEmitter)
            {
                const auto emitter = std::dynamic_pointer_cast<ParticleEmitterAsset>(manager->GetAsset(handle));
                if (emitter)
                {
                    const auto& properties = emitter->TemplateProps;
                    auto [iterator, inserted] = m_ParticlePreviews.try_emplace(handle, 128);
                    auto& particles = iterator->second;
                    float& remainder = m_EmissionRemainders[handle];
                    auto advance = [&](float seconds)
                    {
                        particles.OnUpdate(seconds);
                        remainder += std::clamp(emitter->EmissionRate, 0.0f, 512.0f) * seconds;
                        while (remainder >= 1.0f)
                        {
                            particles.Emit(properties);
                            remainder -= 1.0f;
                        }
                    };
                    if (inserted)
                    {
                        for (int step = 0; step < 20; ++step)
                            advance(0.04f);
                        particles.Emit(properties);
                    }
                    if (hovered)
                        advance(std::min(ImGui::GetIO().DeltaTime, 0.1f));

                    const float extent = std::max(0.1f, std::max(properties.sizeBegin, properties.sizeEnd) +
                            (glm::length(properties.velocity) + glm::length(properties.velocityVariation)) * properties.lifetime);
                    const float scale = size * 0.45f / extent;
                    auto* drawing = ImGui::GetWindowDrawList();
                    drawing->PushClipRect(origin, ImVec2(left + size, top + size), true);
                    particles.ForEachAlive([&](const ParticleSystem::ParticleView& particle)
                    {
                        const float progress = 1 - particle.remainingLife / std::max(0.001f, particle.lifetime);
                        const auto tint = glm::mix(particle.colorBegin, particle.colorEnd, progress);
                        const auto color = ImGui::GetColorU32(ImVec4(tint.r, tint.g, tint.b, tint.a));
                        const float half = std::max(0.6f, glm::mix(particle.sizeBegin, particle.sizeEnd, progress) * scale * 0.5f);
                        const auto offset = (particle.position - properties.position) * scale;
                        const ImVec2 center(left + size * 0.5f + offset.x, top + size * 0.5f - offset.y);
                        if (particle.shape == ParticleShape::Circle)
                            drawing->AddCircleFilled(center, half, color);
                        else
                        {
                            const ImVec2 first(center.x - half, center.y - half), last(center.x + half, center.y + half);
                            if (particle.textureHandle)
                            {
                                auto texture = std::dynamic_pointer_cast<Texture2D>(manager->GetAsset(particle.textureHandle));
                                if (texture)
                                {
                                    const auto& corners = SpriteSheetUtility::FullTextureImGuiUvCorners;
                                    drawing->AddImage((ImTextureID)(intptr_t)texture->GetRendererID(), first, last,
                                            ImVec2(corners.TopLeft.x, corners.TopLeft.y),
                                            ImVec2(corners.BottomRight.x, corners.BottomRight.y), color);
                                    return;
                                }
                            }
                            drawing->AddRectFilled(first, last, color);
                        }
                    });
                    drawing->PopClipRect();
                    return;
                }
            }
            else
                preview = GetOrCreateAssetThumbnail(manager.get(), handle);
        }

        if (!preview)
            preview = Lowercase(relativePath.extension().string()) == ".cs" ? m_ScriptIcon :
                    type == AssetType::Scene || type == AssetType::Prefab ? m_SceneIcon : m_FileIcon;
        if (preview && rectangle.z > 0 && rectangle.w > 0)
        {
            const auto corners = SpriteSheetUtility::PixelRectToImGuiImageUv(rectangle, preview->GetWidth(), preview->GetHeight());
            const float scale = size / std::max(rectangle.z, rectangle.w);
            const ImVec2 minimum(left + (size - rectangle.z * scale) / 2, top + (size - rectangle.w * scale) / 2);
            ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)preview->GetRendererID(), minimum,
                    ImVec2(minimum.x + rectangle.z * scale, minimum.y + rectangle.w * scale),
                    ImVec2(corners.TopLeft.x, corners.TopLeft.y), ImVec2(corners.BottomRight.x, corners.BottomRight.y));
        }
        else
            DrawAspectFitThumbnail(preview, origin, size);
    }

    void ContentBrowserPanel::DrawAssetItem(size_t index, float width)
    {
        const auto& entry = m_Entries[index];
        const auto& path = entry.Path;
        const auto relative = path.lexically_relative(m_BaseDirectory);
        const std::string name = path.filename().u8string();
        const auto& category = Categories[CategoryIndex(path, entry.Type)];
        const float size = m_ListView ? ImGui::GetFrameHeight() : std::min(m_ThumbnailSize, std::max(1.0f, width - 12));
        const float height = m_ListView ? size + 6 : size + ImGui::GetFrameHeight() + 14;
        const bool selected = m_Selection.count(path) != 0;
        const bool editing = m_RenamePath == path;
        ImGui::PushID(relative.generic_u8string().c_str());
        const ImVec2 minimum = ImGui::GetCursorScreenPos();
        if (editing)
            ImGui::Dummy(ImVec2(width, height));
        else
            ImGui::InvisibleButton("##Asset", ImVec2(width, height));
        const ImVec2 maximum = ImGui::GetItemRectMax();
        const bool hovered = ImGui::IsItemHovered();
        if (selected && m_ScrollToSelectedItem && (!m_FocusRename || editing))
        {
            ImGui::SetScrollHereY();
            m_ScrollToSelectedItem = false;
        }
        if (ImGui::IsItemVisible())
        {
            auto* drawing = ImGui::GetWindowDrawList();
            if (selected || hovered)
                drawing->AddRectFilled(minimum, maximum,
                        ImGui::GetColorU32(selected ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered), 4);
            const float left = minimum.x + (m_ListView ? 8.0f : (width - size) * 0.5f);
            const float top = minimum.y + (m_ListView ? 3.0f : 6.0f);
            DrawPreview(relative, entry.Type, entry.Directory, left, top, size, hovered);
            if (!entry.Directory)
            {
                if (m_ListView)
                    drawing->AddRectFilled(minimum, ImVec2(minimum.x + 3, maximum.y), category.Color);
                else
                    drawing->AddRectFilled(ImVec2(minimum.x, top + size + 3), ImVec2(maximum.x, top + size + 6), category.Color);
            }
            if (!editing)
            {
                const float textLeft = m_ListView ? left + size + 8 : minimum.x + 4;
                const bool showType = m_ListView && width > 280;
                const auto label = TruncateTextToWidth(name.c_str(), maximum.x - textLeft - (showType ? 120 : 4));
                const float x = m_ListView ? textLeft : minimum.x + (width - ImGui::CalcTextSize(label.c_str()).x) * 0.5f;
                const float y = m_ListView ? minimum.y + (height - ImGui::GetTextLineHeight()) * 0.5f :
                                             maximum.y - (ImGui::GetFrameHeight() + ImGui::GetTextLineHeight()) * 0.5f;
                drawing->AddText(ImVec2(x, y), ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
                if (showType)
                    drawing->AddText(ImVec2(maximum.x - 112, y), ImGui::GetColorU32(ImGuiCol_Text, 0.8f),
                                     entry.Directory ? "Folder" : entry.Type == AssetType::None && path.extension() != ".cs" ?
                                     "File" : category.Label);
            }
        }

        if (editing)
        {
            const auto after = ImGui::GetCursorScreenPos();
            const float inputWidth = width;
            const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
            ImGui::SetCursorScreenPos(ImVec2(std::min(minimum.x, right - inputWidth), maximum.y - ImGui::GetFrameHeight()));
            ImGui::SetNextItemWidth(inputWidth);
            if (m_FocusRename)
            {
                ImGui::SetKeyboardFocusHere();
                m_FocusRename = false;
            }
            if (ImGui::InputText("##RenameAsset", m_RenameText.data(), m_RenameText.size(),
                                 ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
                FinishRename();
            else if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsItemDeactivated())
                m_RenamePath.clear();
            if (path.extension() == ".cs" && ImGui::IsItemActive())
                ImGui::SetTooltip("Renames the matching class and current scene bindings.\nUse IDE Rename for other references.");
            ImGui::SetCursorScreenPos(after);
            ImGui::Dummy(ImVec2(0, 0));
            ImGui::PopID();
            return;
        }

        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            OpenItem(path);
        else if (ImGui::IsItemClicked() || (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !selected))
        {
            const auto& input = ImGui::GetIO();
            if (!input.KeyCtrl)
                m_Selection.clear();
            if (input.KeyShift && !m_SelectionAnchor.empty())
            {
                const auto anchor = std::find_if(m_Entries.begin(), m_Entries.end(),
                        [&](const BrowserEntry& candidate) { return candidate.Path == m_SelectionAnchor; });
                const size_t first = anchor == m_Entries.end() ? index : static_cast<size_t>(anchor - m_Entries.begin());
                for (size_t position = std::min(first, index); position <= std::max(first, index); ++position)
                    m_Selection.insert(m_Entries[position].Path);
            }
            else
            {
                if (input.KeyCtrl && selected)
                    m_Selection.erase(path);
                else
                    m_Selection.insert(path);
                m_SelectionAnchor = path;
            }
        }
        if (ImGui::BeginDragDropSource())
        {
            if (Lowercase(relative.extension().u8string()) == UserInterfaceAsset::Extension)
            {
                const auto handle = Project::GetAssetManager()->ImportAsset(relative);
                ImGui::SetDragDropPayload("HIMII_UI_ASSET", &handle, sizeof(handle));
            }
            else if (relative.extension() == ".cs")
            {
                const auto itemPath = relative.generic_u8string();
                ImGui::SetDragDropPayload(ScriptSource::DragPayload, itemPath.c_str(), itemPath.size() + 1);
            }
            else
            {
                const auto itemPath = relative.wstring();
                ImGui::SetDragDropPayload("CONTENT_BROWSER_ITEM", itemPath.c_str(), (itemPath.size() + 1) * sizeof(wchar_t));
            }
            ImGui::TextUnformatted(name.c_str());
            ImGui::EndDragDropSource();
        }
        if (entry.Directory && ImGui::BeginDragDropTarget())
        {
            TryAcceptPrefabDrop(path);
            ImGui::EndDragDropTarget();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", relative.generic_u8string().c_str());
        if (ImGui::BeginPopupContextItem("AssetMenu"))
        {
            if (entry.Directory)
                DrawCreateMenu(path);
            if (ImGui::MenuItem("Rename", "F2", false, m_Selection.size() == 1))
                BeginRename(path);
            if (!entry.Directory && ImGui::MenuItem("Duplicate", "Ctrl+D"))
                DuplicateSelection();
            if (ImGui::MenuItem("Delete...", "Delete", false, !m_Selection.empty()))
                RequestDeletion();
            if (m_Favorites.count(path))
            {
                if (ImGui::MenuItem("Remove from Favorites"))
                    m_Favorites.erase(path);
            }
            else if (ImGui::MenuItem("Add to Favorites"))
                m_Favorites.insert(path);
            if (entry.Type == AssetType::Mesh && ImGui::MenuItem("Reimport"))
                BeginStaticMeshReimport(relative);
            if (entry.Type == AssetType::Shader)
            {
                if (ImGui::MenuItem("Open in IDE"))
                    OpenShaderAssetInIde(path);
                if (ImGui::MenuItem("Create Material From Shader"))
                    BeginMaterialCreationFromShader(relative);
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }

    void ContentBrowserPanel::DrawAssetGrid()
    {
        if (m_RefreshEntries || ImGui::GetTime() >= m_NextRefresh)
            RebuildEntries();
        if (m_ScrollToTop)
        {
            ImGui::SetScrollY(0);
            m_ScrollToTop = false;
        }
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput
            && m_RenamePath.empty() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        {
            if (!ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                RequestDeletion();
            if (m_Selection.size() == 1 && ImGui::IsKeyPressed(ImGuiKey_F2, false))
                BeginRename(*m_Selection.begin());
            if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
                DuplicateSelection();
        }
        if (m_PrefabDropEnabled)
        {
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            if (ImGui::BeginDragDropTargetCustom(window->InnerRect, window->ID))
            {
                TryAcceptPrefabDrop(m_CurrentDirectory);
                ImGui::EndDragDropTarget();
            }
        }
        const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const int columns = m_ListView ? 1 : std::max(1, static_cast<int>((available + gap) / (m_ThumbnailSize + 16 + gap)));
        const float width = std::floor((available + gap) / columns - gap);
        const float start = ImGui::GetCursorPosX();
        const float top = ImGui::GetCursorPosY();
        const float height = m_ListView ? ImGui::GetFrameHeight() + 6 :
                std::min(m_ThumbnailSize, std::max(1.0f, width - 12)) + ImGui::GetFrameHeight() + 14;
        const float stride = height + ImGui::GetStyle().ItemSpacing.y;
        const int rows = static_cast<int>((m_Entries.size() + columns - 1) / columns);
        ImGuiListClipper clipper;
        clipper.Begin(rows, stride);
        if (m_ScrollToSelectedItem || !m_RenamePath.empty())
        {
            for (size_t index = 0; index < m_Entries.size(); ++index)
                if (m_RenamePath.empty() ? m_Selection.count(m_Entries[index].Path) != 0 : m_RenamePath == m_Entries[index].Path)
                {
                    clipper.IncludeItemByIndex(static_cast<int>(index / columns));
                    break;
                }
        }
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                for (int column = 0; column < columns; ++column)
                {
                    const size_t index = static_cast<size_t>(row) * columns + column;
                    if (index >= m_Entries.size())
                        break;
                    ImGui::SetCursorPos(ImVec2(start + column * (width + gap), top + row * stride));
                    DrawAssetItem(index, width);
                }
            }
        }
        if (m_Entries.empty())
            ImGui::TextDisabled(m_Search[0] || m_TypeFilter ? "No matching assets" : "Empty folder");
        if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            m_Selection.clear();
        if (ImGui::BeginPopupContextWindow("ContentBrowserContext",
                        ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
        {
            DrawCreateMenu(m_CurrentDirectory);
            if (ImGui::MenuItem("Refresh Previews"))
                m_RefreshPreviews = true;
            if (ImGui::MenuItem("Import Asset..."))
            {
                std::string selectedPath = FileDialog::OpenFile(
                    "Static Mesh Sources (*.glb;*.gltf;*.fbx;*.obj)\0*.glb;*.gltf;*.fbx;*.obj\0"
                    "Images (*.png;*.jpg;*.jpeg)\0*.png;*.jpg;*.jpeg\0"
                    "Animations (*.anim)\0*.anim\0"
                    "Tile Sets (*.tileset)\0*.tileset\0"
                    "Tile Maps (*.tilemap)\0*.tilemap\0"
                    "Particle Emitters (*.particle)\0*.particle\0"
                    "C# Scripts (*.cs)\0*.cs\0"
                    "All Files (*.*)\0*.*\0");
                if (!selectedPath.empty())
                    ImportFilesFromPaths({selectedPath});
            }
            ImGui::EndPopup();
        }
    }

    void ContentBrowserPanel::RevealAsset(const std::filesystem::path& path)
    {
        m_PendingReveal = path.lexically_normal();
    }

    void ContentBrowserPanel::OnImGuiRender()
    {
        if (!m_PendingReveal.empty() || (m_OpenCreationModal && m_OnScriptCreated))
            ImGui::SetNextWindowFocus();
        const bool visible = ImGui::Begin("Content Browser");
        m_HasFocus = visible && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (!visible || !Project::GetActive())
        {
            if (visible)
                ImGui::TextUnformatted("Please open a project.");
            ImGui::End();
            return;
        }
        if (m_BaseDirectory != Project::GetAssetDirectory() || m_RefreshPreviews)
        {
            Refresh();
            m_RefreshPreviews = false;
        }
        std::error_code error;
        if (!m_PendingReveal.empty())
        {
            if (IsPathInsideAssetsDirectory(m_PendingReveal) && std::filesystem::is_regular_file(m_PendingReveal, error))
            {
                Navigate(m_PendingReveal.parent_path());
                m_Selection = {m_PendingReveal};
                m_SelectionAnchor = m_PendingReveal;
                m_ScrollToSelectedItem = true;
            }
            m_PendingReveal.clear();
        }
        if (!std::filesystem::is_directory(m_CurrentDirectory, error))
            Navigate(m_BaseDirectory);
        if (auto manager = ResourceSystem::GetAssetManager())
            ProcessPendingAssetThumbnails(manager.get(), 2);
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows))
        {
            auto paths = EditorExternalFileDrop::ConsumePendingPaths();
            if (!paths.empty())
                ImportFilesFromPaths(paths);
        }

        DrawNavigation();
        ImGui::Separator();
        if (ImGui::BeginTable("ContentBrowserTable", 2,
                ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Folders", ImGuiTableColumnFlags_WidthFixed, 185);
            ImGui::TableSetupColumn("Assets", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##Folders"))
            {
                DrawShortcuts();
                DrawTree(m_BaseDirectory, m_BaseDirectory);
            }
            ImGui::EndChild();
            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##Breadcrumbs", ImVec2(0, ImGui::GetFrameHeight() + 2),
                                  ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar))
            {
                std::vector<std::filesystem::path> trail;
                for (auto path = m_CurrentDirectory; !path.empty(); path = path.parent_path())
                {
                    trail.push_back(path);
                    if (path == m_BaseDirectory || path == path.parent_path())
                        break;
                }
                for (auto iterator = trail.rbegin(); iterator != trail.rend(); ++iterator)
                {
                    if (iterator != trail.rbegin())
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled(">");
                        ImGui::SameLine();
                    }
                    ImGui::PushID(iterator->u8string().c_str());
                    if (ImGui::Button(*iterator == m_BaseDirectory ? "Assets" : iterator->filename().u8string().c_str()))
                        Navigate(*iterator);
                    if (ImGui::BeginDragDropTarget())
                    {
                        TryAcceptPrefabDrop(*iterator);
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::PopID();
                }
                if (m_RefreshEntries)
                    ImGui::SetScrollHereX(1.0f);
            }
            ImGui::EndChild();
            const float footer = ImGui::GetFrameHeightWithSpacing() *
                    (ImGui::GetContentRegionAvail().x > 350 ? 1 : 2);
            if (ImGui::BeginChild("##AssetGrid", ImVec2(0, -footer)))
                DrawAssetGrid();
            ImGui::EndChild();
            DrawContentDetailBar();
            ImGui::EndTable();
        }
        if (!m_PendingDirectory.empty())
        {
            Navigate(m_PendingDirectory);
            m_PendingDirectory.clear();
        }
        DrawDeletionConfirmation();
        if (m_ConfirmScriptCopy)
        {
            ImGui::OpenPopup("Duplicate scripts?");
            m_ConfirmScriptCopy = false;
        }
        if (ImGui::BeginPopupModal("Duplicate scripts?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
            ImGui::TextUnformatted("The copies will keep their C# type names. Duplicate types can prevent "
                                   "compilation until you rename them in the copied files.");
            ImGui::PopTextWrapPos();
            if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();
            ImGui::SameLine();
            if (ImGui::Button("Copy files"))
            {
                DuplicateSelection(true);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if (!m_OperationError.empty())
            ImGui::OpenPopup("Asset operation");
        if (ImGui::BeginPopupModal("Asset operation", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
            ImGui::TextUnformatted(m_OperationError.c_str());
            ImGui::PopTextWrapPos();
            if (ImGui::Button("OK"))
            {
                m_OperationError.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        DrawCreationModal();
        DrawStaticMeshImportDialogIfNeeded();
        ImGui::End();
    }

    void ContentBrowserPanel::DrawCreateMenu(const std::filesystem::path &targetDirectory, bool nested)
    {
        if (nested && !ImGui::BeginMenu("Create"))
            return;

        if (ImGui::MenuItem("Folder"))
            BeginCreation(CreationType::Folder, targetDirectory, "New Folder");
        if (ImGui::MenuItem("C# Script"))
            BeginCreation(CreationType::CSharpScript, targetDirectory, "NewScript");
        if (ImGui::MenuItem("Scene"))
            BeginCreation(CreationType::Scene, targetDirectory, "New Scene");

        if (ImGui::BeginMenu("User Interface"))
        {
            if (ImGui::MenuItem("UI Screen"))
                BeginCreation(CreationType::Screen, targetDirectory, "New Screen");
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("Design a full interface such as a main menu or HUD. The root is a Canvas.");
            if (ImGui::MenuItem("UI Widget"))
                BeginCreation(CreationType::Widget, targetDirectory, "New Widget");
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("Design a single element such as a health bar or item slot. Set its size on the root Rect Transform.");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Rendering"))
        {
            if (ImGui::MenuItem("Shader"))
                BeginCreation(CreationType::Shader, targetDirectory, "NewShader");
            if (ImGui::MenuItem("Material"))
                BeginMaterialCreationWithDefaultShader(targetDirectory);
            if (ImGui::MenuItem("Particle Emitter"))
                BeginCreation(CreationType::ParticleEmitter, targetDirectory, "New Particle Emitter");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Animation"))
        {
            if (ImGui::MenuItem("Sprite Animation"))
                BeginCreation(CreationType::SpriteAnimation, targetDirectory, "New Animation");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Tilemap"))
        {
            if (ImGui::MenuItem("Tile Map"))
                BeginCreation(CreationType::TileMap, targetDirectory, "New Tile Map");
            if (ImGui::MenuItem("Tile Set"))
                BeginCreation(CreationType::TileSet, targetDirectory, "New Tile Set");
            ImGui::EndMenu();
        }

        if (nested)
            ImGui::EndMenu();
    }

    void ContentBrowserPanel::RequestScriptCreation(std::function<void(const std::string&)> onCreated)
    {
        const auto target = IsPathInsideAssetsDirectory(m_CurrentDirectory) ? m_CurrentDirectory : Project::GetAssetDirectory();
        BeginCreation(CreationType::CSharpScript, target, "NewScript");
        m_OnScriptCreated = std::move(onCreated);
    }

    void ContentBrowserPanel::BeginCreation(CreationType creationType,
                                            const std::filesystem::path &targetDirectory,
                                            const char *defaultName)
    {
        m_OnScriptCreated = {};
        m_PendingCreationType = creationType;
        m_CreationTargetDirectory = targetDirectory;
        m_CreationNameBuffer.fill('\0');
        if (defaultName)
        {
            const size_t characterCount =
                    std::min(std::strlen(defaultName), m_CreationNameBuffer.size() - 1);
            std::copy_n(defaultName, characterCount, m_CreationNameBuffer.begin());
        }
        m_CreationErrorMessage.clear();
        m_OpenCreationModal = true;
    }

    void ContentBrowserPanel::DrawCreationModal()
    {
        if (m_OpenCreationModal)
        {
            ImGui::OpenPopup("Create Asset");
            m_OpenCreationModal = false;
        }

        if (!ImGui::BeginPopupModal("Create Asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            return;

        if (m_PendingCreationType == CreationType::CSharpScript)
        {
            ImGui::TextUnformatted(m_OnScriptCreated ? "Create and attach C# script" : "Create C# script");
            ImGui::TextDisabled("%s", m_CreationTargetDirectory.u8string().c_str());
            if (ImGui::Button("Choose Folder"))
            {
                const auto chosen = std::filesystem::u8path(FileDialog::OpenFolder(m_CreationTargetDirectory.u8string().c_str()));
                if (!chosen.empty() && IsPathInsideAssetsDirectory(chosen))
                {
                    m_CreationTargetDirectory = chosen;
                    m_CreationErrorMessage.clear();
                }
                else if (!chosen.empty())
                    m_CreationErrorMessage = "Choose a folder inside the project's asset directory.";
            }
        }
        ImGui::TextUnformatted("Name");
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(320.0f);
        const bool submittedByKeyboard = ImGui::InputText(
                "##CreationName", m_CreationNameBuffer.data(), m_CreationNameBuffer.size(),
                ImGuiInputTextFlags_EnterReturnsTrue);

        if (!m_CreationErrorMessage.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.3f, 1.0f));
            ImGui::TextWrapped("%s", m_CreationErrorMessage.c_str());
            ImGui::PopStyleColor();
        }

        const bool createRequested = submittedByKeyboard || ImGui::Button("Create");
        if (createRequested)
        {
            if (CreatePendingItem())
            {
                m_PendingCreationType = CreationType::None;
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            m_PendingCreationType = CreationType::None;
            m_OnScriptCreated = {};
            m_CreationErrorMessage.clear();
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    bool ContentBrowserPanel::ValidateCreationName(const std::string &name,
                                                   std::string &errorMessage) const
    {
        if (name.empty())
        {
            errorMessage = "Name cannot be empty.";
            return false;
        }
        if (name == "." || name == "..")
        {
            errorMessage = "This name is reserved.";
            return false;
        }
        if (std::isspace(static_cast<unsigned char>(name.front()))
            || std::isspace(static_cast<unsigned char>(name.back()))
            || name.back() == '.')
        {
            errorMessage = "Name cannot start or end with whitespace or a period.";
            return false;
        }

        constexpr const char *invalidCharacters = "<>:\"/\\|?*";
        if (name.find_first_of(invalidCharacters) != std::string::npos
            || std::any_of(name.begin(), name.end(), [](unsigned char character)
                           {
                               return character < 32;
                           }))
        {
            errorMessage = "Name contains characters that are invalid on Windows.";
            return false;
        }

        std::string uppercaseName(name);
        std::transform(uppercaseName.begin(), uppercaseName.end(), uppercaseName.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::toupper(character));
                       });
        static const std::unordered_set<std::string> reservedWindowsNames = {
                "CON", "PRN", "AUX", "NUL",
                "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
        if (reservedWindowsNames.find(uppercaseName) != reservedWindowsNames.end())
        {
            errorMessage = "This name is reserved by Windows.";
            return false;
        }

        return true;
    }

    bool ContentBrowserPanel::IsPathInsideAssetsDirectory(const std::filesystem::path &path) const
    {
        if (!Project::GetActive())
            return false;

        const std::filesystem::path normalizedAssetsDirectory =
                NormalizePath(Project::GetAssetDirectory());
        const std::filesystem::path normalizedPath = NormalizePath(path);
        std::error_code errorCode;
        const std::filesystem::path relativePath =
                std::filesystem::relative(normalizedPath, normalizedAssetsDirectory, errorCode);
        if (errorCode || relativePath.empty())
            return normalizedPath == normalizedAssetsDirectory;

        const std::string relativeString = relativePath.generic_string();
        return relativeString != ".." && relativeString.rfind("../", 0) != 0;
    }

    bool ContentBrowserPanel::CreatePendingItem()
    {
        m_CreationErrorMessage.clear();
        const std::string itemName = m_CreationNameBuffer.data();
        if (!ValidateCreationName(itemName, m_CreationErrorMessage))
            return false;
        if (!std::filesystem::is_directory(m_CreationTargetDirectory)
            || !IsPathInsideAssetsDirectory(m_CreationTargetDirectory))
        {
            m_CreationErrorMessage = "The target directory is outside the active project's Assets directory.";
            return false;
        }

        std::filesystem::path expectedItemPath;
        switch (m_PendingCreationType)
        {
            case CreationType::Folder:
                expectedItemPath = m_CreationTargetDirectory / itemName;
                break;
            case CreationType::CSharpScript:
                if (!ScriptSource::ValidName(itemName))
                {
                    m_CreationErrorMessage = "Use a C# class name with letters, digits or underscores. Start with a letter or underscore.";
                    return false;
                }
                if (ScriptEngine::EntityClassExists(itemName) || !ScriptSource::FileForClass(itemName).empty())
                {
                    m_CreationErrorMessage = "A script with this class name already exists.";
                    return false;
                }
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".cs");
                break;
            case CreationType::Screen:
            case CreationType::Widget:
                expectedItemPath = m_CreationTargetDirectory / std::filesystem::u8path(itemName + UserInterfaceAsset::Extension);
                break;
            case CreationType::Scene:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".himii");
                break;
            case CreationType::Material:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".hmaterial");
                break;
            case CreationType::Shader:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".hshader");
                break;
            case CreationType::ParticleEmitter:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".particle");
                break;
            case CreationType::SpriteAnimation:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".anim");
                break;
            case CreationType::TileMap:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".tilemap");
                break;
            case CreationType::TileSet:
                expectedItemPath = m_CreationTargetDirectory / (itemName + ".tileset");
                break;
            default:
                break;
        }
        if (!expectedItemPath.empty() && std::filesystem::exists(expectedItemPath))
        {
            m_CreationErrorMessage = "An item with this name already exists.";
            return false;
        }
        if (m_PendingCreationType == CreationType::TileMap)
        {
            const std::filesystem::path expectedTileSetPath =
                    m_CreationTargetDirectory / (itemName + ".tileset");
            if (std::filesystem::exists(expectedTileSetPath))
            {
                m_CreationErrorMessage = "An item with this name already exists.";
                return false;
            }
        }

        bool created = false;
        switch (m_PendingCreationType)
        {
            case CreationType::Folder:
                created = CreateFolder(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::CSharpScript:
                created = CreateCSharpScript(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::Screen:
            case CreationType::Widget:
            {
                auto manager = ResourceSystem::GetAssetManager();
                const auto kind = m_PendingCreationType == CreationType::Screen
                                      ? UserInterfaceKind::Screen : UserInterfaceKind::Widget;
                if (manager && UserInterfaceAsset::Create(kind, itemName)->Save(expectedItemPath))
                {
                    const auto handle = manager->ImportAsset(expectedItemPath.lexically_relative(m_BaseDirectory));
                    created = static_cast<uint64_t>(handle) != 0;
                    if (created)
                        manager->SerializeAssetRegistry();
                    if (!created)
                        m_CreationErrorMessage = "UI file created, but registration failed. See Console.";
                }
                break;
            }
            case CreationType::Scene:
                created = CreateSceneAsset(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::Material:
                created = CreateMaterialAsset(m_CreationTargetDirectory, itemName, m_PendingCreationShaderHandle);
                break;
            case CreationType::Shader:
                created = CreateShaderAsset(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::ParticleEmitter:
                created = CreateParticleEmitterAsset(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::SpriteAnimation:
                created = CreateSpriteAnimationAsset(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::TileMap:
                created = CreateTileMapAssetPair(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::TileSet:
                created = CreateTileSetAsset(m_CreationTargetDirectory, itemName);
                break;
            case CreationType::None:
            default:
                m_CreationErrorMessage = "No creation type was selected.";
                return false;
        }

        if (!created)
        {
            if (m_CreationErrorMessage.empty())
                m_CreationErrorMessage = "An item with this name already exists or could not be created.";
            return false;
        }

        Navigate(m_CreationTargetDirectory);
        m_Selection = {expectedItemPath};
        m_SelectionAnchor = expectedItemPath;
        m_ScrollToSelectedItem = true;
        m_PendingCreationShaderHandle = 0;
        if (m_PendingCreationType == CreationType::CSharpScript)
        {
            if (m_OnScriptCreated)
            {
                auto attach = std::move(m_OnScriptCreated);
                m_OnScriptCreated = {};
                attach(itemName);
            }
            if (m_OnScriptChanged)
                m_OnScriptChanged();
            ScriptIDELauncher::OpenScript(Project::GetProjectDirectory(), Project::GetConfig().Name, expectedItemPath);
        }
        return true;
    }

    void ContentBrowserPanel::RequestOpenScene(const std::filesystem::path& relativePath)
    {
        m_SceneOpenRequest = Project::GetAssetFileSystemPath(relativePath);
    }

    bool ContentBrowserPanel::TryAcceptPrefabDrop(const std::filesystem::path& directory)
    {
        if (!m_PrefabDropEnabled)
            return false;

        const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(HierarchyEntityDragDropPayload);
        if (!payload || payload->DataSize != static_cast<int>(sizeof(UUID)))
            return false;

        const UUID entityIdentifier = *static_cast<const UUID*>(payload->Data);
        if (static_cast<uint64_t>(entityIdentifier) == 0)
            return false;

        m_PrefabSaveEntityIdentifier = entityIdentifier;
        m_PrefabSaveDirectory = directory;
        return true;
    }

    void ContentBrowserPanel::DrawTree(const std::filesystem::path& path,
                                       const std::filesystem::path& assetsPath)
    {
        std::string displayName = path.filename().u8string();
        if (displayName.empty())
            displayName = path.string();
        if (NormalizePath(path) == NormalizePath(assetsPath))
            displayName = "Assets";

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick
                                   | ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_DrawLinesToNodes;

        if (NormalizePath(path) == NormalizePath(m_CurrentDirectory))
            flags |= ImGuiTreeNodeFlags_Selected;

        if (IsOnPathToCurrentDirectory(path))
            flags |= ImGuiTreeNodeFlags_DefaultOpen;

        if (m_ScrollToTop && path != m_CurrentDirectory && IsOnPathToCurrentDirectory(path))
            ImGui::SetNextItemOpen(true);
        const bool opened = ImGui::TreeNodeEx(path.generic_u8string().c_str(), flags, "%s", displayName.c_str());

        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
            Navigate(path);

        if (ImGui::BeginDragDropTarget())
        {
            TryAcceptPrefabDrop(path);
            ImGui::EndDragDropTarget();
        }

        if (opened)
        {
            std::vector<std::filesystem::path> folders;
            std::error_code error;
            for (std::filesystem::directory_iterator iterator(path, std::filesystem::directory_options::skip_permission_denied, error);
                 !error && iterator != std::filesystem::directory_iterator{}; iterator.increment(error))
            {
                if (iterator->is_directory(error) && !iterator->is_symlink(error)
                    && !ShouldHideFromContentBrowser(iterator->path().lexically_relative(assetsPath)))
                    folders.push_back(iterator->path());
            }
            std::sort(folders.begin(), folders.end());
            for (const auto& folder : folders)
                DrawTree(folder, assetsPath);
            ImGui::TreePop();
        }
    }
    void ContentBrowserPanel::Refresh()
    {
        m_ImageThumbnailCache.clear();
        ClearAssetThumbnailCache();
        m_Waveforms.clear();
        m_ParticlePreviews.clear();
        m_EmissionRemainders.clear();
        m_RefreshEntries = true;
        if (Project::GetActive() && m_BaseDirectory != Project::GetAssetDirectory())
        {
            m_BaseDirectory = Project::GetAssetDirectory();
            m_Recent.clear();
            m_Favorites.clear();
            m_PendingDirectory.clear();
            m_ConfirmScriptCopy = false;
            m_OperationError.clear();
            m_ConfirmDeletion = false;
            m_PendingDeletion.clear();
            m_Entries.clear();
            Navigate(m_BaseDirectory);
        }
    }

    std::filesystem::path ContentBrowserPanel::ResolveUniqueDestination(
        const std::filesystem::path& destinationDirectory, const std::filesystem::path& fileName) const
    {
        std::filesystem::path destination = destinationDirectory / fileName;
        if (!std::filesystem::exists(destination))
            return destination;

        const std::string stem = fileName.stem().string();
        const std::string extension = fileName.extension().string();

        for (int duplicateIndex = 1; duplicateIndex < 1000; ++duplicateIndex)
        {
            const std::string candidateFileName =
                stem + " (" + std::to_string(duplicateIndex) + ")" + extension;
            destination = destinationDirectory / candidateFileName;
            if (!std::filesystem::exists(destination))
                return destination;
        }

        return destinationDirectory / fileName;
    }

    void ContentBrowserPanel::ImportSingleFile(const std::filesystem::path& sourcePath,
                                               const std::filesystem::path& assetsDirectory)
    {
        if (!std::filesystem::exists(sourcePath) || !std::filesystem::is_regular_file(sourcePath))
            return;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return;

        std::error_code errorCode;
        const bool sourceInsideAssets = IsPathInsideAssetsDirectory(sourcePath);

        std::filesystem::path destinationPath;
        std::filesystem::path relativePath;
        if (sourceInsideAssets)
        {
            // Already under Assets: import in place without copying a duplicate.
            destinationPath = sourcePath;
            relativePath = std::filesystem::relative(destinationPath, assetsDirectory, errorCode);
            if (errorCode)
            {
                HIMII_CORE_ERROR("Failed to resolve asset-relative path for: {0}", sourcePath.string());
                return;
            }
        }
        else
        {
            const std::filesystem::path fileName = sourcePath.filename();
            destinationPath = ResolveUniqueDestination(m_CurrentDirectory, fileName);

            try
            {
                std::filesystem::copy_file(sourcePath, destinationPath,
                                           std::filesystem::copy_options::overwrite_existing);
            }
            catch (const std::filesystem::filesystem_error& error)
            {
                HIMII_CORE_ERROR("Failed to copy asset file: {0}", error.what());
                return;
            }

            relativePath = std::filesystem::relative(destinationPath, assetsDirectory, errorCode);
            if (errorCode)
            {
                HIMII_CORE_ERROR("Failed to resolve asset-relative path for: {0}", destinationPath.string());
                return;
            }
        }

        relativePath = std::filesystem::path(relativePath.generic_string());

        if (destinationPath.extension() == ".cs")
        {
            if (m_OnScriptChanged)
                m_OnScriptChanged();
            return;
        }

        std::string fileExtension = destinationPath.extension().string();
        std::transform(fileExtension.begin(), fileExtension.end(), fileExtension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (IsStaticMeshSourceExtension(fileExtension))
        {
            BeginStaticMeshSourceImport(relativePath);
            return;
        }

        AssetHandle handle = assetManager->ImportAsset(relativePath);
        if (handle == 0)
            HIMII_CORE_WARNING("Imported file is not a registered asset type: {0}", destinationPath.string());
    }

    void ContentBrowserPanel::ImportFilesFromPaths(const std::vector<std::filesystem::path>& sourcePaths)
    {
        m_RefreshEntries = true;
        if (!Project::GetActive() || sourcePaths.empty())
            return;

        const std::filesystem::path assetsDirectory = Project::GetAssetDirectory();

        for (const std::filesystem::path& sourcePath : sourcePaths)
        {
            if (!std::filesystem::exists(sourcePath))
                continue;

            if (std::filesystem::is_directory(sourcePath))
            {
                for (const auto& directoryEntry :
                     std::filesystem::recursive_directory_iterator(sourcePath))
                {
                    if (directoryEntry.is_regular_file())
                        ImportSingleFile(directoryEntry.path(), assetsDirectory);
                }
            }
            else
            {
                ImportSingleFile(sourcePath, assetsDirectory);
            }
        }

        if (auto assetManager = ResourceSystem::GetAssetManager())
            assetManager->SerializeAssetRegistry();
    }

    AssetHandle ContentBrowserPanel::RegisterCreatedAsset(const std::filesystem::path &absolutePath,
                                                        bool persistRegistry)
    {
        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager || !Project::GetActive())
            return 0;

        std::error_code errorCode;
        const std::filesystem::path relativePath =
                std::filesystem::relative(absolutePath, Project::GetAssetDirectory(), errorCode);
        if (errorCode)
            return 0;

        const AssetHandle assetHandle = assetManager->ImportAsset(relativePath);
        if (assetHandle != 0 && persistRegistry)
            assetManager->SerializeAssetRegistry();
        return assetHandle;
    }

    bool ContentBrowserPanel::CreateFolder(const std::filesystem::path &directory,
                                           const std::string &folderName)
    {
        const std::filesystem::path folderPath = directory / folderName;
        if (std::filesystem::exists(folderPath))
            return false;

        std::error_code errorCode;
        const bool created = std::filesystem::create_directory(folderPath, errorCode);
        return created && !errorCode;
    }

    bool ContentBrowserPanel::CreateCSharpScript(const std::filesystem::path& directory, const std::string& className)
    {
        if (className.empty())
            return false;

        std::filesystem::path scriptPath = directory / (className + ".cs");
        if (std::filesystem::exists(scriptPath))
            return false;

        std::ofstream file(scriptPath);
        if (!file.is_open())
            return false;

        file << "using HimiiEngine;\n\n";
        file << "public class " << className << " : Entity\n";
        file << "{\n";
        file << "    public override void OnCreate()\n    {\n    }\n\n";
        file << "    public override void OnUpdate(float timestep)\n    {\n    }\n";
        file << "}\n";
        file.close();
        return !file.fail();
    }

    bool ContentBrowserPanel::CreateSceneAsset(const std::filesystem::path &directory,
                                               const std::string &sceneName)
    {
        if (!Project::GetActive())
            return false;

        const std::filesystem::path scenePath = directory / (sceneName + ".himii");
        if (std::filesystem::exists(scenePath))
            return false;

        Ref<Scene> scene = CreateRef<Scene>();
        Entity cameraEntity = scene->CreateEntity("Main Camera");
        auto &cameraComponent = cameraEntity.AddComponent<CameraComponent>();
        cameraEntity.GetComponent<TransformComponent>().Position = glm::vec3(0.0f, 0.0f, 10.0f);

        if (Project::GetActive()->GetConfig().Is2D)
        {
            cameraComponent.Camera.SetProjectionType(SceneCamera::ProjectionType::Orthographic);
        }
        else
        {
            cameraComponent.Camera.SetProjectionType(SceneCamera::ProjectionType::Perspective);

            Entity lightEntity = scene->CreateEntity("Directional Light");
            lightEntity.GetComponent<TransformComponent>().Rotation =
                    glm::radians(glm::vec3(50.0f, -30.0f, 0.0f));
            lightEntity.AddComponent<LightComponent>();

            Entity environmentEntity = scene->CreateEntity("Environment");
            auto &environmentComponent = environmentEntity.AddComponent<EnvironmentComponent>();
            environmentComponent.EnvironmentMap = Project::FindDefaultEnvironmentMapHandle();
            environmentComponent.Intensity = 1.0f;
            environmentComponent.AmbientColor = glm::vec4(1.0f);
            environmentComponent.AmbientIntensity = 0.15f;
            environmentComponent.Enabled = true;
        }

        SceneSerializer sceneSerializer(scene);
        sceneSerializer.Serialize(scenePath.string());
        RegisterCreatedAsset(scenePath);
        return std::filesystem::exists(scenePath);
    }

    bool ContentBrowserPanel::CreateMaterialAsset(const std::filesystem::path &directory,
                                                  const std::string &materialName,
                                                  AssetHandle shaderHandle)
    {
        if (materialName.empty() || !Project::GetActive())
            return false;

        const std::filesystem::path absoluteMaterialPath = directory / (materialName + ".hmaterial");
        if (std::filesystem::exists(absoluteMaterialPath))
            return false;

        if (shaderHandle == 0)
            shaderHandle = BuiltinShaderRegistry::GetDefaultLitShaderHandle();

        Ref<MaterialAsset> materialAsset =
                MaterialAssetSerializer::CreateDefaultMaterialInstance(shaderHandle);
        MaterialAssetSerializer::Serialize(absoluteMaterialPath, materialAsset);

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const std::filesystem::path relativeMaterialPath =
                std::filesystem::relative(absoluteMaterialPath, Project::GetAssetDirectory());
        const AssetHandle materialHandle = assetManager->ImportAsset(relativeMaterialPath.generic_string());
        if (materialHandle == 0)
            return false;

        materialAsset->Handle = materialHandle;
        MaterialAssetSerializer::Serialize(absoluteMaterialPath, materialAsset);
        assetManager->SerializeAssetRegistry();
        return true;
    }

    bool ContentBrowserPanel::CreateShaderAsset(const std::filesystem::path &directory,
                                                const std::string &shaderName)
    {
        if (shaderName.empty() || !Project::GetActive())
            return false;

        const std::filesystem::path absoluteShaderPath = directory / (shaderName + ".hshader");
        if (std::filesystem::exists(absoluteShaderPath))
            return false;

        Ref<ShaderAsset> shaderAsset = CreateRef<ShaderAsset>();
        shaderAsset->PipelineType = ShaderPipelineType::SpatialLit;
        shaderAsset->PropertyDefinitions = BuiltinShaderRegistry::GetMeshLitPropertyDefinitions();
        shaderAsset->SourceCode = ShaderAssetSerializer::BuildDefaultSpatialLitTemplate();
        ShaderAssetSerializer::Serialize(absoluteShaderPath, shaderAsset);

        RegisterCreatedAsset(absoluteShaderPath);
        return std::filesystem::exists(absoluteShaderPath);
    }

    void ContentBrowserPanel::OpenShaderAssetInIde(const std::filesystem::path &absoluteShaderPath)
    {
        if (!Project::GetActive() || absoluteShaderPath.empty())
            return;

        ScriptIDELauncher::OpenScript(Project::GetProjectDirectory(), Project::GetConfig().Name,
                                      absoluteShaderPath);
    }

    void ContentBrowserPanel::BeginMaterialCreationWithDefaultShader(
            const std::filesystem::path &targetDirectory)
    {
        m_PendingCreationShaderHandle = BuiltinShaderRegistry::GetDefaultLitShaderHandle();
        BeginCreation(CreationType::Material, targetDirectory, "NewMaterial");
    }

    void ContentBrowserPanel::BeginMaterialCreationFromShader(
            const std::filesystem::path &relativeShaderPath)
    {
        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return;

        const AssetHandle shaderHandle = assetManager->ImportAsset(relativeShaderPath);
        if (shaderHandle == 0)
            return;

        m_PendingCreationShaderHandle = shaderHandle;
        const std::string defaultMaterialName = relativeShaderPath.stem().string() + "_Material";
        BeginCreation(CreationType::Material, relativeShaderPath.parent_path(),
                      defaultMaterialName.c_str());
    }

    bool ContentBrowserPanel::CreateParticleEmitterAsset(const std::filesystem::path &directory,
                                                         const std::string &emitterName)
    {
        const std::filesystem::path emitterPath = directory / (emitterName + ".particle");
        if (std::filesystem::exists(emitterPath))
            return false;

        Ref<ParticleEmitterAsset> emitterAsset = CreateRef<ParticleEmitterAsset>();
        ParticleEmitterAssetSerializer::Serialize(emitterPath, emitterAsset);
        const AssetHandle emitterHandle = RegisterCreatedAsset(emitterPath);
        if (emitterHandle != 0)
        {
            emitterAsset->Handle = emitterHandle;
            ParticleEmitterAssetSerializer::Serialize(emitterPath, emitterAsset);
        }
        return std::filesystem::exists(emitterPath);
    }

    bool ContentBrowserPanel::CreateSpriteAnimationAsset(const std::filesystem::path &directory,
                                                         const std::string &animationName)
    {
        const std::filesystem::path animationPath = directory / (animationName + ".anim");
        if (std::filesystem::exists(animationPath))
            return false;

        Ref<SpriteAnimation> animationAsset = CreateRef<SpriteAnimation>();
        animationAsset->EnsureClip(SpriteAnimationDefaultClipName);
        SpriteAnimationSerializer::Serialize(animationPath, animationAsset);
        const AssetHandle animationHandle = RegisterCreatedAsset(animationPath);
        if (animationHandle != 0)
        {
            animationAsset->Handle = animationHandle;
            SpriteAnimationSerializer::Serialize(animationPath, animationAsset);
        }
        return std::filesystem::exists(animationPath);
    }

    bool ContentBrowserPanel::CreateTileSetAsset(const std::filesystem::path &directory,
                                                 const std::string &tileSetName)
    {
        const std::filesystem::path tileSetPath = directory / (tileSetName + ".tileset");
        if (std::filesystem::exists(tileSetPath))
            return false;

        Ref<TileSet> tileSetAsset = CreateRef<TileSet>();
        TileAtlasSource atlasSource;
        atlasSource.TileSize = 16;
        tileSetAsset->AddAtlasSource(atlasSource);
        TileSetSerializer::Serialize(tileSetPath, tileSetAsset);
        const AssetHandle tileSetHandle = RegisterCreatedAsset(tileSetPath);
        if (tileSetHandle != 0)
        {
            tileSetAsset->Handle = tileSetHandle;
            TileSetSerializer::Serialize(tileSetPath, tileSetAsset);
        }
        return std::filesystem::exists(tileSetPath);
    }

    bool ContentBrowserPanel::CreateTileMapAssetPair(const std::filesystem::path &directory,
                                                     const std::string &tileMapName)
    {
        const std::filesystem::path tileSetPath = directory / (tileMapName + ".tileset");
        const std::filesystem::path tileMapPath = directory / (tileMapName + ".tilemap");
        if (std::filesystem::exists(tileSetPath) || std::filesystem::exists(tileMapPath))
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        Ref<TileSet> tileSetAsset = CreateRef<TileSet>();
        TileAtlasSource atlasSource;
        atlasSource.TileSize = 16;
        tileSetAsset->AddAtlasSource(atlasSource);
        TileSetSerializer::Serialize(tileSetPath, tileSetAsset);
        const AssetHandle tileSetHandle = RegisterCreatedAsset(tileSetPath, false);
        if (tileSetHandle == 0)
        {
            std::error_code errorCode;
            std::filesystem::remove(tileSetPath, errorCode);
            return false;
        }
        tileSetAsset->Handle = tileSetHandle;
        TileSetSerializer::Serialize(tileSetPath, tileSetAsset);

        Ref<TileMapData> tileMapAsset = CreateRef<TileMapData>();
        tileMapAsset->SetTileSetHandle(tileSetHandle);
        tileMapAsset->SetCellSize(1.0f);
        TileMapDataSerializer::Serialize(tileMapPath, tileMapAsset);
        const AssetHandle tileMapHandle = RegisterCreatedAsset(tileMapPath, false);
        if (tileMapHandle == 0)
        {
            std::error_code errorCode;
            std::filesystem::remove(tileMapPath, errorCode);
            std::filesystem::remove(tileSetPath, errorCode);
            assetManager->DeserializeAssetRegistry();
            return false;
        }
        tileMapAsset->Handle = tileMapHandle;
        TileMapDataSerializer::Serialize(tileMapPath, tileMapAsset);
        assetManager->SerializeAssetRegistry();
        return true;
    }

    void ContentBrowserPanel::BeginStaticMeshSourceImport(const std::filesystem::path &relativeSourcePath)
    {
        m_StaticMeshImportDialogState = {};
        m_StaticMeshImportDialogState.Open = true;
        m_StaticMeshImportDialogState.IsReimport = false;
        m_StaticMeshImportDialogState.RelativeSourcePath = relativeSourcePath;
        ImGui::OpenPopup("Import Static Mesh");
    }

    void ContentBrowserPanel::BeginStaticMeshReimport(const std::filesystem::path &relativeHmeshPath)
    {
        m_StaticMeshImportDialogState = {};
        m_StaticMeshImportDialogState.Open = true;
        m_StaticMeshImportDialogState.IsReimport = true;
        m_StaticMeshImportDialogState.RelativeHmeshPath = relativeHmeshPath;

        const std::filesystem::path absoluteHmeshPath =
                Project::GetAssetFileSystemPath(relativeHmeshPath);
        StaticMeshImportSettings savedSettings;
        std::filesystem::path relativeSourcePath;
        std::vector<AssetHandle> materialHandles;
        std::vector<std::string> materialSlotNames;
        if (MeshAssetSerializer::ReadStaticMeshMeta(absoluteHmeshPath, savedSettings, relativeSourcePath,
                                                    materialHandles, materialSlotNames))
        {
            m_StaticMeshImportDialogState.Settings = savedSettings;
            m_StaticMeshImportDialogState.RelativeSourcePath = relativeSourcePath;
            m_StaticMeshImportDialogState.HasExistingCompanionMaterials =
                    !relativeSourcePath.empty()
                    && MeshCompanionMaterialsExistOnDisk(relativeSourcePath);
        }

        ImGui::OpenPopup("Import Static Mesh");
    }

    void ContentBrowserPanel::DrawStaticMeshImportDialogIfNeeded()
    {
        if (m_StaticMeshImportDialogState.Open && !ImGui::IsPopupOpen("Import Static Mesh"))
            ImGui::OpenPopup("Import Static Mesh");

        if (!DrawStaticMeshImportDialog(m_StaticMeshImportDialogState))
            return;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return;

        if (m_StaticMeshImportDialogState.IsReimport)
        {
            StaticMeshImporter::ReimportProduct(
                    *assetManager, m_StaticMeshImportDialogState.RelativeHmeshPath,
                    &m_StaticMeshImportDialogState.Settings,
                    m_StaticMeshImportDialogState.PreserveCompanionMaterialsOnReimport);
        }
        else
        {
            StaticMeshImporter::ImportFromSource(
                    *assetManager, m_StaticMeshImportDialogState.RelativeSourcePath,
                    m_StaticMeshImportDialogState.Settings);
        }

        assetManager->SerializeAssetRegistry();
        m_RefreshPreviews = true;
    }
} // namespace Himii
