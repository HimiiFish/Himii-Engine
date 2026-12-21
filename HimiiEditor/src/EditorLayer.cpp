#include "EditorLayer.h"
#include "panel/DesignerLayout.h"
#include "EditorLayoutDefaults.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "EngineCore/Core/FileSystem.h"
#include "Module/Script/ScriptEngine.h"
#include "World/Scene/PrefabSerializer.h"
#include "Module/Script/ScriptCompiler.h"
#include "Module/Script/ScriptIDELauncher.h"
#include "EngineCore/Editor/EditorSettings.h"
#include "Project/Project.h"
#include "Resource/ResourceSystem.h"
#include "ProjectBuildPipeline.h"

#include "Module/Render/Renderer/Renderer3D.h"
#include "Module/Render/Mesh/MeshAsset.h"
#include "Module/Render/Shader/ShaderAsset.h"
#include "Module/Render/Shader/ShaderCompilationService.h"
#include "panel/MaterialThumbnailUtility.h"
#include "World/Scene/Components.h"

#include "glm/gtc/matrix_transform.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "glm/gtx/quaternion.hpp"

#include "EngineCore/Utils/PlatformUtils.h"
#include "ImGuizmo.h"
#include "yaml-cpp/yaml.h"
#include "commands/EditorCommands.h"
#include "EditorExternalFileDrop.h"
#include "TilemapEditorUtility.h"
#include "Resource/SpriteSheetUtility.h"
#include "EngineCore/Events/ApplicationEvent.h"
#include "Module/Tilemap/TileSet.h"
#include "Module/Tilemap/TileMapCoordinateUtility.h"
#include "Module/Tilemap/TilemapColliderBuilder.h"
#include "Module/Tilemap/RuleTileResolver.h"
#include "EngineCore/ImGui/ImGuiLayer.h"
#include "Module/Render/Renderer/Renderer.h"
#include "Module/Render/Renderer/SceneColorResolvePass.h"
#include "Module/Render/Renderer/SceneRenderer.h"
#include "Module/Render/RHI/RenderCommand.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <GLFW/glfw3.h>

#ifdef HIMII_PLATFORM_WINDOWS
#include <Windows.h>
#include <shellapi.h>
#endif

namespace Himii
{
    namespace
    {
        std::string BuildPrefabFileName(const std::string& entityName)
        {
            constexpr const char* invalidCharacters = "<>:\"/\\|?*";
            std::string sanitizedName;
            sanitizedName.reserve(entityName.size());
            for (char rawCharacter : entityName)
            {
                const unsigned char character = static_cast<unsigned char>(rawCharacter);
                if (character < 32 || std::strchr(invalidCharacters, rawCharacter) != nullptr)
                    sanitizedName.push_back('_');
                else
                    sanitizedName.push_back(rawCharacter);
            }

            while (!sanitizedName.empty()
                   && (sanitizedName.back() == ' ' || sanitizedName.back() == '.'))
                sanitizedName.pop_back();

            std::size_t startIndex = 0;
            while (startIndex < sanitizedName.size() && sanitizedName[startIndex] == ' ')
                ++startIndex;
            sanitizedName.erase(0, startIndex);

            if (sanitizedName.empty())
                sanitizedName = "Prefab";
            return sanitizedName + ".hprefab";
        }

        std::filesystem::path AllocateUniquePrefabPath(const std::filesystem::path& directory,
                                                       const std::string& fileName)
        {
            std::filesystem::path destination = directory / fileName;
            if (!std::filesystem::exists(destination))
                return destination;

            const std::string stem = std::filesystem::path(fileName).stem().string();
            const std::string extension = std::filesystem::path(fileName).extension().string();
            for (int duplicateIndex = 1; duplicateIndex < 1000; ++duplicateIndex)
            {
                destination = directory / (stem + " (" + std::to_string(duplicateIndex) + ")" + extension);
                if (!std::filesystem::exists(destination))
                    return destination;
            }

            return {};
        }
    }

    EditorLayer::EditorLayer() :
        Layer("Example2D"), m_CameraController(1280.0f / 720.0f)
    {
    }

    void EditorLayer::OnAttach()
    {
        HIMII_PROFILE_FUNCTION();

        m_EditorStartupState = EditorStartupState::Splash;
        m_StartupLoadingStep = EditorStartupLoadingStep::ToolbarIcons;
        m_StartupProgress = 0.0f;
        m_StartupStatusMessage = "正在启动 Himii Editor…";
        m_StartupSplashElapsedSeconds = 0.0f;

        const std::array<std::filesystem::path, 1> splash_image_candidates = {
            "resources/splash/HimiiEngineSplash.png",
        };

        for (const std::filesystem::path &candidate_path : splash_image_candidates)
        {
            if (!FileSystem::Exists(candidate_path.string()))
                continue;

            m_EngineSplashTexture = Texture2D::Create(candidate_path.string());
            if (m_EngineSplashTexture && m_EngineSplashTexture->IsLoaded())
            {
                HIMII_CORE_INFO("Engine splash image loaded: {0} ({1}x{2})", candidate_path.string(),
                                m_EngineSplashTexture->GetWidth(), m_EngineSplashTexture->GetHeight());
                break;
            }

            m_EngineSplashTexture = nullptr;
        }

        if (!m_EngineSplashTexture || !m_EngineSplashTexture->IsLoaded())
            HIMII_CORE_WARNING("Engine splash image could not be loaded from resources/splash/HimiiEngineSplash.png");

        ApplySplashWindowSize();
    }

    void EditorLayer::ApplySplashWindowSize()
    {
        uint32_t image_width = 543;
        uint32_t image_height = 304;

        if (m_EngineSplashTexture && m_EngineSplashTexture->IsLoaded())
        {
            image_width = m_EngineSplashTexture->GetWidth();
            image_height = m_EngineSplashTexture->GetHeight();
        }

        const uint32_t client_width = image_width;
        const uint32_t client_height = image_height;

        Window &window = Application::Get().GetWindow();
        window.SetClientSize(client_width, client_height);
        window.CenterOnScreen();
    }

    void EditorLayer::TransitionToProjectHubWindow()
    {
        Window &window = Application::Get().GetWindow();
        window.SetDecorated(true);
        window.SetClientSize(ProjectHubClientWidth, ProjectHubClientHeight);
        window.CenterOnScreen();
        Renderer::OnWindowResize(window.GetFramebufferWidth(), window.GetFramebufferHeight());
    }

    void EditorLayer::TransitionToEditorWindow()
    {
        Window &window = Application::Get().GetWindow();
        window.MaximizeForEditor();
        Renderer::OnWindowResize(window.GetFramebufferWidth(), window.GetFramebufferHeight());
    }

    void EditorLayer::AdvanceEditorStartupLoading()
    {
        HIMII_PROFILE_FUNCTION();

        switch (m_StartupLoadingStep)
        {
            case EditorStartupLoadingStep::ToolbarIcons:
            {
                m_StartupStatusMessage = "正在加载编辑器图标…";
                m_IconLightGizmo = Texture2D::Create("resources/icons/Component_Light.png");
                m_IconCameraGizmo = Texture2D::Create("resources/icons/Component_Camera.png");
                m_StartupProgress = 0.15f;
                m_StartupLoadingStep = EditorStartupLoadingStep::Skybox;
                break;
            }
            case EditorStartupLoadingStep::Skybox:
            {
                m_StartupStatusMessage = "正在加载天空盒…";
                std::vector<std::string> skybox_faces = {
                    "resources/skybox/right.bmp",  "resources/skybox/left.bmp",  "resources/skybox/top.bmp",
                    "resources/skybox/bottom.bmp", "resources/skybox/front.bmp", "resources/skybox/back.bmp"};
                m_SkyboxTexture = TextureCube::Create(skybox_faces);
                m_StartupProgress = 0.30f;
                m_StartupLoadingStep = EditorStartupLoadingStep::Fonts;
                break;
            }
            case EditorStartupLoadingStep::Fonts:
            {
                m_StartupStatusMessage = "正在加载编辑器字体…";
                // Gameplay default font is initialized from project assets after OpenProject (G1).
                if (ImGuiLayer *imgui_layer = Application::Get().GetImGuiLayer())
                    imgui_layer->LoadEditorFonts();
                HIMII_CORE_INFO("Editor UI fonts loaded from engine content.");
                m_StartupProgress = 0.45f;
                m_StartupLoadingStep = EditorStartupLoadingStep::Scene;
                break;
            }
            case EditorStartupLoadingStep::Scene:
            {
                m_StartupStatusMessage = "正在初始化场景…";
                m_World = CreateRef<World>();
                Application::Get().SetCurrentWorld(m_World);
                m_EditorScene = CreateRef<Scene>();
                m_EditorScene->SetSkybox(m_SkyboxTexture);
                m_ActiveScene = m_EditorScene;
                m_World->SetActiveScene(m_ActiveScene);

                FramebufferSpecification framebuffer_specification{1280, 720};
                framebuffer_specification.Attachments = {FramebufferFormat::RGBA16F, FramebufferFormat::RED_INTEGER,
                                                         FramebufferFormat::Depth};
                m_Framebuffer = Framebuffer::Create(framebuffer_specification);

                FramebufferSpecification sceneDisplaySpecification{1280, 720};
                sceneDisplaySpecification.Attachments = {FramebufferFormat::RGBA8, FramebufferFormat::Depth};
                m_SceneDisplayFramebuffer = Framebuffer::Create(sceneDisplaySpecification);

                FramebufferSpecification gameFramebufferSpecification{
                        m_GameTargetResolution.x, m_GameTargetResolution.y};
                gameFramebufferSpecification.Attachments = {
                        FramebufferFormat::RGBA16F, FramebufferFormat::Depth};
                m_GameFramebuffer = Framebuffer::Create(gameFramebufferSpecification);

                FramebufferSpecification gameDisplaySpecification{
                        m_GameTargetResolution.x, m_GameTargetResolution.y};
                gameDisplaySpecification.Attachments = {FramebufferFormat::RGBA8, FramebufferFormat::Depth};
                m_GameDisplayFramebuffer = Framebuffer::Create(gameDisplaySpecification);

                m_EditorCamera = EditorCamera(45.0f, 1.778f, 0.1f, 1000.0f);
                m_StartupProgress = 0.60f;
                m_StartupLoadingStep = EditorStartupLoadingStep::Panels;
                break;
            }
            case EditorStartupLoadingStep::Panels:
            {
                m_StartupStatusMessage = "正在初始化面板…";
                m_SceneHierarchyPanel.SetContext(m_ActiveScene);
                m_SceneHierarchyPanel.SetCommandHistory(&m_CommandHistory);

                if (GLFWwindow *window =
                        static_cast<GLFWwindow *>(Application::Get().GetWindow().GetNativeWindow()))
                    EditorExternalFileDrop::Install(window);

                m_ContentBrowserPanel.SetOnScriptRenamed([this](const std::string& previous, const std::string& replacement)
                {
                    if (!m_EditorScene)
                        return;
                    const auto shortName = previous.substr(previous.find_last_of('.') + 1);
                    const auto& classes = ScriptEngine::GetEntityClassNames();
                    const bool alias = ScriptEngine::EntityClassExists(shortName)
                            && std::find(classes.begin(), classes.end(), shortName) == classes.end();
                    auto scripts = m_EditorScene->GetAllEntitiesWith<ScriptComponent>();
                    for (auto handle : scripts)
                    {
                        auto& script = scripts.get<ScriptComponent>(handle);
                        if (script.ClassName == previous || (alias && script.ClassName == shortName))
                            script.ClassName = replacement;
                    }
                });
                m_ContentBrowserPanel.SetOnScriptChanged([this]() { MarkScriptsDirtyFromWatcher(); });
                m_ContentBrowserPanel.SetOnAssetRenamed([this](const std::filesystem::path& original,
                                                               const std::filesystem::path& destination)
                {
                    auto updatePath = [&](std::filesystem::path& path)
                    {
                        const auto suffix = path.lexically_relative(original);
                        if (suffix.empty() || *suffix.begin() == "..")
                            return false;
                        path = suffix == "." ? destination : destination / suffix;
                        return true;
                    };
                    updatePath(m_EditorScenePath);
                    auto& startScene = Project::GetConfig().StartScene;
                    auto absoluteStartScene = Project::GetAssetFileSystemPath(startScene);
                    if (!startScene.empty() && updatePath(absoluteStartScene))
                    {
                        startScene = absoluteStartScene.lexically_relative(Project::GetAssetDirectory());
                        if (!Project::SaveActive(m_ActiveProjectFilePath))
                            HIMII_CORE_ERROR("Could not save the new start scene path.");
                    }
                    UpdateMainWindowTitle();
                });
                m_StartupProgress = 0.75f;
                m_StartupLoadingStep = EditorStartupLoadingStep::ProjectData;
                break;
            }
            case EditorStartupLoadingStep::ProjectData:
            {
                m_StartupStatusMessage = "正在加载项目列表与设置…";
                LoadRecentProjects();
                EditorSettings::Get().Load();

                auto command_line_arguments = Application::Get().GetCommandLineArgs();
                if (command_line_arguments.Count > 1)
                    OpenProject(command_line_arguments.Args[1]);

                UpdateMainWindowTitle();
                m_StartupStatusMessage = "加载完成";
                m_StartupProgress = 1.0f;
                m_StartupLoadingStep = EditorStartupLoadingStep::Complete;
                break;
            }
            case EditorStartupLoadingStep::Complete:
                break;
        }
    }

    void EditorLayer::OnDetach()
    {
        HIMII_PROFILE_FUNCTION();
        SaveEditorView();

        if (Project::GetActive())
        {
            if (Ref<AssetManager> assetManager = ResourceSystem::GetAssetManager())
                assetManager->SerializeAssetRegistry();
        }
    }

    void EditorLayer::OnUpdate(Timestep ts)
    {
        HIMII_PROFILE_FUNCTION();

        if (m_EditorStartupState == EditorStartupState::Splash)
        {
            m_StartupSplashElapsedSeconds += ts.GetSeconds();

            if (m_StartupLoadingStep != EditorStartupLoadingStep::Complete)
                AdvanceEditorStartupLoading();
            else if (m_StartupSplashElapsedSeconds >= MinimumSplashDisplaySeconds)
            {
                m_EditorStartupState = EditorStartupState::Ready;
                if (Project::GetActive())
                    TransitionToEditorWindow();
                else
                    TransitionToProjectHubWindow();
            }

            return;
        }

        UpdateBuildPipelineSession();

        const bool buildPipelineLocksEditor = IsBuildPipelineBusy();
        if (Project::GetActive() && !buildPipelineLocksEditor)
        {
            m_ScriptFileWatcher.Update(ts.GetSeconds());
            m_ScriptProjectFileWatcher.Update(ts.GetSeconds());
            m_ShaderFileWatcher.Update(ts.GetSeconds());
        }
        if (!ProjectBuildPipeline::IsSessionActive())
            ScriptCompiler::Update();

        if (Project::GetActive() && !buildPipelineLocksEditor)
        {
            if (m_ScriptStatus == ScriptStatus::Waiting && m_SceneState == SceneState::Edit)
            {
                m_ScriptCompileDelay -= ts.GetSeconds();
                if (m_ScriptCompileDelay <= 0 && !ScriptCompiler::IsCompiling())
                    RequestScriptCompile();
            }
            if (m_PendingPlayAfterCompile && m_ScriptStatus == ScriptStatus::Ready && !ScriptCompiler::IsCompiling())
            {
                m_PendingPlayAfterCompile = false;
                StartScenePlay();
            }
        }

        if (FramebufferSpecification spec = m_Framebuffer->GetSpecification();
            m_ViewportSize.x > 0.0f && m_ViewportSize.y > 0.0f &&
            (spec.Width != (uint32_t)m_ViewportSize.x || spec.Height != (uint32_t)m_ViewportSize.y))
        {
            m_Framebuffer->Resize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);
            m_CameraController.OnResize(m_ViewportSize.x, m_ViewportSize.y);
            m_EditorCamera.SetViewportSize(m_ViewportSize.x, m_ViewportSize.y);
        }

        if (m_GameResolutionPreset == GameResolutionPreset::FreeAspect)
        {
            m_GameTargetResolution.x =
                    std::max(1u, static_cast<uint32_t>(m_GameViewportPanelSize.x));
            m_GameTargetResolution.y =
                    std::max(1u, static_cast<uint32_t>(m_GameViewportPanelSize.y));
        }
        m_ActiveScene->OnViewportResize(m_GameTargetResolution.x, m_GameTargetResolution.y);

        // 从 EditorLayer 获取 Scene 面板的期望尺寸并驱动 FBO 调整
        Renderer2D::ResetStats();

        const uint32_t sceneViewportWidth =
                std::max(1u, static_cast<uint32_t>(m_ViewportSize.x));
        const uint32_t sceneViewportHeight =
                std::max(1u, static_cast<uint32_t>(m_ViewportSize.y));
        EnsureSceneDisplayFramebuffer(sceneViewportWidth, sceneViewportHeight);

        m_Framebuffer->Bind();

        glm::vec4 clearColor = {0.18f, 0.28f, 0.46f, 1.0f};

        Entity camera = m_ActiveScene->GetPrimaryCameraEntity();
        if (camera)
            clearColor = camera.GetComponent<CameraComponent>().Camera.GetBackgroundColor();
        
        RenderCommand::SetClearColor(clearColor);
        RenderCommand::Clear();

        m_Framebuffer->ClearAttachment(1, -1); // 1号附件清除为 -1（无实体）

        switch (m_SceneState)
        {
            case SceneState::Edit:
            {
                bool is2D = false;
                if (Project::GetActive())
                    is2D = Project::GetActive()->GetConfig().Is2D;

                m_EditorCamera.SetOrthographicProjection(is2D);
                m_EditorCamera.OnUpdate(ts, m_ViewportHovered, is2D);
                
                m_ActiveScene->OnUpdateEditor(ts, m_EditorCamera, false);
                break;
            }
            case SceneState::Play:
            {
                bool isTwoDimensional = false;
                if (Project::GetActive())
                    isTwoDimensional = Project::GetActive()->GetConfig().Is2D;
                m_EditorCamera.SetOrthographicProjection(isTwoDimensional);
                m_EditorCamera.OnUpdate(
                        ts, m_ViewportHovered, isTwoDimensional);
                m_ActiveScene->RenderEditorView(
                        m_EditorCamera, false);
                break;
            }
            case SceneState::Simulate:
                {
                    bool is2D = false;
                    if (Project::GetActive())
                        is2D = Project::GetActive()->GetConfig().Is2D;

                    m_EditorCamera.SetOrthographicProjection(is2D);
                    m_EditorCamera.OnUpdate(ts, m_ViewportHovered, is2D);
                    m_World->OnUpdateSimulation(ts, m_EditorCamera);
                }
                break;
            default:
                break;
        }

        // 在选择遮罩、编辑器辅助图形和 Game 视图改变渲染计数之前保存场景数据。
        m_SceneStatistics.Rendering2D = Renderer2D::GetStatistics();
        m_SceneStatistics.Rendering3D = Renderer3D::GetStatistics();
        UpdateFrameTiming(ts);
        HIMII_PROFILE_SCOPE("Renderer Draw");

        m_HoveredEntity = {};
        const auto mouse = ImGui::GetMousePos();
        const glm::vec2 local = glm::vec2(mouse.x, mouse.y) - m_ViewportBounds[0];
        const glm::vec2 viewportSize = m_ViewportBounds[1] - m_ViewportBounds[0];
        if (m_ViewportHovered && local.x >= 0 && local.y >= 0 && local.x < viewportSize.x && local.y < viewportSize.y)
        {
            const auto &target = m_Framebuffer->GetSpecification();
            const int column = static_cast<int>(local.x / viewportSize.x * target.Width);
            const int row = static_cast<int>(local.y / viewportSize.y * target.Height);
            const int pixel = m_Framebuffer->ReadPixel(1, column, static_cast<int>(target.Height) - 1 - row);
            if (pixel != -1 && m_ActiveScene->Registry().valid(static_cast<entt::entity>(pixel)))
                m_HoveredEntity = Entity(static_cast<entt::entity>(pixel), m_ActiveScene.get());
        }

        m_Framebuffer->Unbind();

        Ref<Framebuffer> selectionMask;
        uint32_t activeIdentifier = 0;
        if (m_SceneState == SceneState::Edit && m_SceneViewportVisible)
        {
            auto selection = m_SceneHierarchyPanel.GetSelectedEntities();
            if (!selection.empty())
                activeIdentifier = static_cast<uint32_t>(selection.back());
            selection.erase(std::remove_if(selection.begin(), selection.end(), [](Entity entity)
            {
                return !entity.HasComponent<TransformComponent>()
                        || (!entity.HasComponent<MeshComponent>() && !entity.HasComponent<SpriteRendererComponent>()
                            && !entity.HasComponent<CircleRendererComponent>() && !entity.HasComponent<TilemapComponent>());
            }), selection.end());
            if (!selection.empty())
            {
                const auto &source = m_Framebuffer->GetSpecification();
                if (!m_SelectionMask)
                {
                    FramebufferSpecification specification{source.Width, source.Height};
                    specification.Attachments = {FramebufferFormat::RGBA8, FramebufferFormat::RED_INTEGER,
                                                 FramebufferFormat::Depth};
                    m_SelectionMask = Framebuffer::Create(specification);
                }
                else if (m_SelectionMask->GetSpecification().Width != source.Width
                         || m_SelectionMask->GetSpecification().Height != source.Height)
                    m_SelectionMask->Resize(source.Width, source.Height);

                // 独立深度只处理选中物体之间的遮挡，场景拾取图仍保留最前方实体。
                selectionMask = m_SelectionMask;
                selectionMask->Bind();
                RenderCommand::SetDepthMask(true);
                RenderCommand::ClearDepth();
                selectionMask->ClearAttachment(1, -1);
                SceneRenderer::RenderSelectionMask(*m_EditorScene, m_EditorCamera, selection);
                selectionMask->Unbind();
            }
        }
        m_SceneDisplayFramebuffer->Bind();
        SceneColorResolvePass::Resolve(
                m_Framebuffer, ResolvePrimaryCameraExposure(),
                SceneColorResolvePass::SelectEncoding(
                        Project::GetActive() && Project::GetConfig().Is2D,
                        m_EditorCamera.IsOrthographicProjection()), selectionMask, activeIdentifier);
        RenderCommand::ClearDepth();
        // 相机/画布调试边界始终在 LDR 上绘制；屏幕 UI 元素由开关控制。
        m_ActiveScene->RenderUIInEditor(m_EditorCamera, EditorSettings::Get().ShowSceneUserInterface);
        OnOverlayRender();
        m_SceneDisplayFramebuffer->Unbind();

        const FramebufferSpecification gameFramebufferSpecification =
                m_GameFramebuffer->GetSpecification();
        if (gameFramebufferSpecification.Width != m_GameTargetResolution.x
            || gameFramebufferSpecification.Height != m_GameTargetResolution.y)
        {
            m_GameFramebuffer->Resize(
                    m_GameTargetResolution.x, m_GameTargetResolution.y);
        }
        EnsureGameDisplayFramebuffer(m_GameTargetResolution.x, m_GameTargetResolution.y);

        Renderer2D::ResetStats();
        Renderer3D::ResetStats();
        m_GameFramebuffer->Bind();
        Entity primaryCameraEntity = m_ActiveScene->GetPrimaryCameraEntity();
        m_GameViewHasValidPrimaryCamera =
                primaryCameraEntity
                && primaryCameraEntity.HasComponent<TransformComponent>();
        glm::vec4 gameClearColor{0.18f, 0.28f, 0.46f, 1.0f};
        if (m_GameViewHasValidPrimaryCamera)
            gameClearColor =
                    primaryCameraEntity.GetComponent<CameraComponent>().Camera.GetBackgroundColor();
        RenderCommand::SetClearColor(gameClearColor);
        RenderCommand::Clear();

