#include "EditorCommands.h"

#include <algorithm>

namespace Himii
{
    auto ComponentPresenceCommand::Factories() -> std::unordered_map<std::string, Factory> &
    {
        static std::unordered_map<std::string, Factory> factories;
        return factories;
    }

    Scope<IEditorCommand> ComponentPresenceCommand::CaptureRemoval(
            const std::string &key, const Ref<Scene> &scene, Entity entity)
    {
        const auto iterator = Factories().find(key);
        return iterator != Factories().end() ? iterator->second(scene, entity) : nullptr;
    }

    void ComponentPresenceCommand::Apply(bool present)
    {
        if (Entity entity = m_Scene->GetEntityByUUID(m_Identifier))
        {
            m_Apply(entity, present);
            m_Scene->MarkEntityTransformDirty(entity);
        }
    }

    void ComponentPresenceCommand::Execute()
    {
        if (!m_FirstExecution)
            Apply(m_Added);
        m_FirstExecution = false;
    }

    void ComponentPresenceCommand::Undo()
    {
        Apply(!m_Added);
    }

    void EditorCommandGroup::Add(Scope<IEditorCommand> command)
    {
        m_Commands.push_back(std::move(command));
    }

    void EditorCommandGroup::SetSelectionCallback(std::function<void(bool)> callback)
    {
        m_Select = std::move(callback);
    }

    void EditorCommandGroup::Execute()
    {
        for (auto &command : m_Commands)
            command->Execute();
        if (m_Select)
            m_Select(true);
    }

    void EditorCommandGroup::Undo()
    {
        for (auto iterator = m_Commands.rbegin(); iterator != m_Commands.rend(); ++iterator)
            (*iterator)->Undo();
        if (m_Select)
            m_Select(false);
    }

    CreateEntityCommand::CreateEntityCommand(const Ref<Scene>& scene,
                                             CreateEntityFunction createEntityFunction)
        : m_Scene(scene)
        , m_CreateEntityFunction(std::move(createEntityFunction))
    {
        Description = "Create Entity";
    }

    void CreateEntityCommand::Execute()
    {
        if (!m_EntitySnapshotYaml.empty())
        {
            EntitySnapshot::RestoreSubtree(m_Scene, m_EntitySnapshotYaml);
            return;
        }

        Entity createdEntity = m_CreateEntityFunction(m_Scene);
        if (createdEntity)
            m_EntityIdentifier = createdEntity.GetUUID();
    }

    void CreateEntityCommand::Undo()
    {
        Entity entity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (!entity)
            return;

        m_EntitySnapshotYaml = EntitySnapshot::SerializeSubtree(m_Scene, entity);
        m_Scene->DestroyEntity(entity);
    }

    DeleteEntityCommand::DeleteEntityCommand(const Ref<Scene>& scene, Entity entity,
                                             std::function<void(Entity)> onEntityRestored)
        : m_Scene(scene)
        , m_EntityIdentifier(entity.GetUUID())
        , m_OnEntityRestored(std::move(onEntityRestored))
    {
        Description = "Delete Entity";
        m_EntitySnapshotYaml = EntitySnapshot::SerializeSubtree(m_Scene, entity);
    }

    void DeleteEntityCommand::Execute()
    {
        Entity entity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (entity)
            m_Scene->DestroyEntity(entity);
    }

    void DeleteEntityCommand::Undo()
    {
        EntitySnapshot::RestoreSubtree(m_Scene, m_EntitySnapshotYaml);
        Entity restoredEntity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (restoredEntity && m_OnEntityRestored)
            m_OnEntityRestored(restoredEntity);
    }

    ModifyTransformCommand::ModifyTransformCommand(const Ref<Scene>& scene, UUID entityIdentifier,
                                                   const TransformComponent& beforeTransform,
                                                   const TransformComponent& afterTransform)
        : m_Scene(scene)
        , m_EntityIdentifier(entityIdentifier)
        , m_BeforeTransform(beforeTransform)
        , m_AfterTransform(afterTransform)
    {
        Description = "Transform";
    }

    void ModifyTransformCommand::ApplyTransform(const TransformComponent& transform)
    {
        Entity entity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (entity && entity.HasComponent<TransformComponent>())
        {
            entity.GetComponent<TransformComponent>() = transform;
            entity.GetComponent<TransformComponent>().WorldTransformDirty = true;
            m_Scene->NotifyEntityLocalTransformChanged(entity);
        }
    }

