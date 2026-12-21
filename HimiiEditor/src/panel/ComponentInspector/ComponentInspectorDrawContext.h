#pragma once

#include <any>
#include <unordered_map>
#include <vector>
#include "commands/IEditorCommand.h"
#include <filesystem>
#include <functional>
#include <string>

#include "EngineCore/Core/UUID.h"
#include "World/Scene/Entity.h"
#include "World/Scene/Scene.h"
#include "Module/Render/RenderCore/Texture.h"

namespace Himii
{
    class EditorCommandHistory;

    enum class ComponentAction { None, Reset, Copy, Paste, PasteAsNew, Remove };

    struct ComponentInspectorDrawContext
    {
        Ref<Scene> scene;
        Entity entity;
        EditorCommandHistory* commandHistory = nullptr;

        /// 当前帧的编辑目标。锁定面板时仅包含锁定实体。
        std::vector<Entity> targets;
        std::any* clipboard = nullptr;
        std::function<void(Scope<IEditorCommand>)> recordChange;
        ComponentAction action = ComponentAction::None;
        /// 界面文档的画布由资产类型决定。
        bool userInterfaceDocument = false;
        AssetHandle userInterfaceAsset = 0;
        std::function<void(AssetHandle)> requestUserInterfaceEditor;
        bool canRemove = false;
        bool canPaste = false;
        bool canPasteAsNew = false;
        bool readOnly = false;

        /// 搜索只临时展开匹配项，折叠偏好由面板按组件类型保存。
        std::string search;
        std::unordered_map<std::string, bool>* expansion = nullptr;
        float* labelWidth = nullptr;
        std::function<void(const std::filesystem::path&)> revealAsset;

        // 从组件 key 获取图标（由 SceneHierarchyPanel 提供）
        std::function<Ref<Texture2D>(const std::string& iconKey)> getComponentIcon;

        // 打开联动面板（由 SceneHierarchyPanel 提供）
        std::function<void(AssetHandle)> requestTextureInspector;
        std::function<void(AssetHandle)> requestParticleEmitterEditor;
        std::function<void(AssetHandle)> requestTileMapEditor;
        std::function<void(AssetHandle)> requestMaterialEditor;
        std::function<void(const std::filesystem::path&)> requestAnimationEditor;
    };
} // namespace Himii

