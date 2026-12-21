#pragma once

#include "Engine.h"
#include "commands/IEditorCommand.h"
#include "Module/Render/RenderCore/Texture.h"

#include <any>
#include <array>
#include <filesystem>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Himii
{
    /// Hierarchy 实体拖放载荷。Content Browser 接收同一标识，用来把实体存成 Prefab。
    inline constexpr const char* HierarchyEntityDragDropPayload = "HIMII_ENTITY_UUID";

    class EditorCommandHistory;

    class SceneHierarchyPanel {
    public:
        SceneHierarchyPanel();
        SceneHierarchyPanel(const Ref<Scene> &context);

        void SetContext(const Ref<Scene> &context);
        void SetCommandHistory(EditorCommandHistory* commandHistory);
        void SetPrefabAuthoringEnabled(bool enabled);

        void OnImGuiRender();

        /// 限制界面文档的根节点操作，并按资产隔离拖放数据。
        void SetUserInterfaceRoot(UUID root, AssetHandle handle);
        /// 在调用者提供的窗口内绘制实体树与属性。
        void DrawHierarchy();
        /// 将拖入的 Screen 挂到场景，或在当前界面中创建 Widget 引用。
        void AcceptUserInterfaceDrop(Entity parent = {});
        AssetHandle ConsumeUserInterfaceRequest()
        {
            const auto handle = m_UserInterfaceRequest;
            m_UserInterfaceRequest = 0;
            return handle;
        }
        void DrawProperties();
        /// 保存或关闭文档前提交正在合并的属性编辑。
        void FinishInspectorEdit();
        /// 包括仍在拖动的属性和未离开输入框的名称编辑。
        bool HasPendingInspectorEdit() const { return m_PendingInspectorChange || m_EditingTag; }

        /// 当前主选择用于 Inspector 和 Pivot。
        Entity GetSelectedEntity();
        /// 替换选择并定位到主实体，空实体清除选择。
        void SetSelectedEntity(Entity entity);
        /// 按选择顺序返回有效实体，可排除已经随父级操作的子实体。
        std::vector<Entity> GetSelectedEntities(bool rootsOnly = false);
        /// 替换选择，最后一个有效实体为主选择。
        void SetSelectedEntities(const std::vector<Entity> &entities, bool reveal = true);
        /// 按稳定标识符恢复撤销或重做后的选择。
        void RestoreSelection(const std::vector<UUID> &identifiers);
        /// 将当前选中的子树作为一次删除操作。
        void DeleteSelection();

        /// 将新脚本绑定到打开创建对话框时选中的实体。
        std::function<void(const std::string&)> ConsumeScriptCreationRequest()
        {
            auto request = std::move(m_CreateScript);
            m_CreateScript = {};
            return request;
        }

        /// 取出本帧请求在资源浏览器中选中的源文件。
        std::filesystem::path ConsumeRevealRequest()
        {
            std::filesystem::path path;
            path.swap(m_RevealRequest);
            return path;
        }

        AssetHandle GetTileMapEditorRequest()
        {
            AssetHandle h = m_TileMapEditorRequest;
            m_TileMapEditorRequest = 0;
            return h;
        }

        AssetHandle GetParticleEmitterEditorRequest()
        {
            AssetHandle h = m_ParticleEmitterEditorRequest;
            m_ParticleEmitterEditorRequest = 0;
            return h;
        }

        AssetHandle GetTextureInspectorRequest()
        {
            AssetHandle handle = m_TextureInspectorRequest;
            m_TextureInspectorRequest = 0;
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
        template<typename T>
        void DisplayAddComponentEntry(Entity entity, const std::string &entryName, const std::string &searchFilter);

        void DrawEntityNode(Entity entity);
        void BeginRename(Entity entity);
        void DrawComponents(Entity entity);
        void DrawScriptEntries(const std::string& search);
        void AcceptScriptDrop(const std::vector<Entity>& targets);
        void AttachScript(const std::vector<Entity>& targets, const std::string& name);
        std::function<void(const std::string&)> m_CreateScript;
        void DrawHierarchyRoots(bool userInterfaceEntities);
        void HandleEntityReparent(Entity draggedEntity, Entity newParentEntity);
        void DrawCreateEntityMenu(Entity parentEntity = {});
        void DrawAddComponentMenu(Entity entity, const std::string &searchFilter = {});
        void CreateEntityFromMenu(
                const std::string &baseName,
                const std::function<Entity(const Ref<Scene>&, const std::string&)> &createEntityFunction,
                Entity parentEntity = {});
        std::string BuildUniqueSiblingName(const std::string &baseName, Entity parentEntity,
                                           bool userInterfaceEntity) const;

    private:
        Ref<Scene> m_Context;
        UUID m_UserInterfaceRoot = 0;
        AssetHandle m_UserInterfaceAsset = 0;
        AssetHandle m_UserInterfaceRequest = 0;
        std::string m_EntityPayload = HierarchyEntityDragDropPayload;
        Entity m_SelectionContext;
        std::vector<Entity> m_Selection;
        std::unordered_set<uint32_t> m_SelectedHandles;
        std::vector<Entity> m_VisibleRows;
        Entity m_RangeAnchor;
        Entity m_ClickedRow;
        bool m_RevealSelection = false;
        bool m_DeleteRequested = false;
        void SelectHierarchyRow(Entity entity);
        UUID m_LockedEntityIdentifier = 0;
        std::unordered_map<std::string, Ref<Texture2D>> m_ComponentIcons;
        AssetHandle m_TileMapEditorRequest = 0;
        AssetHandle m_ParticleEmitterEditorRequest = 0;
        AssetHandle m_TextureInspectorRequest = 0;
        AssetHandle m_MaterialEditorRequest = 0;
        std::filesystem::path m_AnimationEditorRequest;

        EditorCommandHistory* m_CommandHistory = nullptr;
        std::any m_ComponentClipboard;
        std::vector<Entity> m_InspectorTargets;
        Scope<IEditorCommand> m_PendingInspectorChange;
        bool m_EditingTag = false;
        bool m_PrefabAuthoringEnabled = true;

        std::string m_TagEditStartValue;
        std::filesystem::path m_RevealRequest;
        std::array<char, 128> m_PropertySearch{};
        std::unordered_map<std::string, bool> m_ComponentExpansion;
        float m_PropertyLabelWidth = 140.0f;
        std::array<char, 128> m_EntitySearch{};
        std::unordered_set<uint64_t> m_FilteredEntities;
        bool m_ExpandSearchResults = false;
        std::vector<char> m_RenameBuffer;
        UUID m_RenameTarget = 0;
        bool m_FocusRename = false;
        std::array<char, 128> m_AddComponentSearchBuffer{};
    };
}