        Scene::UserInterfacePointerFrameInput userInterfacePointerInput{};
        const float gameExposure = ResolvePrimaryCameraExposure();
        if (m_SceneState == SceneState::Play)
        {
            const bool primaryButtonHeld = Input::IsMouseButtonPressed(Mouse::ButtonLeft);
            userInterfacePointerInput.Enabled =
                    m_GameViewportHovered && m_ShowGameUserInterface && m_GameViewHasValidPrimaryCamera;
            if (userInterfacePointerInput.Enabled)
            {
                const glm::vec2 mousePosition = Input::GetMousePosition();
                const glm::vec2 gameImageSize = m_GameViewportBounds[1] - m_GameViewportBounds[0];
                if (gameImageSize.x > 0.0f && gameImageSize.y > 0.0f
                    && m_GameTargetResolution.x > 0 && m_GameTargetResolution.y > 0)
                {
                    const float normalizedX =
                            (mousePosition.x - m_GameViewportBounds[0].x) / gameImageSize.x;
                    const float normalizedY =
                            (mousePosition.y - m_GameViewportBounds[0].y) / gameImageSize.y;
                    if (normalizedX >= 0.0f && normalizedX <= 1.0f
                        && normalizedY >= 0.0f && normalizedY <= 1.0f)
                    {
                        userInterfacePointerInput.HasPosition = true;
                        userInterfacePointerInput.PositionInTargetPixels = {
                                normalizedX * static_cast<float>(m_GameTargetResolution.x),
                                (1.0f - normalizedY) * static_cast<float>(m_GameTargetResolution.y)};
                    }
                }
            }
            userInterfacePointerInput.PrimaryButtonHeld = primaryButtonHeld;
            userInterfacePointerInput.PrimaryButtonPressedThisFrame =
                    primaryButtonHeld && !m_GameUserInterfacePrimaryButtonWasHeld;
            userInterfacePointerInput.PrimaryButtonReleasedThisFrame =
                    !primaryButtonHeld && m_GameUserInterfacePrimaryButtonWasHeld;
            m_GameUserInterfacePrimaryButtonWasHeld = primaryButtonHeld;
            m_ActiveScene->SetUserInterfacePointerInput(userInterfacePointerInput);
            m_World->OnUpdateRuntime(ts, false);
        }
        else if (m_GameViewHasValidPrimaryCamera)
        {
            m_GameUserInterfacePrimaryButtonWasHeld = false;
            m_ActiveScene->SetUserInterfacePointerInput({});
            m_ActiveScene->RenderGameView(
                    m_GameTargetResolution.x, m_GameTargetResolution.y,
                    false);
        }
        m_GameStatistics.Rendering2D = Renderer2D::GetStatistics();
        m_GameStatistics.Rendering3D = Renderer3D::GetStatistics();
        m_GameFramebuffer->Unbind();
        RenderCameraPreview();

        bool gameCameraIsOrthographic = false;
        if (primaryCameraEntity && primaryCameraEntity.HasComponent<CameraComponent>())
        {
            gameCameraIsOrthographic =
                    primaryCameraEntity.GetComponent<CameraComponent>().Camera.GetProjectionType()
                    == SceneCamera::ProjectionType::Orthographic;
        }

