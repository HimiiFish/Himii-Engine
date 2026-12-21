#pragma once

#include "EngineCore/Core/UUID.h"
#include "World/Scene/Components.h"
#include "Scene.h"

#include "entt/entt.hpp"
#include <stdexcept>
#include <type_traits>

namespace Himii
{
    namespace SceneInternal
    {
        // 实体创建时指定身份和名称。独立复制实体时保留新身份，不继承原父级。
        using CreationComponents = entt::type_list<IDComponent, TagComponent>;
        using HierarchyComponents = entt::type_list<RelationshipComponent>;
        using ValueComponents = entt::type_list<
                SpriteRendererComponent, CircleRendererComponent, CameraComponent, ScriptComponent,
                MeshComponent, LightComponent, EnvironmentComponent, TilemapComponent,
                TilemapCollider2DComponent, UIImageComponent, UITextComponent,
                UIToggleComponent, UISliderComponent, UIInputFieldComponent, UIDropdownComponent, UIScrollViewComponent,
                UserInterfaceScreenComponent, UserInterfaceWidgetComponent, UserInterfaceLayoutComponent>;
        // 这些组件必须在 Scene.cpp 提供对应的运行时状态重置函数。
        using StatefulComponents = entt::type_list<
                TransformComponent, RectTransformComponent, NativeScriptComponent, Rigidbody2DComponent,
                BoxCollider2DComponent, CircleCollider2DComponent, SpriteAnimationComponent,
                ParticleEmitterComponent, UIButtonComponent, SoundPlayerComponent>;
        // Canvas 初始化依赖已经复制好的矩形变换。
        using EntityComponents = entt::type_list_cat_t<ValueComponents, StatefulComponents,
                                                        entt::type_list<CanvasComponent>>;
        using SceneComponents = entt::type_list_cat_t<EntityComponents, HierarchyComponents>;
        using RegisteredComponents = entt::type_list_cat_t<CreationComponents, SceneComponents>;

        template<typename Component>
        inline constexpr bool IsRegisteredComponent = entt::type_list_contains_v<RegisteredComponents, Component>;
    }

    class Entity {
    public:
        Entity() = default;
        Entity(entt::entity handle, Scene *scene);
        Entity(const Entity &other) = default;

        // Add a component of type T to this entity and return a reference to it
        template<typename T, typename... Args>
        T &AddComponent(Args &&...args)
        {
            ValidateComponent<T>();
            T &component = m_Scene->m_Registry.emplace<T>(m_EntityHandle, std::forward<Args>(args)...);
            m_Scene->OnComponentAdded(*this, component);
            return component;
        }

        template<typename T, typename... Args>
        T &AddOrReplaceComponent(Args &&...args)
        {
            ValidateComponent<T>();
            T &component = m_Scene->m_Registry.emplace_or_replace<T>(m_EntityHandle, std::forward<Args>(args)...);
            m_Scene->OnComponentAdded(*this, component);
            return component;
        }

        template<typename T>
        bool HasComponent() const
        {
            return m_Scene->Registry().all_of<T>(m_EntityHandle);
        }

        template<typename T>
        T &GetComponent()
        {
            return m_Scene->Registry().get<T>(m_EntityHandle);
        }

        template<typename T>
        const T &GetComponent() const
        {
            return m_Scene->Registry().get<T>(m_EntityHandle);
        }

        template<typename T>
        void RemoveComponent()
        {
            m_Scene->Registry().remove<T>(m_EntityHandle);
        }

        operator bool() const
        {
            return m_EntityHandle != entt::null;
        }

        operator uint32_t() const
        {
            return static_cast<uint32_t>(m_EntityHandle);
        }

        operator entt::entity() const
        {
            return m_EntityHandle;
        }

        UUID GetUUID()
        {
            return GetComponent<IDComponent>().ID;
        }

        UUID GetUUID() const
        {
            return GetComponent<IDComponent>().ID;
        }

        const std::string &GetName()
        {
            return GetComponent<TagComponent>().Tag;
        }

        const std::string &GetName() const
        {
            return GetComponent<TagComponent>().Tag;
        }

        bool operator==(const Entity &other) const
        {
            return m_EntityHandle == other.m_EntityHandle && m_Scene == other.m_Scene;
        }

        bool operator!=(const Entity &other) const
        {
            return !(*this == other);
        }

    private:
        template<typename T>
        void ValidateComponent() const
        {
            static_assert(SceneInternal::IsRegisteredComponent<T>,
                          "请在 Entity.h 的 SceneInternal 组件清单中登记组件并指定复制方式。");
            if constexpr (std::is_same_v<T, TransformComponent>)
            {
                if (HasComponent<RectTransformComponent>())
                    throw std::logic_error(
                            "TransformComponent cannot coexist with RectTransformComponent.");
            }
            else if constexpr (std::is_same_v<T, RectTransformComponent>)
            {
                if (HasComponent<TransformComponent>())
                    throw std::logic_error(
                            "RectTransformComponent cannot coexist with TransformComponent.");
            }
        }

        entt::entity m_EntityHandle{entt::null};
        Scene *m_Scene{};
    };

} // namespace Himii