    void ModifyTransformCommand::Execute()
    {
        ApplyTransform(m_AfterTransform);
    }

    void ModifyTransformCommand::Undo()
    {
        ApplyTransform(m_BeforeTransform);
    }

    bool ModifyTransformCommand::TryMerge(const IEditorCommand& other)
    {
        const auto* otherCommand = dynamic_cast<const ModifyTransformCommand*>(&other);
        if (!otherCommand || otherCommand->m_EntityIdentifier != m_EntityIdentifier)
            return false;

        m_AfterTransform = otherCommand->m_AfterTransform;
        return true;
    }

    ModifyRectTransformCommand::ModifyRectTransformCommand(
            const Ref<Scene>& scene, UUID entityIdentifier,
            const RectTransformComponent& beforeTransform,
            const RectTransformComponent& afterTransform)
        : m_Scene(scene)
        , m_EntityIdentifier(entityIdentifier)
        , m_BeforeTransform(beforeTransform)
        , m_AfterTransform(afterTransform)
    {
        Description = "Rect Transform";
    }

    void ModifyRectTransformCommand::ApplyTransform(const RectTransformComponent& transform)
    {
        Entity entity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (entity && entity.HasComponent<RectTransformComponent>())
        {
            entity.GetComponent<RectTransformComponent>() = transform;
            entity.GetComponent<RectTransformComponent>().WorldTransformDirty = true;
            m_Scene->NotifyEntityLocalTransformChanged(entity);
        }
    }

    void ModifyRectTransformCommand::Execute()
    {
        ApplyTransform(m_AfterTransform);
    }

    void ModifyRectTransformCommand::Undo()
    {
        ApplyTransform(m_BeforeTransform);
    }

    bool ModifyRectTransformCommand::TryMerge(const IEditorCommand& other)
    {
        const auto* otherCommand = dynamic_cast<const ModifyRectTransformCommand*>(&other);
        if (!otherCommand || otherCommand->m_EntityIdentifier != m_EntityIdentifier)
            return false;

        m_AfterTransform = otherCommand->m_AfterTransform;
        return true;
    }

    ModifyUITextFontSizeCommand::ModifyUITextFontSizeCommand(const Ref<Scene>& scene, UUID entityIdentifier,
                                                             float beforeFontSize, float afterFontSize)
        : m_Scene(scene)
        , m_EntityIdentifier(entityIdentifier)
        , m_BeforeFontSize(beforeFontSize)
        , m_AfterFontSize(afterFontSize)
    {
        Description = "Change Font Size";
    }

    void ModifyUITextFontSizeCommand::ApplyFontSize(float fontSize)
    {
        Entity entity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (entity && entity.HasComponent<UITextComponent>())
            entity.GetComponent<UITextComponent>().FontSize = std::max(fontSize, 1.0f);
    }

    void ModifyUITextFontSizeCommand::Execute()
    {
        ApplyFontSize(m_AfterFontSize);
    }

    void ModifyUITextFontSizeCommand::Undo()
    {
        ApplyFontSize(m_BeforeFontSize);
    }

    bool ModifyUITextFontSizeCommand::TryMerge(const IEditorCommand& other)
    {
        const auto* otherCommand = dynamic_cast<const ModifyUITextFontSizeCommand*>(&other);
        if (!otherCommand || otherCommand->m_EntityIdentifier != m_EntityIdentifier)
            return false;

        m_AfterFontSize = otherCommand->m_AfterFontSize;
        return true;
    }

    ModifyEntityTagCommand::ModifyEntityTagCommand(const Ref<Scene>& scene, UUID entityIdentifier,
                                                   std::string beforeTag, std::string afterTag)
        : m_Scene(scene)
        , m_EntityIdentifier(entityIdentifier)
        , m_BeforeTag(std::move(beforeTag))
        , m_AfterTag(std::move(afterTag))
    {
        Description = "Rename Entity";
    }

    void ModifyEntityTagCommand::ApplyTag(const std::string& tag)
    {
        Entity entity = m_Scene->GetEntityByUUID(m_EntityIdentifier);
        if (entity && entity.HasComponent<TagComponent>())
            entity.GetComponent<TagComponent>().Tag = tag;
    }

    void ModifyEntityTagCommand::Execute()
    {
        ApplyTag(m_AfterTag);
    }

    void ModifyEntityTagCommand::Undo()
    {
        ApplyTag(m_BeforeTag);
    }

