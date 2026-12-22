#include "Engine.h"
#include "EngineCore/Core/FileSystem.h"
#include "EngineCore/Core/EntryPoint.h"
#include "EngineCore/Core/Input.h"
#include "Project/Project.h"
#include "Project/ProjectSerializer.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include <algorithm>
#include "Module/Script/ScriptEngine.h"
#include "Module/Render/RenderCore/Framebuffer.h"
#include "Module/Render/Renderer/SceneColorResolvePass.h"
#include "Module/Render/RHI/RenderCommand.h"
#include "World/World.h"
#include "World/Scene/Components.h"

namespace Himii
{
    static WindowProps ReadPlayerWindow()
    {
        WindowProps properties;
        properties.Player = true;
        const auto project = CreateRef<Project>();
        const auto path = PlatformProcess::GetExecutableDirectory() / GamePackageLayout::ProjectFile;
        if (!std::filesystem::is_regular_file(path) || !ProjectSerializer(project).Deserialize(path))
            return properties;
        const auto& configuration = project->Configuration();
        const auto& player = configuration.Player;
        properties.Title = player.WindowTitle.empty() ? configuration.ProductName() : player.WindowTitle;
        properties.Width = std::clamp(player.Width, 320, 16384);
        properties.Height = std::clamp(player.Height, 200, 16384);
        properties.Maximized = false;
        properties.CenterOnScreen = !player.Fullscreen;
        properties.Fullscreen = player.Fullscreen;
        properties.VSync = player.VSync;
        return properties;
    }

    class RuntimeLayer : public Himii::Layer {
    public:
        RuntimeLayer() : Layer("RuntimeLayer")
        {
        }

        void OnEvent(Event& event) override
        {
            if (m_ActiveScene && m_ActiveScene->QueueUserInterfaceEvent(event))
                event.Handled = true;
        }

        void OnAttach() override
        {
            try
            {
                if (LoadGame())
                    return;
            }
            catch (const std::exception& exception)
            {
                HIMII_CORE_ERROR("Cannot start game: {0}", exception.what());
            }
            Application::Get().Close();
        }

        bool LoadGame()
        {
            if (!FileSystem::MountGamePackage())
            {
                HIMII_CORE_ERROR("Cannot open game package or its asset registry: {0}", GamePackageLayout::Package);
                return false;
            }
            const auto projectFile = FileSystem::GetExecutableDirectory() / GamePackageLayout::ProjectFile;
            if (!Project::Load(projectFile))
            {
                HIMII_CORE_ERROR("Cannot load project or game asset registry: {0}", projectFile.u8string());
                return false;
            }

            const auto& configuration = Project::GetConfig();
            if (configuration.AssetDirectory != GamePackageLayout::Assets
                || configuration.ScriptModulePath != GamePackageLayout::Assembly
                || configuration.StartScene.has_root_path())
            {
                HIMII_CORE_ERROR("Invalid published project paths in {0}", projectFile.u8string());
                return false;
            }
            const auto startScenePath = Project::GetAssetFileSystemPath(configuration.StartScene);
            if (!FileSystem::ProjectFileExists(startScenePath))
            {
                HIMII_CORE_ERROR("Startup scene missing from game package: {0}", configuration.StartScene.u8string());
                return false;
            }

            Project::InitializeGameplayDefaultFont();
            if (ImGuiLayer* layer = Application::Get().GetImGuiLayer())
                layer->LoadEditorFonts();

            const auto assembly = Project::GetProjectDirectory() / configuration.ScriptModulePath;
            if (!ScriptEngine::LoadAppAssembly(assembly))
            {
                HIMII_CORE_ERROR("Cannot load game assembly: {0}", assembly.u8string());
                return false;
            }

            m_World = CreateRef<World>();
            Application::Get().SetCurrentWorld(m_World);
            auto scene = CreateRef<Scene>();
            SceneSerializer serializer(scene);
            if (!serializer.Deserialize(startScenePath.string()))
            {
                HIMII_CORE_ERROR("Cannot deserialize startup scene: {0}", configuration.StartScene.u8string());
                return false;
            }
            ScriptEngine::SetActiveSceneRelativePath(configuration.StartScene.generic_u8string());
            m_ActiveScene = scene;
            m_World->SetActiveScene(scene);
            m_World->OnRuntimeStart();

            auto& window = Application::Get().GetWindow();
            scene->OnViewportResize(window.GetFramebufferWidth(), window.GetFramebufferHeight());
            EnsureHdrFramebuffer(window.GetFramebufferWidth(), window.GetFramebufferHeight());
            return true;
        }

