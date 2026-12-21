#include "Scene.h"
#include "Entity.h"
#include "Hepch.h"

#include "Components.h"
#include "Module/Animation/SpriteAnimationUtility.h"
#include "Module/Animation/SpriteAnimationSystem.h"
#include "Module/Particle/ParticleEmitterSystem.h"
#include "Project/Project.h"
#include "Module/Render/Renderer/Renderer2D.h"
#include "Module/Render/Renderer/Renderer3D.h"
#include "Module/Render/RHI/RenderCommand.h"
#include "Module/Audio/AudioEngine.h"
#include "Module/Audio/SoundPlayerUtility.h"
#include "Module/Render/Renderer/Font.h"
#include "Module/Particle/ParticleSystem.h"
#include "Module/Script/ScriptEngine.h"
#include "ScriptableEntity.h"
#include "World/Scene/SceneInternal.h"
#include "EngineCore/Core/Log.h"
#include "World/World.h"
#include "Module/Physics/Physics2DWorld.h"
#include "Module/Render/Renderer/SceneRenderer.h"

#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace Himii
{
    Scene::Scene() = default;

    Scene::~Scene()
    {
        m_OwningWorld = nullptr;
    }

    WorldModuleRegistry &Scene::GetWorldModuleRegistry()
    {
        HIMII_CORE_ASSERT(m_OwningWorld, "Scene is not bound to a World");
        return m_OwningWorld->GetModuleRegistry();
    }

    Scene::RaycastHit2D Scene::Raycast2D(glm::vec2 start, glm::vec2 end)
    {
        if (m_OwningWorld)
        {
            if (Physics2DWorld *physics2DWorld = m_OwningWorld->GetPhysics2DWorld())
                return physics2DWorld->Raycast2D(start, end);
        }
        RaycastHit2D hit;
        hit.Hit = false;
        return hit;
    }

    void Scene::SyncEntityTransformToPhysics(Entity entity)
    {
        if (m_OwningWorld)
        {
            if (Physics2DWorld *physics2DWorld = m_OwningWorld->GetPhysics2DWorld())
                physics2DWorld->SyncEntityTransform(entity);
        }
    }
    Entity Scene::CreateEntityWithUUID(UUID uuid, const std::string &name)
    {
        Entity entity(m_Registry.create(), this);

        entity.AddComponent<IDComponent>(uuid);
        entity.AddComponent<TransformComponent>();
        auto &tag = entity.AddComponent<TagComponent>();
        tag.Tag = name.empty() ? "Entity" : name;

        m_EntityMap[uuid] = entity;

        return entity;
    }

    Entity Scene::CreateEntity(const std::string &name)
    {
        return CreateEntityWithUUID(UUID(), name);
    }

    Entity Scene::CreateUIEntity(const std::string &name)
    {
        return CreateUIEntityWithUUID(UUID(),name);
    }

    Entity Scene::CreateUIEntityWithUUID(UUID uuid, const std::string &name)
    {
        Entity entity(m_Registry.create(), this);

        entity.AddComponent<IDComponent>(uuid);
        entity.AddComponent<RectTransformComponent>();
        auto &tag = entity.AddComponent<TagComponent>();
        tag.Tag = name.empty() ? "Entity" : name;

        m_EntityMap[uuid] = entity;

        return entity;
    }

    Entity Scene::CreateCanvasEntity(const std::string &name)
    {
        if (FindCanvasEntity())
        {
            HIMII_CORE_WARNING("Scene already has a Canvas; only one Canvas is allowed.");
            return {};
        }

        Entity canvasEntity = CreateUIEntity(name.empty() ? "Canvas" : name);
        auto& canvas = canvasEntity.AddComponent<CanvasComponent>();
        canvas.ReferenceResolution = {1920.0f, 1080.0f};
        canvas.MatchWidthOrHeight = 0.5f;
        SyncCanvasReferenceResolutionToTransform(canvasEntity);
        return canvasEntity;
    }

    Entity Scene::CreateUIButtonEntity(const std::string &name)
    {
        Entity buttonEntity = CreateUIEntity(name.empty() ? "Button" : name);
        auto& userInterfaceTransform = buttonEntity.GetComponent<RectTransformComponent>();
        userInterfaceTransform.SizeDelta = {160.0f, 40.0f};
        userInterfaceTransform.ResolvedSize = userInterfaceTransform.SizeDelta;

        auto& image = buttonEntity.AddComponent<UIImageComponent>();
        image.Color = {1.0f, 1.0f, 1.0f, 1.0f};
        buttonEntity.AddComponent<UIButtonComponent>();
        return buttonEntity;
    }
    void Scene::DestroyEntity(entt::entity entityHandle)
    {
        if (!m_Registry.valid(entityHandle))
            return;

        Entity entity{entityHandle, this};
        const std::vector<UUID> childIdentifiers = GetEntityChildren(entity);
        for (UUID childIdentifier : childIdentifiers)
        {
            Entity childEntity = GetEntityByUUID(childIdentifier);
            if (childEntity)
                DestroyEntity((entt::entity)childEntity);
        }

        if (auto *identifierComponent = m_Registry.try_get<IDComponent>(entityHandle))
        {
            if (m_ScreenEntities.erase(identifierComponent->ID))
            {
                ScriptEngine::ReleaseEntityInstance(identifierComponent->ID);
                if (entity.HasComponent<SoundPlayerComponent>())
                    SoundPlayerUtility::Stop(entity.GetComponent<SoundPlayerComponent>());
            }
            ScriptEngine::ClearButtonOnClick(identifierComponent->ID);
            auto identifierIterator = m_EntityMap.find(identifierComponent->ID);
            if (identifierIterator != m_EntityMap.end())
                m_EntityMap.erase(identifierIterator);
        }
        // 脚本析构
        if (NativeScriptComponent *nativeScriptComponent = m_Registry.try_get<NativeScriptComponent>(entityHandle))
        {
            if (nativeScriptComponent->Instance)
            {
                nativeScriptComponent->Instance->OnDestroy();
            }
            if (nativeScriptComponent->DestroyScript)
            {
                nativeScriptComponent->DestroyScript(nativeScriptComponent);
            }
        }
        m_Registry.destroy(entityHandle);
        RebuildHierarchyCache();
    }

    void Scene::ClearEntities()
    {
        std::vector<entt::entity> entityHandles;
        m_Registry.view<IDComponent>().each(
            [&](entt::entity entityHandle, IDComponent&)
            {
                entityHandles.push_back(entityHandle);
            });

        for (entt::entity entityHandle : entityHandles)
            DestroyEntity(entityHandle);
    }

    void Scene::OnRuntimeStart()
    {
        m_ScreenPreview.reset();
        MountScreens();
        m_RuntimeScreens = true;
        ScriptEngine::OnRuntimeStart(this);
        GetWorldModuleRegistry().RuntimeStartAll();

        {
            auto animationView = m_Registry.view<SpriteAnimationComponent>();
            for (auto entityHandle : animationView)
            {
                Entity entity = {entityHandle, this};
                ResetSpriteAnimationPlayback(entity.GetComponent<SpriteAnimationComponent>());
            }
        }
        {
            // OnCreate 中可动态创建界面，新实例由下一次界面更新单独初始化。
            std::vector<UUID> scripts;
            std::vector<UUID> sounds;
            for (auto handle : m_Registry.view<ScriptComponent>())
                scripts.push_back(m_Registry.get<IDComponent>(handle).ID);
            for (auto handle : m_Registry.view<SoundPlayerComponent>())
                sounds.push_back(m_Registry.get<IDComponent>(handle).ID);
            for (UUID identifier : scripts)
            {
                Entity entity = GetEntityByUUID(identifier);
                if (entity && entity.HasComponent<ScriptComponent>())
                    ScriptEngine::OnCreateEntity(entity);
            }
            for (UUID identifier : sounds)
            {
                Entity entity = GetEntityByUUID(identifier);
                if (!entity || !entity.HasComponent<SoundPlayerComponent>())
                    continue;
                auto& soundPlayer = entity.GetComponent<SoundPlayerComponent>();
                soundPlayer.RuntimeVoiceHandle = AudioEngine::InvalidVoiceHandle;
                soundPlayer.RuntimePaused = false;
                if (soundPlayer.PlayOnStart)
                    SoundPlayerUtility::Play(soundPlayer);
            }
        }
    }

    void Scene::OnSimulationStart()
    {
        GetWorldModuleRegistry().RuntimeStartAll();
    }

    void Scene::OnSimulationStop()
    {
        GetWorldModuleRegistry().RuntimeStopAll();
    }

    void Scene::OnRuntimeStop()
    {
        SoundPlayerUtility::StopAllPlayersInScene(this);
        GetWorldModuleRegistry().RuntimeStopAll();
        m_RuntimeScreens = false;
        ScriptEngine::OnRuntimeStop();
        ClearScreens();
    }

    void Scene::AwakenInstantiatedSubtree(Entity rootEntity)
    {
        if (!rootEntity)
            return;

        std::vector<Entity> subtreeEntities;
        std::vector<Entity> pendingEntities;
        pendingEntities.push_back(rootEntity);
        while (!pendingEntities.empty())
        {
            Entity entity = pendingEntities.back();
            pendingEntities.pop_back();
            if (!entity)
                continue;

            subtreeEntities.push_back(entity);
            const std::vector<UUID> childIdentifiers = GetEntityChildren(entity);
            for (auto childIterator = childIdentifiers.rbegin(); childIterator != childIdentifiers.rend();
                 ++childIterator)
                pendingEntities.push_back(GetEntityByUUID(*childIterator));
        }

        if (m_OwningWorld)
        {
            if (Physics2DWorld *physicsWorld = m_OwningWorld->GetPhysics2DWorld())
            {
                for (Entity entity : subtreeEntities)
                    physicsWorld->CreateBodyForEntity(entity);
            }
        }

        for (Entity entity : subtreeEntities)
        {
            if (entity.HasComponent<SpriteAnimationComponent>())
                ResetSpriteAnimationPlayback(entity.GetComponent<SpriteAnimationComponent>());
        }

        for (Entity entity : subtreeEntities)
        {
            if (entity.HasComponent<ScriptComponent>())
                ScriptEngine::OnCreateEntity(entity);
        }

        for (Entity entity : subtreeEntities)
        {
            if (!entity.HasComponent<SoundPlayerComponent>())
                continue;

            SoundPlayerComponent &soundPlayer = entity.GetComponent<SoundPlayerComponent>();
            soundPlayer.RuntimeVoiceHandle = AudioEngine::InvalidVoiceHandle;
            soundPlayer.RuntimePaused = false;
            if (soundPlayer.PlayOnStart)
                SoundPlayerUtility::Play(soundPlayer);
        }
    }

    void Scene::OnUpdateEditor(Timestep ts, EditorCamera &camera, bool drawUserInterfaceContent)
    {
        UpdateSpriteAnimations(ts, true);
        RenderEditorView(camera, drawUserInterfaceContent);
    }

    void Scene::RenderEditorView(EditorCamera& camera, bool drawUserInterfaceContent)
    {
        SceneRenderer::RenderWorld(*this, camera);
        RenderUIInEditor(camera, drawUserInterfaceContent);
    }

    bool Scene::RenderGameView(
            uint32_t targetWidth, uint32_t targetHeight,
            bool drawUserInterfaceContent)
    {
        if (!SceneRenderer::RenderGameWorld(*this, targetWidth, targetHeight))
            return false;
        if (drawUserInterfaceContent)
            RenderGameUserInterface(targetWidth, targetHeight);
        return true;
    }

    void Scene::UpdateSpriteAnimations(Timestep timestep, bool allowEditorPreview)
    {
        SpriteAnimationSystem::Update(*this, timestep, allowEditorPreview);
    }

    void Scene::RunScriptFixedUpdate(Timestep ts)
    {
        auto view = m_Registry.view<ScriptComponent>();
        for (auto entityHandle : view)
        {
            Entity entity = {entityHandle, this};
            ScriptEngine::OnFixedUpdateScript(entity, ts);
        }
    }

    void Scene::UpdateManagedAndNativeScripts(Timestep ts)
    {
        auto view = m_Registry.view<ScriptComponent>();
        for (auto entityHandle : view)
        {
            Entity entity = {entityHandle, this};
            ScriptEngine::OnUpdateScript(entity, ts);
        }

        m_Registry.view<NativeScriptComponent>().each(
                [=](auto entity, auto &nativeScriptComponent)
                {
                    if (!nativeScriptComponent.Instance)
                    {
                        nativeScriptComponent.Instance = nativeScriptComponent.InstantiateScript();
                        nativeScriptComponent.Instance->m_Entity = Entity{entity, this};
                        nativeScriptComponent.Instance->OnCreate();
                    }

                    nativeScriptComponent.Instance->OnUpdate(ts);
                });
    }

    void Scene::UpdateParticleEmittersAndSystem(Timestep ts)
    {
        ParticleEmitterSystem::UpdateEmittersAndSimulate(*this, m_ParticleSystem, ts);
    }

    void Scene::OnUpdateRuntime(Timestep ts, bool drawUserInterfaceContent)
    {
        if (m_OwningWorld)
            m_OwningWorld->OnUpdateRuntime(ts, drawUserInterfaceContent);
    }

    void Scene::OnUpdateSimulation(Timestep ts, EditorCamera &camera)
    {
        if (m_OwningWorld)
            m_OwningWorld->OnUpdateSimulation(ts, camera);
    }

    void Scene::RenderSimulationView(EditorCamera &camera)
    {
        SceneRenderer::RenderWorld(*this, camera);
    }

    namespace
    {
        static_assert(entt::type_list_unique_t<SceneInternal::RegisteredComponents>::size
                              == SceneInternal::RegisteredComponents::size,
                      "同一组件只能登记一种复制方式。");

        void ResetRuntimeState(TransformComponent &component)
        {
            component.WorldTransformDirty = true;
            component.CachedWorldTransform = glm::mat4(1.0f);
        }

        void ResetRuntimeState(RectTransformComponent &component)
        {
            component.WorldTransformDirty = true;
            component.CachedWorldTransform = glm::mat4(1.0f);
            component.ResolvedSize = component.SizeDelta;
        }

        void ResetRuntimeState(NativeScriptComponent &component)
        {
            // 保留脚本工厂，实例由目标场景创建和销毁。
            component.Instance = nullptr;
        }

        void ResetRuntimeState(Rigidbody2DComponent &component)
        {
            component.RuntimeBody = nullptr;
        }

        void ResetRuntimeState(BoxCollider2DComponent &component)
        {
            component.RuntimeFixture = nullptr;
        }

        void ResetRuntimeState(CircleCollider2DComponent &component)
        {
            component.RuntimeFixture = nullptr;
        }

        void ResetRuntimeState(SpriteAnimationComponent &component)
        {
            component.Timer = 0.0f;
            component.CurrentFrame = 0;
            component.PlaybackDirection = 1;
        }

        void ResetRuntimeState(ParticleEmitterComponent &component)
        {
            component.EmissionAccumulator = 0.0f;
        }

        void ResetRuntimeState(UIButtonComponent &component)
        {
            component.IsPointerInside = false;
            component.IsPressed = false;
            component.WasClickedThisFrame = false;
        }

        void ResetRuntimeState(SoundPlayerComponent &component)
        {
            component.RuntimeVoiceHandle = AudioEngine::InvalidVoiceHandle;
            component.RuntimePaused = false;
        }

        template<typename Component>
        Component CopyComponentState(const Component &source)
        {
            Component copy(source);
            if constexpr (entt::type_list_contains_v<SceneInternal::StatefulComponents, Component>)
                ResetRuntimeState(copy);
            return copy;
        }

        template<typename Component>
        void CopyComponentStorage(entt::registry &destination, const entt::registry &source,
                                  const std::unordered_map<UUID, entt::entity> &destinations)
        {
            auto view = source.view<const Component, const IDComponent>();
            for (auto handle : view)
            {
                const auto target = destinations.at(view.template get<const IDComponent>(handle).ID);
                destination.emplace_or_replace<Component>(
                        target, CopyComponentState(view.template get<const Component>(handle)));
            }
        }

        template<typename... Components>
        void CopySceneComponents(entt::type_list<Components...>, entt::registry &destination,
                                 const entt::registry &source, const std::unordered_map<UUID, entt::entity> &destinations)
        {
            (CopyComponentStorage<Components>(destination, source, destinations), ...);

            // 直接写入 EnTT 的组件会绕过 Entity 的编译期检查。
            for (const auto &[identifier, storage] : source.storage())
            {
                if (storage.empty())
                    continue;
                const auto *copied = destination.storage(identifier);
                if (!copied || copied->size() < storage.size())
                    HIMII_CORE_ERROR("Scene copy omitted instances of {0}: copied {1} of {2}.",
                                     storage.type().name(), copied ? copied->size() : 0, storage.size());
            }
        }

        template<typename Component>
        void DuplicateComponent(Entity source, Entity destination)
        {
            if (source.HasComponent<Component>())
                destination.AddOrReplaceComponent<Component>(CopyComponentState(source.GetComponent<Component>()));
        }

        template<typename... Components>
        void DuplicateComponents(entt::type_list<Components...>, Entity source, Entity destination)
        {
            (DuplicateComponent<Components>(source, destination), ...);
        }
    }

    Ref<Scene> Scene::Copy(Ref<Scene> other)
    {
        Ref<Scene> newScene = CreateRef<Scene>();

        newScene->m_ViewportWidth = other->m_ViewportWidth;
        newScene->m_ViewportHeight = other->m_ViewportHeight;

        newScene->m_SkyboxTexture = other->m_SkyboxTexture;

        auto &source = other->m_Registry;
        for (auto handle : source.view<IDComponent>())
        {
            const UUID identifier = source.get<IDComponent>(handle).ID;
            const auto &name = source.get<TagComponent>(handle).Tag;
            if (source.all_of<RectTransformComponent>(handle))
                newScene->CreateUIEntityWithUUID(identifier, name);
            else
                newScene->CreateEntityWithUUID(identifier, name);
        }

        CopySceneComponents(SceneInternal::SceneComponents{}, newScene->m_Registry, source, newScene->m_EntityMap);

        newScene->RebuildHierarchyCache();

        return newScene;
    }

    Entity Scene::DuplicateEntity(Entity entity)
    {
        std::string name = entity.GetName();
        const bool isUserInterfaceEntity = entity.HasComponent<RectTransformComponent>();
        Entity newEntity = isUserInterfaceEntity ? CreateUIEntity(name) : CreateEntity(name);

        DuplicateComponents(SceneInternal::EntityComponents{}, entity, newEntity);

        return newEntity;
    }

    Entity Scene::FindEntityByName(const std::string &name)
    {
        auto view = m_Registry.view<TagComponent>();
        for (auto entity: view)
        {
            const TagComponent &tc = view.get<TagComponent>(entity);
            if (tc.Tag == name && !IsScreenInstanceEntity(m_Registry.get<IDComponent>(entity).ID))
                return Entity{entity, this};
        }
        return {};
    }

    Entity Scene::GetEntityByUUID(UUID uuid)
    {
        if (m_EntityMap.find(uuid) != m_EntityMap.end())
            return {m_EntityMap.at(uuid), this};

        return {};
    }

    Entity Scene::GetEntityByUUID(UUID uuid) const
    {
        return const_cast<Scene*>(this)->GetEntityByUUID(uuid);
    }

    void Scene::OnViewportResize(uint32_t width, uint32_t height)
    {
        if (m_ViewportWidth == width && m_ViewportHeight == height)
            return;

        m_ViewportWidth = width;
        m_ViewportHeight = height;

        auto view = m_Registry.view<CameraComponent>();
        for (auto entity: view)
        {
            auto &cameraComponent = view.get<CameraComponent>(entity);
            if (!cameraComponent.FixedAspectRatio)
                cameraComponent.Camera.SetViewportSize(width, height);
        }
    }

    Entity Scene::GetPrimaryCameraEntity()
    {
        auto view = m_Registry.view<TransformComponent, CameraComponent>();
        for (auto entity: view)
        {
            const auto &cameraComponent = view.get<CameraComponent>(entity);
            if (cameraComponent.Primary)
            {
                return Entity{entity, this};
            }
        }
        return {};
    }

    void Scene::OnComponentAdded(Entity entity, CameraComponent &component)
    {
        if (m_ViewportWidth > 0 && m_ViewportHeight > 0)
        {
            component.Camera.SetViewportSize(m_ViewportWidth, m_ViewportHeight);
        }
    }

    void Scene::OnComponentAdded(Entity entity, SpriteAnimationComponent &component)
    {
        if (!entity.HasComponent<SpriteRendererComponent>())
            HIMII_CORE_WARNING("Entity '{0}' has Sprite Animation but no Sprite Renderer.",
                            entity.GetName());
    }

    void Scene::OnComponentAdded(Entity entity, MeshComponent &component)
    {
        (void)entity;
        NormalizeMeshComponentMaterialSlots(component);
    }

    void Scene::OnComponentAdded(Entity entity, UITextComponent &component)
    {
        if (!component.FontAsset)
            component.FontAsset = Font::GetDefault();
    }

    void Scene::OnComponentAdded(Entity entity, SoundPlayerComponent &component)
    {
        (void)entity;
        component.RuntimeVoiceHandle = AudioEngine::InvalidVoiceHandle;
        component.RuntimePaused = false;
        SoundPlayerUtility::ResolveSoundAsset(component);
    }

    void Scene::OnComponentAdded(Entity entity, CanvasComponent &component)
    {
        (void)component;
        SyncCanvasReferenceResolutionToTransform(entity);
    }

} // namespace Himii
