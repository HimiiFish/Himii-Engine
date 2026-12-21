#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>
#include <vector>
#include "EngineCore/Core/Timestep.h"
#include "EngineCore/Core/UUID.h"
#include "Module/Render/Renderer/EditorCamera.h"
#include "World/Scene/SceneCamera.h"
#include "Module/Render/RenderCore/Texture.h"
#include "World/WorldModuleRegistry.h"

#include "Module/Particle/ParticleSystem.h"

namespace Himii
{
    class Event;
    class Entity;
    class World;
    struct CameraComponent;
    struct SpriteAnimationComponent;
    struct MeshComponent;
    struct UITextComponent;
    struct SoundPlayerComponent;
    struct CanvasComponent;

    class Scene {
    public:
        Scene();
        ~Scene();

        static Ref<Scene> Copy(Ref<Scene> other);
        
        struct RaycastHit2D {
            glm::vec2 Point;
            glm::vec2 Normal;
            float Distance;
            uint64_t EntityID; 
            bool Hit;
        };
        RaycastHit2D Raycast2D(glm::vec2 start, glm::vec2 end);

        Entity CreateEntityWithUUID(UUID uuid, const std::string &name);
        Entity CreateEntity(const std::string &name);

        Entity CreateUIEntity(const std::string &name);
        Entity CreateUIEntityWithUUID(UUID uuid, const std::string &name);
        Entity CreateCanvasEntity(const std::string &name = "Canvas");
        Entity CreateUIButtonEntity(const std::string &name = "Button");

        struct UserInterfacePointerFrameInput
        {
            /// false = 本帧不处理 UI 指针（编辑态 / 视口未悬停等）。
            bool Enabled = false;
            bool HasPosition = false;
            glm::vec2 PositionInTargetPixels{0.0f};
            bool PrimaryButtonHeld = false;
            bool PrimaryButtonPressedThisFrame = false;
            bool PrimaryButtonReleasedThisFrame = false;
        };

        /// 将窗口的字符、编辑键和滚轮事件交给当前游戏界面。
        bool QueueUserInterfaceEvent(Event& event);
        void SetUserInterfacePointerInput(const UserInterfacePointerFrameInput &input);
        bool WasUserInterfacePointerHandled() const { return m_UserInterfacePointerHandled; }

        void DestroyEntity(entt::entity e);
        void ClearEntities();

        entt::registry &Registry()
        {
            return m_Registry;
        }

        void OnRuntimeStart();
        void OnSimulationStart();
        void OnRuntimeStop();
        void OnSimulationStop();

        /// 运行时实例化之后唤醒这棵子树：先补物理，再重置动画，再按先根后后代调用 OnCreate，最后播放 PlayOnStart。
        /// 编辑态不要调用。OnCreate 发生在调用方 SetParent 之前。
        void AwakenInstantiatedSubtree(Entity rootEntity);

        void OnUpdateEditor(Timestep ts, EditorCamera &camera, bool drawUserInterfaceContent = true);
        /// 转发到 OwningWorld；无绑定时为空操作。
        void OnUpdateRuntime(Timestep ts, bool drawUserInterfaceContent = true);
        void OnUpdateSimulation(Timestep ts, EditorCamera &camera);
        void RenderEditorView(EditorCamera& camera, bool drawUserInterfaceContent = true);
        /// 使用场景 Primary Camera 渲染世界与 Runtime UI；无有效相机时返回 false。
        bool RenderGameView(
                uint32_t targetWidth, uint32_t targetHeight,
                bool drawUserInterfaceContent = true);
        /// Simulate 模式下用编辑相机渲染世界（不含 UI 输入管线）。
        void RenderSimulationView(EditorCamera &camera);

        uint32_t GetViewportWidth() const { return m_ViewportWidth; }
        uint32_t GetViewportHeight() const { return m_ViewportHeight; }

