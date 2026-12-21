#pragma once
#include "Engine.h"
#include "panel/SceneHierarchyPanel.h"
#include "panel/ContentBrowserPanel.h"
#include "panel/AnimationEditorPanel.h"
#include "panel/TileMapEditorPanel.h"
#include "panel/ParticleEmitterEditorPanel.h"
#include "panel/ConsolePanel.h"
#include "panel/EditorPreferencesPanel.h"
#include "panel/ProjectSettingsPanel.h"
#include "panel/TextureInspectorPanel.h"
#include "panel/MaterialEditorPanel.h"
#include "panel/UserInterfaceEditorPanel.h"
#include "panel/FontDiagnosticsPanel.h"

#include "EngineCore/Core/FileWatcher.h"
#include "Module/Tilemap/TileMapCoordinateUtility.h"
#include "Module/Render/Renderer/EditorCamera.h"
#include "Module/Render/Renderer/Renderer3D.h"
#include "commands/EditorCommandHistory.h"
#include "World/World.h"

namespace Himii
{
    class EditorLayer : public Himii::Layer {
    public:
        EditorLayer();
        virtual ~EditorLayer() = default;

        virtual void OnAttach() override;
        virtual void OnDetach() override;

        virtual void OnUpdate(Himii::Timestep ts) override;
        virtual void OnImGuiRender() override;
        virtual void OnEvent(Himii::Event &event) override;

    private:
        bool OnKeyPressed(KeyPressedEvent &e);
        bool OnMouseButtonPressed(MouseButtonPressedEvent &e);

        void OnOverlayRender();
        struct ViewportStatistics
        {
            bool ShowFrameRate = false;
            bool ShowFrameTime = false;
            bool ShowRendering = false;
            bool ShowScene = false;
            Renderer2D::Statistics Rendering2D{};
            Renderer3D::Statistics Rendering3D{};
        };
        void UpdateFrameTiming(Timestep timestep);
        void DrawStatisticsMenu(ViewportStatistics &statistics);
        void DrawViewportStatistics(const ViewportStatistics &statistics, const glm::vec2 *bounds);
        void DrawViewportTools();
        void FocusSelection(Entity selectedEntity);
        void AlignCameraToView(Entity selectedEntity);
        void DrawAxisNavigator(float size, float margin);
        void RenderCameraPreview();
        void DrawCameraPreview(float margin);
        float ResolvePrimaryCameraExposure();
        void EnsureSceneDisplayFramebuffer(uint32_t width, uint32_t height);
        void EnsureGameDisplayFramebuffer(uint32_t width, uint32_t height);
        /// 选中态视口 Gizmo：Light 图标 + 方向箭头、Camera 图标 + 视锥线框。
        void DrawSelectionGizmos(Entity selectedEntity);
        void DrawLightGizmo(Entity lightEntity);
        void DrawCameraGizmo(Entity cameraEntity);
        void DrawBillboardIcon(const Ref<Texture2D> &iconTexture, const glm::vec3 &worldPosition,
                               float worldSize, const glm::vec4 &tintColor);
        void HandleTilemapScenePaint(bool allowPainting);
        void UpdateTilemapPaintSession();
        void DrawTilemapEditOverlay();
        void DrawTilemapGhostPreviewInViewport();
        void DrawTilemapBoxSelectionOverlay(Entity selectedEntity, float cellSize);
        void ResetTilemapBoxSelection();
        void UpdateTilemapHoverFromInput();
        bool TryGetTilemapPaintContext(Entity &outEntity, Ref<TileMapData> &outMapData,
                                       TransformComponent const *&outTransform);
        bool IsTilemapEditContextActive();
        bool IsTilemapPaintActive();
        bool IsTilemapMoveEntityActive();

        void CreateProject(const std::filesystem::path& projectPath, bool is2D = true);
        void OpenProject(const std::filesystem::path &path);
        void SaveProject();
        void BuildProject();
        /// Build Project 前：停止 Play、落盘脏资产、确保 StartScene / AssetRegistry 在磁盘上。
        bool FlushProjectStateForBuild(std::string& errorMessage);
        void UpdateBuildPipelineSession();
        void DrawBuildProgressModal();
        void OpenBuildOutputDirectory(const std::filesystem::path& directoryPath);
        bool IsBuildPipelineBusy() const;

        void OpenCSProject();

        void NewScene();
        void OpenScene();
        void OpenScene(const std::filesystem::path& path);
        void SaveScene();
        void SaveSceneAs();

        void SerializeScene(Ref<Scene> scene, const std::filesystem::path &path);

        void OnScenePlay();
        void OnSceneSimulate();
        void OnSceneStop();

        void OnDuplicateEntity();
        void CompileAndReloadScripts();
        void RequestScriptCompile();
        void StartScenePlay();
        bool IsScriptAssemblyUpToDate() const;
        void MarkScriptsDirtyFromWatcher();
        void SetupScriptFileWatchers();
        void SetupShaderFileWatchers();
        void ReloadShaderAssetsFromWatcher();

