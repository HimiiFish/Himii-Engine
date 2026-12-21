#include "Hepch.h"
#include "UserInterfaceAsset.h"
#include "World/Scene/Entity.h"
#include "Resource/ResourceSystem.h"
#include "Resource/AssetManager.h"
#include <algorithm>
#include <unordered_set>

namespace Himii
{
    UUID Scene::CreateScreen(UUID asset, int order, bool visible, bool modal, UUID owner)
    {
        auto manager = ResourceSystem::GetAssetManager();
        if (!manager || !static_cast<uint64_t>(asset))
            return 0;

        std::vector<UUID> created;
        std::unordered_set<UUID> expanding;
        auto expand = [&](auto&& recurse, UUID handle, Entity parent) -> Entity
        {
            // 同一控件可在不同分支重复使用，但不能引用当前祖先。
            if (expanding.size() >= 64 || !expanding.insert(handle).second)
                throw std::runtime_error("Cyclic or excessively deep widget reference");
            auto source = std::dynamic_pointer_cast<UserInterfaceAsset>(manager->GetAsset(handle));
            if (!source || source->GetKind() != (parent ? UserInterfaceKind::Widget : UserInterfaceKind::Screen))
                throw std::runtime_error("Missing UI asset or incorrect Screen / Widget type");

            const auto& scene = source->GetScene();
            std::unordered_map<UUID, UUID> identifiers;
            for (auto entityHandle : scene->GetAllEntitiesWith<IDComponent>())
            {
                Entity original(entityHandle, scene.get());
                if (created.size() >= 65536)
                    throw std::runtime_error("UI instance exceeds the entity limit");
                Entity copy = DuplicateEntity(original);
                created.push_back(copy.GetUUID());
                identifiers.emplace(original.GetUUID(), copy.GetUUID());
            }
            Entity root = GetEntityByUUID(identifiers.at(source->GetRoot()));
            for (const auto& [originalIdentifier, copyIdentifier] : identifiers)
            {
                Entity original = scene->GetEntityByUUID(originalIdentifier);
                Entity copy = GetEntityByUUID(copyIdentifier);
                if (originalIdentifier != source->GetRoot())
                {
                    const auto& relationship = original.GetComponent<RelationshipComponent>();
                    auto& target = copy.AddComponent<RelationshipComponent>();
                    target.Parent = identifiers.at(relationship.Parent);
                    target.SiblingIndex = relationship.SiblingIndex;
                }
                else if (parent)
                {
                    copy.AddComponent<RelationshipComponent>().Parent = parent.GetUUID();
                    auto& rectangle = copy.GetComponent<RectTransformComponent>();
                    rectangle.AnchorMinimum = glm::vec2(0);
                    rectangle.AnchorMaximum = glm::vec2(1);
                    rectangle.SizeDelta = rectangle.AnchoredPosition = glm::vec2(0);
                }
                if (copy.HasComponent<ScriptComponent>())
                {
                    for (auto& [name, field] : copy.GetComponent<ScriptComponent>().Fields)
                    {
                        if (field.Type != ScriptFieldType::Entity && field.Type != ScriptFieldType::Button)
                            continue;
                        const auto found = identifiers.find(field.GetValue<uint64_t>());
                        field.SetValue<uint64_t>(found == identifiers.end() ? 0 : static_cast<uint64_t>(found->second));
                    }
                }
                if (copy.HasComponent<UserInterfaceWidgetComponent>())
                {
                    const auto widget = copy.GetComponent<UserInterfaceWidgetComponent>().Widget;
                    if (static_cast<uint64_t>(widget))
                        recurse(recurse, widget, copy);
                }
            }
            expanding.erase(handle);
            return root;
        };

        try
        {
            Entity root = expand(expand, asset, {});
            RebuildHierarchyCache();
            for (UUID identifier : created)
                m_ScreenEntities.emplace(identifier, root.GetUUID());
            m_Screens.push_back({root.GetUUID(), owner, order, visible, modal, false, m_RuntimeScreens});
            return root.GetUUID();
        }
        catch (const std::exception& exception)
        {
            HIMII_CORE_ERROR("Cannot instantiate screen {0}: {1}", static_cast<uint64_t>(asset), exception.what());
            for (UUID identifier : created)
            {
                if (Entity entity = GetEntityByUUID(identifier))
                    m_Registry.destroy(static_cast<entt::entity>(entity));
                m_EntityMap.erase(identifier);
                m_ScreenEntities.erase(identifier);
            }
            RebuildHierarchyCache();
            return 0;
        }
    }