        void UpdateSpriteAnimations(Timestep timestep, bool allowEditorPreview);

        void SetExternalViewProjection(const glm::mat4 *vp)
        {
            if (vp)
            {
                m_UseExternalVP = true;
                m_ExternalVP = *vp;
            }
            else
            {
                m_UseExternalVP = false;
            }
        }

        void OnViewportResize(uint32_t width, uint32_t hieght);

        Entity DuplicateEntity(Entity entity);

        Entity FindEntityByName(const std::string &name);
        Entity GetEntityByUUID(UUID uuid);
        Entity GetEntityByUUID(UUID uuid) const;

        Entity GetPrimaryCameraEntity();

        Entity GetParentEntity(Entity entity) const;
        const std::vector<UUID>& GetEntityChildren(Entity entity) const;
        std::vector<Entity> GetRootEntities(bool userInterfaceEntities) const;
        bool EntitiesShareTransformDomain(Entity left, Entity right) const;

        bool SetEntityParent(Entity child, Entity parent, bool keepWorldPosition = true);
        void UnparentEntity(Entity child, bool keepWorldPosition = true);
        bool IsEntityDescendantOf(Entity potentialDescendant, Entity potentialAncestor) const;

        glm::mat4 GetEntityWorldTransformMatrix(Entity entity) const;
        glm::vec3 GetEntityWorldTranslation(Entity entity) const;
        glm::vec3 GetEntityWorldRotation(Entity entity) const;
        glm::vec3 GetEntityWorldScale(Entity entity) const;
        void ApplyWorldMatrixAsLocalTransform(Entity entity, const glm::mat4& worldMatrix);
        void MarkEntityTransformDirty(Entity entity);
        void NotifyEntityLocalTransformChanged(Entity entity);
        void SyncEntityTransformSubtreeToPhysics(Entity entity);
        void RebuildHierarchyCache();

        /// 实例标识只在当前运行场景有效，创建失败返回零。排序值较大的界面后绘制。
        UUID CreateScreen(UUID asset, int order, bool visible, bool modal, UUID owner = 0);
        /// 查找场景挂载点对应的实例。
        UUID GetMountedScreen(UUID owner) const;
        /// 读取或修改运行时显示状态。标记销毁后立即停止显示和接收输入。
        bool GetScreenState(UUID root, int& order, bool& visible, bool& modal) const;
        bool SetScreenState(UUID root, int order, bool visible, bool modal);
        bool DestroyScreen(UUID root);
        /// 区分动态生成的控件和可持久化的场景实体。
        bool IsScreenInstanceEntity(UUID identifier) const;
        /// 仅运行场景允许脚本创建界面。
        bool CanCreateScreens() const { return m_RuntimeScreens; }

        Entity FindCanvasEntity() const;
        bool IsEntityUnderCanvas(Entity entity) const;

        struct CanvasLayoutContext
        {
            bool Valid = false;
            glm::vec2 TargetSize{0.0f};
            glm::vec2 LogicalSize{0.0f};
            float ScaleFactor = 1.0f;
        };

        struct ResolvedRectTransform
        {
            bool Valid = false;
            glm::vec2 Size{0.0f};
            glm::mat4 WorldTransform{1.0f};
            /// 画布逻辑坐标中的祖先滚动窗口交集。
            bool Clipped = false;
            glm::vec4 Clip{0};
        };

        struct LayoutChild
        {
            UUID Identifier;
            ResolvedRectTransform Bounds;
        };

        /// 按绘制顺序一次计算直接子控件的矩形，父矩形使用画布逻辑坐标。
        std::vector<LayoutChild> ResolveLayoutChildren(Entity parent, const ResolvedRectTransform& bounds) const;
        /// 返回子控件的位置和尺寸是否由父容器管理。
        bool IsLayoutControlled(Entity child) const;