        void OnUpdate(Timestep ts) override
        {
            if (!m_ActiveScene || !m_World)
                return;

            auto& window = Application::Get().GetWindow();
            const uint32_t framebufferWidth = window.GetFramebufferWidth();
            const uint32_t framebufferHeight = window.GetFramebufferHeight();
            m_ActiveScene->OnViewportResize(framebufferWidth, framebufferHeight);
            EnsureHdrFramebuffer(framebufferWidth, framebufferHeight);
            if (!m_HdrFramebuffer)
                return;

            Scene::UserInterfacePointerFrameInput userInterfacePointerInput{};
            userInterfacePointerInput.Enabled = true;
            userInterfacePointerInput.HasPosition = true;
            const glm::vec2 mousePosition = Input::GetMousePosition();
            float framebufferCursorX = 0.0f;
            float framebufferCursorY = 0.0f;
            window.MapWindowCursorToFramebufferPixels(
                    mousePosition.x, mousePosition.y, framebufferCursorX, framebufferCursorY);
            // 窗口/帧缓冲光标 Y 向下；UI ortho Y 向上。
            userInterfacePointerInput.PositionInTargetPixels = {
                    framebufferCursorX,
                    static_cast<float>(framebufferHeight) - framebufferCursorY};
            const bool primaryButtonHeld = Input::IsMouseButtonPressed(Mouse::ButtonLeft);
            userInterfacePointerInput.PrimaryButtonHeld = primaryButtonHeld;
            userInterfacePointerInput.PrimaryButtonPressedThisFrame =
                    primaryButtonHeld && !m_PrimaryButtonWasHeld;
            userInterfacePointerInput.PrimaryButtonReleasedThisFrame =
                    !primaryButtonHeld && m_PrimaryButtonWasHeld;
            m_PrimaryButtonWasHeld = primaryButtonHeld;
            m_ActiveScene->SetUserInterfacePointerInput(userInterfacePointerInput);

            glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
            float exposure = SceneColorResolvePass::DefaultExposure;
            bool cameraIsOrthographic = false;
            Entity primaryCameraEntity = m_ActiveScene->GetPrimaryCameraEntity();
            if (primaryCameraEntity && primaryCameraEntity.HasComponent<CameraComponent>())
            {
                const CameraComponent &cameraComponent =
                        primaryCameraEntity.GetComponent<CameraComponent>();
                clearColor = cameraComponent.Camera.GetBackgroundColor();
                exposure = SceneColorResolvePass::ClampExposure(cameraComponent.Exposure);
                cameraIsOrthographic = cameraComponent.Camera.GetProjectionType()
                        == SceneCamera::ProjectionType::Orthographic;
            }

            m_HdrFramebuffer->Bind();
            RenderCommand::SetClearColor(clearColor);
            RenderCommand::Clear();
            m_World->OnUpdateRuntime(ts, false);
            m_HdrFramebuffer->Unbind();

            RenderCommand::SetViewport(0, 0, framebufferWidth, framebufferHeight);
            SceneColorResolvePass::Resolve(
                    m_HdrFramebuffer, exposure,
                    SceneColorResolvePass::SelectEncoding(
                            Project::GetActive() && Project::GetConfig().Is2D,
                            cameraIsOrthographic));
            RenderCommand::ClearDepth();
            m_ActiveScene->RenderGameUserInterface(framebufferWidth, framebufferHeight);
        }

        private:
        void EnsureHdrFramebuffer(uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0)
                return;

            if (!m_HdrFramebuffer)
            {
                FramebufferSpecification specification{width, height};
                specification.Attachments = {FramebufferFormat::RGBA16F, FramebufferFormat::Depth};
                m_HdrFramebuffer = Framebuffer::Create(specification);
                return;
            }

            const FramebufferSpecification &specification = m_HdrFramebuffer->GetSpecification();
            if (specification.Width != width || specification.Height != height)
                m_HdrFramebuffer->Resize(width, height);
        }

        Ref<World> m_World;
        Ref<Scene> m_ActiveScene;
        Ref<Framebuffer> m_HdrFramebuffer;
        bool m_PrimaryButtonWasHeld = false;
    };

    class Runtime : public Application {
    public:
        Runtime(const ApplicationCommandLineArgs &args) : Application("Himii Game Engine", args, ReadPlayerWindow())
        {
            PushLayer(new RuntimeLayer());
        }

        ~Runtime()
        {
        }
    };

    Application *CreateApplication(ApplicationCommandLineArgs args)
    {
        return new Runtime(args);
    }
} // namespace Himii