    bool Scene::IsScreenInstanceEntity(UUID identifier) const
    {
        return m_ScreenEntities.count(identifier) != 0;
    }

    UUID Scene::GetMountedScreen(UUID owner) const
    {
        for (const auto& screen : m_Screens)
            if (screen.Owner == owner && !screen.PendingDestroy && static_cast<uint64_t>(owner))
                return screen.Root;
        return 0;
    }

    bool Scene::GetScreenState(UUID root, int& order, bool& visible, bool& modal) const
    {
        for (const auto& screen : m_Screens)
        {
            if (screen.Root != root || screen.PendingDestroy)
                continue;
            order = screen.Order;
            visible = screen.Visible;
            modal = screen.Modal;
            return true;
        }
        return false;
    }

    bool Scene::SetScreenState(UUID root, int order, bool visible, bool modal)
    {
        for (auto& screen : m_Screens)
        {
            if (screen.Root != root || screen.PendingDestroy)
                continue;
            screen.Order = order;
            screen.Visible = visible;
            screen.Modal = modal;
            return true;
        }
        return false;
    }

    bool Scene::DestroyScreen(UUID root)
    {
        for (auto& screen : m_Screens)
            if (screen.Root == root && !screen.PendingDestroy)
            {
                screen.PendingDestroy = true;
                screen.Visible = false;
                return true;
            }
        return false;
    }

    void Scene::MountScreens()
    {
        std::vector<UUID> owners;
        for (auto handle : m_Registry.view<UserInterfaceScreenComponent>())
            owners.push_back(Entity(handle, this).GetUUID());
        std::sort(owners.begin(), owners.end());
        for (UUID owner : owners)
        {
            const auto screen = GetEntityByUUID(owner).GetComponent<UserInterfaceScreenComponent>();
            CreateScreen(screen.Screen, screen.SortOrder, screen.Visible, screen.Modal, owner);
        }
    }

    void Scene::UpdateScreens()
    {
        // 脚本回调可以申请创建和销毁界面，等到输入处理前再修改生命周期。
        std::vector<UUID> start;
        std::vector<UUID> destroy;
        for (auto& screen : m_Screens)
        {
            if (screen.PendingDestroy || (static_cast<uint64_t>(screen.Owner) && !GetEntityByUUID(screen.Owner)))
            {
                screen.PendingDestroy = true;
                destroy.push_back(screen.Root);
            }
            else if (screen.PendingStart)
            {
                screen.PendingStart = false;
                start.push_back(screen.Root);
            }
        }
        for (UUID identifier : destroy)
        {
            if (Entity root = GetEntityByUUID(identifier))
                DestroyEntity(root);
            m_Screens.erase(std::remove_if(m_Screens.begin(), m_Screens.end(),
                [identifier](const auto& screen) { return screen.Root == identifier; }), m_Screens.end());
        }
        for (UUID identifier : start)
        {
            int order;
            bool visible, modal;
            if (GetScreenState(identifier, order, visible, modal))
                AwakenInstantiatedSubtree(GetEntityByUUID(identifier));
        }
    }

    void Scene::ClearScreens()
    {
        m_RuntimeScreens = false;
        for (const auto& screen : m_Screens)
            if (Entity entity = GetEntityByUUID(screen.Root))
                DestroyEntity(entity);
        m_Screens.clear();
        m_ScreenEntities.clear();
    }

    std::vector<Scene::ScreenInstance> Scene::VisibleScreens() const
    {
        std::vector<ScreenInstance> result;
        for (const auto& screen : m_Screens)
            if (screen.Visible && !screen.PendingDestroy)
                result.push_back(screen);
        std::stable_sort(result.begin(), result.end(),
                         [](const auto& left, const auto& right) { return left.Order < right.Order; });
        return result;
    }

    void Scene::RenderScreens(float width, float height)
    {
        for (const auto& screen : VisibleScreens())
            RenderUI(GetEntityByUUID(screen.Root), width, height);
    }
}