        /// 预览只借用本次绘制期间有效的实体和布局，允许组合来自多个 Widget 的内容。
        struct UserInterfacePreviewItem
        {
            const Entity& Target;
            const ResolvedRectTransform& Bounds;
        };

        /// 向当前离屏目标绘制已排版的界面，不更新输入或脚本。原点位于左下角。
        static void RenderUserInterfacePreview(const std::vector<UserInterfacePreviewItem>& items,
                                               glm::vec2 size, glm::vec2 center, float scale, glm::vec2 pixelRatio,
                                               const glm::vec4& background);

        CanvasLayoutContext GetCanvasLayoutContext(float targetWidth, float targetHeight) const;
        ResolvedRectTransform ResolveRectTransform(
                Entity entity, float targetWidth, float targetHeight) const;
        float ComputeCanvasScaleFactor(float targetWidth, float targetHeight) const;
        glm::mat4 GetCanvasToScreenMatrix(float viewportWidth, float viewportHeight) const;
        void SyncCanvasReferenceResolutionToTransform(Entity canvasEntity);

        struct OrthographicViewBounds {
            bool Valid = false;
            glm::mat4 CameraWorldMatrix{1.0f};
            float Left = 0.0f;
            float Right = 0.0f;
            float Bottom = 0.0f;
            float Top = 0.0f;
        };

        /// Edit：Canvas 设计框在世界 XY（z=0）上的半宽半高；中心固定在世界原点。
        struct DesignFrameWorldBounds {
            bool Valid = false;
            float HalfWidth = 0.0f;
            float HalfHeight = 0.0f;
            float DesignToWorldScale = 1.0f;
        };

        OrthographicViewBounds GetPrimaryOrthographicViewBounds() const;
        DesignFrameWorldBounds GetDesignFrameWorldBounds() const;
        /// 设计空间（中心原点）→ 世界空间（Edit 预览用，中心钉在世界原点）。
        glm::mat4 GetDesignToWorldMatrix() const;
        void DrawPrimaryCameraBounds(const glm::vec4& color) const;
        void DrawCanvasDesignBounds(const glm::vec4& color) const;
        void RenderUIInEditor(EditorCamera& editorCamera, bool drawUserInterfaceContent = true);
        /// Game / Runtime：在 LDR 目标上绘制屏幕空间 UI（须在 HDR resolve 之后调用）。
        void RenderGameUserInterface(uint32_t targetWidth, uint32_t targetHeight);
        bool IsWorldPositionInsideDesignFrame(const glm::vec2& worldPosition) const;

        /// 将 Transform 写入物理刚体（Play/Simulate 期间脚本改 Position/Rotation 时调用）。
        void SyncEntityTransformToPhysics(Entity entity);

        /// 物理步进后写回实体世界变换（由 Physics2DWorld 调用）。
        void ApplyPhysicsWorldTransform(
                Entity entity, const glm::vec2 &worldPosition, float worldRotationZ);

        /// World 脚本模块调度入口（由 ScriptUpdateModule / ScriptFixedUpdateModule 调用）。
        void UpdateManagedAndNativeScripts(Timestep timestep);
        void RunScriptFixedUpdate(Timestep timestep);

        /// World 粒子模块调度入口（由 ParticleModule 调用）。
        void UpdateParticleEmittersAndSystem(Timestep timestep);

        /// World UI 模块调度入口（由 UserInterfaceModule 调用）。
        void ProcessUserInterfacePointer();

        /// 由 World::SetActiveScene 绑定；世界模块表在 World 上。
        World *GetOwningWorld() const { return m_OwningWorld; }

        WorldModuleRegistry &GetWorldModuleRegistry();

        template<typename... Components>
        auto GetAllEntitiesWith()
        {
            return m_Registry.view<Components...>();
        }

        void SetSkybox(const Ref<TextureCube> &skybox)
        {
            m_SkyboxTexture = skybox;
        }
        Ref<TextureCube> GetSkybox() const
        {
            return m_SkyboxTexture;
        }

