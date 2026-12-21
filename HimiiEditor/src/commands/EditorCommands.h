#pragma once

#include "IEditorCommand.h"
#include "EntitySnapshot.h"
#include "Engine.h"
#include <functional>
#include <unordered_map>

namespace Himii
{
    /// 记录组件增删，重新查找实体以支持删除实体后再撤销的情况。
    class ComponentPresenceCommand final : public IEditorCommand
    {
    public:
        /// 与 Inspector 使用同一组件键，只在实际删除时复制组件。
        template<typename Component>
        static void Register(const std::string &key)
        {
            Factories()[key] = [](const Ref<Scene> &scene, Entity entity) -> Scope<IEditorCommand>
            {
                if (!entity.HasComponent<Component>())
                    return {};
                return Capture<Component>(scene, entity, false);
            };
        }

        /// 新增完成后或删除之前调用，首次执行保留控件已经完成的操作。
        template<typename Component>
        static Scope<IEditorCommand> Capture(const Ref<Scene> &scene, Entity entity, bool added)
        {
            auto command = CreateScope<ComponentPresenceCommand>();
            command->m_Scene = scene;
            command->m_Identifier = entity.GetUUID();
            command->m_Added = added;
            command->Description = added ? "Add Component" : "Remove Component";
            command->m_Apply = [value = entity.GetComponent<Component>()](Entity target, bool present) mutable
            {
                if (present && !target.HasComponent<Component>())
                    target.AddComponent<Component>(value);
                else if (!present && target.HasComponent<Component>())
                {
                    value = target.GetComponent<Component>();
                    target.RemoveComponent<Component>();
                }
            };
            return command;
        }

        /// 从已注册的组件类型创建删除记录。
        static Scope<IEditorCommand> CaptureRemoval(const std::string &key, const Ref<Scene> &scene, Entity entity);
        void Execute() override;
        void Undo() override;

    private:
        using Factory = Scope<IEditorCommand> (*)(const Ref<Scene> &, Entity);
        static std::unordered_map<std::string, Factory> &Factories();
        void Apply(bool present);
        Ref<Scene> m_Scene;
        UUID m_Identifier = 0;
        bool m_Added = false;
        bool m_FirstExecution = true;
        std::function<void(Entity, bool)> m_Apply;
    };

    /// 一次用户操作对应一条历史记录，撤销时按相反顺序恢复。
    class EditorCommandGroup final : public IEditorCommand
    {
    public:
        /// 追加命令，命令的执行顺序与添加顺序相同。
        void Add(Scope<IEditorCommand> command);
        /// 所有实体恢复后再按标识符重新选择，避免持有已失效的实体。
        void SetSelectionCallback(std::function<void(bool)> callback);
        void Execute() override;
        void Undo() override;

    private:
        std::vector<Scope<IEditorCommand>> m_Commands;
        std::function<void(bool)> m_Select;
    };

    class CreateEntityCommand : public IEditorCommand
    {
    public:
        using CreateEntityFunction = std::function<Entity(Ref<Scene>)>;

        CreateEntityCommand(const Ref<Scene>& scene, CreateEntityFunction createEntityFunction);

        void Execute() override;
        void Undo() override;

    private:
        Ref<Scene> m_Scene;
        CreateEntityFunction m_CreateEntityFunction;
        UUID m_EntityIdentifier = 0;
        std::string m_EntitySnapshotYaml;
    };

    class DeleteEntityCommand : public IEditorCommand
    {
    public:
        DeleteEntityCommand(const Ref<Scene>& scene, Entity entity,
                            std::function<void(Entity)> onEntityRestored = nullptr);

        void Execute() override;
        void Undo() override;

    private:
        Ref<Scene> m_Scene;
        UUID m_EntityIdentifier = 0;
        std::string m_EntitySnapshotYaml;
        std::function<void(Entity)> m_OnEntityRestored;
    };

    class ModifyTransformCommand : public IEditorCommand
    {
    public:
        ModifyTransformCommand(const Ref<Scene>& scene, UUID entityIdentifier,
                               const TransformComponent& beforeTransform,
                               const TransformComponent& afterTransform);

        void Execute() override;
        void Undo() override;
        bool TryMerge(const IEditorCommand& other) override;

    private:
        void ApplyTransform(const TransformComponent& transform);

        Ref<Scene> m_Scene;
        UUID m_EntityIdentifier;
        TransformComponent m_BeforeTransform;
        TransformComponent m_AfterTransform;
    };

    class ModifyRectTransformCommand : public IEditorCommand
    {
    public:
        ModifyRectTransformCommand(const Ref<Scene>& scene, UUID entityIdentifier,
                                   const RectTransformComponent& beforeTransform,
                                   const RectTransformComponent& afterTransform);

        void Execute() override;
        void Undo() override;
        bool TryMerge(const IEditorCommand& other) override;

    private:
        void ApplyTransform(const RectTransformComponent& transform);

        Ref<Scene> m_Scene;
        UUID m_EntityIdentifier;
        RectTransformComponent m_BeforeTransform;
        RectTransformComponent m_AfterTransform;
    };

    class ModifyUITextFontSizeCommand : public IEditorCommand
    {
    public:
        ModifyUITextFontSizeCommand(const Ref<Scene>& scene, UUID entityIdentifier, float beforeFontSize,
                                    float afterFontSize);

        void Execute() override;
        void Undo() override;
        bool TryMerge(const IEditorCommand& other) override;

    private:
        void ApplyFontSize(float fontSize);

        Ref<Scene> m_Scene;
        UUID m_EntityIdentifier;
        float m_BeforeFontSize = 48.0f;
        float m_AfterFontSize = 48.0f;
    };

    class ModifyEntityTagCommand : public IEditorCommand
    {
    public:
        ModifyEntityTagCommand(const Ref<Scene>& scene, UUID entityIdentifier,
                               std::string beforeTag, std::string afterTag);

        void Execute() override;
        void Undo() override;

    private:
        void ApplyTag(const std::string& tag);

        Ref<Scene> m_Scene;
        UUID m_EntityIdentifier;
        std::string m_BeforeTag;
        std::string m_AfterTag;
    };

    class InstantiatePrefabCommand : public IEditorCommand
    {
    public:
        InstantiatePrefabCommand(const Ref<Scene>& scene, UUID rootIdentifier);

        void Execute() override;
        void Undo() override;

        UUID GetRootIdentifier() const { return m_RootIdentifier; }

    private:
        Ref<Scene> m_Scene;
        UUID m_RootIdentifier = 0;
        std::string m_SubtreeYaml;
        bool m_SkipNextExecute = true;
    };

    class ReparentEntityCommand : public IEditorCommand
    {
    public:
        ReparentEntityCommand(const Ref<Scene>& scene, Entity child, Entity newParent, bool keepWorldPosition = true);

        void Execute() override;
        void Undo() override;

    private:
        void ApplyParent(UUID parentIdentifier, const TransformComponent& localTransform,
                         const RectTransformComponent& rectTransform, bool isUserInterface);

        Ref<Scene> m_Scene;
        UUID m_ChildIdentifier = 0;
        UUID m_ParentBeforeIdentifier = 0;
        UUID m_ParentAfterIdentifier = 0;
        uint32_t m_PreviousSiblingIndex = 0;
        bool m_HasAppliedParent = false;
        bool m_IsUserInterface = false;
        bool m_KeepWorldPosition = true;
        TransformComponent m_LocalTransformBefore{};
        TransformComponent m_LocalTransformAfter{};
        RectTransformComponent m_RectTransformBefore{};
        RectTransformComponent m_RectTransformAfter{};
    };
}