    ReparentEntityCommand::ReparentEntityCommand(const Ref<Scene>& scene, Entity child, Entity newParent,
                                                 bool keepWorldPosition)
        : m_Scene(scene)
        , m_ChildIdentifier(child.GetUUID())
        , m_ParentAfterIdentifier(newParent ? newParent.GetUUID() : UUID(0))
        , m_KeepWorldPosition(keepWorldPosition)
    {
        Description = "Reparent Entity";
        m_IsUserInterface = child.HasComponent<RectTransformComponent>();
        Entity parentBefore = scene->GetParentEntity(child);
        m_ParentBeforeIdentifier = parentBefore ? parentBefore.GetUUID() : UUID(0);
        if (child.HasComponent<RelationshipComponent>())
            m_PreviousSiblingIndex = child.GetComponent<RelationshipComponent>().SiblingIndex;

        if (m_IsUserInterface)
            m_RectTransformBefore = child.GetComponent<RectTransformComponent>();
        else
            m_LocalTransformBefore = child.GetComponent<TransformComponent>();
    }

    void ReparentEntityCommand::ApplyParent(UUID parentIdentifier,
                                            const TransformComponent& localTransform,
                                            const RectTransformComponent& rectTransform,
                                            bool isUserInterface)
    {
        Entity childEntity = m_Scene->GetEntityByUUID(m_ChildIdentifier);
        if (!childEntity)
            return;

        Entity parentEntity = parentIdentifier != 0 ? m_Scene->GetEntityByUUID(parentIdentifier) : Entity{};
        if (isUserInterface)
            childEntity.GetComponent<RectTransformComponent>() = rectTransform;
        else
            childEntity.GetComponent<TransformComponent>() = localTransform;

        m_Scene->SetEntityParent(childEntity, parentEntity, false);
        m_Scene->NotifyEntityLocalTransformChanged(childEntity);
    }

    void ReparentEntityCommand::Execute()
    {
        Entity childEntity = m_Scene->GetEntityByUUID(m_ChildIdentifier);
        Entity parentEntity =
                m_ParentAfterIdentifier != 0 ? m_Scene->GetEntityByUUID(m_ParentAfterIdentifier) : Entity{};
        if (!childEntity)
            return;

        if (m_HasAppliedParent)
        {
            ApplyParent(m_ParentAfterIdentifier, m_LocalTransformAfter, m_RectTransformAfter, m_IsUserInterface);
            return;
        }
        if (!m_Scene->SetEntityParent(childEntity, parentEntity, m_KeepWorldPosition))
            return;
        m_HasAppliedParent = true;

        if (m_IsUserInterface)
            m_RectTransformAfter = childEntity.GetComponent<RectTransformComponent>();
        else
            m_LocalTransformAfter = childEntity.GetComponent<TransformComponent>();
    }

    void ReparentEntityCommand::Undo()
    {
        if (!m_HasAppliedParent)
            return;
        if (m_IsUserInterface)
            ApplyParent(m_ParentBeforeIdentifier, {}, m_RectTransformBefore, true);
        else
            ApplyParent(m_ParentBeforeIdentifier, m_LocalTransformBefore, {}, false);
        Entity child = m_Scene->GetEntityByUUID(m_ChildIdentifier);
        if (child && child.HasComponent<RelationshipComponent>())
        {
            child.GetComponent<RelationshipComponent>().SiblingIndex = m_PreviousSiblingIndex;
            m_Scene->RebuildHierarchyCache();
        }
    }

    InstantiatePrefabCommand::InstantiatePrefabCommand(const Ref<Scene>& scene, UUID rootIdentifier)
        : m_Scene(scene)
        , m_RootIdentifier(rootIdentifier)
    {
        Description = "Instantiate Prefab";
    }

    void InstantiatePrefabCommand::Execute()
    {
        if (m_SkipNextExecute)
        {
            m_SkipNextExecute = false;
            return;
        }

        if (!m_Scene || m_SubtreeYaml.empty())
            return;

        EntitySnapshot::RestoreSubtree(m_Scene, m_SubtreeYaml);
    }

    void InstantiatePrefabCommand::Undo()
    {
        if (!m_Scene || m_RootIdentifier == 0)
            return;

        Entity rootEntity = m_Scene->GetEntityByUUID(m_RootIdentifier);
        if (!rootEntity)
            return;

        m_SubtreeYaml = EntitySnapshot::SerializeSubtree(m_Scene, rootEntity);
        m_Scene->DestroyEntity(rootEntity);
    }
}
