#pragma once

#include <string>
#include <vector>

#include "ComponentInspectorDrawContext.h"
#include "commands/EditorCommands.h"

namespace Himii
{
    struct ComponentInspectorEntry
    {
        const std::type_info* type = nullptr;
        std::string componentTypeKey;
        std::string displayName;
        std::string iconKey;
        int displayOrder = 0;

        bool (*hasComponent)(Entity entity) = nullptr;
        void (*drawInspectorUI)(ComponentInspectorDrawContext& drawContext) = nullptr;
        void (*removeComponent)(Entity entity) = nullptr;
    };

    class ComponentInspectorRegistry
    {
    public:
        static ComponentInspectorRegistry& Get();

        const std::vector<ComponentInspectorEntry>& GetEntries();

        template<typename ComponentType>
        void RegisterComponentInspector(
            const std::string& componentTypeKey,
            const std::string& displayName,
            const std::string& iconKey,
            int displayOrder,
            void (*drawInspectorUI)(ComponentInspectorDrawContext& drawContext))
        {
            static_assert(SceneInternal::IsRegisteredComponent<ComponentType>,
                          "请先在 Entity.h 中登记 Inspector 所使用的场景组件。");
            ComponentInspectorEntry entry;
            ComponentPresenceCommand::Register<ComponentType>(componentTypeKey);
            entry.type = &typeid(ComponentType);
            entry.componentTypeKey = componentTypeKey;
            entry.displayName = displayName;
            entry.iconKey = iconKey;
            entry.displayOrder = displayOrder;
            entry.hasComponent = &HasComponentByType<ComponentType>;
            entry.drawInspectorUI = drawInspectorUI;
            entry.removeComponent = &RemoveComponentByType<ComponentType>;

            m_Entries.push_back(entry);
            m_IsSorted = false;
        }

        /// 向允许添加该类型且尚未拥有它的目标粘贴组件。
        bool PasteAsNew(ComponentInspectorDrawContext& drawContext, bool apply);
        void DrawAll(ComponentInspectorDrawContext& drawContext);

    private:
        ComponentInspectorRegistry() = default;
        ComponentInspectorRegistry(const ComponentInspectorRegistry&) = delete;
        ComponentInspectorRegistry& operator=(const ComponentInspectorRegistry&) = delete;

        template<typename ComponentType>
        static bool HasComponentByType(Entity entity)
        {
            return entity.HasComponent<ComponentType>();
        }

        template<typename ComponentType>
        static void RemoveComponentByType(Entity entity)
        {
            entity.RemoveComponent<ComponentType>();
        }

    private:
        std::vector<ComponentInspectorEntry> m_Entries;
        bool m_IsSorted = false;
    };
} // namespace Himii