        //UI panel
        void UI_Toolbar();
        void DrawMainMenuBar();
        void UpdateMainWindowTitle();
        void RequestQuitApplication();
        void OpenProjectInternal(const std::filesystem::path &path);
        void DrawUnsavedMaterialsModal();
        bool OnWindowCloseRequested(class WindowCloseEvent &event);
        void UpdateEditorCameraForActiveProject();
        void SaveEditorView();
        void RefreshEditorSkyboxForActiveProject();
        /// 将 Game/ViewPort 同组 Dock 标签前台设为 ViewPort（覆盖 layout ini 的 Selected）。
        bool TrySelectSceneViewportTab();
        void DrawStartupSplash();
        void AdvanceEditorStartupLoading();
        void ApplySplashWindowSize();
        void TransitionToProjectHubWindow();
        void TransitionToEditorWindow();

        enum class EditorStartupState {
            Splash = 0,
            Ready = 1
        };

        enum class EditorStartupLoadingStep {
            ToolbarIcons = 0,
            Skybox,
            Fonts,
            Scene,
            Panels,
            ProjectData,
            Complete
        };

        enum class BuildPipelineUiState {
            Idle = 0,
            Running,
            Succeeded,
            Failed
        };

        static constexpr float MinimumSplashDisplaySeconds = 1.2f;
        static constexpr uint32_t SplashStatusOverlayHeightPixels = 56;
        static constexpr uint32_t ProjectHubClientWidth = 1100;
        static constexpr uint32_t ProjectHubClientHeight = 700;

    private:
        Ref<World> m_World;
        Ref<Scene> m_ActiveScene;
        Ref<Scene> m_EditorScene;

        std::filesystem::path m_EditorScenePath;
        std::filesystem::path m_CSharpProjectPath;
        std::filesystem::path m_ActiveProjectFilePath;

        Entity m_SquareEntity;
        Entity m_CameraEntity;

        Entity m_HoveredEntity;

        OrthographicCameraController m_CameraController;
        EditorCamera m_EditorCamera;

        bool m_ViewportFocused = false, m_ViewportHovered = false;
        bool m_GameViewportFocused = false, m_GameViewportHovered = false;
        bool m_ShowGameUserInterface = true;
        bool m_RequestSceneViewportFocus = false;
        bool m_RequestGameViewportFocus = false;
        bool m_RestoreSceneViewportAfterPlay = true;

        // Scene 视口：HDR 世界色 + 实体 ID；ImGui 显示 LDR resolve 结果
        Ref<Framebuffer> m_Framebuffer;
        Ref<Framebuffer> m_SceneDisplayFramebuffer;
        Ref<Framebuffer> m_SelectionMask;
        Ref<Framebuffer> m_GameFramebuffer;
        Ref<Framebuffer> m_CameraPreviewFramebuffer;
        Ref<Framebuffer> m_CameraPreviewDisplay;
        Entity m_PreviewCamera;
        bool m_ShowCameraPreview = true;
        bool m_SceneViewportVisible = false;
        Ref<Framebuffer> m_GameDisplayFramebuffer;

        glm::vec2 m_ViewportSize = {0.0f, 0.0f};
        ViewportStatistics m_SceneStatistics{true};
        ViewportStatistics m_GameStatistics{};
        float m_FrameTimeSum = 0.0f;
        int m_FrameSampleCount = 0;
        float m_AverageFrameTime = 0.0f;
        glm::vec2 m_ViewportBounds[2];
        glm::vec2 m_GameViewportPanelSize = {0.0f, 0.0f};
        glm::vec2 m_GameViewportBounds[2];
        glm::uvec2 m_GameTargetResolution = {1920, 1080};
        bool m_GameViewHasValidPrimaryCamera = false;
        bool m_GameUserInterfacePrimaryButtonWasHeld = false;

        enum class GameResolutionPreset
        {
            FreeAspect = 0,
            Fixed,
            Custom
        };
        GameResolutionPreset m_GameResolutionPreset = GameResolutionPreset::Fixed;

        int m_GizmoType = -1;
        bool m_UseWorldCoordinates = false;
        bool m_UseSelectionCenter = false;
        bool m_SelectionDragPending = false;
        glm::vec2 m_SelectionStart{};
        Entity m_SelectionPressedEntity;
        std::vector<Entity> FindEntitiesInRectangle(glm::vec2 minimum, glm::vec2 maximum);
        bool m_SnappingEnabled = false;
        float m_TranslationStep = 0.5f;
        float m_RotationStep = 45.0f;
        float m_ScaleStep = 0.5f;

        bool m_ShowLightGizmos = true;
        bool m_ShowCameraGizmos = true;

        enum class SceneState {
            Edit = 0,
            Play = 1,
            Simulate = 2
        };
        SceneHierarchyPanel m_SceneHierarchyPanel;
        ContentBrowserPanel m_ContentBrowserPanel;

        AnimationEditorPanel m_AnimationEditorPanel;
        bool m_ShowAnimationEditorPanel = false;

        TextureInspectorPanel m_TextureInspectorPanel;
        bool m_ShowTextureInspector = false;