        m_GameDisplayFramebuffer->Bind();
        SceneColorResolvePass::Resolve(
                m_GameFramebuffer, gameExposure,
                SceneColorResolvePass::SelectEncoding(
                        Project::GetActive() && Project::GetConfig().Is2D,
                        gameCameraIsOrthographic));
        RenderCommand::ClearDepth();
        if (m_ShowGameUserInterface && m_GameViewHasValidPrimaryCamera)
        {
            m_ActiveScene->RenderGameUserInterface(
                    m_GameTargetResolution.x, m_GameTargetResolution.y);
        }
        m_GameDisplayFramebuffer->Unbind();
    }

    void EditorLayer::UpdateFrameTiming(Timestep timestep)
    {
        const float milliseconds = timestep.GetMilliseconds();
        if (!std::isfinite(milliseconds) || milliseconds <= 0.0f)
            return;

        m_FrameTimeSum += milliseconds;
        ++m_FrameSampleCount;
        if (m_FrameTimeSum >= 250.0f || m_AverageFrameTime == 0.0f)
        {
            m_AverageFrameTime = m_FrameTimeSum / m_FrameSampleCount;
            m_FrameTimeSum = 0.0f;
            m_FrameSampleCount = 0;
        }
    }

    void EditorLayer::DrawStatisticsMenu(ViewportStatistics &statistics)
    {
        ImGui::Checkbox("Show FPS", &statistics.ShowFrameRate);
        ImGui::Checkbox("Frame Time", &statistics.ShowFrameTime);
        ImGui::SetItemTooltip("Average editor frame time, shared by both views");
        ImGui::Separator();
        ImGui::Checkbox("Rendering Stats", &statistics.ShowRendering);
        ImGui::SetItemTooltip("World rendering in this view, excluding UI and editor overlays");
        ImGui::Checkbox("Scene Stats", &statistics.ShowScene);
    }

    void EditorLayer::DrawViewportStatistics(const ViewportStatistics &statistics, const glm::vec2 *bounds)
    {
        if (!statistics.ShowFrameRate && !statistics.ShowFrameTime && !statistics.ShowRendering && !statistics.ShowScene)
            return;

        const float margin = ImGui::GetFontSize() * 0.65f;
        const float left = bounds[0].x + margin;
        const float top = bounds[0].y + margin;
        const float available = bounds[1].x - left - margin;
        const float spacing = ImGui::GetTextLineHeightWithSpacing();
        const ImU32 white = IM_COL32(246, 248, 250, 255);
        const ImU32 gray = IM_COL32(211, 219, 228, 255);
        auto *drawing = ImGui::GetWindowDrawList();
        drawing->PushClipRect({bounds[0].x, bounds[0].y}, {bounds[1].x, bounds[1].y}, true);
        float vertical = top;
        auto label = [&](float position, const char *text, ImU32 color)
        {
            drawing->AddText({position + 1, vertical + 1}, IM_COL32(0, 0, 0, 225), text);
            drawing->AddText({position, vertical}, color, text);
        };
        auto number = [](uint32_t count)
        {
            auto text = std::to_string(count);
            for (int index = static_cast<int>(text.size()) - 3; index > 0; index -= 3)
                text.insert(index, ",");
            return text;
        };
        const float valueRight = left + std::min(available, ImGui::GetFontSize() * 12.0f);
        auto row = [&](const char *name, uint32_t count)
        {
            const auto text = number(count);
            label(left, name, gray);
            const float valueLeft = valueRight - ImGui::CalcTextSize(text.c_str()).x;
            if (valueLeft < left + ImGui::CalcTextSize(name).x + margin)
                vertical += spacing;
            label(std::max(left, valueLeft), text.c_str(), white);
            vertical += spacing;
        };

        char timing[48];
        if (statistics.ShowFrameRate || statistics.ShowFrameTime)
        {
            float next = left;
            if (statistics.ShowFrameRate)
            {
                const float rate = m_AverageFrameTime > 0.0f ? 1000.0f / m_AverageFrameTime : 0.0f;
                ImFormatString(timing, sizeof(timing), "%.0f FPS", rate);
                const ImU32 color = rate >= 59.5f ? IM_COL32(146, 230, 165, 255)
                        : rate >= 29.5f ? IM_COL32(255, 207, 110, 255) : IM_COL32(255, 130, 121, 255);
                label(left, timing, color);
                next += ImGui::CalcTextSize(timing).x + margin * 1.5f;
            }
            if (statistics.ShowFrameTime)
            {
                ImFormatString(timing, sizeof(timing), "%.2f ms", m_AverageFrameTime);
                if (next > left && next + ImGui::CalcTextSize(timing).x > left + available)
                {
                    vertical += spacing;
                    next = left;
                }
                label(next, timing, white);
            }
            vertical += spacing + margin * 0.5f;
        }
        if (statistics.ShowRendering)
        {
            const auto &flat = statistics.Rendering2D;
            const auto &spatial = statistics.Rendering3D;
            row("Draw calls", flat.DrawCalls + spatial.DrawCalls);
            row("Vertices", flat.GetTotalVertexCount() + flat.LineVertexCount + spatial.GetTotalVertexCount());
            row("Triangles", (flat.GetTotalIndexCount() + spatial.GetTotalIndexCount()) / 3);
            vertical += margin * 0.5f;
        }
        if (statistics.ShowScene && m_ActiveScene)
        {
            row("Entities", static_cast<uint32_t>(m_ActiveScene->GetAllEntitiesWith<IDComponent>().size()));
            row("Cameras", static_cast<uint32_t>(m_ActiveScene->GetAllEntitiesWith<CameraComponent>().size()));
            row("Lights", static_cast<uint32_t>(m_ActiveScene->GetAllEntitiesWith<LightComponent>().size()));
        }
        drawing->PopClipRect();
    }

    void EditorLayer::OnImGuiRender()
    {
        HIMII_PROFILE_FUNCTION();

        if (m_EditorStartupState == EditorStartupState::Splash)
        {
            DrawStartupSplash();
            return;
        }

        if (!Project::GetActive())
        {
            DrawProjectHub();
            return;
        }

        static bool dockingEnable = true;

        if (dockingEnable)
        {
            static bool dockspaceOpen = true;
            static bool opt_fullscreen = true;
            static bool opt_padding = false;
            static ImGuiDockNodeFlags dockspace_flags = ImGuiDockNodeFlags_None;

            ImGuiWindowFlags window_flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking;
            if (opt_fullscreen)
            {
                const ImGuiViewport *viewport = ImGui::GetMainViewport();
                ImGui::SetNextWindowPos(viewport->WorkPos);
                ImGui::SetNextWindowSize(viewport->WorkSize);
                ImGui::SetNextWindowViewport(viewport->ID);

                ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
                window_flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                ImGuiWindowFlags_NoMove;
                window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
            }

            if (dockspace_flags & ImGuiDockNodeFlags_PassthruCentralNode)
                window_flags |= ImGuiWindowFlags_NoBackground;

            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin("DockSpace Demo", &dockspaceOpen, window_flags);
            ImGui::PopStyleVar();

            if (opt_fullscreen)
                ImGui::PopStyleVar(2);

            ImGuiIO &io = ImGui::GetIO();
            ImGuiStyle &style = ImGui::GetStyle();
            float minWinSizeX = style.WindowMinSize.x;
            style.WindowMinSize.x = 370.0f;

            DrawMainMenuBar();

            if (io.ConfigFlags & ImGuiConfigFlags_DockingEnable)
            {
                if (ImGuiLayer *imgui_layer = Application::Get().GetImGuiLayer())
                    imgui_layer->EnableLayoutPersistence();

                ImGuiID dockspace_id = ImGui::GetID("MyDockSpace");
                const float footer = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
                ImGui::DockSpace(dockspace_id, ImVec2(0.0f, -footer), dockspace_flags);
                DrawScriptStatus();
                EditorLayoutDefaults::ApplyDefaultDockLayoutIfNeeded(dockspace_id);
            }

            style.WindowMinSize.x = minWinSizeX;

            ImGui::End();

            DrawBuildProgressModal();
            DrawUnsavedMaterialsModal();
            if (const auto handle = m_ContentBrowserPanel.ConsumeUserInterfaceRequest(); handle != 0)
                m_UserInterfaceEditorPanel.Open(handle);
            m_UserInterfaceEditorPanel.OnImGuiRender(m_ContentBrowserPanel);

            const auto &keyboard = ImGui::GetIO();
            if (!m_UserInterfaceEditorPanel.HasFocus() && m_SceneState == SceneState::Edit && !keyboard.WantTextInput && !ImGui::IsAnyItemActive()
                && !m_GizmoTransformCaptureActive && !m_SelectionDragPending && !IsBuildPipelineBusy()
                && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
            {
                if (keyboard.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false))
                {
                    if (keyboard.KeyShift)
                        m_CommandHistory.Redo();
                    else
                        m_CommandHistory.Undo();
                }
                else if (keyboard.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false))
                    m_CommandHistory.Redo();
                else if (!m_ContentBrowserPanel.HasFocus())
                {
                    if (keyboard.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
                        OnDuplicateEntity();
                    else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                        m_SceneHierarchyPanel.DeleteSelection();
                }
            }
            m_SceneHierarchyPanel.OnImGuiRender();
            if (const auto handle = m_SceneHierarchyPanel.ConsumeUserInterfaceRequest(); handle != 0)
                m_UserInterfaceEditorPanel.Open(handle);
            if (auto attach = m_SceneHierarchyPanel.ConsumeScriptCreationRequest())
                m_ContentBrowserPanel.RequestScriptCreation(std::move(attach));
            if (auto path = m_SceneHierarchyPanel.ConsumeRevealRequest(); !path.empty())
                m_ContentBrowserPanel.RevealAsset(path);
            m_ContentBrowserPanel.OnImGuiRender();
            if (m_ShowHistory)
                DrawHistory();
            if (m_FocusScriptConsole)
            {
                m_ShowConsole = true;
                m_FocusScriptConsole = false;
                ImGui::SetNextWindowFocus();
            }
            if (m_ShowConsole)
                m_ConsolePanel.OnImGuiRender(&m_ShowConsole);
            if (m_ShowFontDiagnostics)
            {
                m_FontDiagnosticsPanel.GetShowFlag() = m_ShowFontDiagnostics;
                m_FontDiagnosticsPanel.SetFont(Font::GetDefault());
                m_FontDiagnosticsPanel.OnImGuiRender();
                m_ShowFontDiagnostics = m_FontDiagnosticsPanel.GetShowFlag();
            }
            if (m_ShowEditorPreferences)
                m_EditorPreferencesPanel.OnImGuiRender(&m_ShowEditorPreferences);
            if (m_ShowProjectSettings)
                m_ProjectSettingsPanel.OnImGuiRender(&m_ShowProjectSettings, m_ActiveProjectFilePath);
            m_AnimationEditorPanel.OnImGuiRender(m_ShowAnimationEditorPanel);
            m_TextureInspectorPanel.OnImGuiRender(m_ShowTextureInspector);
            m_MaterialEditorPanel.OnImGuiRender(m_ShowMaterialEditor);
            m_TileMapEditorPanel.OnImGuiRender(m_ShowTileMapEditor);
            UpdateTilemapPaintSession();
            m_ParticleEmitterEditorPanel.OnImGuiRender(m_ShowParticleEmitterEditor);

            AssetHandle tmEditorRequest = m_SceneHierarchyPanel.GetTileMapEditorRequest();
            if (tmEditorRequest != 0)
            {
                m_ShowTileMapEditor = true;
                m_TileMapEditorPanel.Open(tmEditorRequest);
            }
            AssetHandle textureInspectorRequest = m_SceneHierarchyPanel.GetTextureInspectorRequest();
            if (textureInspectorRequest == 0)
                textureInspectorRequest = m_ContentBrowserPanel.GetTextureInspectorRequest();
            if (textureInspectorRequest != 0)
            {
                m_ShowTextureInspector = true;
                m_TextureInspectorPanel.SetTextureHandle(textureInspectorRequest);
            }

            std::filesystem::path animationEditorRequest =
                m_SceneHierarchyPanel.GetAnimationEditorRequest();
            if (animationEditorRequest.empty())
                animationEditorRequest = m_ContentBrowserPanel.GetAnimationEditorRequest();
            if (!animationEditorRequest.empty())
            {
                m_ShowAnimationEditorPanel = true;
                m_AnimationEditorPanel.SetContext(animationEditorRequest);
            }

            AssetHandle peEditorRequest = m_SceneHierarchyPanel.GetParticleEmitterEditorRequest();
            if (peEditorRequest != 0)
            {
                m_ShowParticleEmitterEditor = true;
                m_ParticleEmitterEditorPanel.Open(peEditorRequest);
            }

            AssetHandle materialEditorRequest = m_SceneHierarchyPanel.GetMaterialEditorRequest();
            if (materialEditorRequest == 0)
                materialEditorRequest = m_ContentBrowserPanel.GetMaterialEditorRequest();
            if (materialEditorRequest != 0)
            {
                m_ShowMaterialEditor = true;
                m_MaterialEditorPanel.SetMaterialHandle(materialEditorRequest);
            }

            UUID prefabEntityIdentifier = UUID(0);
            std::filesystem::path prefabDirectory;
            if (m_ContentBrowserPanel.ConsumePrefabSaveRequest(prefabEntityIdentifier, prefabDirectory)
                && m_SceneState == SceneState::Edit && m_EditorScene)
            {
                Entity prefabEntity = m_EditorScene->GetEntityByUUID(prefabEntityIdentifier);
                if (prefabEntity)
                {
                    const std::filesystem::path prefabFilePath =
                            AllocateUniquePrefabPath(prefabDirectory, BuildPrefabFileName(prefabEntity.GetName()));
                    if (!prefabFilePath.empty()
                        && PrefabSerializer::Save(m_EditorScene, prefabEntity, prefabFilePath)
                        && Project::GetActive())
                    {
                        std::error_code relativeError;
                        const std::filesystem::path relativePath = std::filesystem::relative(
                                prefabFilePath, Project::GetAssetDirectory(), relativeError);
                        if (!relativeError)
                        {
                            if (auto assetManager = ResourceSystem::GetAssetManager())
                                assetManager->ImportAsset(relativePath);
                        }
                    }
                }
            }

            const std::filesystem::path sceneOpenRequest = m_ContentBrowserPanel.GetSceneOpenRequest();
            if (!sceneOpenRequest.empty())
                OpenScene(sceneOpenRequest);

            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
            const bool viewportVisible = ImGui::Begin("ViewPort");
            m_SceneViewportVisible = viewportVisible;
            auto viewportMinRegion = ImGui::GetWindowContentRegionMin();
            auto viewportMaxRegion = ImGui::GetWindowContentRegionMax();
            auto viewportOffset = ImGui::GetWindowPos();
            m_ViewportBounds[0] = {viewportMinRegion.x + viewportOffset.x, viewportMinRegion.y + viewportOffset.y};
            m_ViewportBounds[1] = {viewportMaxRegion.x + viewportOffset.x, viewportMaxRegion.y + viewportOffset.y};

            m_ViewportFocused = ImGui::IsWindowFocused();
            m_ViewportHovered = ImGui::IsWindowHovered();
            Application::Get().GetImGuiLayer()->BlockEvents(!m_ViewportHovered || IsBuildPipelineBusy());

            ImVec2 viewportPanelSize = ImGui::GetContentRegionAvail();
            if (m_ViewportSize != *((glm::vec2 *)&viewportPanelSize))
            {
                m_ViewportSize = {viewportPanelSize.x, viewportPanelSize.y};
            }

            uint64_t textureID = m_SceneDisplayFramebuffer->GetColorAttachmentRendererID();
            const ImVec2 viewportImageMin = ImGui::GetCursorScreenPos();
            ImGui::Image(reinterpret_cast<void *>(textureID), ImVec2(m_ViewportSize.x, m_ViewportSize.y), ImVec2(0, 1),
                         ImVec2(1, 0));

            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
                {
                    const wchar_t *path = (const wchar_t *)payload->Data;
                    std::filesystem::path assetPath(path);
                    const std::filesystem::path fullAssetPath =
                            std::filesystem::path(Project::GetAssetDirectory()) / assetPath;

                    if (assetPath.extension() == ".himii")
                    {
                        OpenScene(fullAssetPath);
                    }
                    else if (assetPath.extension() == ".hprefab" && m_EditorScene
                             && m_SceneState == SceneState::Edit)
                    {
                        Entity instantiatedEntity =
                                PrefabSerializer::Instantiate(m_EditorScene, fullAssetPath);
                        if (instantiatedEntity)
                        {
                            m_CommandHistory.Execute(CreateScope<InstantiatePrefabCommand>(
                                    m_EditorScene, instantiatedEntity.GetUUID()));
                            m_SceneHierarchyPanel.SetSelectedEntity(instantiatedEntity);
                        }
                    }
                    else if (assetPath.extension() == ".hmesh" && m_EditorScene && m_SceneState == SceneState::Edit)
                    {
                        if (auto assetManager = ResourceSystem::GetAssetManager())
                        {
                            const AssetHandle meshHandle = assetManager->ImportAsset(assetPath);
                            if (meshHandle != 0)
                            {
                                Entity spawnedEntity =
                                        m_EditorScene->CreateEntity(assetPath.stem().string());
                                auto &meshComponent = spawnedEntity.AddComponent<MeshComponent>();
                                meshComponent.Source = MeshComponent::MeshSource::Asset;
                                meshComponent.MeshAssetHandle = meshHandle;

                                Ref<Asset> meshBase = assetManager->GetAsset(meshHandle);
                                if (meshBase && meshBase->GetType() == AssetType::Mesh)
                                {
                                    Ref<MeshAsset> meshAsset =
                                            std::static_pointer_cast<MeshAsset>(meshBase);
                                    meshComponent.MaterialAssetHandles =
                                            meshAsset->DefaultMaterialHandles;
                                    NormalizeMeshComponentMaterialSlots(meshComponent);
                                }
                                else
                                {
                                    NormalizeMeshComponentMaterialSlots(meshComponent);
                                }

                                if (spawnedEntity.HasComponent<TransformComponent>())
                                {
                                    const glm::vec2 viewportSize =
                                            m_ViewportBounds[1] - m_ViewportBounds[0];
                                    glm::vec2 viewportMouse = {
                                            Input::GetMouseX() - m_ViewportBounds[0].x,
                                            Input::GetMouseY() - m_ViewportBounds[0].y};
                                    viewportMouse.y = viewportSize.y - viewportMouse.y;
                                    const glm::vec3 worldPosition =
                                            TilemapEditorUtility::ViewportMouseToWorldOnPlane(
                                                    viewportMouse, viewportSize,
                                                    m_EditorCamera.GetViewProjection(), 0.0f);
                                    spawnedEntity.GetComponent<TransformComponent>().Position =
                                            worldPosition;
                                }

                                m_CommandHistory.Execute(CreateScope<InstantiatePrefabCommand>(
                                        m_EditorScene, spawnedEntity.GetUUID()));
                                m_SceneHierarchyPanel.SetSelectedEntity(spawnedEntity);
                            }
                        }
                    }
                }

                ImGui::EndDragDropTarget();
            }

            Entity selectEntity = m_SceneHierarchyPanel.GetSelectedEntity();
            if (viewportVisible && !m_UserInterfaceEditorPanel.HasFocus() && m_SceneState == SceneState::Edit && m_EditorScene
                && (m_ViewportFocused || m_ViewportHovered || (keyboard.KeyCtrl && !m_ContentBrowserPanel.HasFocus()))
                && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)
                && !ImGui::IsAnyItemActive() && !ImGuizmo::IsUsing() && !IsBuildPipelineBusy()
                && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)
                && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeyShift && !ImGui::GetIO().KeySuper
                && ImGui::IsKeyPressed(ImGuiKey_F, false))
            {
                if (ImGui::GetIO().KeyCtrl)
                    AlignCameraToView(selectEntity);
                else
                    FocusSelection(selectEntity);
            }
            const bool isTilemapEditEntity =
                    selectEntity && selectEntity.HasComponent<TilemapComponent>();
            if (isTilemapEditEntity)
            {
                const AssetHandle tileMapHandle =
                        selectEntity.GetComponent<TilemapComponent>().TileMapHandle;
                if (tileMapHandle != 0
                    && m_TileMapEditorPanel.GetTileMapHandle() != tileMapHandle)
                {
                    m_TileMapEditorPanel.Open(tileMapHandle);
                }
            }

            const bool tilemapPaintModeActive = IsTilemapPaintActive();

            if (m_ViewportFocused || m_ViewportHovered)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_H) && isTilemapEditEntity)
                    m_TileMapEditorPanel.ToggleMoveEntityMode();
            }

            if (viewportVisible && m_SceneState == SceneState::Edit && !tilemapPaintModeActive)
            {
                UpdateViewportSelection();
                selectEntity = m_SceneHierarchyPanel.GetSelectedEntity();
                if (selectEntity && m_GizmoType != -1)
                    DrawSelectionTransform(selectEntity);
            }
            else
            {
                m_SelectionDragPending = false;
                FinishSelectionTransform();
            }

            if (tilemapPaintModeActive)
            {
                ImGui::SetCursorScreenPos(viewportImageMin);
                ImGui::InvisibleButton("##viewport_tilemap_paint", ImVec2(m_ViewportSize.x, m_ViewportSize.y),
                                        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
                m_TilemapViewportCapture = ImGui::IsItemHovered() || ImGui::IsItemActive();
                HandleTilemapScenePaint(true);
                DrawTilemapGhostPreviewInViewport();
            }
            else
            {
                m_TilemapViewportCapture = false;
                if (IsTilemapEditContextActive())
                    HandleTilemapScenePaint(false);
            }

            ImGui::PopStyleVar();
            if (viewportVisible)
            {
                DrawViewportTools();
                DrawViewportStatistics(m_SceneStatistics, m_ViewportBounds);
            }

            UI_Toolbar();

            ImGui::End();
        }

        if (m_RequestGameViewportFocus)
            ImGui::SetNextWindowFocus();
        const bool gameVisible = ImGui::Begin("Game");
        m_RequestGameViewportFocus = false;
        const char* resolutionPreview = m_GameResolutionPreset == GameResolutionPreset::FreeAspect ? "Free Aspect" : "Custom";
        if (m_GameResolutionPreset == GameResolutionPreset::Fixed)
            for (const auto& preset : DesignerLayout::Presets)
                if (m_GameTargetResolution == glm::uvec2(preset.Width, preset.Height))
                    resolutionPreview = preset.Label;

        ImGui::SetNextItemWidth(150.0f);
        if (ImGui::BeginCombo("Resolution", resolutionPreview))
        {
            if (ImGui::Selectable("Free Aspect", m_GameResolutionPreset == GameResolutionPreset::FreeAspect))
                m_GameResolutionPreset = GameResolutionPreset::FreeAspect;
            for (const auto& preset : DesignerLayout::Presets)
            {
                const glm::uvec2 size(preset.Width, preset.Height);
                if (ImGui::Selectable(preset.Label, m_GameResolutionPreset == GameResolutionPreset::Fixed
                                                     && m_GameTargetResolution == size))
                {
                    m_GameResolutionPreset = GameResolutionPreset::Fixed;
                    m_GameTargetResolution = size;
                }
            }
            if (ImGui::Selectable(
                        "Custom",
                        m_GameResolutionPreset == GameResolutionPreset::Custom))
                m_GameResolutionPreset = GameResolutionPreset::Custom;
            ImGui::EndCombo();
        }

        if (m_GameResolutionPreset == GameResolutionPreset::Custom)
        {
            int customResolution[2] = {
                    static_cast<int>(m_GameTargetResolution.x),
                    static_cast<int>(m_GameTargetResolution.y)};
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::InputInt2("Custom Size", customResolution))
            {
                m_GameTargetResolution.x =
                        static_cast<uint32_t>(std::max(customResolution[0], 1));
                m_GameTargetResolution.y =
                        static_cast<uint32_t>(std::max(customResolution[1], 1));
            }
        }

        ImGui::SameLine();
        ImGui::Checkbox("Show UI", &m_ShowGameUserInterface);
        if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("Stats").x
                + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetItemRectSize().x
                + ImGui::GetStyle().ItemSpacing.x * 2)
            ImGui::SameLine();
        if (ImGui::Button("Stats"))
            ImGui::OpenPopup("##GameStatistics");
        if (ImGui::BeginPopup("##GameStatistics"))
        {
            DrawStatisticsMenu(m_GameStatistics);
            ImGui::EndPopup();
        }

        const ImVec2 gameAvailableSize = ImGui::GetContentRegionAvail();
        m_GameViewportPanelSize = {
                std::max(gameAvailableSize.x, 1.0f),
                std::max(gameAvailableSize.y, 1.0f)};
        const float gameImageScale = std::min(
                m_GameViewportPanelSize.x / static_cast<float>(m_GameTargetResolution.x),
                m_GameViewportPanelSize.y / static_cast<float>(m_GameTargetResolution.y));
        const glm::vec2 gameImageSize = glm::vec2(m_GameTargetResolution) * gameImageScale;
        const glm::vec2 gameImageOffset =
                (m_GameViewportPanelSize - gameImageSize) * 0.5f;
        const ImVec2 gameContentStart = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(
                ImVec2(gameContentStart.x + gameImageOffset.x,
                       gameContentStart.y + gameImageOffset.y));
        const ImVec2 gameImageMinimum = ImGui::GetCursorScreenPos();
        ImGui::Image(
                reinterpret_cast<void*>(
                        static_cast<uint64_t>(
                                m_GameDisplayFramebuffer->GetColorAttachmentRendererID())),
                ImVec2(gameImageSize.x, gameImageSize.y),
                ImVec2(0, 1), ImVec2(1, 0));
        m_GameViewportBounds[0] = {gameImageMinimum.x, gameImageMinimum.y};
        m_GameViewportBounds[1] = {
                gameImageMinimum.x + gameImageSize.x,
                gameImageMinimum.y + gameImageSize.y};
        m_GameViewportFocused = ImGui::IsWindowFocused();
        m_GameViewportHovered = ImGui::IsWindowHovered();
        if (gameVisible)
            DrawViewportStatistics(m_GameStatistics, m_GameViewportBounds);

        if (!m_GameViewHasValidPrimaryCamera)
        {
            const char* errorMessage = "No valid Primary Camera";
            const ImVec2 textSize = ImGui::CalcTextSize(errorMessage);
            ImGui::GetWindowDrawList()->AddText(
                    ImVec2(
                            gameImageMinimum.x + (gameImageSize.x - textSize.x) * 0.5f,
                            gameImageMinimum.y + (gameImageSize.y - textSize.y) * 0.5f),
                    ImGui::GetColorU32(ImGuiCol_Text), errorMessage);
        }
        ImGui::End();

        if (m_RequestSceneViewportFocus && TrySelectSceneViewportTab())
            m_RequestSceneViewportFocus = false;

        Application::Get().GetImGuiLayer()->BlockEvents(
                !(m_ViewportHovered
                  || (m_SceneState == SceneState::Play && m_GameViewportHovered)));
        if (IsBuildPipelineBusy())
            Application::Get().GetImGuiLayer()->BlockEvents(true);

        if (Project::GetActive())
            UpdateMainWindowTitle();
    }

    void EditorLayer::OnEvent(Himii::Event &event)
    {
        if (event.GetEventType() == EventType::WindowClose)
            SaveEditorView();
        if (IsBuildPipelineBusy())
            return;

        if (m_SceneState == SceneState::Play && m_GameViewportHovered && m_ShowGameUserInterface
            && m_ActiveScene && m_ActiveScene->QueueUserInterfaceEvent(event))
        {
            event.Handled = true;
            return;
        }
        m_CameraController.OnEvent(event);
        if (m_ViewportHovered)
            m_EditorCamera.OnEvent(event);

        EventDispatcher dispatcher(event);
        dispatcher.Dispatch<WindowCloseEvent>(BIND_EVENT_FN(EditorLayer::OnWindowCloseRequested));
        dispatcher.Dispatch<KeyPressedEvent>(BIND_EVENT_FN(EditorLayer::OnKeyPressed));
        dispatcher.Dispatch<MouseButtonPressedEvent>(BIND_EVENT_FN(EditorLayer::OnMouseButtonPressed));
    }


    bool EditorLayer::OnKeyPressed(KeyPressedEvent &e)
    {
        if (e.IsRepeat())
            return false;
        if (m_UserInterfaceEditorPanel.HasFocus())
            return false;
        bool control = Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl);
        bool shift = Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift);
        switch (e.GetKeyCode())
        {
            case Key::N:
            {
                if (control)
                {
                    NewScene();
                }
                break;
            }
            case Key::O:
            {
                if (control)
                {
                    OpenScene();
                }
                break;
            }
            case Key::S:
            {
                if (control && shift)
                {
                    SaveSceneAs();
                }
                else if (control)
                {
                    SaveProject();
                }
                break;
            }
            // Gizmo
            case Key::Q:
            {
                if (!ImGuizmo::IsUsing() && !ImGui::GetIO().WantTextInput)
                    m_GizmoType = -1;
                break;
            }
            case Key::W:
            {
                if (!ImGuizmo::IsUsing() && !ImGui::GetIO().WantTextInput)
                    m_GizmoType = ImGuizmo::OPERATION::TRANSLATE;
                break;
            }
            case Key::E:
            {
                if (!ImGuizmo::IsUsing() && !ImGui::GetIO().WantTextInput)
                    m_GizmoType = ImGuizmo::OPERATION::ROTATE;
                break;
            }
            case Key::R:
            {
                if (!ImGuizmo::IsUsing() && !ImGui::GetIO().WantTextInput)
                    m_GizmoType = ImGuizmo::OPERATION::SCALE;
                break;
            }
        }
        return false;
    }

    bool EditorLayer::OnMouseButtonPressed(MouseButtonPressedEvent &e)
    {
        if (e.GetMouseButton() == Mouse::ButtonLeft)
        {
            bool blockViewportSelectionPick = false;
            if (m_SceneState == SceneState::Edit && IsTilemapPaintActive())
            {
                Entity selectedEntity = m_SceneHierarchyPanel.GetSelectedEntity();
                if (selectedEntity && selectedEntity.HasComponent<TilemapComponent>())
                    blockViewportSelectionPick = true;
            }

            if (m_ViewportHovered && (m_GizmoType == -1 || !ImGuizmo::IsOver()) && !Input::IsKeyPressed(Key::LeftAlt)
                && !Input::IsKeyPressed(Key::RightAlt)
                && m_SceneState == SceneState::Edit && !blockViewportSelectionPick)
            {
                Entity pickedEntity = m_HoveredEntity;
                if (pickedEntity && !m_EditorScene->Registry().valid(static_cast<entt::entity>(pickedEntity)))
                    pickedEntity = {};
                if (pickedEntity && pickedEntity.HasComponent<RectTransformComponent>())
                {
                    const glm::vec2 viewportSize = m_ViewportBounds[1] - m_ViewportBounds[0];
                    glm::vec2 viewportMouse = {Input::GetMouseX() - m_ViewportBounds[0].x,
                                              Input::GetMouseY() - m_ViewportBounds[0].y};
                    viewportMouse.y = viewportSize.y - viewportMouse.y;

                    const glm::vec3 worldPosition = TilemapEditorUtility::ViewportMouseToWorldOnPlane(
                            viewportMouse, viewportSize, m_EditorCamera.GetViewProjection(), 0.0f);
                    const bool insideDesignFrame =
                            m_EditorScene->IsWorldPositionInsideDesignFrame(glm::vec2(worldPosition));

                    // Scene UI 关闭时不点选 UI；设计框外也不选 UI。
                    if (!EditorSettings::Get().ShowSceneUserInterface || !insideDesignFrame)
                        pickedEntity = {};
                }

                m_SelectionDragPending = true;
                m_SelectionStart = {ImGui::GetMousePos().x, ImGui::GetMousePos().y};
                m_SelectionPressedEntity = pickedEntity;
            }
        }
        return false;
    }

    void EditorLayer::UpdateTilemapHoverFromInput()
    {
        if (m_SceneState != SceneState::Edit || !IsTilemapEditContextActive())
            return;

        Entity selectedEntity;
        Ref<TileMapData> mapData;
        const TransformComponent *transformComponent = nullptr;
        if (!TryGetTilemapPaintContext(selectedEntity, mapData, transformComponent))
            return;

        const glm::vec2 viewportSize = m_ViewportBounds[1] - m_ViewportBounds[0];
        if (viewportSize.x <= 1.0f || viewportSize.y <= 1.0f)
            return;

        glm::vec2 viewportMouse = {Input::GetMouseX() - m_ViewportBounds[0].x,
                                   Input::GetMouseY() - m_ViewportBounds[0].y};
        viewportMouse.y = viewportSize.y - viewportMouse.y;

        const glm::vec3 worldTranslation = m_EditorScene->GetEntityWorldTranslation(selectedEntity);
        const glm::vec3 worldPosition = TilemapEditorUtility::ViewportMouseToWorldOnPlane(
                viewportMouse, viewportSize, m_EditorCamera.GetViewProjection(), worldTranslation.z);

        const glm::mat4 inverseEntityTransform =
                glm::inverse(m_EditorScene->GetEntityWorldTransformMatrix(selectedEntity));
        const glm::vec3 localPosition = inverseEntityTransform * glm::vec4(worldPosition, 1.0f);

        m_TilemapHoveredTile =
                TilemapEditorUtility::LocalPositionToTileCoordinates(glm::vec2(localPosition), *mapData);
        m_TileMapEditorPanel.SetHoveredTileCoordinates(m_TilemapHoveredTile);
    }

    float EditorLayer::ResolvePrimaryCameraExposure()
    {
        if (!m_ActiveScene)
            return SceneColorResolvePass::DefaultExposure;

        Entity primaryCameraEntity = m_ActiveScene->GetPrimaryCameraEntity();
        if (!primaryCameraEntity || !primaryCameraEntity.HasComponent<CameraComponent>())
            return SceneColorResolvePass::DefaultExposure;

        return SceneColorResolvePass::ClampExposure(
                primaryCameraEntity.GetComponent<CameraComponent>().Exposure);
    }

    void EditorLayer::EnsureSceneDisplayFramebuffer(uint32_t width, uint32_t height)
    {
        if (!m_SceneDisplayFramebuffer)
        {
            FramebufferSpecification specification{width, height};
            specification.Attachments = {FramebufferFormat::RGBA8, FramebufferFormat::Depth};
            m_SceneDisplayFramebuffer = Framebuffer::Create(specification);
            return;
        }

        const FramebufferSpecification &specification = m_SceneDisplayFramebuffer->GetSpecification();
        if (specification.Width != width || specification.Height != height)
            m_SceneDisplayFramebuffer->Resize(width, height);
    }

    void EditorLayer::EnsureGameDisplayFramebuffer(uint32_t width, uint32_t height)
    {
        if (!m_GameDisplayFramebuffer)
        {
            FramebufferSpecification specification{width, height};
            specification.Attachments = {FramebufferFormat::RGBA8, FramebufferFormat::Depth};
            m_GameDisplayFramebuffer = Framebuffer::Create(specification);
            return;
        }

        const FramebufferSpecification &specification = m_GameDisplayFramebuffer->GetSpecification();
        if (specification.Width != width || specification.Height != height)
            m_GameDisplayFramebuffer->Resize(width, height);
    }

    std::vector<Entity> EditorLayer::FindEntitiesInRectangle(glm::vec2 minimum, glm::vec2 maximum)
    {
        std::vector<Entity> result;
        const glm::vec2 size = m_ViewportBounds[1] - m_ViewportBounds[0];
        const glm::mat4 viewProjection = m_EditorCamera.GetViewProjection();
        const glm::mat4 designToWorld = m_EditorScene->GetDesignToWorldMatrix();
        auto entities = m_EditorScene->GetAllEntitiesWith<TagComponent>();
        for (auto handle : entities)
        {
            Entity entity(handle, m_EditorScene.get());
            const bool rectangle = entity.HasComponent<RectTransformComponent>();
            if (rectangle ? !EditorSettings::Get().ShowSceneUserInterface || entity.HasComponent<CanvasComponent>()
                          : !entity.HasComponent<TransformComponent>())
                continue;
            glm::vec4 position = m_EditorScene->GetEntityWorldTransformMatrix(entity)[3];
            if (rectangle)
                position = designToWorld * position;
            const glm::vec4 clip = viewProjection * position;
            if (clip.w <= 0.0f || std::abs(clip.z) > clip.w || std::abs(clip.x) > clip.w || std::abs(clip.y) > clip.w)
                continue;
            const auto point = m_ViewportBounds[0] + size * (glm::vec2(clip.x, -clip.y) / clip.w * 0.5f + 0.5f);
            if (point.x >= minimum.x && point.y >= minimum.y && point.x <= maximum.x && point.y <= maximum.y)
                result.push_back(entity);
        }
        return result;
    }

    void EditorLayer::UpdateViewportSelection()
    {
        if (!m_SelectionDragPending)
            return;
        if (ImGuizmo::IsUsing() || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            m_SelectionDragPending = false;
            return;
        }
        const glm::vec2 mouse(ImGui::GetMousePos().x, ImGui::GetMousePos().y);
        const auto minimum = glm::min(mouse, m_SelectionStart);
        const auto maximum = glm::max(mouse, m_SelectionStart);
        const bool dragging = glm::distance(mouse, m_SelectionStart) >= ImGui::GetIO().MouseDragThreshold;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            if (dragging)
            {
                auto *drawing = ImGui::GetWindowDrawList();
                const ImVec2 first(minimum.x, minimum.y), last(maximum.x, maximum.y);
                drawing->AddRectFilled(first, last, ImGui::GetColorU32(ImGuiCol_HeaderActive, 0.22f));
                drawing->AddRect(first, last, ImGui::GetColorU32(ImGuiCol_HeaderActive));
            }
            return;
        }
        m_SelectionDragPending = false;
        if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            return;
        const auto &input = ImGui::GetIO();
        auto selection = input.KeyCtrl || input.KeyShift ? m_SceneHierarchyPanel.GetSelectedEntities()
                                                       : std::vector<Entity>{};
        if (dragging)
        {
            const auto enclosed = FindEntitiesInRectangle(minimum, maximum);
            selection.insert(selection.end(), enclosed.begin(), enclosed.end());
        }
        else if (m_SelectionPressedEntity)
        {
            auto found = std::find(selection.begin(), selection.end(), m_SelectionPressedEntity);
            if (found == selection.end())
                selection.push_back(m_SelectionPressedEntity);
            else if (input.KeyCtrl)
                selection.erase(found);
        }
        m_SceneHierarchyPanel.SetSelectedEntities(selection);
    }

    glm::mat4 EditorLayer::SelectionWorldMatrix(Entity entity)
    {
        const auto world = m_EditorScene->GetEntityWorldTransformMatrix(entity);
        if (!entity.HasComponent<RectTransformComponent>())
            return world;
        const auto rectangle = m_EditorScene->ResolveRectTransform(entity, float(m_GameTargetResolution.x),
                                                                  float(m_GameTargetResolution.y));
        return m_EditorScene->GetDesignToWorldMatrix() * world
                * glm::scale(glm::mat4(1.0f), glm::vec3(rectangle.Size, 1.0f));
    }

    void EditorLayer::ApplySelectionMatrix(Entity entity, const glm::mat4 &transform)
    {
        if (entity.HasComponent<TransformComponent>())
        {
            if (m_GizmoType == ImGuizmo::TRANSLATE)
            {
                const Entity parent = m_EditorScene->GetParentEntity(entity);
                const auto position = parent
                        ? glm::inverse(m_EditorScene->GetEntityWorldTransformMatrix(parent)) * transform[3]
                        : transform[3];
                entity.GetComponent<TransformComponent>().Position = glm::vec3(position);
            }
            else
                m_EditorScene->ApplyWorldMatrixAsLocalTransform(entity, transform);
            m_EditorScene->NotifyEntityLocalTransformChanged(entity);
            return;
        }
        const glm::mat4 designMatrixWithVisualScale =
                glm::inverse(m_EditorScene->GetDesignToWorldMatrix()) * transform;

        Entity parentEntity = m_EditorScene->GetParentEntity(entity);
        const glm::mat4 parentWorldMatrix =
                parentEntity ? m_EditorScene->GetEntityWorldTransformMatrix(parentEntity)
                             : glm::mat4(1.0f);
        const glm::mat4 localMatrixWithVisualScale =
                glm::inverse(parentWorldMatrix) * designMatrixWithVisualScale;

        glm::vec3 translation{};
        glm::vec3 rotation{};
        glm::vec3 scale{};
        Math::DecomposeTransform(localMatrixWithVisualScale, translation, rotation, scale);

        auto& userInterfaceTransform =
                entity.GetComponent<RectTransformComponent>();
        userInterfaceTransform.RotationRadians = rotation.z;

        float sizeScaleX = std::abs(scale.x);
        float sizeScaleY = std::abs(scale.y);
        glm::vec2 parentRectSize(0.0f);
        Entity parentRectEntity = m_EditorScene->GetParentEntity(entity);
        if (parentRectEntity)
        {
            const Scene::ResolvedRectTransform parentResolvedRectTransform =
                    m_EditorScene->ResolveRectTransform(
                            parentRectEntity,
                            static_cast<float>(m_GameTargetResolution.x),
                            static_cast<float>(m_GameTargetResolution.y));
            parentRectSize = parentResolvedRectTransform.Size;
        }
        const glm::vec2 anchorRange =
                userInterfaceTransform.AnchorMaximum
                - userInterfaceTransform.AnchorMinimum;
        const glm::vec2 stretchedSize = parentRectSize * anchorRange;
        const glm::vec2 manipulatedRectSize(
                std::max(0.01f, sizeScaleX),
                std::max(0.01f, sizeScaleY));
        userInterfaceTransform.SizeDelta =
                manipulatedRectSize - stretchedSize;

        const glm::vec2 anchorReference =
                -parentRectSize * 0.5f
                + parentRectSize
                          * (userInterfaceTransform.AnchorMinimum
                             + anchorRange * userInterfaceTransform.Pivot);
        userInterfaceTransform.AnchoredPosition =
                glm::vec2(translation)
                - (glm::vec2(0.5f) - userInterfaceTransform.Pivot)
                          * manipulatedRectSize
                - anchorReference;
        m_EditorScene->NotifyEntityLocalTransformChanged(entity);
    }

    void EditorLayer::DrawSelectionTransform(Entity active)
    {
        if (active.HasComponent<CanvasComponent>() || (!active.HasComponent<TransformComponent>()
            && !active.HasComponent<RectTransformComponent>()))
            return;
        auto roots = m_SceneHierarchyPanel.GetSelectedEntities(true);
        if (roots.empty())
            return;
        const bool includesLayout = std::any_of(roots.begin(), roots.end(), [](Entity entity)
        {
            return entity.HasComponent<RectTransformComponent>();
        });
        const bool planar = includesLayout || Project::GetConfig().Is2D;
        if (!m_GizmoTransformCaptureActive)
        {
            m_CurrentPivot = SelectionWorldMatrix(active);
            glm::vec3 minimum(m_CurrentPivot[3]), maximum(minimum);
            for (Entity entity : roots)
            {
                if (entity.HasComponent<CanvasComponent>()
                    || (!entity.HasComponent<RectTransformComponent>() && !entity.HasComponent<TransformComponent>()))
                    return;
                Entity parent = m_EditorScene->GetParentEntity(entity);
                if (parent && std::abs(glm::determinant(m_EditorScene->GetEntityWorldTransformMatrix(parent))) < 1.0e-8f)
                    return;
                const glm::vec3 position(SelectionWorldMatrix(entity)[3]);
                minimum = glm::min(minimum, position);
                maximum = glm::max(maximum, position);
            }
            if (m_UseSelectionCenter)
                m_CurrentPivot[3] = glm::vec4((minimum + maximum) * 0.5f, 1.0f);
            if (std::abs(glm::determinant(m_CurrentPivot)) < 1.0e-10f)
                m_CurrentPivot = glm::translate(glm::mat4(1.0f), glm::vec3(m_CurrentPivot[3]));
        }

        ImGuizmo::SetOrthographic(planar);
        ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(m_ViewportBounds[0].x, m_ViewportBounds[0].y, m_ViewportSize.x, m_ViewportSize.y);
        auto operation = static_cast<ImGuizmo::OPERATION>(m_GizmoType);
        if (planar)
        {
            if (operation == ImGuizmo::TRANSLATE)
                operation = ImGuizmo::TRANSLATE_X | ImGuizmo::TRANSLATE_Y;
            else if (operation == ImGuizmo::ROTATE)
                operation = ImGuizmo::ROTATE_Z;
            else if (operation == ImGuizmo::SCALE)
                operation = ImGuizmo::SCALE_X | ImGuizmo::SCALE_Y;
        }
        const auto mode = m_UseWorldCoordinates && !includesLayout && m_GizmoType != ImGuizmo::SCALE
                ? ImGuizmo::WORLD : ImGuizmo::LOCAL;
        const float step = m_GizmoType == ImGuizmo::ROTATE ? m_RotationStep
                : m_GizmoType == ImGuizmo::SCALE ? m_ScaleStep : m_TranslationStep;
        float steps[] = {step, step, step};
        const glm::mat4 previous = m_CurrentPivot;
        if (m_ViewportHovered || ImGuizmo::IsUsing() || !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            ImGuizmo::Manipulate(glm::value_ptr(m_EditorCamera.GetViewMatrix()), glm::value_ptr(m_EditorCamera.GetProjection()),
                    operation, mode, glm::value_ptr(m_CurrentPivot), nullptr,
                    m_SnappingEnabled || ImGui::GetIO().KeyCtrl ? steps : nullptr);
        if (!ImGuizmo::IsUsing())
        {
            FinishSelectionTransform();
            return;
        }
        m_SelectionDragPending = false;
        if (!m_GizmoTransformCaptureActive)
        {
            m_GizmoTransformCaptureActive = true;
            m_CopyOnDrag = ImGui::GetIO().KeyAlt;
            m_StartPivot = previous;
        }
        if (previous == m_CurrentPivot || (m_CopyOnDrag && !m_DragChanged && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)))
            return;
        if (!m_DragChanged)
        {
            if (m_CopyOnDrag)
            {
                if (!DuplicateSelection())
                    return;
                roots = m_SceneHierarchyPanel.GetSelectedEntities(true);
            }
            for (Entity entity : roots)
            {
                SelectionTransform target;
                target.Identifier = entity.GetUUID();
                target.World = SelectionWorldMatrix(entity);
                target.UserInterface = entity.HasComponent<RectTransformComponent>();
                if (target.UserInterface)
                    target.Layout = entity.GetComponent<RectTransformComponent>();
                else
                    target.Transform = entity.GetComponent<TransformComponent>();
                m_TransformTargets.push_back(target);
            }
            m_DragChanged = true;
        }
        // 每一帧都从拖动起点计算，避免反复分解旋转和缩放产生累积误差。
        const glm::mat4 delta = m_CurrentPivot * glm::inverse(m_StartPivot);
        for (const auto &target : m_TransformTargets)
            if (Entity entity = m_EditorScene->GetEntityByUUID(target.Identifier))
                ApplySelectionMatrix(entity, delta * target.World);
    }

    void EditorLayer::FinishSelectionTransform()
    {
        if (!m_GizmoTransformCaptureActive)
            return;
        if (m_DragChanged && m_CopyOnDrag)
            RecordDuplication();
        else if (m_DragChanged)
        {
            auto group = CreateScope<EditorCommandGroup>();
            bool changed = false;
            for (const auto &target : m_TransformTargets)
            {
                Entity entity = m_EditorScene->GetEntityByUUID(target.Identifier);
                if (!entity)
                    continue;
                if (target.UserInterface)
                {
                    const auto &after = entity.GetComponent<RectTransformComponent>();
                    if (target.Layout.AnchoredPosition == after.AnchoredPosition
                        && target.Layout.SizeDelta == after.SizeDelta && target.Layout.RotationRadians == after.RotationRadians)
                        continue;
                    group->Add(CreateScope<ModifyRectTransformCommand>(m_EditorScene, target.Identifier, target.Layout, after));
                }
                else
                {
                    const auto &after = entity.GetComponent<TransformComponent>();
                    if (target.Transform.Position == after.Position && target.Transform.Rotation == after.Rotation
                        && target.Transform.Scale == after.Scale)
                        continue;
                    group->Add(CreateScope<ModifyTransformCommand>(m_EditorScene, target.Identifier, target.Transform, after));
                }
                changed = true;
            }
            if (changed)
            {
                group->Description = "Transform Selection";
                m_CommandHistory.Execute(std::move(group));
            }
        }
        m_TransformTargets.clear();
        m_GizmoTransformCaptureActive = false;
        m_DragChanged = false;
        m_CopyOnDrag = false;
    }

    void EditorLayer::AlignCameraToView(Entity selectedEntity)
    {
        if (!selectedEntity || !m_EditorScene->Registry().valid(static_cast<entt::entity>(selectedEntity))
            || !selectedEntity.HasComponent<CameraComponent>() || !selectedEntity.HasComponent<TransformComponent>())
            return;
        const auto before = selectedEntity.GetComponent<TransformComponent>();
        Entity parent = m_EditorScene->GetParentEntity(selectedEntity);
        if (parent && std::abs(glm::determinant(m_EditorScene->GetEntityWorldTransformMatrix(parent))) < 1.0e-8f)
            return;
        auto &after = selectedEntity.GetComponent<TransformComponent>();
        if (parent)
        {
            m_EditorScene->ApplyWorldMatrixAsLocalTransform(selectedEntity, glm::inverse(m_EditorCamera.GetViewMatrix()));
            after.Scale = before.Scale;
        }
        else
        {
            after.Position = m_EditorCamera.GetPosition();
            after.Rotation = {-m_EditorCamera.GetPitch(), -m_EditorCamera.GetYaw(), 0.0f};
        }
        if (before.Position != after.Position || before.Rotation != after.Rotation)
            m_CommandHistory.Execute(CreateScope<ModifyTransformCommand>(
                    m_EditorScene, selectedEntity.GetUUID(), before, after));
    }

    void EditorLayer::FocusSelection(Entity selectedEntity)
    {
        if (!selectedEntity || !m_EditorScene->Registry().valid(static_cast<entt::entity>(selectedEntity)))
            return;
        glm::mat4 world = m_EditorScene->GetEntityWorldTransformMatrix(selectedEntity);
        glm::vec3 center(0.0f);
        glm::vec3 extent(0.5f);
        if (selectedEntity.HasComponent<RectTransformComponent>())
        {
            const auto rectangle = m_EditorScene->ResolveRectTransform(
                    selectedEntity, float(m_GameTargetResolution.x), float(m_GameTargetResolution.y));
            world = m_EditorScene->GetDesignToWorldMatrix() * world;
            extent = glm::vec3(rectangle.Size * 0.5f, 0.0f);
        }
        else if (selectedEntity.HasComponent<MeshComponent>())
        {
            const auto &mesh = selectedEntity.GetComponent<MeshComponent>();
            auto assets = ResourceSystem::GetAssetManager();
            if (assets && mesh.Source == MeshComponent::MeshSource::Asset && mesh.MeshAssetHandle != 0)
            {
                auto asset = assets->GetAsset(mesh.MeshAssetHandle);
                if (asset && asset->GetType() == AssetType::Mesh)
                {
                    const auto &vertices = std::static_pointer_cast<MeshAsset>(asset)->Vertices;
                    if (!vertices.empty())
                    {
                        glm::vec3 minimum = vertices.front().Position;
                        glm::vec3 maximum = minimum;
                        for (const auto &vertex : vertices)
                        {
                            minimum = glm::min(minimum, vertex.Position);
                            maximum = glm::max(maximum, vertex.Position);
                        }
                        center = (minimum + maximum) * 0.5f;
                        extent = (maximum - minimum) * 0.5f;
                    }
                }
            }
        }
        else if (selectedEntity.HasComponent<SpriteRendererComponent>())
            extent.z = 0.0f;

        // 父级非均匀缩放可能引入剪切，按实际变换后的角点确定半径。
        float radius = 0.1f;
        for (int horizontal : {-1, 1})
            for (int vertical : {-1, 1})
                radius = std::max(radius, glm::length(glm::mat3(world)
                        * (extent * glm::vec3(horizontal, vertical, 1))));
        m_EditorCamera.Focus(glm::vec3(world * glm::vec4(center, 1.0f)), radius);
    }

    void EditorLayer::RenderCameraPreview()
    {
        m_PreviewCamera = {};
        if (!m_ShowCameraPreview || !m_SceneViewportVisible || m_SceneState != SceneState::Edit
            || !m_EditorScene || m_ViewportSize.x < 320 || m_ViewportSize.y < 260)
            return;
        Entity selected = m_SceneHierarchyPanel.GetSelectedEntity();
        if (!selected || !m_EditorScene->Registry().valid(static_cast<entt::entity>(selected))
            || !selected.HasComponent<CameraComponent>() || !selected.HasComponent<TransformComponent>())
            return;

        const auto &component = selected.GetComponent<CameraComponent>();
        SceneCamera camera = component.Camera;
        if (!component.FixedAspectRatio)
            camera.SetViewportSize(m_GameTargetResolution.x, m_GameTargetResolution.y);
        const auto &projection = camera.GetProjection();
        const float aspect = std::abs(projection[1][1] / projection[0][0]);
        if (!std::isfinite(aspect) || aspect <= 0.0f)
            return;
        const float availableWidth = std::min(360.0f, m_ViewportSize.x * 0.3f);
        const float availableHeight = std::min(240.0f, m_ViewportSize.y * 0.3f);
        const uint32_t width = uint32_t(std::min(availableWidth, availableHeight * aspect));
        const uint32_t height = uint32_t(std::min(availableHeight, availableWidth / aspect));
        if (width < 48 || height < 32)
            return;

        auto prepare = [width, height](Ref<Framebuffer> &target, FramebufferFormat format)
        {
            if (!target)
            {
                FramebufferSpecification specification{width, height};
                specification.Attachments = {format, FramebufferFormat::Depth};
                target = Framebuffer::Create(specification);
            }
            else if (target->GetSpecification().Width != width || target->GetSpecification().Height != height)
                target->Resize(width, height);
        };
        prepare(m_CameraPreviewDisplay, FramebufferFormat::RGBA8);

        // 主相机复用叠加屏幕 UI 前的 HDR 画面，避免重复绘制场景和阴影。
        const bool reuseGameView = m_GameViewHasValidPrimaryCamera && selected == m_EditorScene->GetPrimaryCameraEntity();
        if (!reuseGameView)
        {
            prepare(m_CameraPreviewFramebuffer, FramebufferFormat::RGBA16F);
            m_CameraPreviewFramebuffer->Bind();
            RenderCommand::SetClearColor(camera.GetBackgroundColor());
            RenderCommand::Clear();
            SceneRenderer::RenderGameWorld(*m_EditorScene, camera, m_EditorScene->GetEntityWorldTransformMatrix(selected));
            m_CameraPreviewFramebuffer->Unbind();
        }
        m_CameraPreviewDisplay->Bind();
        SceneColorResolvePass::Resolve(reuseGameView ? m_GameFramebuffer : m_CameraPreviewFramebuffer,
                SceneColorResolvePass::ClampExposure(component.Exposure),
                SceneColorResolvePass::SelectEncoding(Project::GetActive() && Project::GetConfig().Is2D,
                        camera.GetProjectionType() == SceneCamera::ProjectionType::Orthographic));
        m_CameraPreviewDisplay->Unbind();
        m_PreviewCamera = selected;
    }

    void EditorLayer::DrawCameraPreview(float margin)
    {
        if (!m_ShowCameraPreview || !m_PreviewCamera || m_SceneState != SceneState::Edit
            || m_SceneHierarchyPanel.GetSelectedEntity() != m_PreviewCamera || !m_EditorScene
            || !m_EditorScene->Registry().valid(static_cast<entt::entity>(m_PreviewCamera)))
            return;
        const auto &specification = m_CameraPreviewDisplay->GetSpecification();
        const float header = ImGui::GetFrameHeight();
        const ImVec2 dimensions(float(specification.Width), float(specification.Height) + header);
        if (dimensions.x + margin * 2 > m_ViewportSize.x || dimensions.y + margin * 3 + header * 5 > m_ViewportSize.y)
            return;
        ImGui::SetCursorScreenPos(ImVec2(m_ViewportBounds[1].x - dimensions.x - margin,
                                         m_ViewportBounds[1].y - dimensions.y - margin));
        if (ImGui::BeginChild("##CameraPreview", dimensions, ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        {
            ImGui::SetCursorPos(ImVec2(margin, (header - ImGui::GetFontSize()) * 0.5f));
            ImGui::TextUnformatted(m_PreviewCamera.GetName().c_str());
            ImGui::SetCursorPos(ImVec2(0, header));
            ImGui::Image(reinterpret_cast<void *>(uint64_t(m_CameraPreviewDisplay->GetColorAttachmentRendererID())),
                         ImVec2(dimensions.x, dimensions.y - header), ImVec2(0, 1), ImVec2(1, 0));
        }
        ImGui::EndChild();
    }

    void EditorLayer::DrawAxisNavigator(float size, float margin)
    {
        const float side = 3.8f * size;
        ImGui::SetCursorScreenPos(ImVec2(m_ViewportBounds[1].x - side - margin,
                                         m_ViewportBounds[0].y + size + 4 + margin * 2));
        if (ImGui::BeginChild("##AxisNavigator", ImVec2(side, side), ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar
                                      | ImGuiWindowFlags_NoScrollWithMouse))
        {
            ImGui::InvisibleButton("##ViewDirection", ImVec2(side, side));
            const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
            const float radius = size * 0.45f;
            const float arm = side * 0.5f - radius - 3;
            const ImU32 colors[] = {IM_COL32(241, 105, 111, 255), IM_COL32(127, 206, 114, 255),
                                    IM_COL32(100, 168, 249, 255)};
            constexpr const char *labels[] = {"X", "Y", "Z"};
            struct Endpoint
            {
                ImVec2 Position;
                float Depth;
                int Axis;
                int Sign;
            };
            std::array<Endpoint, 6> endpoints;
            const glm::mat3 view(m_EditorCamera.GetViewMatrix());
            for (int index = 0; index < 6; ++index)
            {
                const int sign = index < 3 ? 1 : -1;
                const int axis = index % 3;
                const glm::vec3 direction = view[axis] * float(sign);
                endpoints[index] = {{center.x + direction.x * arm, center.y - direction.y * arm},
                                    direction.z, axis, sign};
            }
            std::sort(endpoints.begin(), endpoints.end(), [](const Endpoint &first, const Endpoint &second)
            {
                return first.Depth < second.Depth;
            });

            ImDrawList *drawing = ImGui::GetWindowDrawList();
            const Endpoint *hovered = nullptr;
            const auto mouse = ImGui::GetMousePos();
            for (const auto &point : endpoints)
            {
                const float horizontal = mouse.x - point.Position.x;
                const float vertical = mouse.y - point.Position.y;
                if (ImGui::IsItemHovered() && horizontal * horizontal + vertical * vertical <= radius * radius)
                    hovered = &point;
                drawing->AddLine(center, point.Position, colors[point.Axis], point.Sign > 0 ? 2.0f : 1.0f);
            }
            for (const auto &point : endpoints)
            {
                const bool highlighted = hovered == &point;
                const float dot = point.Sign > 0 || highlighted ? radius : radius * 0.57f;
                const auto ink = IM_COL32(32, 36, 41, 235);
                drawing->AddCircleFilled(point.Position, dot, point.Sign > 0 ? colors[point.Axis] : ink);
                drawing->AddCircle(point.Position, dot, highlighted ? IM_COL32_WHITE
                        : point.Sign > 0 ? ink : colors[point.Axis], 0, 1.5f);
                if (point.Sign > 0 || highlighted)
                {
                    const char *label = labels[point.Axis];
                    const ImVec2 text = ImGui::CalcTextSize(label);
                    drawing->AddText(ImVec2(point.Position.x - text.x * 0.5f, point.Position.y - text.y * 0.5f),
                                     point.Sign > 0 ? ink : colors[point.Axis], label);
                }
            }
            if (hovered)
            {
                // 正对坐标轴时两个端点重合，点击中心切换到背面。
                const int sign = hovered->Depth > 0.9999f ? -hovered->Sign : hovered->Sign;
                const int axis = hovered->Axis;
                ImGui::SetTooltip("View from %c%s", sign > 0 ? '+' : '-', labels[axis]);
                if (ImGui::IsItemClicked())
                {
                    const float pitch = axis == 1 ? glm::radians(90.0f * sign) : 0.0f;
                    const float yaw = axis == 0 ? glm::radians(-90.0f * sign)
                            : axis == 2 && sign < 0 ? glm::radians(180.0f) : 0.0f;
                    m_EditorCamera.SetViewAngles(pitch, yaw);
                }
            }
        }
        ImGui::EndChild();
    }

    void EditorLayer::DrawViewportTools()
    {
        const float size = ImGui::GetFrameHeight();
        const float margin = size * 0.32f;
        const float labelWidth = std::max(ImGui::CalcTextSize("World").x, ImGui::CalcTextSize("Center").x)
                + ImGui::GetStyle().FramePadding.x * 2;
        const bool expanded = m_ViewportSize.x >= 3 * labelWidth + 2 * size + 12 + margin * 2;
        const ImVec2 dimensions(2.0f * size + 6.0f + (expanded ? 3 * labelWidth + 6 : 0), size + 4.0f);
        if (m_ViewportSize.x < dimensions.x + margin || m_ViewportSize.y < dimensions.y + margin)
            return;

        // 独立子窗口让视口拾取、地图笔刷和变换工具避开按钮区域。
        ImGui::SetCursorScreenPos(ImVec2(m_ViewportBounds[1].x - dimensions.x - margin,
                                         m_ViewportBounds[0].y + margin));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2, 2));
        ImGui::SetNextWindowBgAlpha(0.94f);
        const bool visible = ImGui::BeginChild("##ViewportTools", dimensions,
                ImGuiChildFlags_AlwaysUseWindowPadding,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar(2);
        if (visible)
        {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const float unit = size / 24.0f;
            const float stroke = 1.5f * unit;
            auto button = [size](const char* identifier, bool selected, const char* tooltip)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, selected
                        ? ImGui::GetStyle().Colors[ImGuiCol_HeaderActive] : ImVec4(0, 0, 0, 0));
                const bool clicked = ImGui::Button(identifier, ImVec2(size, size));
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                    ImGui::SetTooltip("%s", tooltip);
                return clicked;
            };

            if (expanded)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                if (ImGui::Button(m_UseWorldCoordinates ? "World###Space" : "Local###Space", ImVec2(labelWidth, size)))
                    m_UseWorldCoordinates = !m_UseWorldCoordinates;
                ImGui::SetItemTooltip("Switch move and rotation axes. Scaling and UI use local axes.");
                ImGui::SameLine(0, 2);
                if (ImGui::Button(m_UseSelectionCenter ? "Center###Pivot" : "Pivot###Pivot", ImVec2(labelWidth, size)))
                    m_UseSelectionCenter = !m_UseSelectionCenter;
                ImGui::SetItemTooltip("Transform around the active entity or the center of the selection.");
                ImGui::SameLine(0, 2);
                if (m_SnappingEnabled)
                    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_HeaderActive]);
                const bool toggleSnap = ImGui::Button("Snap", ImVec2(labelWidth, size));
                ImGui::PopStyleColor(m_SnappingEnabled ? 2 : 1);
                if (toggleSnap)
                    m_SnappingEnabled = !m_SnappingEnabled;
                ImGui::SetItemTooltip("Hold Ctrl for temporary snapping. Adjust steps in viewport settings.");
                ImGui::SameLine(0, 2);
            }
            if (button("##Grid", EditorSettings::Get().ShowGrid, EditorSettings::Get().ShowGrid ? "Hide grid" : "Show grid"))
                EditorSettings::Get().ShowGrid = !EditorSettings::Get().ShowGrid;
            const ImVec2 grid = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
            const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
            for (int index = -1; index <= 1; ++index)
            {
                const float offset = index * 6.0f * unit;
                drawList->AddLine(ImVec2(grid.x + offset, grid.y - 6 * unit),
                                  ImVec2(grid.x + offset, grid.y + 6 * unit), color, stroke);
                drawList->AddLine(ImVec2(grid.x - 6 * unit, grid.y + offset),
                                  ImVec2(grid.x + 6 * unit, grid.y + offset), color, stroke);
            }

            ImGui::SameLine(0, 2);
            constexpr const char* settingsPopup = "##ViewportSettings";
            if (button("##Settings", ImGui::IsPopupOpen(settingsPopup), "Viewport settings"))
                ImGui::OpenPopup(settingsPopup);
            const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
            for (int index = 0; index < 32; ++index)
            {
                const float angle = (index - 0.5f) * IM_PI / 16.0f;
                const float radius = (index % 4 < 2 ? 8.0f : 6.0f) * unit;
                drawList->PathLineTo(ImVec2(center.x + radius * std::cos(angle),
                                             center.y + radius * std::sin(angle)));
            }
            drawList->PathStroke(color, ImDrawFlags_Closed, stroke);
            drawList->AddCircle(center, 2.5f * unit, color, 0, stroke);

            ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + 6),
                                    ImGuiCond_Appearing, ImVec2(1, 0));
            if (ImGui::BeginPopup(settingsPopup))
            {
                if (ImGui::BeginMenu("Stats"))
                {
                    DrawStatisticsMenu(m_SceneStatistics);
                    ImGui::EndMenu();
                }
                ImGui::SeparatorText("Gizmos");
                ImGui::Checkbox("Physics colliders", &EditorSettings::Get().ShowPhysicsColliders);
                ImGui::Checkbox("Selected light", &m_ShowLightGizmos);
                ImGui::Checkbox("Selected camera", &m_ShowCameraGizmos);
                ImGui::Checkbox("Camera preview", &m_ShowCameraPreview);
                if (!expanded)
                {
                    ImGui::Checkbox("World axes", &m_UseWorldCoordinates);
                    ImGui::Checkbox("Selection center", &m_UseSelectionCenter);
                }
                ImGui::SeparatorText("Snapping");
                ImGui::Checkbox("Always snap", &m_SnappingEnabled);
                ImGui::PushItemWidth(size * 4);
                ImGui::DragFloat("Move", &m_TranslationStep, 0.01f, 0.001f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::DragFloat("Rotate", &m_RotationStep, 0.5f, 0.1f, 180.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                ImGui::DragFloat("Scale", &m_ScaleStep, 0.01f, 0.001f, 100.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::PopItemWidth();
                ImGui::EndPopup();
            }
        }
        ImGui::EndChild();
        if (!m_EditorCamera.IsOrthographicProjection() && m_ViewportSize.y > 6 * size && m_ViewportSize.x > 5 * size)
            DrawAxisNavigator(size, margin);
        DrawCameraPreview(margin);
    }

    void EditorLayer::OnOverlayRender()
    {
        if (m_SceneState == SceneState::Edit)
            UpdateTilemapHoverFromInput();

        if (m_SceneState == SceneState::Play)
        {
            Entity camera = m_ActiveScene->GetPrimaryCameraEntity();
            if (!camera)
                return;

            Renderer2D::BeginScene(camera.GetComponent<CameraComponent>().Camera,
                                   m_ActiveScene->GetEntityWorldTransformMatrix(camera));
        }
        else
        {
            Renderer2D::BeginScene(m_EditorCamera);
        }

        if (EditorSettings::Get().ShowGrid)
        {
            bool is2D = false;
            if (Project::GetActive())
                 is2D = Project::GetActive()->GetConfig().Is2D;

            if (m_SceneState == SceneState::Play)
            {
               // Scene::OnUpdateRuntime calls RenderScene calls DrawGrid. 
               // Do we need to draw it again? Probably not. 
               // But if we do, it should be correct.
            }
            else
            {
                const bool usePerspectiveGridPlaneRotation =
                    is2D && !m_EditorCamera.IsOrthographicProjection();
                Renderer3D::DrawGrid(m_EditorCamera, usePerspectiveGridPlaneRotation);
            }
        }

        if (EditorSettings::Get().ShowPhysicsColliders)
        {
            // Box Colliders
            {
                auto view = m_ActiveScene->GetAllEntitiesWith<TransformComponent, BoxCollider2DComponent>();
                view.each(
                        [&](auto entity, auto &tc, auto &bc2d)
                        {
                            glm::vec3 translation = tc.Position + glm::vec3(bc2d.Offset, 0.001f);
                            glm::vec3 scale = tc.Scale * glm::vec3(bc2d.Size, 1.0f);

                            glm::mat4 transform =
                                    glm::translate(glm::mat4(1.0f), translation) 
                                * glm::rotate(glm::mat4(1.0f),tc.Rotation.z,glm::vec3(0.0f,0.0f,1.0f))
                                * glm::translate(glm::mat4(1.0f),glm::vec3(bc2d.Offset,0.001f))
                                * glm::scale(glm::mat4(1.0f), scale);

                            Renderer2D::DrawRect(transform, glm::vec4(0, 1, 0, 1));
                        });
            }

            // Circle Colliders
            {
                auto view = m_ActiveScene->GetAllEntitiesWith<TransformComponent, CircleCollider2DComponent>();
                view.each(
                        [&](auto entity, auto &tc, auto &cc2d)
                        {
                            glm::vec3 translation = tc.Position + glm::vec3(cc2d.Offset, 0.001f);
                            glm::vec3 scale = tc.Scale * glm::vec3(cc2d.Radius * 2.0f);

                            glm::mat4 transform =
                                    glm::translate(glm::mat4(1.0f), translation) * glm::scale(glm::mat4(1.0f), scale);

                            Renderer2D::DrawCircle(transform, glm::vec4(0, 1, 0, 1), 0.01f);
                        });
            }

            {
                auto assetManager = ResourceSystem::GetAssetManager();
                auto view = m_ActiveScene->GetAllEntitiesWith<TransformComponent, TilemapComponent,
                                                               TilemapCollider2DComponent>();
                view.each([&](auto entityHandle, auto& transformComponent,
                              auto& tilemapComponent, auto& tilemapColliderComponent)
                {
                    if (!tilemapColliderComponent.Enabled || tilemapComponent.TileMapHandle == 0
                        || !assetManager)
                        return;

                    Ref<TileMapData> mapData = std::static_pointer_cast<TileMapData>(
                            assetManager->GetAsset(tilemapComponent.TileMapHandle));
                    if (!mapData)
                        return;

                    Ref<TileSet> tileSet;
                    if (mapData->GetTileSetHandle() != 0)
                    {
                        tileSet = std::static_pointer_cast<TileSet>(
                                assetManager->GetAsset(mapData->GetTileSetHandle()));
                    }

                    const float cellSize = mapData->GetCellSize();
                    if (cellSize <= 0.0f)
                        return;

                    Entity sceneEntity = {entityHandle, m_ActiveScene.get()};
                    const glm::mat4 entityTransform =
                            m_ActiveScene->GetEntityWorldTransformMatrix(sceneEntity);
                    const glm::vec3 worldScale = m_ActiveScene->GetEntityWorldScale(sceneEntity);
                    const glm::vec4 colliderColor = {0.0f, 1.0f, 0.0f, 1.0f};

                    mapData->ForEachTile([&](int32_t tileX, int32_t tileY, uint16_t tileIdentifier)
                    {
                        if (!tileSet
                            || !TilemapColliderBuilder::ShouldCellCollide(tileIdentifier, *tileSet))
                            return;

                        const glm::vec2 tileCenter =
                                TileMapCoordinateUtility::TileLocalCenter(tileX, tileY, cellSize);
                        glm::mat4 colliderTransform = entityTransform
                                * glm::translate(glm::mat4(1.0f), glm::vec3(tileCenter.x, tileCenter.y, 0.001f))
                                * glm::scale(glm::mat4(1.0f),
                                             glm::vec3(cellSize * worldScale.x,
                                                       cellSize * worldScale.y, 1.0f));
                        Renderer2D::DrawRect(colliderTransform, colliderColor);
                    });
                });
            }
        }
        if (m_SceneState == SceneState::Edit)
        {
            if (Entity active = m_SceneHierarchyPanel.GetSelectedEntity())
                DrawSelectionGizmos(active);

            DrawTilemapEditOverlay();
        }

        Renderer2D::EndScene();

        if (m_SceneState != SceneState::Edit || !EditorSettings::Get().ShowSceneUserInterface)
            return;

        bool drawingLayout = false;
        const Entity active = m_SceneHierarchyPanel.GetSelectedEntity();
        for (Entity entity : m_SceneHierarchyPanel.GetSelectedEntities())
        {
            if (!entity.HasComponent<RectTransformComponent>() || entity.HasComponent<CanvasComponent>()
                || !m_EditorScene->IsEntityUnderCanvas(entity))
                continue;
            if (!drawingLayout)
            {
                Renderer2D::BeginScene(m_EditorCamera);
                drawingLayout = true;
            }
            const auto rectangle = m_EditorScene->ResolveRectTransform(
                    entity, float(m_GameTargetResolution.x), float(m_GameTargetResolution.y));
            const auto transform = m_EditorScene->GetDesignToWorldMatrix() * rectangle.WorldTransform
                    * glm::scale(glm::mat4(1.0f), glm::vec3(rectangle.Size, 1.0f));
            Renderer2D::DrawRect(transform, entity == active ? glm::vec4(1.0f, 0.68f, 0.24f, 1.0f)
                                                             : glm::vec4(0.83f, 0.51f, 0.20f, 0.85f));
        }
        if (drawingLayout)
            Renderer2D::EndScene();
    }

    void EditorLayer::DrawSelectionGizmos(Entity selectedEntity)
    {
        if (!selectedEntity || !selectedEntity.HasComponent<TransformComponent>())
            return;

        if (m_ShowLightGizmos && selectedEntity.HasComponent<LightComponent>())
            DrawLightGizmo(selectedEntity);

        if (m_ShowCameraGizmos && selectedEntity.HasComponent<CameraComponent>())
            DrawCameraGizmo(selectedEntity);
    }

    void EditorLayer::DrawBillboardIcon(const Ref<Texture2D> &iconTexture, const glm::vec3 &worldPosition,
                                        float worldSize, const glm::vec4 &tintColor)
    {
        if (!iconTexture)
            return;

        const glm::mat4 billboardTransform = glm::translate(glm::mat4(1.0f), worldPosition)
                * glm::toMat4(m_EditorCamera.GetOrientation())
                * glm::scale(glm::mat4(1.0f), glm::vec3(worldSize, worldSize, 1.0f));
        Renderer2D::DrawQuad(billboardTransform, iconTexture, 1.0f, tintColor);
    }

    void EditorLayer::DrawLightGizmo(Entity lightEntity)
    {
        const glm::mat4 worldTransform = m_EditorScene->GetEntityWorldTransformMatrix(lightEntity);
        const glm::vec3 lightPosition = glm::vec3(worldTransform[3]);
        const LightComponent &light = lightEntity.GetComponent<LightComponent>();
        const glm::vec4 gizmoColor = light.Enabled
                ? glm::vec4(glm::vec3(light.Color), 1.0f)
                : glm::vec4(0.55f, 0.55f, 0.55f, 1.0f);

        // Keep the icon roughly screen-sized so it stays usable at any camera distance.
        const float distanceToCamera = glm::length(m_EditorCamera.GetPosition() - lightPosition);
        const float gizmoWorldSize = std::clamp(distanceToCamera * 0.06f, 0.2f, 3.0f);
        DrawBillboardIcon(m_IconLightGizmo, lightPosition, gizmoWorldSize,
                          light.Enabled ? glm::vec4(1.0f) : glm::vec4(0.6f, 0.6f, 0.6f, 0.6f));

        if (light.Type == LightType::Point)
        {
            constexpr float FullCircleRadians = 6.283185307179586f;
            constexpr uint32_t RingSegmentCount = 48;
            const float ringRadius = std::max(light.Range, 0.01f);

            const auto drawAxisAlignedRing = [&](const glm::vec3 &axisA, const glm::vec3 &axisB)
            {
                glm::vec3 previousPoint =
                        lightPosition + axisA * ringRadius;
                for (uint32_t segmentIndex = 1; segmentIndex <= RingSegmentCount; ++segmentIndex)
                {
                    const float angleRadians = FullCircleRadians
                            * static_cast<float>(segmentIndex) / static_cast<float>(RingSegmentCount);
                    const glm::vec3 currentPoint = lightPosition
                            + axisA * (std::cos(angleRadians) * ringRadius)
                            + axisB * (std::sin(angleRadians) * ringRadius);
                    Renderer2D::DrawLine(previousPoint, currentPoint, gizmoColor);
                    previousPoint = currentPoint;
                }
            };

            drawAxisAlignedRing(glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            drawAxisAlignedRing(glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
            drawAxisAlignedRing(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
            return;
        }

        glm::vec3 lightTravelDirection = -glm::vec3(worldTransform[2]);
        if (glm::dot(lightTravelDirection, lightTravelDirection) < 1e-8f)
            lightTravelDirection = glm::vec3(0.0f, -1.0f, 0.0f);
        lightTravelDirection = glm::normalize(lightTravelDirection);

        glm::vec3 sideAxis = glm::cross(lightTravelDirection, glm::vec3(0.0f, 1.0f, 0.0f));
        if (glm::dot(sideAxis, sideAxis) < 1e-6f)
            sideAxis = glm::cross(lightTravelDirection, glm::vec3(1.0f, 0.0f, 0.0f));
        sideAxis = glm::normalize(sideAxis);
        const glm::vec3 upAxis = glm::normalize(glm::cross(sideAxis, lightTravelDirection));

        constexpr float FullCircleRadians = 6.283185307179586f;
        constexpr uint32_t RingSegmentCount = 32;
        constexpr uint32_t ParallelRayCount = 6;

        const float ringRadius = gizmoWorldSize * 0.62f;
        const float rayLength = gizmoWorldSize * 3.2f;
        const float arrowHeadLength = rayLength * 0.2f;
        const float arrowHeadHalfWidth = arrowHeadLength * 0.42f;

        const auto ringPointAt = [&](float angleRadians)
        {
            const glm::vec3 radialAxis =
                    sideAxis * std::cos(angleRadians) + upAxis * std::sin(angleRadians);
            return lightPosition + radialAxis * ringRadius;
        };

        // Ring perpendicular to the light axis, then a bundle of parallel rays leaving it:
        // reads as "parallel light travelling this way" rather than a single stick arrow.
        glm::vec3 previousRingPoint = ringPointAt(0.0f);
        for (uint32_t segmentIndex = 1; segmentIndex <= RingSegmentCount; ++segmentIndex)
        {
            const float angleRadians =
                    FullCircleRadians * static_cast<float>(segmentIndex) / static_cast<float>(RingSegmentCount);
            const glm::vec3 currentRingPoint = ringPointAt(angleRadians);
            Renderer2D::DrawLine(previousRingPoint, currentRingPoint, gizmoColor);
            previousRingPoint = currentRingPoint;
        }

        for (uint32_t rayIndex = 0; rayIndex < ParallelRayCount; ++rayIndex)
        {
            const float angleRadians =
                    FullCircleRadians * static_cast<float>(rayIndex) / static_cast<float>(ParallelRayCount);
            const glm::vec3 radialAxis =
                    sideAxis * std::cos(angleRadians) + upAxis * std::sin(angleRadians);

            const glm::vec3 rayStart = lightPosition + radialAxis * ringRadius;
            const glm::vec3 rayEnd = rayStart + lightTravelDirection * rayLength;
            const glm::vec3 arrowHeadBase = rayEnd - lightTravelDirection * arrowHeadLength;

            Renderer2D::DrawLine(rayStart, rayEnd, gizmoColor);
            Renderer2D::DrawLine(rayEnd, arrowHeadBase + radialAxis * arrowHeadHalfWidth, gizmoColor);
            Renderer2D::DrawLine(rayEnd, arrowHeadBase - radialAxis * arrowHeadHalfWidth, gizmoColor);
        }
    }

    void EditorLayer::DrawCameraGizmo(Entity cameraEntity)
    {
        const glm::mat4 worldTransform = m_EditorScene->GetEntityWorldTransformMatrix(cameraEntity);
        const glm::vec3 cameraPosition = glm::vec3(worldTransform[3]);

        const float distanceToEditorCamera = glm::length(m_EditorCamera.GetPosition() - cameraPosition);
        const float iconWorldSize = std::clamp(distanceToEditorCamera * 0.06f, 0.2f, 3.0f);
        DrawBillboardIcon(m_IconCameraGizmo, cameraPosition, iconWorldSize, glm::vec4(1.0f));

        const SceneCamera &sceneCamera = cameraEntity.GetComponent<CameraComponent>().Camera;

        float aspectRatio = 16.0f / 9.0f;
        if (m_GameTargetResolution.x > 0 && m_GameTargetResolution.y > 0)
        {
            aspectRatio = static_cast<float>(m_GameTargetResolution.x)
                    / static_cast<float>(m_GameTargetResolution.y);
        }

        // Far clips default to hundreds of units; the wireframe is a preview, so cap its reach.
        constexpr float MaximumFrustumPreviewDistance = 25.0f;

        float nearDistance = 0.0f;
        float farDistance = 0.0f;
        float nearHalfHeight = 0.0f;
        float farHalfHeight = 0.0f;

        if (sceneCamera.GetProjectionType() == SceneCamera::ProjectionType::Perspective)
        {
            nearDistance = std::max(sceneCamera.GetPerspectiveNearClip(), 0.01f);
            farDistance = std::min(sceneCamera.GetPerspectiveFarClip(),
                                   nearDistance + MaximumFrustumPreviewDistance);
            const float halfAngleTangent = std::tan(sceneCamera.GetPerspectiveVerticalFOV() * 0.5f);
            nearHalfHeight = halfAngleTangent * nearDistance;
            farHalfHeight = halfAngleTangent * farDistance;
        }
        else
        {
            nearDistance = std::max(sceneCamera.GetOrthographicNearClip(), 0.0f);
            farDistance = std::min(sceneCamera.GetOrthographicFarClip(),
                                   nearDistance + MaximumFrustumPreviewDistance);
            nearHalfHeight = sceneCamera.GetOrthographicSize() * 0.5f;
            farHalfHeight = nearHalfHeight;
        }

        if (farDistance <= nearDistance)
            return;

        const auto planeCorner = [&](float planeDistance, float halfHeight, float horizontalSign,
                                     float verticalSign)
        {
            const glm::vec4 localCorner(horizontalSign * halfHeight * aspectRatio,
                                        verticalSign * halfHeight, -planeDistance, 1.0f);
            return glm::vec3(worldTransform * localCorner);
        };

        const glm::vec3 nearTopLeft = planeCorner(nearDistance, nearHalfHeight, -1.0f, 1.0f);
        const glm::vec3 nearTopRight = planeCorner(nearDistance, nearHalfHeight, 1.0f, 1.0f);
        const glm::vec3 nearBottomRight = planeCorner(nearDistance, nearHalfHeight, 1.0f, -1.0f);
        const glm::vec3 nearBottomLeft = planeCorner(nearDistance, nearHalfHeight, -1.0f, -1.0f);
        const glm::vec3 farTopLeft = planeCorner(farDistance, farHalfHeight, -1.0f, 1.0f);
        const glm::vec3 farTopRight = planeCorner(farDistance, farHalfHeight, 1.0f, 1.0f);
        const glm::vec3 farBottomRight = planeCorner(farDistance, farHalfHeight, 1.0f, -1.0f);
        const glm::vec3 farBottomLeft = planeCorner(farDistance, farHalfHeight, -1.0f, -1.0f);

        const glm::vec4 frustumColor(0.35f, 0.75f, 1.0f, 1.0f);
        Renderer2D::DrawLine(nearTopLeft, nearTopRight, frustumColor);
        Renderer2D::DrawLine(nearTopRight, nearBottomRight, frustumColor);
        Renderer2D::DrawLine(nearBottomRight, nearBottomLeft, frustumColor);
        Renderer2D::DrawLine(nearBottomLeft, nearTopLeft, frustumColor);

        Renderer2D::DrawLine(farTopLeft, farTopRight, frustumColor);
        Renderer2D::DrawLine(farTopRight, farBottomRight, frustumColor);
        Renderer2D::DrawLine(farBottomRight, farBottomLeft, frustumColor);
        Renderer2D::DrawLine(farBottomLeft, farTopLeft, frustumColor);

        Renderer2D::DrawLine(nearTopLeft, farTopLeft, frustumColor);
        Renderer2D::DrawLine(nearTopRight, farTopRight, frustumColor);
        Renderer2D::DrawLine(nearBottomRight, farBottomRight, frustumColor);
        Renderer2D::DrawLine(nearBottomLeft, farBottomLeft, frustumColor);
    }

    void EditorLayer::CreateProject(const std::filesystem::path& projectPath, bool is2D)
    {
        if (std::filesystem::exists(projectPath))
        {
            // 如果目录已存在且非空，可能需要警告，这里简化处理只判断是否存在
            // Project::CreateProjectFiles 会处理文件生成
        }
        else
        {
            std::filesystem::create_directories(projectPath);
        }

        std::string projectName = projectPath.filename().string();
        std::filesystem::path newProjectFilePath = projectPath / (projectName + ".hproj");

        // 2. 生成物理文件 (csproj 和 assets 文件夹)
        Project::CreateProjectFiles(projectName, projectPath);

        //创建临时场景
        Ref<Scene> startScene = CreateRef<Scene>();
        startScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);

        {
            Entity cameraEntity = startScene->CreateEntity("Main Camera");
            auto &cc = cameraEntity.AddComponent<CameraComponent>();
            
            if (is2D)
            {
                cc.Camera.SetProjectionType(SceneCamera::ProjectionType::Orthographic);
                cameraEntity.GetComponent<TransformComponent>().Position = {0.0f, 0.0f, 10.0f};
            }
            else
            {
                cc.Camera.SetProjectionType(SceneCamera::ProjectionType::Perspective);
                cameraEntity.GetComponent<TransformComponent>().Position = {0.0f, 0.0f, 10.0f};
                // 透视相机可能需要旋转一下看清东西，或者默认朝向 -Z
            }
        }

        std::filesystem::path relativeScenePath = "scenes/Start.himii";
        std::filesystem::path fullScenePath = projectPath / "assets" / relativeScenePath;

        SceneSerializer sceneSerializer(startScene);
        sceneSerializer.Serialize(fullScenePath.string());

        HIMII_CORE_INFO("Created default scene at {0}", fullScenePath.string());

        // 2. 在内存中配置 Project 对象
        Ref<Project> newProject = Project::New();
        newProject->GetConfig().Name = projectName;
        newProject->GetConfig().AssetDirectory = "assets"; // 相对路径
        newProject->GetConfig().StartScene = relativeScenePath;
        newProject->GetConfig().ScriptModulePath = "bin/Debug/GameAssembly.dll";
        newProject->GetConfig().Is2D = is2D;

        // 3. 序列化 .hproj 文件
        Project::SaveActive(newProjectFilePath);

        // 4. 立即加载这个新项目
        OpenProject(newProjectFilePath);

        HIMII_CORE_INFO("New project created and loaded: {0}", newProjectFilePath.string());
    }

    void EditorLayer::OpenProject(const std::filesystem::path &path)
    {
        if (Project::GetActive() && (m_MaterialEditorPanel.HasDirtyMaterials() || m_UserInterfaceEditorPanel.HasChanges()))
        {
            m_PendingOpenProjectPath = path;
            m_PendingEditorSessionAction = PendingEditorSessionAction::OpenProject;
            m_ShowUnsavedMaterialsModal = true;
            return;
        }

        OpenProjectInternal(path);
    }

    void EditorLayer::OpenProjectInternal(const std::filesystem::path &path)
    {
        SaveEditorView();
        m_MaterialEditorPanel.ResetForProjectChange();
        m_ShowMaterialEditor = false;

        if (Project::Load(path))
        {
            m_ActiveProjectFilePath = std::filesystem::absolute(path).lexically_normal();
            auto projectDir = Project::GetProjectDirectory();
            Project::SyncScriptCoreToProjectDirectory(projectDir);
            Project::EnsureGameAssemblyProjectIncludesAllAssetScripts();
            Project::EnsureSeededDefaultAssets();
            Project::InitializeGameplayDefaultFont();
            RefreshEditorSkyboxForActiveProject();
            m_ProjectSettingsPanel.Reset();
            m_UserInterfaceEditorPanel.Reset();

            // 更新最近项目列表
            {
                std::string projectName = Project::GetConfig().Name;
                std::string projectPath = path.string();
                
                // remove existing if present
                auto it = std::remove_if(m_RecentProjects.begin(), m_RecentProjects.end(), [&](const RecentProject& p){
                    return p.FilePath == projectPath;
                });
                m_RecentProjects.erase(it, m_RecentProjects.end());

                m_RecentProjects.insert(m_RecentProjects.begin(), {projectName, projectPath, std::time(nullptr)});
                
                // keep max 5?
                if(m_RecentProjects.size() > 5)
                    m_RecentProjects.resize(5);

                SaveRecentProjects();
            }

            // 假设 csproj 就在项目根目录
            m_CSharpProjectPath = projectDir / "GameAssembly.csproj";

            SetupScriptFileWatchers();
            SetupShaderFileWatchers();
            m_ScriptStatus = ScriptStatus::Ready;
            m_ScriptCompileDelay = 0;
            m_PendingPlayAfterCompile = false;

            if (IsScriptAssemblyUpToDate())
            {
                const auto assemblyPath = ScriptEngine::GetGameAssemblyDllPath();
                if (ScriptEngine::LoadAppAssembly(assemblyPath))
                {
                    HIMII_CORE_INFO("Skipped script compile: GameAssembly.dll is up to date.");
                }
                else
                {
                    HIMII_CORE_WARNING("Failed to load existing GameAssembly.dll, compiling instead.");
                    CompileAndReloadScripts();
                }
            }
            else
            {
                CompileAndReloadScripts();
            }

            // 重置 ContentBrowser 面板
            m_ContentBrowserPanel.Refresh();

            // 加载默认场景 (StartScene)
            auto startScenePath = Project::GetAssetDirectory() / Project::GetConfig().StartScene;
            if (!Project::GetConfig().StartScene.empty() && std::filesystem::exists(startScenePath))
            {
                OpenScene(startScenePath);
            }
            else
            {
                NewScene();
            }

            UpdateEditorCameraForActiveProject();
            UpdateMainWindowTitle();

            // 从 Hub / 对话框进入工程时进入编辑态，应显示 Scene ViewPort 而非 Game。
            m_RequestSceneViewportFocus = true;
            m_RequestGameViewportFocus = false;

            // Splash 阶段打开工程时延迟到 Splash 结束再最大化，避免启动闪一下。
            if (m_EditorStartupState == EditorStartupState::Ready)
                TransitionToEditorWindow();
        }
    }

    void EditorLayer::RefreshEditorSkyboxForActiveProject()
    {
        if (!Project::GetActive())
            return;

        if (Project::GetConfig().Is2D)
            return;

        static const char *skyboxFaceNames[] = {"right", "left", "top", "bottom", "front", "back"};
        std::vector<std::string> projectSkyboxFaces;
        projectSkyboxFaces.reserve(6);
        for (const char *faceName : skyboxFaceNames)
        {
            const std::filesystem::path facePath =
                    Project::GetAssetFileSystemPath(std::filesystem::path("skybox") / (std::string(faceName) + ".bmp"));
            if (!std::filesystem::exists(facePath))
            {
                HIMII_CORE_INFO("Project skybox incomplete; keeping engine editor skybox.");
                return;
            }
            projectSkyboxFaces.push_back(facePath.string());
        }

        Ref<TextureCube> projectSkybox = TextureCube::Create(projectSkyboxFaces);
        if (!projectSkybox)
        {
            HIMII_CORE_WARNING("Failed to load project skybox; keeping engine editor skybox.");
            return;
        }

        m_SkyboxTexture = projectSkybox;
        if (m_EditorScene)
            m_EditorScene->SetSkybox(m_SkyboxTexture);
        if (m_ActiveScene && m_ActiveScene != m_EditorScene)
            m_ActiveScene->SetSkybox(m_SkyboxTexture);
    }

    bool EditorLayer::TrySelectSceneViewportTab()
    {
        ImGuiWindow *viewportWindow = ImGui::FindWindowByName("ViewPort");
        if (!viewportWindow)
            return false;

        ImGuiDockNode *dockNode = viewportWindow->DockNode;
        if (!dockNode)
        {
            ImGui::FocusWindow(viewportWindow);
            return true;
        }

        // 必须在改写前读取：本帧 TabBar 可能已按 ini / 后 Begin(Game) 选中了 Game。
        const bool alreadySelected =
                (dockNode->TabBar && dockNode->TabBar->SelectedTabId == viewportWindow->TabId)
                || (!dockNode->TabBar && dockNode->SelectedTabId == viewportWindow->TabId);

        dockNode->SelectedTabId = viewportWindow->TabId;
        if (dockNode->TabBar)
            dockNode->TabBar->NextSelectedTabId = viewportWindow->TabId;

        ImGui::FocusWindow(viewportWindow);
        return alreadySelected;
    }

    void EditorLayer::SaveEditorView()
    {
        if (m_ActiveProjectFilePath.empty())
            return;
        auto &settings = EditorSettings::Get();
        settings.ProjectViews[m_ActiveProjectFilePath.generic_string()] = {
                m_EditorCamera.GetPosition(), m_EditorCamera.GetPitch(),
                m_EditorCamera.GetYaw(), m_EditorCamera.GetDistance()};
        settings.Save();
    }

    void EditorLayer::UpdateEditorCameraForActiveProject()
    {
        const bool is_two_dimensional_project =
            Project::GetActive() && Project::GetActive()->GetConfig().Is2D;
        m_EditorCamera.SetOrthographicProjection(is_two_dimensional_project);
        const auto &views = EditorSettings::Get().ProjectViews;
        const auto iterator = views.find(m_ActiveProjectFilePath.generic_string());
        if (iterator != views.end())
        {
            const auto &view = iterator->second;
            m_EditorCamera.RestoreView(view.Position, view.Pitch, view.Yaw, view.Distance);
        }
        else
            m_EditorCamera.RestoreView({0.0f, 0.0f, 10.0f}, 0.0f, 0.0f, 10.0f);
    }

    void EditorLayer::UpdateMainWindowTitle()
    {
        std::string windowTitle = "Himii Editor";
        if (Project::GetActive())
            windowTitle = Project::GetConfig().Name + " - Himii Editor";

        if (m_MaterialEditorPanel.HasDirtyMaterials() || m_UserInterfaceEditorPanel.HasChanges())
            windowTitle += "*";

        Application::Get().GetWindow().SetTitle(windowTitle);
    }

    void EditorLayer::RequestQuitApplication()
    {
        SaveEditorView();
        if (Project::GetActive() && (m_MaterialEditorPanel.HasDirtyMaterials() || m_UserInterfaceEditorPanel.HasChanges()))
        {
            m_PendingEditorSessionAction = PendingEditorSessionAction::QuitApplication;
            m_ShowUnsavedMaterialsModal = true;
            return;
        }

        Application::Get().Close();
    }

    bool EditorLayer::OnWindowCloseRequested(WindowCloseEvent &event)
    {
        if (!Project::GetActive() || (!m_MaterialEditorPanel.HasDirtyMaterials() && !m_UserInterfaceEditorPanel.HasChanges()))
            return false;

        m_PendingEditorSessionAction = PendingEditorSessionAction::QuitApplication;
        m_ShowUnsavedMaterialsModal = true;
        event.Handled = true;
        return true;
    }

    void EditorLayer::DrawUnsavedMaterialsModal()
    {
        if (m_ShowUnsavedMaterialsModal && !ImGui::IsPopupOpen("Unsaved Asset Changes"))
        {
            m_UserInterfaceSaveFailed = false;
            ImGui::OpenPopup("Unsaved Asset Changes");
        }

        if (!ImGui::BeginPopupModal("Unsaved Asset Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            return;

        const size_t dirtyMaterialCount = m_MaterialEditorPanel.GetDirtyMaterialCount();
        if (dirtyMaterialCount)
            ImGui::Text("Modified materials: %zu", dirtyMaterialCount);
        if (m_UserInterfaceEditorPanel.HasChanges())
            ImGui::TextUnformatted("UI assets have unsaved changes.");
        if (m_UserInterfaceSaveFailed)
            ImGui::TextUnformatted("Could not save all UI assets. Check the files and Console.");
        ImGui::TextUnformatted("Save before continuing?");

        if (ImGui::Button("Save and Continue", ImVec2(160.0f, 0.0f)))
        {
            if (!m_UserInterfaceEditorPanel.SaveAll())
            {
                m_UserInterfaceSaveFailed = true;
                ImGui::EndPopup();
                return;
            }
            if (m_MaterialEditorPanel.SaveAllDirtyMaterialAssets() > 0)
                HIMII_CORE_INFO("Unsaved materials saved before continuing session action.");

            m_ShowUnsavedMaterialsModal = false;
            ImGui::CloseCurrentPopup();

            if (m_PendingEditorSessionAction == PendingEditorSessionAction::QuitApplication)
                Application::Get().Close();
            else if (m_PendingEditorSessionAction == PendingEditorSessionAction::OpenProject)
                OpenProjectInternal(m_PendingOpenProjectPath);

            m_PendingEditorSessionAction = PendingEditorSessionAction::None;
            m_PendingOpenProjectPath.clear();
        }

        ImGui::SameLine();
        if (ImGui::Button("Discard and Continue", ImVec2(160.0f, 0.0f)))
        {
            m_MaterialEditorPanel.DiscardAllDirtyMaterialChanges();
            m_ShowUnsavedMaterialsModal = false;
            ImGui::CloseCurrentPopup();

            if (m_PendingEditorSessionAction == PendingEditorSessionAction::QuitApplication)
                Application::Get().Close();
            else if (m_PendingEditorSessionAction == PendingEditorSessionAction::OpenProject)
                OpenProjectInternal(m_PendingOpenProjectPath);

            m_PendingEditorSessionAction = PendingEditorSessionAction::None;
            m_PendingOpenProjectPath.clear();
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
        {
            m_ShowUnsavedMaterialsModal = false;
            m_PendingEditorSessionAction = PendingEditorSessionAction::None;
            m_PendingOpenProjectPath.clear();
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    void EditorLayer::DrawMainMenuBar()
    {
        if (!ImGui::BeginMenuBar())
            return;

        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("Save Project"))
                SaveProject();
            if (ImGui::MenuItem("Project Settings...", nullptr, false, Project::GetActive() != nullptr))
                m_ShowProjectSettings = true;
            if (ImGui::MenuItem("Build Project...", nullptr, false, !IsBuildPipelineBusy()))
                BuildProject();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit"))
        {
            const bool editing = !m_UserInterfaceEditorPanel.HasFocus()
                && m_SceneState == SceneState::Edit && !m_GizmoTransformCaptureActive;
            if (ImGui::MenuItem("Undo", "Ctrl+Z", false, editing && m_CommandHistory.CanUndo()))
                m_CommandHistory.Undo();
            if (ImGui::MenuItem("Redo", "Ctrl+Y", false, editing && m_CommandHistory.CanRedo()))
                m_CommandHistory.Redo();
            ImGui::Separator();
            if (ImGui::MenuItem("Project Settings...", nullptr, false, Project::GetActive() != nullptr))
                m_ShowProjectSettings = true;
            if (ImGui::MenuItem("Preferences..."))
                m_ShowEditorPreferences = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Options"))
        {
            if (ImGui::MenuItem("New Scene..", "Ctrl+N"))
                NewScene();

            if (ImGui::MenuItem("Open Scene..", "Ctrl+O"))
                OpenScene();

            if (ImGui::MenuItem("Save Scene As..", "Ctrl+Shift+S"))
                SaveSceneAs();

            if (ImGui::MenuItem("Quit"))
                RequestQuitApplication();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Script"))
        {
            bool compiling = ScriptCompiler::IsCompiling();
            if (ImGui::MenuItem("Compile and Reload", nullptr, false, !compiling))
                CompileAndReloadScripts();
            if (ImGui::MenuItem("Open C# Solution"))
                OpenCSProject();
            if (ImGui::MenuItem("External Tools..."))
            {
                m_EditorPreferencesPanel.ShowExternalTools();
                m_ShowEditorPreferences = true;
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Window"))
        {
            ImGui::MenuItem("Animation Editor", nullptr, &m_ShowAnimationEditorPanel);
            ImGui::MenuItem("Texture Inspector", nullptr, &m_ShowTextureInspector);
            ImGui::MenuItem("Material Editor", nullptr, &m_ShowMaterialEditor);
            ImGui::MenuItem("TileMap Setup", nullptr, &m_ShowTileMapEditor);
            ImGui::MenuItem("Particle Emitter Editor", nullptr, &m_ShowParticleEmitterEditor);
            ImGui::MenuItem("History", nullptr, &m_ShowHistory);
            ImGui::MenuItem("Console", nullptr, &m_ShowConsole);
            ImGui::MenuItem("Font Diagnostics", nullptr, &m_ShowFontDiagnostics);
            ImGui::MenuItem("Show Grid", nullptr, &EditorSettings::Get().ShowGrid);
            ImGui::EndMenu();
        }

        const size_t dirtyMaterialCount = m_MaterialEditorPanel.GetDirtyMaterialCount();
        if (dirtyMaterialCount > 0)
        {
            const float statusWidth = ImGui::CalcTextSize("999 material(s) unsaved").x + 16.0f;
            ImGui::SameLine(ImGui::GetWindowWidth() - statusWidth);
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%zu material(s) unsaved",
                               dirtyMaterialCount);
        }

        ImGui::EndMenuBar();
    }

    bool EditorLayer::FlushProjectStateForBuild(std::string& errorMessage)
    {
        if (!Project::GetActive())
        {
            errorMessage = "No active project.";
            return false;
        }

        if (m_SceneState != SceneState::Edit)
            OnSceneStop();

        if (m_AnimationEditorPanel.HasUnsavedAnimationWithoutDiskPath())
        {
            errorMessage =
                    "Animation Editor has unsaved changes with no file path. "
                    "Save the .anim asset (Save As) before building.";
            return false;
        }

        if (!m_UserInterfaceEditorPanel.SaveAll())
            HIMII_CORE_ERROR("Could not save all UI assets.");
        if (m_TextureInspectorPanel.SaveActiveTextureMeta())
            HIMII_CORE_INFO("Build Project: texture import meta saved.");

        if (m_MaterialEditorPanel.SaveAllDirtyMaterialAssets() > 0)
            HIMII_CORE_INFO("Build Project: material assets saved.");

        if (m_TileMapEditorPanel.SaveActiveTileMapAssets())
            HIMII_CORE_INFO("Build Project: TileMap assets saved.");

        if (m_AnimationEditorPanel.SaveActiveAnimationAsset())
            HIMII_CORE_INFO("Build Project: animation asset saved.");

        const ProjectConfig& projectConfiguration = Project::GetConfig();
        if (projectConfiguration.StartScene.empty())
        {
            errorMessage = "Project Start Scene is empty. Set Project Settings → Start Scene before building.";
            return false;
        }

        const std::filesystem::path startSceneAbsolutePath =
                Project::GetAssetDirectory() / projectConfiguration.StartScene;
        if (!std::filesystem::exists(startSceneAbsolutePath))
        {
            errorMessage = "Start Scene file missing: " + startSceneAbsolutePath.string();
            return false;
        }

        std::error_code startSceneCanonicalError;
        const std::filesystem::path startSceneCanonical =
                std::filesystem::weakly_canonical(startSceneAbsolutePath, startSceneCanonicalError);

        std::error_code editorSceneCanonicalError;
        const std::filesystem::path editorSceneCanonical =
                m_EditorScenePath.empty()
                        ? std::filesystem::path{}
                        : std::filesystem::weakly_canonical(m_EditorScenePath, editorSceneCanonicalError);

        const bool editorSceneIsStartScene =
                !startSceneCanonicalError
                && !editorSceneCanonicalError
                && !editorSceneCanonical.empty()
                && !startSceneCanonical.empty()
                && editorSceneCanonical == startSceneCanonical;

        if (!m_EditorScenePath.empty() && m_EditorScene)
        {
            SerializeScene(m_EditorScene, m_EditorScenePath);
            HIMII_CORE_INFO("Build Project: scene saved to {0}", m_EditorScenePath.string());
        }

        if (!editorSceneIsStartScene)
        {
            HIMII_CORE_WARNING(
                    "Build Project: open scene is not the Start Scene. "
                    "Package will launch '{0}' from disk (current editor scene is not the start scene).",
                    projectConfiguration.StartScene.string());
        }

        if (m_EditorScenePath.empty())
        {
            HIMII_CORE_WARNING(
                    "Build Project: current editor scene has no saved path. "
                    "Only the Start Scene on disk will be included as the launch scene.");
        }

        Ref<AssetManager> assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
        {
            errorMessage = "AssetManager is unavailable.";
            return false;
        }

        assetManager->SerializeAssetRegistry();

        const std::filesystem::path assetRegistryPath = Project::GetAssetRegistryPath();
        if (!std::filesystem::exists(assetRegistryPath))
        {
            errorMessage = "AssetRegistry.yaml missing after save: " + assetRegistryPath.string();
            return false;
        }

        return true;
    }

    void EditorLayer::BuildProject()
    {
        if (IsBuildPipelineBusy())
            return;

        if (!Project::GetActive())
        {
            HIMII_CORE_ERROR("Build Project: no active project.");
            return;
        }

        std::string flushErrorMessage;
        if (!FlushProjectStateForBuild(flushErrorMessage))
        {
            HIMII_CORE_ERROR("Build Project failed: {0}", flushErrorMessage);
            m_BuildPipelineUiState = BuildPipelineUiState::Failed;
            m_BuildResultMessage = flushErrorMessage;
            m_BuildProgressStageLabel = "Build failed";
            m_BuildProgressNormalized = 0.0f;
            m_BuildProgressModalOpenRequested = true;
            return;
        }

        const std::string filepath = FileDialog::SaveFile("Executable (*.exe)\0*.exe\0");
        if (filepath.empty())
            return;

        m_ConsolePanel.OnBuildStarted();
        const ProjectBuildPipelineResult beginResult =
                ProjectBuildPipeline::BeginSession(std::filesystem::path(filepath));
        if (!beginResult.Succeeded)
        {
            m_ConsolePanel.RecordBuildStage(beginResult.ErrorMessage);
            HIMII_CORE_ERROR("Build Project failed: {0}", beginResult.ErrorMessage);
            m_BuildPipelineUiState = BuildPipelineUiState::Failed;
            m_BuildResultMessage = beginResult.ErrorMessage;
            m_BuildProgressStageLabel = "Build failed";
            m_BuildProgressNormalized = 0.0f;
            m_BuildProgressModalOpenRequested = true;
            return;
        }

        m_BuildOutputDirectory = std::filesystem::path(filepath).parent_path();
        m_BuildPipelineUiState = BuildPipelineUiState::Running;
        m_BuildProgressStageLabel = "Compiling Release GameAssembly...";
        m_BuildProgressNormalized = 0.1f;
        m_BuildResultMessage.clear();
        m_BuildProgressModalOpenRequested = true;
    }

    bool EditorLayer::IsBuildPipelineBusy() const
    {
        return m_BuildPipelineUiState == BuildPipelineUiState::Running
                || ProjectBuildPipeline::IsSessionActive();
    }

    void EditorLayer::UpdateBuildPipelineSession()
    {
        if (m_BuildPipelineUiState != BuildPipelineUiState::Running)
            return;

        ProjectBuildPipelineProgress progress;
        const bool stillRunning = ProjectBuildPipeline::UpdateSession(progress);
        m_ConsolePanel.RecordBuildStage(progress.StageLabel);
        m_BuildProgressStageLabel = progress.StageLabel;
        m_BuildProgressNormalized = progress.ProgressNormalized;

        if (stillRunning)
            return;

        const ProjectBuildPipelineResult sessionResult = ProjectBuildPipeline::GetSessionResult();
        m_BuildOutputDirectory = ProjectBuildPipeline::GetSessionOutputDirectory();

        if (sessionResult.Succeeded)
        {
            m_BuildPipelineUiState = BuildPipelineUiState::Succeeded;
            m_BuildResultMessage = "Build completed successfully.";
            m_ConsolePanel.RecordBuildStage(m_BuildResultMessage + " " + m_BuildOutputDirectory.u8string());
            m_BuildProgressNormalized = 1.0f;
            m_BuildProgressStageLabel = "Build succeeded";
            HIMII_CORE_INFO("Build Project completed: {0}", m_BuildOutputDirectory.string());
            OpenBuildOutputDirectory(m_BuildOutputDirectory);
        }
        else
        {
            m_BuildPipelineUiState = BuildPipelineUiState::Failed;
            m_BuildResultMessage = sessionResult.ErrorMessage.empty()
                                           ? "Build failed."
                                           : sessionResult.ErrorMessage;
            m_ConsolePanel.RecordBuildStage(m_BuildResultMessage);
            HIMII_CORE_ERROR("Build Project failed: {0}", m_BuildResultMessage);
        }
    }

    void EditorLayer::DrawBuildProgressModal()
    {
        if (m_BuildProgressModalOpenRequested)
        {
            ImGui::OpenPopup("Build Project");
            m_BuildProgressModalOpenRequested = false;
        }

        // Escape can dismiss ImGui modals; keep the progress dialog open while packaging runs (C1).
        if (m_BuildPipelineUiState == BuildPipelineUiState::Running && !ImGui::IsPopupOpen("Build Project"))
            ImGui::OpenPopup("Build Project");

        if (m_BuildPipelineUiState == BuildPipelineUiState::Idle)
            return;

        ImGui::SetNextWindowSize(ImVec2(420.0f, 0.0f), ImGuiCond_Appearing);
        if (!ImGui::BeginPopupModal("Build Project", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
            return;

        ImGui::TextUnformatted(m_BuildProgressStageLabel.c_str());
        ImGui::ProgressBar(m_BuildProgressNormalized, ImVec2(-1.0f, 0.0f));

        if (m_BuildPipelineUiState == BuildPipelineUiState::Running)
        {
            ImGui::TextUnformatted("Please wait. The editor is locked until the build finishes.");
        }
        else if (m_BuildPipelineUiState == BuildPipelineUiState::Succeeded)
        {
            ImGui::TextWrapped("%s", m_BuildResultMessage.c_str());
            if (!m_BuildOutputDirectory.empty())
                ImGui::TextWrapped("Output: %s", m_BuildOutputDirectory.string().c_str());
            if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
            {
                m_BuildPipelineUiState = BuildPipelineUiState::Idle;
                ImGui::CloseCurrentPopup();
            }
        }
        else if (m_BuildPipelineUiState == BuildPipelineUiState::Failed)
        {
            ImGui::TextWrapped("%s", m_BuildResultMessage.c_str());
            if (ImGui::Button("OK", ImVec2(120.0f, 0.0f)))
            {
                m_BuildPipelineUiState = BuildPipelineUiState::Idle;
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    }

    void EditorLayer::OpenBuildOutputDirectory(const std::filesystem::path& directoryPath)
    {
        if (directoryPath.empty() || !std::filesystem::exists(directoryPath))
            return;

#ifdef HIMII_PLATFORM_WINDOWS
        const std::wstring wideDirectoryPath = directoryPath.wstring();
        const HINSTANCE shellResult = ShellExecuteW(
                nullptr, L"open", wideDirectoryPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(shellResult) <= 32)
        {
            HIMII_CORE_WARNING("Failed to open build output directory: {0}", directoryPath.string());
        }
#else
        HIMII_CORE_INFO("Build output directory: {0}", directoryPath.string());
#endif
    }

    void EditorLayer::OpenCSProject()
    {
        if (!Project::GetActive())
            return;

        auto projectDir = Project::GetProjectDirectory();
        std::string projectName = Project::GetConfig().Name;

        if (!ScriptIDELauncher::OpenProject(projectDir, projectName))
        {
            m_EditorPreferencesPanel.ShowExternalTools();
            m_ShowEditorPreferences = true;
        }
    }

    void EditorLayer::NewScene()
    {
        FinishSelectionTransform();
        m_SelectionDragPending = false;
        m_CommandHistory.Clear();
        m_SceneHierarchyPanel.SetSelectedEntity({});
        m_HoveredEntity = {};

        m_EditorScene = CreateRef<Scene>();
        m_ActiveScene = m_EditorScene;
        m_World->SetActiveScene(m_ActiveScene);
        m_ActiveScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);

        if (m_SkyboxTexture)
            m_ActiveScene->SetSkybox(m_SkyboxTexture);

        const bool isTwoDimensional =
                Project::GetActive() && Project::GetActive()->GetConfig().Is2D;
        if (!isTwoDimensional)
        {
            Entity lightEntity = m_ActiveScene->CreateEntity("Directional Light");
            auto &lightTransform = lightEntity.GetComponent<TransformComponent>();
            lightTransform.Rotation = glm::radians(glm::vec3(50.0f, -30.0f, 0.0f));
            auto &lightComponent = lightEntity.AddComponent<LightComponent>();
            lightComponent.Type = LightType::Directional;
            lightComponent.Color = glm::vec4(1.0f);
            lightComponent.Intensity = 1.0f;
            lightComponent.Enabled = true;

            Entity environmentEntity = m_ActiveScene->CreateEntity("Environment");
            auto &environmentComponent = environmentEntity.AddComponent<EnvironmentComponent>();
            environmentComponent.EnvironmentMap = Project::FindDefaultEnvironmentMapHandle();
            environmentComponent.Intensity = 1.0f;
            environmentComponent.AmbientColor = glm::vec4(1.0f);
            environmentComponent.AmbientIntensity = 0.15f;
            environmentComponent.Enabled = true;
        }

        m_SceneHierarchyPanel.SetContext(m_ActiveScene);

        m_EditorScenePath = std::filesystem::path();
    }

    void EditorLayer::LoadRecentProjects()
    {
        m_RecentProjects.clear();
        std::filesystem::path recentProjectsPath = "recent_projects.yaml";
        if (std::filesystem::exists(recentProjectsPath))
        {
            try
            {
                YAML::Node data = YAML::LoadFile(recentProjectsPath.string());
                auto projects = data["RecentProjects"];
                if (projects)
                {
                    for (auto project : projects)
                    {
                        RecentProject p;
                        p.Name = project["Name"].as<std::string>();
                        p.FilePath = project["FilePath"].as<std::string>();
                        p.LastOpened = project["LastOpened"].as<long long>();

                        // Filter out non-existing projects
                        if(std::filesystem::exists(p.FilePath))
                            m_RecentProjects.push_back(p);
                    }
                }
            }
            catch (YAML::ParserException &e)
            {
                HIMII_CORE_ERROR("Failed to load recent projects: {0}", e.what());
            }
        }
        // sort by last opened descending
         std::sort(m_RecentProjects.begin(), m_RecentProjects.end(), [](const RecentProject& a, const RecentProject& b) {
            return a.LastOpened > b.LastOpened;
        });
    }

    void EditorLayer::SaveRecentProjects()
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "RecentProjects" << YAML::Value << YAML::BeginSeq;
        for (const auto &project : m_RecentProjects)
        {
            out << YAML::BeginMap;
            out << YAML::Key << "Name" << YAML::Value << project.Name;
            out << YAML::Key << "FilePath" << YAML::Value << project.FilePath;
            out << YAML::Key << "LastOpened" << YAML::Value << project.LastOpened;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;

        std::ofstream fout("recent_projects.yaml");
        fout << out.c_str();
    }

    void EditorLayer::DrawStartupSplash()
    {
        ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::SetNextWindowViewport(viewport->ID);

        ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
                                        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                        ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoBackground;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

        ImGui::Begin("Startup Splash", nullptr, window_flags);
        ImGui::PopStyleVar(3);

        ImDrawList *draw_list = ImGui::GetWindowDrawList();
        const ImVec2 window_position = ImGui::GetWindowPos();
        const ImVec2 window_size = ImGui::GetWindowSize();
        const ImVec2 window_max = {window_position.x + window_size.x, window_position.y + window_size.y};

        if (m_EngineSplashTexture && m_EngineSplashTexture->IsLoaded() &&
            m_EngineSplashTexture->GetRendererID() != 0)
        {
            const auto &texture_uv_corners = SpriteSheetUtility::FullTextureImGuiUvCorners;
            draw_list->AddImage((ImTextureID)(intptr_t)m_EngineSplashTexture->GetRendererID(), window_position,
                                window_max,
                                ImVec2(texture_uv_corners.TopLeft.x, texture_uv_corners.TopLeft.y),
                                ImVec2(texture_uv_corners.BottomRight.x, texture_uv_corners.BottomRight.y));

            const float overlay_height = (float)SplashStatusOverlayHeightPixels;
            const ImVec2 overlay_min = {window_position.x, window_max.y - overlay_height};
            const ImVec2 overlay_max = window_max;
            draw_list->AddRectFilled(overlay_min, overlay_max, IM_COL32(0, 0, 0, 160));

            const float horizontal_padding = 16.0f;
            const ImVec2 status_position = {overlay_min.x + horizontal_padding, overlay_min.y + 10.0f};
            draw_list->AddText(status_position, IM_COL32(255, 255, 255, 255),
                               m_StartupStatusMessage.c_str());

            const float progress_bar_height = 6.0f;
            const float progress_bar_bottom_padding = 12.0f;
            const ImVec2 progress_bar_min = {overlay_min.x + horizontal_padding,
                                             overlay_max.y - progress_bar_bottom_padding - progress_bar_height};
            const ImVec2 progress_bar_max = {overlay_max.x - horizontal_padding,
                                             overlay_max.y - progress_bar_bottom_padding};
            draw_list->AddRectFilled(progress_bar_min, progress_bar_max, IM_COL32(48, 48, 48, 255));

            const float progress_clamped = std::clamp(m_StartupProgress, 0.0f, 1.0f);
            const ImVec2 progress_fill_max = {
                progress_bar_min.x + (progress_bar_max.x - progress_bar_min.x) * progress_clamped,
                progress_bar_max.y};
            draw_list->AddRectFilled(progress_bar_min, progress_fill_max, IM_COL32(230, 170, 50, 255));
        }
        else
        {
            draw_list->AddRectFilled(window_position, window_max, IM_COL32(20, 20, 20, 255));
            const char *fallback_title = "Himii Engine";
            const ImVec2 title_size = ImGui::CalcTextSize(fallback_title);
            const ImVec2 title_position = {window_position.x + (window_size.x - title_size.x) * 0.5f,
                                           window_position.y + (window_size.y - title_size.y) * 0.5f};
            draw_list->AddText(title_position, IM_COL32(255, 255, 255, 255), fallback_title);
        }

        ImGui::End();
    }

    void EditorLayer::DrawProjectHub()
    {
        ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::SetNextWindowViewport(viewport->ID);

        ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
                                        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                        ImGuiWindowFlags_NoNavFocus;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 20.0f));

        ImGui::Begin("Project Hub", nullptr, window_flags);
        ImGui::PopStyleVar(3);
        
        ImGui::Text("Himii Engine - Project Hub");
        ImGui::Separator();
        
        ImGui::Columns(2, nullptr, false);
        ImGui::SetColumnWidth(0, 300.0f);

        // Left Column: Actions
        if (ImGui::Button("Create New Project", ImVec2(280, 50)))
        {
            ImGui::OpenPopup("New Project Setup");
        }

        // Always center this window when appearing
        ImVec2 center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

        if (ImGui::BeginPopupModal("New Project Setup", NULL, ImGuiWindowFlags_AlwaysAutoResize))
        {
            static char projectName[256] = "NewProject";
            static char projectPath[512] = ""; 
            if(strlen(projectPath) == 0)
                 strcpy(projectPath, std::filesystem::current_path().string().c_str());

            static int projectType = 0; // 0: 2D, 1: 3D
            
            ImGui::Text("Project Name:");
            ImGui::InputText("##project_name", projectName, 256);
            
            ImGui::Text("Location:");
            ImGui::PushItemWidth(300);
            ImGui::InputText("##project_path", projectPath, 512, ImGuiInputTextFlags_ReadOnly);
            ImGui::PopItemWidth();
            ImGui::SameLine();
            if (ImGui::Button("...", ImVec2(30, 0)))
            {
                std::string folder = FileDialog::OpenFolder(projectPath);
                if (!folder.empty())
                {
                    strcpy(projectPath, folder.c_str());
                }
            }

            ImGui::Separator();
            ImGui::Text("Select Project Template:");
            ImGui::RadioButton("2D Project (Orthographic Camera)", &projectType, 0);
            ImGui::RadioButton("3D Project (Perspective Camera)", &projectType, 1);

            ImGui::Separator();

            if (ImGui::Button("Create", ImVec2(120, 0)))
            { 
               std::filesystem::path fullPath = std::filesystem::path(projectPath) / projectName;
               CreateProject(fullPath, projectType == 0);
               ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemDefaultFocus();
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(120, 0))) { ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
        ImGui::Dummy(ImVec2(0, 10));
        if (ImGui::Button("Open Project", ImVec2(280, 50)))
        {
             std::string filepath = FileDialog::OpenFile("Himii Project (*.hproj)\0*.hproj\0");
             if (!filepath.empty())
                 OpenProject(filepath);
        }

        ImGui::NextColumn();

        // Right Column: Recent Projects
        ImGui::Text("Recent Projects");
        ImGui::Separator();
        
        ImGui::BeginChild("RecentProjectsList");
        for (const auto& project : m_RecentProjects)
        {
            std::string label = project.Name + " (" + project.FilePath + ")";
            if (ImGui::Button(label.c_str(), ImVec2(-1, 40)))
            {
                OpenProject(project.FilePath);
            }
        }
        ImGui::EndChild();

        ImGui::Columns(1);
        ImGui::End();
    }

    void EditorLayer::OpenScene()
    {
        std::string filePath = FileDialog::OpenFile("Himii Scene(*.himii)\0*.himii\0");

        if (!filePath.empty())
        {
            OpenScene(filePath);
        }
    }

    void EditorLayer::OpenScene(const std::filesystem::path &path)
    {
        if (m_SceneState != SceneState::Edit)
        {
            OnSceneStop();
        }

        m_SceneHierarchyPanel.SetSelectedEntity({});
        m_HoveredEntity = {};

        Ref<Scene> newScene = CreateRef<Scene>();
        SceneSerializer serializer(newScene);
        if (serializer.Deserialize(path.string()))
        {
            FinishSelectionTransform();
            m_SelectionDragPending = false;
            m_CommandHistory.Clear();
            m_EditorScene = newScene;

            if (m_SkyboxTexture)
                m_EditorScene->SetSkybox(m_SkyboxTexture);
            m_SceneHierarchyPanel.SetContext(m_EditorScene);
            m_EditorScene->OnViewportResize((uint32_t)m_ViewportSize.x, (uint32_t)m_ViewportSize.y);

            m_ActiveScene = m_EditorScene;
            m_World->SetActiveScene(m_ActiveScene);
            m_EditorScenePath = path;

            if (Project::GetActive())
            {
                std::error_code errorCode;
                std::filesystem::path relativeScenePath =
                        std::filesystem::relative(path, Project::GetAssetDirectory(), errorCode);
                if (!errorCode)
                    ScriptEngine::SetActiveSceneRelativePath(relativeScenePath.generic_string());
            }
        }
    }

    void EditorLayer::SaveScene()
    {
        if (!m_EditorScenePath.empty())
        {
            SerializeScene(m_ActiveScene, m_EditorScenePath);
        }
        else
        {
            SaveSceneAs();
        }
    }

    void EditorLayer::SaveProject()
    {
        SaveEditorView();
        // Save Project Settings (including Asset Registry)
        auto project = Project::GetActive();
        if(!project) return;
        
        auto projectDir = Project::GetProjectDirectory();
        auto appName = project->GetConfig().Name;
        std::filesystem::path projectFile = projectDir / (appName + ".hproj");
        
        if (Project::SaveActive(projectFile))
        {
            HIMII_CORE_INFO("Project saved successfully to {0}", projectFile.string());
        }
        else
        {
            HIMII_CORE_ERROR("Failed to save project to {0}", projectFile.string());
        }

        if (m_TextureInspectorPanel.SaveActiveTextureMeta())
        {
            HIMII_CORE_INFO("Texture import meta saved.");
        }

        if (m_MaterialEditorPanel.SaveAllDirtyMaterialAssets() > 0)
            HIMII_CORE_INFO("Material assets saved.");

        UpdateMainWindowTitle();

        if (m_TileMapEditorPanel.SaveActiveTileMapAssets())
        {
            HIMII_CORE_INFO("TileMap assets saved.");
        }

        if (m_AnimationEditorPanel.SaveActiveAnimationAsset())
        {
            HIMII_CORE_INFO("Animation asset saved.");
        }

        // Save Scene
        SaveScene();
    }
    
    void EditorLayer::SaveSceneAs()
    {
        std::string filePath = FileDialog::SaveFile("Himii Scene(*.himii)\0*.himii\0");
        if (!filePath.empty())
        {
            SerializeScene(m_ActiveScene, filePath);

            m_EditorScenePath = filePath;
        }
    }

    void EditorLayer::SerializeScene(Ref<Scene> scene, const std::filesystem::path &path)
    {
        SceneSerializer serializer(scene);
        serializer.Serialize(path.string());
    }

    void EditorLayer::OnScenePlay()
    {
        if (m_SceneState == SceneState::Simulate)
            OnSceneStop();
        if (m_PendingPlayAfterCompile)
        {
            m_PendingPlayAfterCompile = false;
            return;
        }
        if (m_ScriptStatus != ScriptStatus::Ready || ScriptCompiler::IsCompiling() || !IsScriptAssemblyUpToDate())
        {
            m_PendingPlayAfterCompile = true;
            if (!ScriptCompiler::IsCompiling())
                RequestScriptCompile();
            return;
        }
        StartScenePlay();
    }

    void EditorLayer::StartScenePlay()
    {
        if (ScriptCompiler::IsCompiling() || m_PendingPlayAfterCompile)
            return;
        FinishSelectionTransform();
        if (m_SceneState == SceneState::Simulate)
            OnSceneStop();

        m_SceneHierarchyPanel.SetCommandHistory(nullptr);
        m_ConsolePanel.OnPlayStarted();

        m_RestoreSceneViewportAfterPlay =
                m_ViewportFocused || !m_GameViewportFocused;
        m_RequestGameViewportFocus = true;
        m_SceneState = SceneState::Play;

        m_ActiveScene = Scene::Copy(m_EditorScene);
        m_World->SetActiveScene(m_ActiveScene);
        m_World->OnRuntimeStart();

        if (Project::GetActive() && !m_EditorScenePath.empty())
        {
            std::error_code errorCode;
            std::filesystem::path relativeScenePath =
                    std::filesystem::relative(m_EditorScenePath, Project::GetAssetDirectory(), errorCode);
            if (!errorCode)
                ScriptEngine::SetActiveSceneRelativePath(relativeScenePath.generic_string());
        }

        m_SceneHierarchyPanel.SetContext(m_ActiveScene);
        m_SceneHierarchyPanel.SetPrefabAuthoringEnabled(false);
        m_ContentBrowserPanel.SetPrefabDropEnabled(false);
    }

    void EditorLayer::OnSceneSimulate()
    {
        FinishSelectionTransform();
        if (m_SceneState == SceneState::Play)
            OnSceneStop();

        m_SceneHierarchyPanel.SetCommandHistory(nullptr);
        m_SceneState = SceneState::Simulate;

        m_ActiveScene = Scene::Copy(m_EditorScene);
        m_World->SetActiveScene(m_ActiveScene);
        m_World->OnSimulationStart();

        m_SceneHierarchyPanel.SetContext(m_ActiveScene);
        m_SceneHierarchyPanel.SetPrefabAuthoringEnabled(false);
        m_ContentBrowserPanel.SetPrefabDropEnabled(false);
    }

    void EditorLayer::OnSceneStop()
    {
        m_SceneHierarchyPanel.SetSelectedEntity({});
        const bool wasPlaying = m_SceneState == SceneState::Play;

        if (wasPlaying)
            m_World->OnRuntimeStop();
        else if (m_SceneState == SceneState::Simulate)
            m_World->OnSimulationStop();

        m_SceneState = SceneState::Edit;

        m_ActiveScene = m_EditorScene;
        m_World->SetActiveScene(m_EditorScene);

        m_SceneHierarchyPanel.SetContext(m_ActiveScene);
        m_SceneHierarchyPanel.SetCommandHistory(&m_CommandHistory);
        m_SceneHierarchyPanel.SetPrefabAuthoringEnabled(true);
        m_ContentBrowserPanel.SetPrefabDropEnabled(true);

        if (wasPlaying)
        {
            m_RequestSceneViewportFocus = m_RestoreSceneViewportAfterPlay;
            m_RequestGameViewportFocus = !m_RestoreSceneViewportAfterPlay;
        }
    }

    void EditorLayer::OnDuplicateEntity()
    {
        if (m_SceneState == SceneState::Edit && !m_GizmoTransformCaptureActive && DuplicateSelection())
            RecordDuplication();
    }

    bool EditorLayer::DuplicateSelection()
    {
        auto roots = m_SceneHierarchyPanel.GetSelectedEntities(true);
        if (!m_EditorScene || roots.empty())
            return false;
        const auto copies = EntitySnapshot::DuplicateSubtrees(m_EditorScene, roots);
        if (copies.empty())
            return false;
        m_SelectionBeforeCopy.clear();
        for (Entity entity : m_SceneHierarchyPanel.GetSelectedEntities())
            m_SelectionBeforeCopy.push_back(entity.GetUUID());
        m_SceneHierarchyPanel.SetSelectedEntities(copies);
        return true;
    }

    void EditorLayer::RecordDuplication()
    {
        auto group = CreateScope<EditorCommandGroup>();
        std::vector<UUID> copies;
        for (Entity entity : m_SceneHierarchyPanel.GetSelectedEntities(true))
        {
            copies.push_back(entity.GetUUID());
            group->Add(CreateScope<InstantiatePrefabCommand>(m_EditorScene, entity.GetUUID()));
        }
        group->SetSelectionCallback([this, copies, originals = m_SelectionBeforeCopy](bool created)
        {
            m_SceneHierarchyPanel.RestoreSelection(created ? copies : originals);
        });
        group->Description = "Duplicate Selection";
        m_CommandHistory.Execute(std::move(group));
        m_SelectionBeforeCopy.clear();
    }

    void EditorLayer::SetupScriptFileWatchers()
    {
        const std::filesystem::path assetsDirectory = Project::GetAssetDirectory();
        m_ScriptFileWatcher.Watch(assetsDirectory, [this]() { MarkScriptsDirtyFromWatcher(); }, 0.0f);

        if (!m_CSharpProjectPath.empty())
        {
            m_ScriptProjectFileWatcher.WatchFile(m_CSharpProjectPath, [this]() { MarkScriptsDirtyFromWatcher(); }, 0.0f);
        }
        else
        {
            m_ScriptProjectFileWatcher.Clear();
        }
    }

    void EditorLayer::SetupShaderFileWatchers()
    {
        const std::filesystem::path assetsDirectory = Project::GetAssetDirectory();
        m_ShaderFileWatcher.Watch(assetsDirectory, [this]() { ReloadShaderAssetsFromWatcher(); });
    }

    void EditorLayer::ReloadShaderAssetsFromWatcher()
    {
        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return;

        bool reloadedAnyShader = false;
        const auto &registry = assetManager->GetAssetRegistry();
        for (const auto &[handle, metadata] : registry)
        {
            if (metadata.Type != AssetType::Shader)
                continue;

            if (assetManager->IsAssetLoaded(handle))
            {
                assetManager->UnloadAsset(handle);
                reloadedAnyShader = true;
            }

            Ref<Asset> reloadedShaderBase = assetManager->GetAsset(handle);
            if (reloadedShaderBase && reloadedShaderBase->GetType() == AssetType::Shader)
                reloadedAnyShader = true;
        }

        if (reloadedAnyShader)
        {
            m_ContentBrowserPanel.Refresh();
        }
    }

    void EditorLayer::MarkScriptsDirtyFromWatcher()
    {
        // 资源面板、项目文件和源码目录共用一个静默期。
        m_ScriptStatus = ScriptStatus::Waiting;
        m_ScriptCompileDelay = 0.45f;
    }

    bool EditorLayer::IsScriptAssemblyUpToDate() const
    {
        if (!Project::GetActive() || m_CSharpProjectPath.empty())
            return false;

        const auto assemblyPath = ScriptEngine::GetGameAssemblyDllPath();
        if (assemblyPath.empty())
            return false;
        std::error_code error;
        const auto assemblyTime = std::filesystem::last_write_time(assemblyPath, error);
        if (error)
            return false;
        const auto projectTime = std::filesystem::last_write_time(m_CSharpProjectPath, error);
        if (error || projectTime > assemblyTime)
            return false;

        std::filesystem::recursive_directory_iterator iterator(Project::GetAssetDirectory(), error), end;
        for (; !error && iterator != end; iterator.increment(error))
        {
            if (iterator->path().extension() != ".cs")
                continue;
            if (iterator->is_regular_file(error) && iterator->last_write_time(error) > assemblyTime)
                return false;
            if (error)
                return false;
        }
        return !error;
    }

    void EditorLayer::RefreshScriptFields()
    {
        if (!m_EditorScene)
            return;
        for (auto handle : m_EditorScene->GetAllEntitiesWith<ScriptComponent>())
        {
            Entity entity{handle, m_EditorScene.get()};
            if (ScriptEngine::EntityClassExists(entity.GetComponent<ScriptComponent>().ClassName))
                ScriptEngine::GetScriptFieldMap(entity);
        }
    }

    void EditorLayer::RequestScriptCompile()
    {
        if (!Project::GetActive() || m_CSharpProjectPath.empty())
            return;
        if (IsBuildPipelineBusy() || m_SceneState != SceneState::Edit || ScriptCompiler::IsCompiling())
        {
            m_ScriptStatus = ScriptStatus::Waiting;
            return;
        }

        m_ScriptStatus = ScriptStatus::Compiling;
        m_ScriptCompileDelay = 0;
        m_ConsolePanel.OnRecompileStarted();
        if (!ScriptEngine::RequestCompileAndReload(m_CSharpProjectPath, [this](ScriptReloadResult result)
        {
            // 构建期间收到新的保存请求时保留等待状态，不能用旧结果放行 Play。
            if (result == ScriptReloadResult::Superseded || m_ScriptStatus == ScriptStatus::Waiting)
                return;
            if (result == ScriptReloadResult::Success)
            {
                m_ScriptStatus = ScriptStatus::Ready;
                RefreshScriptFields();
                return;
            }
            m_ScriptStatus = result == ScriptReloadResult::BuildFailed ? ScriptStatus::BuildFailed : ScriptStatus::LoadFailed;
            m_FocusScriptConsole = m_PendingPlayAfterCompile;
            m_PendingPlayAfterCompile = false;
        }, [this]() { return m_ScriptStatus == ScriptStatus::Compiling; }))
        {
            m_ScriptStatus = ScriptStatus::BuildFailed;
            m_PendingPlayAfterCompile = false;
        }
    }

    void EditorLayer::CompileAndReloadScripts()
    {
        if (m_SceneState != SceneState::Edit)
            OnSceneStop();
        if (Project::GetActive())
            Project::SyncScriptCoreToProjectDirectory(Project::GetProjectDirectory());
        m_ScriptCompileDelay = 0;
        RequestScriptCompile();
    }

    void EditorLayer::DrawScriptStatus()
    {
        const char* text = "Scripts ready";
        ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        if (IsBuildPipelineBusy())
            text = "Building project...";
        else if (m_ScriptStatus == ScriptStatus::Waiting || m_ScriptStatus == ScriptStatus::Compiling)
        {
            color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
            if (m_SceneState != SceneState::Edit)
                text = "Scripts changed · Reload on stop";
            else if (m_ScriptStatus == ScriptStatus::Waiting)
                text = ScriptCompiler::IsCompiling() ? "Compiling · Changes pending" : "Script build queued";
            else
                text = m_PendingPlayAfterCompile ? "Compiling before Play..." : "Compiling scripts...";
        }
        else if (m_ScriptStatus != ScriptStatus::Ready)
        {
            text = m_ScriptStatus == ScriptStatus::LoadFailed ? "Script reload failed" : "Script compilation failed";
            color = ImVec4(0.96f, 0.5f, 0.42f, 1);
        }
        ImGui::SetCursorPosX(8.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        if (ImGui::Selectable(text, false, 0, ImVec2(ImGui::CalcTextSize(text).x + 10, ImGui::GetTextLineHeight())))
            m_FocusScriptConsole = true;
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Open Console");
    }

    void EditorLayer::UI_Toolbar()
    {
        ImGuiWindowClass toolbarWindowClass;
        toolbarWindowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_HiddenTabBar;
        ImGui::SetNextWindowClass(&toolbarWindowClass);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 2));
        const bool visible = ImGui::Begin("##toolbar", nullptr,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        if (!visible)
        {
            ImGui::End();
            return;
        }

        enum class ToolbarIcon { Select, Move, Rotate, Scale, Layers, Play, Simulate, Stop };
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        const float size = std::max(1.0f, std::min({ImGui::GetContentRegionAvail().y,
                                                   ImGui::GetFrameHeight() * 1.4f, width / 8.0f}));
        const float unit = size / 32.0f;
        const float thickness = 1.8f * unit;
        const float start = ImGui::GetCursorPosX();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ImGui::GetContentRegionAvail().y - size) * 0.5f);
        ImGui::SetCursorPosX(start + 4.0f * unit);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f * unit, 0));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));

        auto drawIcon = [&](ToolbarIcon icon, ImU32 color)
        {
            const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
            auto point = [center, unit](float x, float y)
            {
                return ImVec2(center.x + (x - 12.0f) * unit, center.y + (y - 12.0f) * unit);
            };
            auto drawCorner = [&](ImVec2 start, ImVec2 corner, ImVec2 end)
            {
                const ImVec2 points[] = {start, corner, end};
                drawList->AddPolyline(points, IM_ARRAYSIZE(points), color, ImDrawFlags_None, thickness);
            };

            switch (icon)
            {
                case ToolbarIcon::Select:
                {
                    const ImVec2 cursor[] = {
                        point(4, 3), point(20, 12), point(13, 13.5f), point(17.5f, 20),
                        point(14.5f, 22), point(10, 15.5f), point(6, 21)
                    };
                    drawList->AddPolyline(cursor, IM_ARRAYSIZE(cursor), color, ImDrawFlags_Closed, thickness);
                    break;
                }
                case ToolbarIcon::Move:
                    drawList->AddLine(point(2, 12), point(22, 12), color, thickness);
                    drawList->AddLine(point(12, 2), point(12, 22), color, thickness);
                    drawCorner(point(8.5f, 5.5f), point(12, 2), point(15.5f, 5.5f));
                    drawCorner(point(8.5f, 18.5f), point(12, 22), point(15.5f, 18.5f));
                    drawCorner(point(5.5f, 8.5f), point(2, 12), point(5.5f, 15.5f));
                    drawCorner(point(18.5f, 8.5f), point(22, 12), point(18.5f, 15.5f));
                    break;
                case ToolbarIcon::Rotate:
                    drawList->PathArcTo(center, 9.0f * unit, IM_PI * 0.12f, IM_PI * 1.88f);
                    drawList->PathStroke(color, ImDrawFlags_None, thickness);
                    drawCorner(point(14, 9), point(20.5f, 9), point(20.5f, 2.5f));
                    break;
                case ToolbarIcon::Scale:
                    drawList->AddLine(point(3, 21), point(21, 3), color, thickness);
                    drawCorner(point(3, 13), point(3, 21), point(11, 21));
                    drawCorner(point(13, 3), point(21, 3), point(21, 11));
                    break;
                case ToolbarIcon::Layers:
                {
                    const ImVec2 layer[] = {point(2, 7), point(12, 2), point(22, 7), point(12, 12)};
                    drawList->AddPolyline(layer, IM_ARRAYSIZE(layer), color, ImDrawFlags_Closed, thickness);
                    drawCorner(point(2, 12), point(12, 17), point(22, 12));
                    drawCorner(point(2, 17), point(12, 22), point(22, 17));
                    break;
                }
                case ToolbarIcon::Play:
                    drawList->AddTriangleFilled(point(6, 3), point(21, 12), point(6, 21), color);
                    break;
                case ToolbarIcon::Simulate:
                {
                    const ImVec2 cube[] = {point(12, 2), point(21, 7), point(21, 17),
                                           point(12, 22), point(3, 17), point(3, 7)};
                    drawList->AddPolyline(cube, IM_ARRAYSIZE(cube), color, ImDrawFlags_Closed, thickness);
                    drawCorner(point(3, 7), point(12, 12), point(21, 7));
                    drawList->AddLine(point(12, 12), point(12, 22), color, thickness);
                    break;
                }
                case ToolbarIcon::Stop:
                    drawList->AddRectFilled(point(4, 4), point(20, 20), color, 2.0f * unit);
                    break;
            }
        };

        auto button = [&](const char* identifier, ToolbarIcon icon, bool selected, const char* tooltip)
        {
            if (selected)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_HeaderActive]);
            const bool clicked = ImGui::Button(identifier, ImVec2(size, size));
            if (selected)
                ImGui::PopStyleColor();

            const bool highlighted = selected || ImGui::IsItemHovered() || ImGui::IsItemActive();
            const ImU32 color = icon == ToolbarIcon::Stop
                    ? ImGui::GetColorU32(ImVec4(1.0f, 0.48f, 0.43f, 1.0f))
                    : ImGui::GetColorU32(ImGuiCol_Text, highlighted ? 1.0f : 0.78f);
            drawIcon(icon, color);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", tooltip);
            return clicked;
        };

        if (button("##Select", ToolbarIcon::Select, m_GizmoType == -1, "Select (Q)"))
            m_GizmoType = -1;
        ImGui::SameLine();
        if (button("##Move", ToolbarIcon::Move, m_GizmoType == ImGuizmo::TRANSLATE, "Move (W)"))
            m_GizmoType = ImGuizmo::TRANSLATE;
        ImGui::SameLine();
        if (button("##Rotate", ToolbarIcon::Rotate, m_GizmoType == ImGuizmo::ROTATE, "Rotate (E)"))
            m_GizmoType = ImGuizmo::ROTATE;
        ImGui::SameLine();
        if (button("##Scale", ToolbarIcon::Scale, m_GizmoType == ImGuizmo::SCALE, "Scale (R)"))
            m_GizmoType = ImGuizmo::SCALE;

        const ImVec2 separator = ImGui::GetItemRectMax();
        drawList->AddLine(ImVec2(separator.x + 6 * unit, separator.y - 24 * unit),
                          ImVec2(separator.x + 6 * unit, separator.y - 8 * unit),
                          ImGui::GetColorU32(ImGuiCol_Text, 0.3f));
        ImGui::SameLine(0, 12 * unit);
        if (button("##SceneUI", ToolbarIcon::Layers, EditorSettings::Get().ShowSceneUserInterface,
                   EditorSettings::Get().ShowSceneUserInterface ? "Hide UI in the Scene view" : "Show UI in the Scene view"))
            EditorSettings::Get().ShowSceneUserInterface = !EditorSettings::Get().ShowSceneUserInterface;

        // 窄窗口中优先保证运行按钮与左侧工具互不遮挡。
        ImGui::SameLine(0, 6 * unit);
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), start + width * 0.5f - size - unit));
        const bool playing = m_SceneState == SceneState::Play;
        const bool simulating = m_SceneState == SceneState::Simulate;
        ImGui::BeginDisabled(!m_ActiveScene);
        const bool playClicked = button("##Play", playing ? ToolbarIcon::Stop : ToolbarIcon::Play,
                                        false, playing ? "Stop play mode" : "Play");
        ImGui::SameLine();
        const bool simulateClicked = button("##Simulate", simulating ? ToolbarIcon::Stop : ToolbarIcon::Simulate,
                                            false, simulating ? "Stop simulation" : "Simulate physics");
        ImGui::EndDisabled();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if ((playClicked && playing) || (simulateClicked && simulating))
            OnSceneStop();
        else if (playClicked)
            OnScenePlay();
        else if (simulateClicked)
            OnSceneSimulate();
        ImGui::End();
    }

    bool EditorLayer::IsTilemapMoveEntityActive()
    {
        if (m_SceneState != SceneState::Edit)
            return false;

        return m_TileMapEditorPanel.IsMoveEntityModeEnabled();
    }

    void EditorLayer::UpdateTilemapPaintSession()
    {
        if (m_SceneState != SceneState::Edit)
            return;

        Entity selectedEntity = m_SceneHierarchyPanel.GetSelectedEntity();
        UUID currentTilemapEntityUUID = 0;
        bool isTilemapEditTarget = false;

        if (selectedEntity && selectedEntity.HasComponent<TilemapComponent>())
        {
            const TilemapComponent& tilemapComponent = selectedEntity.GetComponent<TilemapComponent>();
            if (tilemapComponent.TileMapHandle != 0 && Project::GetActive())
            {
                auto assetManager = ResourceSystem::GetAssetManager();
                if (assetManager && assetManager->IsAssetHandleValid(tilemapComponent.TileMapHandle)
                    && assetManager->GetAsset(tilemapComponent.TileMapHandle))
                {
                    isTilemapEditTarget = true;
                    currentTilemapEntityUUID = selectedEntity.GetUUID();
                }
            }
        }

        const bool tileMapEditorWindowClosed = m_TileMapEditorWasVisible && !m_ShowTileMapEditor;
        const bool leftTilemapEditTarget = m_TilemapPaintSessionEntityUUID != 0 && !isTilemapEditTarget;
        const bool switchedTilemapEntity = isTilemapEditTarget && m_TilemapPaintSessionEntityUUID != 0
            && currentTilemapEntityUUID != m_TilemapPaintSessionEntityUUID;

        if (tileMapEditorWindowClosed || leftTilemapEditTarget || switchedTilemapEntity)
        {
            m_TileMapEditorPanel.ClearScenePaintSession();
            ResetTilemapBoxSelection();
            m_TilemapHoveredTile = {TileMapCoordinateUtility::InvalidTileCoordinate,
                                    TileMapCoordinateUtility::InvalidTileCoordinate};
            if (leftTilemapEditTarget || tileMapEditorWindowClosed)
                m_TilemapPaintSessionEntityUUID = 0;
        }

        if (isTilemapEditTarget)
            m_TilemapPaintSessionEntityUUID = currentTilemapEntityUUID;

        m_TileMapEditorWasVisible = m_ShowTileMapEditor;
    }

    bool EditorLayer::IsTilemapEditContextActive()
    {
        if (m_SceneState != SceneState::Edit)
            return false;

        Entity selectedEntity = m_SceneHierarchyPanel.GetSelectedEntity();
        if (!selectedEntity || !selectedEntity.HasComponent<TilemapComponent>())
            return false;

        const TilemapComponent &tilemapComponent = selectedEntity.GetComponent<TilemapComponent>();
        if (tilemapComponent.TileMapHandle == 0)
            return false;

        if (!Project::GetActive())
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager || !assetManager->IsAssetHandleValid(tilemapComponent.TileMapHandle))
            return false;

        return assetManager->GetAsset(tilemapComponent.TileMapHandle) != nullptr;
    }

    bool EditorLayer::IsTilemapPaintActive()
    {
        if (!IsTilemapEditContextActive() || IsTilemapMoveEntityActive())
            return false;

        return m_TileMapEditorPanel.CanPaintInScene();
    }

    bool EditorLayer::TryGetTilemapPaintContext(Entity &outEntity, Ref<TileMapData> &outMapData,
                                                TransformComponent const *&outTransform)
    {
        outEntity = m_SceneHierarchyPanel.GetSelectedEntity();
        if (!outEntity || !outEntity.HasComponent<TilemapComponent>()
            || !outEntity.HasComponent<TransformComponent>())
            return false;

        const TilemapComponent &tilemapComponent = outEntity.GetComponent<TilemapComponent>();
        if (tilemapComponent.TileMapHandle == 0)
            return false;

        if (m_TileMapEditorPanel.GetTileMapHandle() != tilemapComponent.TileMapHandle)
            m_TileMapEditorPanel.Open(tilemapComponent.TileMapHandle);

        outMapData = m_TileMapEditorPanel.GetMapData();
        if (!outMapData)
            return false;

        outTransform = &outEntity.GetComponent<TransformComponent>();
        return true;
    }

    void EditorLayer::HandleTilemapScenePaint(bool allowPainting)
    {
        if (m_SceneState != SceneState::Edit)
            return;

        if (!m_ViewportHovered && !m_TilemapViewportCapture)
            return;

        Entity selectedEntity;
        Ref<TileMapData> mapData;
        const TransformComponent *transformComponent = nullptr;
        if (!TryGetTilemapPaintContext(selectedEntity, mapData, transformComponent))
            return;

        if (allowPainting && !IsTilemapPaintActive())
            return;

        if (m_TilemapViewportCapture || m_ViewportFocused || m_ViewportHovered)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_B))
            {
                m_TileMapEditorPanel.SetCurrentTool(TileMapEditorPanel::Tool::Brush);
                ResetTilemapBoxSelection();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_E))
            {
                const bool shiftHeld = ImGui::IsKeyDown(ImGuiKey_LeftShift) || ImGui::IsKeyDown(ImGuiKey_RightShift);
                m_TileMapEditorPanel.SetCurrentTool(
                        shiftHeld ? TileMapEditorPanel::Tool::BoxErase : TileMapEditorPanel::Tool::Eraser);
                ResetTilemapBoxSelection();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_G))
            {
                m_TileMapEditorPanel.SetCurrentTool(TileMapEditorPanel::Tool::BoxFill);
                ResetTilemapBoxSelection();
            }
        }

        const glm::vec2 viewportSize = m_ViewportBounds[1] - m_ViewportBounds[0];
        glm::vec2 viewportMouse = {ImGui::GetMousePos().x - m_ViewportBounds[0].x,
                                   ImGui::GetMousePos().y - m_ViewportBounds[0].y};
        viewportMouse.y = viewportSize.y - viewportMouse.y;

        const float paintPlaneZ = m_EditorScene->GetEntityWorldTranslation(selectedEntity).z;
        const glm::vec3 worldPosition = TilemapEditorUtility::ViewportMouseToWorldOnPlane(
                viewportMouse, viewportSize, m_EditorCamera.GetViewProjection(), paintPlaneZ);

        const glm::mat4 inverseEntityTransform =
                glm::inverse(m_EditorScene->GetEntityWorldTransformMatrix(selectedEntity));
        const glm::vec3 localPosition = inverseEntityTransform * glm::vec4(worldPosition, 1.0f);

        const glm::ivec2 tileCoordinates =
                TilemapEditorUtility::LocalPositionToTileCoordinates(glm::vec2(localPosition), *mapData);

        m_TilemapHoveredTile = tileCoordinates;
        m_TileMapEditorPanel.SetHoveredTileCoordinates(tileCoordinates);

        const bool validTileCoordinate = TileMapCoordinateUtility::IsValidTileCoordinate(tileCoordinates);

        if (!m_TilemapViewportCapture && !m_ViewportHovered)
            return;

        if (ImGuizmo::IsUsing())
            return;

        if (m_TilemapBoxSelecting && !m_TileMapEditorPanel.IsBoxToolActive())
            ResetTilemapBoxSelection();

        if (!allowPainting)
        {
            if (m_TilemapBoxSelecting && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                ResetTilemapBoxSelection();
            return;
        }

        const TileMapEditorPanel::Tool currentTool = m_TileMapEditorPanel.GetCurrentTool();
        if (m_TileMapEditorPanel.IsBoxTool(currentTool))
        {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && validTileCoordinate)
            {
                m_TilemapBoxSelecting = true;
                m_TilemapBoxSelectionStart = tileCoordinates;
                m_TilemapBoxSelectionEnd = tileCoordinates;
            }

            if (m_TilemapBoxSelecting)
            {
                if (validTileCoordinate)
                    m_TilemapBoxSelectionEnd = tileCoordinates;

                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                {
                    if (TileMapCoordinateUtility::IsValidTileCoordinate(m_TilemapBoxSelectionStart)
                        && TileMapCoordinateUtility::IsValidTileCoordinate(m_TilemapBoxSelectionEnd))
                    {
                        m_TileMapEditorPanel.ApplyBoxTool(m_TilemapBoxSelectionStart.x,
                                                          m_TilemapBoxSelectionStart.y,
                                                          m_TilemapBoxSelectionEnd.x,
                                                          m_TilemapBoxSelectionEnd.y);
                    }
                    ResetTilemapBoxSelection();
                }
            }
            return;
        }

        if (!validTileCoordinate)
            return;

        if (Input::IsMouseButtonPressed(Mouse::ButtonLeft))
            m_TileMapEditorPanel.ApplyToolAtTile(tileCoordinates.x, tileCoordinates.y);
    }

    void EditorLayer::ResetTilemapBoxSelection()
    {
        m_TilemapBoxSelecting = false;
        m_TilemapBoxSelectionStart = {TileMapCoordinateUtility::InvalidTileCoordinate,
                                      TileMapCoordinateUtility::InvalidTileCoordinate};
        m_TilemapBoxSelectionEnd = {TileMapCoordinateUtility::InvalidTileCoordinate,
                                    TileMapCoordinateUtility::InvalidTileCoordinate};
    }

    void EditorLayer::DrawTilemapBoxSelectionOverlay(Entity selectedEntity, float cellSize)
    {
        if (!selectedEntity || !m_EditorScene)
            return;

        if (!m_TilemapBoxSelecting)
            return;

        if (!TileMapCoordinateUtility::IsValidTileCoordinate(m_TilemapBoxSelectionStart)
            || !TileMapCoordinateUtility::IsValidTileCoordinate(m_TilemapBoxSelectionEnd))
            return;

        int32_t minTileX = m_TilemapBoxSelectionStart.x;
        int32_t maxTileX = m_TilemapBoxSelectionEnd.x;
        int32_t minTileY = m_TilemapBoxSelectionStart.y;
        int32_t maxTileY = m_TilemapBoxSelectionEnd.y;

        if (minTileX > maxTileX)
            std::swap(minTileX, maxTileX);
        if (minTileY > maxTileY)
            std::swap(minTileY, maxTileY);

        const glm::mat4 entityTransform = m_EditorScene->GetEntityWorldTransformMatrix(selectedEntity);
        const glm::vec2 selectionBottomLeft =
                TileMapCoordinateUtility::TileLocalBottomLeft(minTileX, minTileY, cellSize);
        const glm::vec2 selectionTopRight = TileMapCoordinateUtility::TileLocalBottomLeft(
                maxTileX + 1, maxTileY + 1, cellSize);

        const bool isBoxErase =
                m_TileMapEditorPanel.GetCurrentTool() == TileMapEditorPanel::Tool::BoxErase;
        const glm::vec4 fillColor =
                isBoxErase ? glm::vec4(1.0f, 0.35f, 0.35f, 0.22f) : glm::vec4(0.35f, 0.9f, 0.45f, 0.22f);
        const glm::vec4 borderColor =
                isBoxErase ? glm::vec4(1.0f, 0.45f, 0.45f, 0.85f) : glm::vec4(0.45f, 1.0f, 0.55f, 0.85f);

        const glm::vec3 selectionCenter = {
                (selectionBottomLeft.x + selectionTopRight.x) * 0.5f,
                (selectionBottomLeft.y + selectionTopRight.y) * 0.5f,
                0.04f};
        const glm::vec3 selectionScale = {
                selectionTopRight.x - selectionBottomLeft.x,
                selectionTopRight.y - selectionBottomLeft.y,
                1.0f};

        glm::mat4 selectionTransform = entityTransform
                * glm::translate(glm::mat4(1.0f), selectionCenter)
                * glm::scale(glm::mat4(1.0f), selectionScale);

        Renderer2D::DrawRect(selectionTransform, fillColor);

        const glm::vec3 cornerBottomLeft = entityTransform
                * glm::vec4(selectionBottomLeft.x, selectionBottomLeft.y, 0.04f, 1.0f);
        const glm::vec3 cornerBottomRight = entityTransform
                * glm::vec4(selectionTopRight.x, selectionBottomLeft.y, 0.04f, 1.0f);
        const glm::vec3 cornerTopRight =
                entityTransform * glm::vec4(selectionTopRight.x, selectionTopRight.y, 0.04f, 1.0f);
        const glm::vec3 cornerTopLeft = entityTransform
                * glm::vec4(selectionBottomLeft.x, selectionTopRight.y, 0.04f, 1.0f);
        Renderer2D::DrawLine(cornerBottomLeft, cornerBottomRight, borderColor);
        Renderer2D::DrawLine(cornerBottomRight, cornerTopRight, borderColor);
        Renderer2D::DrawLine(cornerTopRight, cornerTopLeft, borderColor);
        Renderer2D::DrawLine(cornerTopLeft, cornerBottomLeft, borderColor);
    }

    static const TileDef *ResolveEditorPaintPreviewTileDefinition(
            const TileMapData &mapData,
            const TileSet &tileSet,
            int32_t tileX,
            int32_t tileY,
            uint16_t selectedTileIdentifier,
            uint32_t &quarterTurnsClockwise,
            bool &mirrorHorizontal,
            bool &mirrorVertical)
    {
        quarterTurnsClockwise = 0;
        mirrorHorizontal = false;
        mirrorVertical = false;

        const TileDef *tileDefinition = tileSet.GetTileDef(selectedTileIdentifier);
        if (tileDefinition)
            return tileDefinition;

        if (!tileSet.GetRuleTileDefinition(selectedTileIdentifier))
            return nullptr;

        const RuleTileResolveResult resolved = RuleTileResolver::Resolve(
                mapData, tileSet, tileX, tileY, selectedTileIdentifier);
        if (!resolved.HasOutput)
            return nullptr;

        quarterTurnsClockwise = resolved.QuarterTurnsClockwise;
        mirrorHorizontal = resolved.MirrorHorizontal;
        mirrorVertical = resolved.MirrorVertical;
        return tileSet.GetTileDef(resolved.OutputTileIdentifier);
    }

    static void ApplyPreviewTextureCoordinateTransform(std::array<glm::vec2, 4> &textureCoordinates,
                                                      uint32_t quarterTurnsClockwise,
                                                      bool mirrorHorizontal,
                                                      bool mirrorVertical)
    {
        if (quarterTurnsClockwise == 0 && !mirrorHorizontal && !mirrorVertical)
            return;

        glm::vec2 mutableCoordinates[4] = {
                textureCoordinates[0], textureCoordinates[1], textureCoordinates[2],
                textureCoordinates[3]};
        RuleTileResolver::ApplyTextureCoordinateTransform(
                mutableCoordinates, quarterTurnsClockwise, mirrorHorizontal, mirrorVertical);
        textureCoordinates[0] = mutableCoordinates[0];
        textureCoordinates[1] = mutableCoordinates[1];
        textureCoordinates[2] = mutableCoordinates[2];
        textureCoordinates[3] = mutableCoordinates[3];
    }

    void EditorLayer::DrawTilemapGhostPreviewInViewport()
    {
        if (m_SceneState != SceneState::Edit || !TileMapCoordinateUtility::IsValidTileCoordinate(m_TilemapHoveredTile)
            || !IsTilemapPaintActive())
            return;

        Entity selectedEntity;
        Ref<TileMapData> mapData;
        const TransformComponent *transformComponent = nullptr;
        if (!TryGetTilemapPaintContext(selectedEntity, mapData, transformComponent))
            return;

        const uint16_t selectedTileIdentifier = m_TileMapEditorPanel.GetSelectedTileID();
        if (selectedTileIdentifier == 0)
            return;

        if (m_TileMapEditorPanel.GetCurrentTool() == TileMapEditorPanel::Tool::Eraser
            || m_TileMapEditorPanel.GetCurrentTool() == TileMapEditorPanel::Tool::BoxErase
            || m_TileMapEditorPanel.IsBoxToolActive())
            return;

        Ref<TileSet> tileSet = m_TileMapEditorPanel.GetTileSet();
        if (!tileSet)
            return;

        uint32_t quarterTurnsClockwise = 0;
        bool mirrorHorizontal = false;
        bool mirrorVertical = false;
        const TileDef *tileDefinition = ResolveEditorPaintPreviewTileDefinition(
                *mapData, *tileSet, m_TilemapHoveredTile.x, m_TilemapHoveredTile.y,
                selectedTileIdentifier, quarterTurnsClockwise, mirrorHorizontal, mirrorVertical);
        if (!tileDefinition || tileDefinition->SourceType != TileSourceType::Atlas)
            return;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return;

        const auto &atlasSources = tileSet->GetAtlasSources();
        if (tileDefinition->AtlasSourceIndex >= atlasSources.size())
            return;

        const TileAtlasSource &atlasSource = atlasSources[tileDefinition->AtlasSourceIndex];
        Ref<Texture2D> atlasTexture =
                std::static_pointer_cast<Texture2D>(assetManager->GetAsset(atlasSource.TextureHandle));
        if (!atlasTexture)
            return;

        const float cellSize = mapData->GetCellSize();
        const glm::vec2 tileBottomLeft = TileMapCoordinateUtility::TileLocalBottomLeft(
                m_TilemapHoveredTile.x, m_TilemapHoveredTile.y, cellSize);

        const glm::mat4 entityTransform = m_EditorScene->GetEntityWorldTransformMatrix(selectedEntity);
        const glm::vec3 worldBottomLeft =
                entityTransform * glm::vec4(tileBottomLeft.x, tileBottomLeft.y, 0.06f, 1.0f);
        const glm::vec3 worldBottomRight =
                entityTransform * glm::vec4(tileBottomLeft.x + cellSize, tileBottomLeft.y, 0.06f, 1.0f);
        const glm::vec3 worldTopLeft =
                entityTransform * glm::vec4(tileBottomLeft.x, tileBottomLeft.y + cellSize, 0.06f, 1.0f);
        const glm::vec3 worldTopRight = entityTransform
                * glm::vec4(tileBottomLeft.x + cellSize, tileBottomLeft.y + cellSize, 0.06f, 1.0f);

        const glm::vec2 viewportSize = m_ViewportBounds[1] - m_ViewportBounds[0];
        const glm::vec2 viewportOrigin = m_ViewportBounds[0];
        const glm::mat4 viewProjection = m_EditorCamera.GetViewProjection();

        const glm::vec2 screenBottomLeft =
                TilemapEditorUtility::WorldToViewportScreen(worldBottomLeft, viewportSize, viewportOrigin, viewProjection);
        const glm::vec2 screenBottomRight = TilemapEditorUtility::WorldToViewportScreen(
                worldBottomRight, viewportSize, viewportOrigin, viewProjection);
        const glm::vec2 screenTopLeft =
                TilemapEditorUtility::WorldToViewportScreen(worldTopLeft, viewportSize, viewportOrigin, viewProjection);
        const glm::vec2 screenTopRight =
                TilemapEditorUtility::WorldToViewportScreen(worldTopRight, viewportSize, viewportOrigin, viewProjection);

        const float textureWidth = (float)atlasTexture->GetWidth();
        const float textureHeight = (float)atlasTexture->GetHeight();
        const float tilePixelSize = (float)atlasSource.TileSize;
        if (tilePixelSize <= 0.0f)
            return;

        const glm::ivec4 pixelRect = SpriteSheetUtility::AtlasGridCoordsToPixelRect(
                tileDefinition->AtlasCoords, static_cast<uint32_t>(tilePixelSize));
        std::array<glm::vec2, 4> imguiQuadUVs =
                SpriteSheetUtility::PixelRectToImGuiQuadUVsForScreenCorners(
                        pixelRect, atlasTexture->GetWidth(), atlasTexture->GetHeight());
        ApplyPreviewTextureCoordinateTransform(
                imguiQuadUVs, quarterTurnsClockwise, mirrorHorizontal, mirrorVertical);

        ImDrawList *drawList = ImGui::GetWindowDrawList();
        drawList->AddImageQuad((ImTextureID)(uint64_t)atlasTexture->GetRendererID(),
                               ImVec2(screenBottomLeft.x, screenBottomLeft.y),
                               ImVec2(screenBottomRight.x, screenBottomRight.y),
                               ImVec2(screenTopRight.x, screenTopRight.y),
                               ImVec2(screenTopLeft.x, screenTopLeft.y),
                               ImVec2(imguiQuadUVs[0].x, imguiQuadUVs[0].y),
                               ImVec2(imguiQuadUVs[1].x, imguiQuadUVs[1].y),
                               ImVec2(imguiQuadUVs[2].x, imguiQuadUVs[2].y),
                               ImVec2(imguiQuadUVs[3].x, imguiQuadUVs[3].y),
                               IM_COL32(255, 255, 255, 180));
    }

    void EditorLayer::DrawTilemapEditOverlay()
    {
        if (m_SceneState != SceneState::Edit)
            return;

        Entity selectedEntity = m_SceneHierarchyPanel.GetSelectedEntity();
        if (!selectedEntity || !selectedEntity.HasComponent<TilemapComponent>()
            || !selectedEntity.HasComponent<TransformComponent>())
            return;

        Ref<TileMapData> mapData = m_TileMapEditorPanel.GetMapData();
        if (!mapData)
            return;

        const glm::mat4 entityTransform = m_EditorScene->GetEntityWorldTransformMatrix(selectedEntity);

        const float cellSize = mapData->GetCellSize();
        const TileMapEditorGridBounds gridBounds =
                TileMapCoordinateUtility::GetEditorGridBounds(*mapData);

        const glm::vec4 gridColor = {0.4f, 0.8f, 1.0f, 0.35f};
        const glm::vec4 borderColor = {0.9f, 0.9f, 0.2f, 0.7f};

        const glm::vec2 gridBottomLeft = TileMapCoordinateUtility::TileLocalBottomLeft(
                gridBounds.MinTileX, gridBounds.MinTileY, cellSize);
        const glm::vec2 gridTopRight = TileMapCoordinateUtility::TileLocalBottomLeft(
                gridBounds.MaxTileX + 1, gridBounds.MaxTileY + 1, cellSize);

        for (int32_t gridX = gridBounds.MinTileX; gridX <= gridBounds.MaxTileX + 1; ++gridX)
        {
            const float localX = TileMapCoordinateUtility::TileLocalBottomLeft(gridX, 0, cellSize).x;
            const glm::vec3 start = entityTransform * glm::vec4(localX, gridBottomLeft.y, 0.02f, 1.0f);
            const glm::vec3 end = entityTransform * glm::vec4(localX, gridTopRight.y, 0.02f, 1.0f);
            Renderer2D::DrawLine(start, end, gridColor);
        }

        for (int32_t gridY = gridBounds.MinTileY; gridY <= gridBounds.MaxTileY + 1; ++gridY)
        {
            const float localY = TileMapCoordinateUtility::TileLocalBottomLeft(0, gridY, cellSize).y;
            const glm::vec3 start = entityTransform * glm::vec4(gridBottomLeft.x, localY, 0.02f, 1.0f);
            const glm::vec3 end = entityTransform * glm::vec4(gridTopRight.x, localY, 0.02f, 1.0f);
            Renderer2D::DrawLine(start, end, gridColor);
        }

        const glm::vec3 cornerBottomLeft =
                entityTransform * glm::vec4(gridBottomLeft.x, gridBottomLeft.y, 0.02f, 1.0f);
        const glm::vec3 cornerBottomRight =
                entityTransform * glm::vec4(gridTopRight.x, gridBottomLeft.y, 0.02f, 1.0f);
        const glm::vec3 cornerTopRight =
                entityTransform * glm::vec4(gridTopRight.x, gridTopRight.y, 0.02f, 1.0f);
        const glm::vec3 cornerTopLeft =
                entityTransform * glm::vec4(gridBottomLeft.x, gridTopRight.y, 0.02f, 1.0f);

        Renderer2D::DrawLine(cornerBottomLeft, cornerBottomRight, borderColor);
        Renderer2D::DrawLine(cornerBottomRight, cornerTopRight, borderColor);
        Renderer2D::DrawLine(cornerTopRight, cornerTopLeft, borderColor);
        Renderer2D::DrawLine(cornerTopLeft, cornerBottomLeft, borderColor);

        DrawTilemapBoxSelectionOverlay(selectedEntity, cellSize);

        if (TileMapCoordinateUtility::IsValidTileCoordinate(m_TilemapHoveredTile)
            && !m_TilemapBoxSelecting && !m_TileMapEditorPanel.IsBoxToolActive())
        {
            const glm::vec2 tileCenter = TileMapCoordinateUtility::TileLocalCenter(
                    m_TilemapHoveredTile.x, m_TilemapHoveredTile.y, cellSize);

            glm::mat4 highlightTransform = entityTransform
                    * glm::translate(glm::mat4(1.0f), glm::vec3(tileCenter.x, tileCenter.y, 0.05f))
                    * glm::scale(glm::mat4(1.0f), glm::vec3(cellSize * 0.98f, cellSize * 0.98f, 1.0f));

            const glm::vec4 highlightColor = {0.3f, 0.85f, 1.0f, 0.25f};
            Renderer2D::DrawRect(highlightTransform, highlightColor);

            const uint16_t selectedTileIdentifier = m_TileMapEditorPanel.GetSelectedTileID();
            if (IsTilemapPaintActive() && selectedTileIdentifier != 0
                && m_TileMapEditorPanel.GetCurrentTool() != TileMapEditorPanel::Tool::Eraser
                && m_TileMapEditorPanel.GetCurrentTool() != TileMapEditorPanel::Tool::BoxErase)
            {
                Ref<TileSet> tileSet = m_TileMapEditorPanel.GetTileSet();
                if (tileSet)
                {
                    uint32_t quarterTurnsClockwise = 0;
                    bool mirrorHorizontal = false;
                    bool mirrorVertical = false;
                    const TileDef *tileDefinition = ResolveEditorPaintPreviewTileDefinition(
                            *mapData, *tileSet, m_TilemapHoveredTile.x, m_TilemapHoveredTile.y,
                            selectedTileIdentifier, quarterTurnsClockwise, mirrorHorizontal,
                            mirrorVertical);
                    if (tileDefinition && tileDefinition->SourceType == TileSourceType::Atlas)
                    {
                        const auto &atlasSources = tileSet->GetAtlasSources();
                        if (tileDefinition->AtlasSourceIndex < atlasSources.size())
                        {
                            auto assetManager = ResourceSystem::GetAssetManager();
                            if (assetManager)
                            {
                                const TileAtlasSource &atlasSource =
                                        atlasSources[tileDefinition->AtlasSourceIndex];
                                Ref<Texture2D> atlasTexture = std::static_pointer_cast<Texture2D>(
                                        assetManager->GetAsset(atlasSource.TextureHandle));
                                if (atlasTexture && atlasSource.TileSize > 0)
                                {
                                    std::array<glm::vec2, 4> textureCoordinates =
                                            SpriteSheetUtility::AtlasGridCoordsToWorldQuadUVs(
                                                    tileDefinition->AtlasCoords, atlasSource.TileSize,
                                                    atlasTexture->GetWidth(), atlasTexture->GetHeight());
                                    ApplyPreviewTextureCoordinateTransform(
                                            textureCoordinates, quarterTurnsClockwise, mirrorHorizontal,
                                            mirrorVertical);

                                    glm::mat4 ghostTransform = entityTransform
                                            * glm::translate(glm::mat4(1.0f),
                                                             glm::vec3(tileCenter.x, tileCenter.y, 0.06f))
                                            * glm::scale(glm::mat4(1.0f),
                                                         glm::vec3(cellSize * 0.98f, cellSize * 0.98f, 1.0f));

                                    Renderer2D::DrawQuadUV(ghostTransform, atlasTexture, textureCoordinates, 1.0f,
                                                          glm::vec4(1.0f, 1.0f, 1.0f, 0.55f));
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    void EditorLayer::DrawHistory()
    {
        ImGui::SetNextWindowSize(ImVec2(300, 360), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("History", &m_ShowHistory))
        {
            ImGui::BeginDisabled(m_SceneState != SceneState::Edit || m_GizmoTransformCaptureActive);
            const size_t cursor = m_CommandHistory.GetCursor();
            size_t target = cursor;
            for (size_t index = 0; index <= m_CommandHistory.GetCount(); ++index)
            {
                ImGui::PushID(static_cast<int>(index));
                if (index > cursor)
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                const char* name = index ? m_CommandHistory.GetDescription(index - 1).c_str() : "Oldest State";
                if (ImGui::Selectable(name, index == cursor))
                    target = index;
                if (index > cursor)
                    ImGui::PopStyleColor();
                ImGui::PopID();
            }
            ImGui::EndDisabled();
            while (target < m_CommandHistory.GetCursor() && m_CommandHistory.Undo()) {}
            while (target > m_CommandHistory.GetCursor() && m_CommandHistory.Redo()) {}
        }
        ImGui::End();
    }
} // namespace Himii
