#pragma once

#include "EngineCore/Core/Core.h"
#include "Resource/Asset.h"
#include <filesystem>

namespace Himii
{
    class Scene;

    /// Screen 自带画布，Widget 由使用它的父容器提供布局空间。
    enum class UserInterfaceKind { Screen, Widget };

    /// 独立的界面实体树。编辑时保留文件中的实体标识，不运行游戏生命周期。
    class UserInterfaceAsset final : public Asset
    {
    public:
        static constexpr const char* Extension = ".hui";
        AssetType GetType() const override { return AssetType::UserInterface; }
        UserInterfaceKind GetKind() const { return m_Kind; }
        const Ref<Scene>& GetScene() const { return m_Scene; }
        UUID GetRoot() const { return m_Root; }

        /// 检查控件依赖，拒绝缺失、类型不符和循环嵌套。
        static bool CanEmbed(AssetHandle document, AssetHandle widget);
        /// 供编辑预览在界面资产保存后重建实例。
        static uint64_t Revision() { return s_Revision; }

        /// 创建带单个根节点的界面。
        static Ref<UserInterfaceAsset> Create(UserInterfaceKind kind, const std::string& name);
        /// 读取并验证完整层级，失败返回空引用。
        static Ref<UserInterfaceAsset> Load(const std::filesystem::path& path);
        /// 在写入前验证根节点、父子关系和组件类型。
        bool Save(const std::filesystem::path& path) const;

    private:
        static inline uint64_t s_Revision = 0;
        Ref<Scene> m_Scene;
        UserInterfaceKind m_Kind = UserInterfaceKind::Screen;
        UUID m_Root = 0;
    };
}