        MaterialEditorPanel m_MaterialEditorPanel;
        UserInterfaceEditorPanel m_UserInterfaceEditorPanel;
        bool m_UserInterfaceSaveFailed = false;
        bool m_ShowMaterialEditor = false;

        FontDiagnosticsPanel m_FontDiagnosticsPanel;
        bool m_ShowFontDiagnostics = false;

        TileMapEditorPanel m_TileMapEditorPanel;
        bool m_ShowTileMapEditor = false;

        ParticleEmitterEditorPanel m_ParticleEmitterEditorPanel;
        bool m_ShowParticleEmitterEditor = false;

        ConsolePanel m_ConsolePanel;
        void DrawHistory();
        bool m_ShowHistory = false;
        bool m_ShowConsole = true;

        EditorPreferencesPanel m_EditorPreferencesPanel;
        bool m_ShowEditorPreferences = false;

        ProjectSettingsPanel m_ProjectSettingsPanel;
        bool m_ShowProjectSettings = false;

        FileWatcher m_ScriptFileWatcher;
        FileWatcher m_ScriptProjectFileWatcher;
        FileWatcher m_ShaderFileWatcher;
        enum class ScriptStatus { Ready, Waiting, Compiling, BuildFailed, LoadFailed };
        ScriptStatus m_ScriptStatus = ScriptStatus::Ready;
        float m_ScriptCompileDelay = 0.0f;
        bool m_PendingPlayAfterCompile = false;
        bool m_FocusScriptConsole = false;
        void DrawScriptStatus();
        void RefreshScriptFields();

        Ref<Texture2D> m_IconLightGizmo, m_IconCameraGizmo;
        Ref<Texture2D> m_EngineSplashTexture;
        Ref<TextureCube> m_SkyboxTexture;

        EditorStartupState m_EditorStartupState = EditorStartupState::Splash;
        EditorStartupLoadingStep m_StartupLoadingStep = EditorStartupLoadingStep::ToolbarIcons;
        float m_StartupProgress = 0.0f;
        std::string m_StartupStatusMessage;
        float m_StartupSplashElapsedSeconds = 0.0f;

        SceneState m_SceneState = SceneState::Edit;
        std::string m_Clipboard;

        Ref<Font> m_DefaultFont;

        EditorCommandHistory m_CommandHistory;

        bool m_GizmoTransformCaptureActive = false;
        struct SelectionTransform
        {
            UUID Identifier = 0;
            glm::mat4 World{1.0f};
            TransformComponent Transform;
            RectTransformComponent Layout;
            bool UserInterface = false;
        };
        std::vector<SelectionTransform> m_TransformTargets;
        std::vector<UUID> m_SelectionBeforeCopy;
        glm::mat4 m_StartPivot{1.0f};
        glm::mat4 m_CurrentPivot{1.0f};
        bool m_CopyOnDrag = false;
        bool m_DragChanged = false;
        void UpdateViewportSelection();
        glm::mat4 SelectionWorldMatrix(Entity entity);
        void ApplySelectionMatrix(Entity entity, const glm::mat4 &transform);
        void DrawSelectionTransform(Entity active);
        void FinishSelectionTransform();
        bool DuplicateSelection();
        void RecordDuplication();

        glm::ivec2 m_TilemapHoveredTile{TileMapCoordinateUtility::InvalidTileCoordinate,
                                        TileMapCoordinateUtility::InvalidTileCoordinate};
        glm::ivec2 m_TilemapBoxSelectionStart{TileMapCoordinateUtility::InvalidTileCoordinate,
                                              TileMapCoordinateUtility::InvalidTileCoordinate};
        glm::ivec2 m_TilemapBoxSelectionEnd{TileMapCoordinateUtility::InvalidTileCoordinate,
                                            TileMapCoordinateUtility::InvalidTileCoordinate};
        bool m_TilemapBoxSelecting = false;
        bool m_TilemapViewportCapture = false;
        UUID m_TilemapPaintSessionEntityUUID = 0;
        bool m_TileMapEditorWasVisible = false;

        enum class PendingEditorSessionAction
        {
            None = 0,
            QuitApplication,
            OpenProject
        };

        PendingEditorSessionAction m_PendingEditorSessionAction = PendingEditorSessionAction::None;
        std::filesystem::path m_PendingOpenProjectPath;
        bool m_ShowUnsavedMaterialsModal = false;

    private:
        struct RecentProject
        {
            std::string Name;
            std::string FilePath;
            long long LastOpened;
        };
        std::vector<RecentProject> m_RecentProjects;

        void LoadRecentProjects();
        void SaveRecentProjects();
        void DrawProjectHub();

        BuildPipelineUiState m_BuildPipelineUiState = BuildPipelineUiState::Idle;
        bool m_BuildProgressModalOpenRequested = false;
        std::string m_BuildProgressStageLabel;
        float m_BuildProgressNormalized = 0.0f;
        std::string m_BuildResultMessage;
        std::filesystem::path m_BuildOutputDirectory;
    };
}