    private:
        template<typename Component>
        void OnComponentAdded(const Entity &, Component &) {}
        void OnComponentAdded(Entity entity, CameraComponent &component);
        void OnComponentAdded(Entity entity, SpriteAnimationComponent &component);
        void OnComponentAdded(Entity entity, MeshComponent &component);
        void OnComponentAdded(Entity entity, UITextComponent &component);
        void OnComponentAdded(Entity entity, SoundPlayerComponent &component);
        void OnComponentAdded(Entity entity, CanvasComponent &component);

        struct ScreenInstance
        {
            UUID Root = 0;
            UUID Owner = 0;
            int Order = 0;
            bool Visible = true;
            bool Modal = false;
            bool PendingDestroy = false;
            bool PendingStart = false;
        };
        std::vector<ScreenInstance> m_Screens;
        std::unordered_map<UUID, UUID> m_ScreenEntities;
        Entity CanvasFor(Entity entity) const;
        CanvasLayoutContext LayoutFor(Entity canvas, float width, float height) const;
        glm::mat4 ScreenMatrixFor(Entity canvas, float width, float height) const;
        float ScaleFor(Entity canvas, float width, float height) const;
        bool m_RuntimeScreens = false;
        Ref<Scene> m_ScreenPreview;
        std::vector<uint64_t> m_PreviewSettings;
        std::vector<ScreenInstance> VisibleScreens() const;
        void MountScreens();
        void UpdateScreens();
        void ClearScreens();
        void RenderScreens(float width, float height);
        void RenderUI(Entity canvas, float viewportWidth, float viewportHeight);
        void PrepareUserInterfaceFonts();
        void RenderUIElements(Entity canvas,
                const glm::mat4& designToTargetMatrix, float targetWidth, float targetHeight);
        void ProcessControlInput(Entity hit, float width, float height);
        Entity HitTestUserInterfaceControl(Entity canvas,
                float targetWidth, float targetHeight, const glm::vec2 &pointerInTargetPixels) const;
        bool IsPointInsideResolvedRect(
                const ResolvedRectTransform &resolvedRectTransform,
                const glm::mat4 &designToTargetMatrix,
                const glm::vec2 &pointerInTargetPixels) const;
        void ClearUserInterfacePointerTransientState();

    private:
        entt::registry m_Registry;
        uint32_t m_ViewportWidth = 0, m_ViewportHeight = 0;
        std::unordered_map<UUID, entt::entity> m_EntityMap;
        bool m_UseExternalVP{false};
        glm::mat4 m_ExternalVP{1.0f};

        UserInterfacePointerFrameInput m_UserInterfacePointerInput{};
        bool m_UserInterfacePointerHandled = false;
        UUID m_FocusedControl = 0;
        UUID m_DraggedControl = 0;
        size_t m_TextCursor = 0;
        int m_FirstOption = 0;
        int m_HighlightedOption = 0;
        float m_ScrollWheel = 0;
        float m_ScrollGrabPosition = 0;
        bool m_DraggingScrollbar = false;
        std::vector<int> m_TextEvents;
        UUID m_UserInterfaceHoverEntityIdentifier = 0;
        UUID m_UserInterfacePressedEntityIdentifier = 0;

        friend class Entity;
        friend class SceneSerializer;
        friend class SceneHierarchyPanel;
        friend class World;
        friend class SceneRenderer;

        void SetOwningWorld(World *world) { m_OwningWorld = world; }

        Ref<TextureCube> m_SkyboxTexture;

        World *m_OwningWorld = nullptr;

        ParticleSystem m_ParticleSystem{ 50000 };

        std::unordered_map<UUID, std::vector<UUID>> m_ChildrenCache;
        static inline const std::vector<UUID> s_EmptyChildrenList{};

        void ApplyMatrixAsLocalTransform(Entity entity, const glm::mat4& localMatrix);
    };
}
