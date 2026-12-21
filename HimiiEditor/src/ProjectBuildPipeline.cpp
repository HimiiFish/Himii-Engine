#include "ProjectBuildPipeline.h"

#include "EngineCore/Core/Application.h"
#include "EngineCore/Core/Log.h"
#include "Project/Project.h"
#include "Project/ProjectSerializer.h"
#include "Module/Script/ScriptCompiler.h"

#include "EngineCore/Utils/PlatformUtils.h"
#include <algorithm>
#include <chrono>
#include <future>
#include <cctype>
#include <vector>

namespace Himii
{
    namespace
    {
        constexpr bool WindowsHost = HIMII_BUILD_HOST_WINDOWS;
        constexpr auto RuntimeExecutable = "HimiiRuntime.exe";
        constexpr auto EngineDirectory = "HimiiEngine";
        constexpr const char* EngineFiles[] = {"engine.hpck", "ScriptCore.dll", "ScriptCore.runtimeconfig.json"};
        constexpr auto AssetsDirectory = "assets";
        constexpr auto ProjectFile = "Game.hproj";
        constexpr auto RegistryFile = "AssetRegistry.yaml";
        constexpr auto AssemblyFile = "GameAssembly.dll";
        constexpr auto ScriptProject = "GameAssembly.csproj";
        constexpr auto TemporarySuffix = ".himii-build-tmp";
        constexpr auto BackupSuffix = ".himii-build-bak";

        enum class BuildSessionStage
        {
            Preparing, CompilingGameAssembly, WritingTemporaryPackage, CommittingPackage, CleaningTemporaryDirectory, Finished
        };

        struct PackageInputs
        {
            std::filesystem::path TemplateDirectory;
            std::filesystem::path TemporaryDirectory;
            std::filesystem::path ExecutableFileName;
            std::filesystem::path Assembly;
            std::filesystem::path Assets;
            std::filesystem::path Registry;
            std::vector<std::filesystem::path> NativeDependencies;
            bool IncludeSymbols = false;
        };

        struct BuildSessionState
        {
            bool Active = false;
            bool OwnsTemporaryDirectory = false;
            BuildSessionStage Stage = BuildSessionStage::Preparing;
            ProjectBuildPipelineResult Result{};
            PackageInputs Inputs;
            std::filesystem::path StartupScene;
            std::filesystem::path OutputDirectory;
            std::future<std::string> Work;
            std::vector<std::string> Log;
            std::string StageLabel;
            float ProgressNormalized = 0.0f;
        };

        BuildSessionState& GetSession()
        {
            static BuildSessionState session;
            return session;
        }

        ProjectBuildPipelineResult MakeFailure(const std::string& errorMessage)
        {
            HIMII_CORE_ERROR("Build Pipeline failed: {0}", errorMessage);
            return {false, errorMessage};
        }

        ProjectBuildPipelineResult MakeSuccess()
        {
            return {true, {}};
        }

        void FinishSession(const ProjectBuildPipelineResult& result)
        {
            BuildSessionState& session = GetSession();
            if (session.OwnsTemporaryDirectory && !result.Succeeded)
            {
                session.OwnsTemporaryDirectory = false;
                session.Stage = BuildSessionStage::CleaningTemporaryDirectory;
                session.StageLabel = "Removing incomplete package...";
                session.Log.push_back(result.ErrorMessage);
                session.Log.push_back(session.StageLabel);
                try
                {
                    session.Work = std::async(std::launch::async,
                        [directory = session.Inputs.TemporaryDirectory, message = result.ErrorMessage]
                    {
                        std::error_code error;
                        std::filesystem::remove_all(directory, error);
                        if (error)
                            return message + " Could not remove " + directory.u8string() + ": " + error.message();
                        return message;
                    });
                    return;
                }
                catch (const std::exception& exception)
                {
                    session.Log.push_back(std::string("Could not start cleanup: ") + exception.what());
                }
            }
            session.Log.push_back(result.Succeeded ? "Build succeeded" : result.ErrorMessage);
            session.Result = result;
            session.Stage = BuildSessionStage::Finished;
            session.Active = false;
            session.ProgressNormalized = result.Succeeded ? 1.0f : session.ProgressNormalized;
            session.StageLabel = result.Succeeded ? "Build succeeded" : "Build failed";
        }

        bool CopyFileRequired(const std::filesystem::path& sourcePath,
                              const std::filesystem::path& destinationPath,
                              std::string& errorMessage)
        {
            if (!std::filesystem::exists(sourcePath))
            {
                errorMessage = "Required file missing: " + sourcePath.string();
                return false;
            }

            std::error_code errorCode;
            std::filesystem::create_directories(destinationPath.parent_path(), errorCode);
            if (errorCode)
            {
                errorMessage = "Failed to create directory for " + destinationPath.string() + ": " +
                               errorCode.message();
                return false;
            }

            errorCode.clear();
            std::filesystem::copy_file(sourcePath, destinationPath,
                                       std::filesystem::copy_options::overwrite_existing, errorCode);
            if (errorCode)
            {
                errorMessage = "Failed to copy " + sourcePath.string() + " -> " +
                               destinationPath.string() + ": " + errorCode.message();
                return false;
            }

            return true;
        }

        bool CopyDirectoryRecursiveRequired(const std::filesystem::path& sourceDirectory,
                                            const std::filesystem::path& destinationDirectory,
                                            std::string& errorMessage)
        {
            if (!std::filesystem::exists(sourceDirectory) ||
                !std::filesystem::is_directory(sourceDirectory))
            {
                errorMessage = "Required directory missing: " + sourceDirectory.string();
                return false;
            }

            std::error_code errorCode;
            std::filesystem::create_directories(destinationDirectory, errorCode);
            if (errorCode)
            {
                errorMessage = "Failed to create directory " + destinationDirectory.string() + ": " +
                               errorCode.message();
                return false;
            }

            errorCode.clear();
            std::filesystem::copy(sourceDirectory, destinationDirectory,
                                  std::filesystem::copy_options::recursive |
                                          std::filesystem::copy_options::overwrite_existing,
                                  errorCode);
            if (errorCode)
            {
                errorMessage = "Failed to copy directory " + sourceDirectory.string() + " -> " +
                               destinationDirectory.string() + ": " + errorCode.message();
                return false;
            }

            return true;
        }

        bool IsDirectoryEmpty(const std::filesystem::path& directoryPath, std::string& errorMessage)
        {
            std::error_code errorCode;
            auto directoryIterator = std::filesystem::directory_iterator(directoryPath, errorCode);
            if (errorCode)
            {
                errorMessage = "Failed to inspect output directory: " + errorCode.message();
                return false;
            }

            return directoryIterator == std::filesystem::directory_iterator{};
        }

        bool IsRecognizedPublishPackage(const std::filesystem::path& directoryPath)
        {
            return std::filesystem::exists(directoryPath / ProjectFile)
                    && std::filesystem::exists(directoryPath / EngineDirectory / EngineFiles[0])
                    && std::filesystem::exists(directoryPath / AssemblyFile);
        }

        bool ValidateOutputDirectoryGate(const std::filesystem::path& outputDirectory,
                                         std::string& errorMessage)
        {
            if (!std::filesystem::exists(outputDirectory))
                return true;

            if (!std::filesystem::is_directory(outputDirectory))
            {
                errorMessage = "Output path parent is not a directory: " + outputDirectory.string();
                return false;
            }

            std::string directoryInspectError;
            const bool directoryIsEmpty = IsDirectoryEmpty(outputDirectory, directoryInspectError);
            if (!directoryInspectError.empty())
            {
                errorMessage = directoryInspectError;
                return false;
            }

            if (directoryIsEmpty)
                return true;

            if (IsRecognizedPublishPackage(outputDirectory))
                return true;

            errorMessage =
                    "Output directory is not empty and is not a previous Himii publish package. "
                    "Choose an empty folder, or a folder that already contains Game.hproj, "
                    "HimiiEngine/engine.hpck, and GameAssembly.dll.";
            return false;
        }

        bool IsExportTemplateDirectoryValid(const std::filesystem::path& templateDirectory)
        {
            if (!std::filesystem::is_regular_file(templateDirectory / RuntimeExecutable))
                return false;
            for (const auto& file : EngineFiles)
                if (!std::filesystem::is_regular_file(templateDirectory / EngineDirectory / file))
                    return false;
            return true;
        }

        bool ResolveExportTemplateDirectory(std::filesystem::path& outTemplateDirectory,
                                            std::string& errorMessage)
        {
            const std::filesystem::path editorExecutableDirectory =
                    Application::Get().GetExecutableDir();
            const std::filesystem::path embeddedTemplateDirectory =
                    editorExecutableDirectory / "ExportTemplates" / "Windows";
            const std::filesystem::path sourceTreeRuntimeDirectory =
                    editorExecutableDirectory.parent_path().parent_path() / "HimiiRuntime" / "Release";

            if (IsExportTemplateDirectoryValid(embeddedTemplateDirectory))
            {
                outTemplateDirectory = embeddedTemplateDirectory;
                HIMII_CORE_INFO("Build Pipeline: using Export Templates at {0}",
                                embeddedTemplateDirectory.string());
                return true;
            }

            if (IsExportTemplateDirectoryValid(sourceTreeRuntimeDirectory))
            {
                outTemplateDirectory = sourceTreeRuntimeDirectory;
                HIMII_CORE_INFO("Build Pipeline: using source-tree Release Runtime at {0}",
                                sourceTreeRuntimeDirectory.string());
                return true;
            }

            const bool embeddedTemplateDirectoryExists =
                    std::filesystem::exists(embeddedTemplateDirectory);
            if (!embeddedTemplateDirectoryExists)
            {
                errorMessage =
                        "Export Templates not found at: " + embeddedTemplateDirectory.string() +
                        ". Install or rebuild the editor with Release Export Templates "
                        "(cmake --install / Release Editor POST_BUILD). "
                        "Source-tree fallback also missing: " + sourceTreeRuntimeDirectory.string();
            }
            else
            {
                errorMessage =
                        "Export Templates at " + embeddedTemplateDirectory.string() +
                        " are incomplete (need HimiiRuntime.exe, HimiiEngine/engine.hpck, "
                        "ScriptCore.dll, ScriptCore.runtimeconfig.json). "
                        "Source-tree Release Runtime fallback also missing or incomplete: " +
                        sourceTreeRuntimeDirectory.string();
            }

            return false;
        }

        bool CollectNativeDependencyDllPaths(const std::filesystem::path& templateDirectory,
                                             std::vector<std::filesystem::path>& outDllPaths,
                                             std::string& errorMessage)
        {
            outDllPaths.clear();

            std::error_code errorCode;
            for (const auto& directoryEntry :
                 std::filesystem::directory_iterator(templateDirectory, errorCode))
            {
                if (errorCode)
                    break;

                if (!directoryEntry.is_regular_file())
                    continue;

                std::string extension = directoryEntry.path().extension().string();
                for (char& character : extension)
                    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

                if (extension != ".dll")
                    continue;

                std::string stemName = directoryEntry.path().stem().string();
                for (char& character : stemName)
                    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

                if (stemName == "gameassembly")
                    continue;

                outDllPaths.push_back(directoryEntry.path());
            }

            if (errorCode)
            {
                errorMessage = "Failed to scan Export Template directory for DLLs: " +
                               errorCode.message();
                return false;
            }

            for (const auto& dependencyDllPath : outDllPaths)
            {
                if (!std::filesystem::exists(dependencyDllPath))
                {
                    errorMessage = "Dependency DLL missing: " + dependencyDllPath.string();
                    return false;
                }
            }

            return true;
        }

        bool WritePublishProjectFile(const std::filesystem::path& destinationProjectFilePath,
                                     const std::filesystem::path& startupScene,
                                     std::string& errorMessage)
        {
            if (!Project::GetActive())
            {
                errorMessage = "No active project.";
                return false;
            }

            const ProjectConfig originalConfiguration = Project::GetConfig();
            if (startupScene.is_absolute())
            {
                errorMessage =
                        "StartScene must be a path relative to assets. Absolute StartScene is not allowed: " +
                        startupScene.string();
                return false;
            }

            // 深拷贝后改写发布字段；序列化期间临时写回 active config，作用域结束立即还原，不触碰源 .hproj。
            struct ActiveConfigurationRestorer
            {
                ProjectConfig OriginalConfiguration;
                ~ActiveConfigurationRestorer() { Project::GetConfig() = OriginalConfiguration; }
            } configurationRestorer{originalConfiguration};

            Project::GetConfig().StartScene = startupScene;
            Project::GetConfig().ScriptModulePath = AssemblyFile;
            Project::GetConfig().AssetDirectory = AssetsDirectory;

            ProjectSerializer serializer(Project::GetActive());
            const bool serializeSucceeded =
                    serializer.Serialize(destinationProjectFilePath, true /* omitScriptIDEFields */);

            if (!serializeSucceeded || !std::filesystem::exists(destinationProjectFilePath))
            {
                errorMessage = "Failed to write publish Game.hproj: " + destinationProjectFilePath.string();
                return false;
            }

            return true;
        }

        bool CommitTemporaryPackage(const std::filesystem::path& temporaryDirectory,
                                    const std::filesystem::path& outputDirectory,
                                    std::string& errorMessage)
        {
            auto backupDirectory = outputDirectory;
            backupDirectory += BackupSuffix;
            if (std::filesystem::exists(backupDirectory))
            {
                errorMessage = "Backup directory already exists: " + backupDirectory.u8string();
                return false;
            }

            std::error_code errorCode;
            const bool hadPreviousPackage = std::filesystem::exists(outputDirectory);
            if (hadPreviousPackage)
            {
                std::filesystem::rename(outputDirectory, backupDirectory, errorCode);
                if (errorCode)
                {
                    errorMessage =
                            "Failed to move existing package aside (is the game exe still running?): " +
                            errorCode.message();
                    return false;
                }
            }

            errorCode.clear();
            std::filesystem::rename(temporaryDirectory, outputDirectory, errorCode);
            if (errorCode)
            {
                std::error_code restoreErrorCode;
                if (hadPreviousPackage)
                    std::filesystem::rename(backupDirectory, outputDirectory, restoreErrorCode);

                errorMessage = "Failed to commit build package: " + errorCode.message();
                if (restoreErrorCode)
                    errorMessage += " Restore failed: " + restoreErrorCode.message() + " Backup: " + backupDirectory.u8string();
                return false;
            }

            if (hadPreviousPackage)
                std::filesystem::remove_all(backupDirectory, errorCode);
            if (errorCode)
                HIMII_CORE_WARNING("Unable to remove backup: {0}", backupDirectory.u8string());
            return true;
        }

        bool ValidateProjectInputs(const std::filesystem::path& startupScene, std::string& errorMessage)
        {
            if (!Project::GetActive())
            {
                errorMessage = "No active project. Open a project before building.";
                return false;
            }

            const ProjectConfig& projectConfiguration = Project::GetConfig();
            if (startupScene.is_absolute())
            {
                errorMessage =
                        "StartScene must be a path relative to assets. Absolute StartScene is not allowed: " +
                        startupScene.string();
                return false;
            }

            const std::filesystem::path projectDirectory = Project::GetProjectDirectory();
            const std::filesystem::path sourceProjectFile =
                    projectDirectory / (projectConfiguration.Name + ".hproj");
            const std::filesystem::path assetDirectory = Project::GetAssetDirectory();
            const std::filesystem::path startScenePath =
                    assetDirectory / startupScene;
            const std::filesystem::path csharpProjectPath = projectDirectory / ScriptProject;

            if (!std::filesystem::exists(sourceProjectFile))
            {
                errorMessage = "Source project file missing: " + sourceProjectFile.string();
                return false;
            }

            if (!std::filesystem::exists(assetDirectory) || !std::filesystem::is_directory(assetDirectory))
            {
                errorMessage = "Project assets directory missing: " + assetDirectory.string();
                return false;
            }

            if (startupScene.empty() || !std::filesystem::is_regular_file(startScenePath))
            {
                errorMessage =
                        "StartScene file missing: " + startScenePath.string() +
                        " (check Project Settings → Start Scene).";
                return false;
            }

            if (!std::filesystem::is_regular_file(csharpProjectPath))
            {
                errorMessage = "GameAssembly.csproj not found: " + csharpProjectPath.string();
                return false;
            }

            const std::filesystem::path sourceAssetRegistryPath = Project::GetAssetRegistryPath();
            if (!std::filesystem::is_regular_file(sourceAssetRegistryPath))
            {
                errorMessage =
                        "AssetRegistry.yaml missing: " + sourceAssetRegistryPath.string() +
                        ". Save the project / run Build after assets are registered.";
                return false;
            }

            return true;
        }

        bool WriteTemporaryPackageContents(const PackageInputs& inputs, std::string& errorMessage)
        {
            const auto& directory = inputs.TemporaryDirectory;
            if (!CopyFileRequired(inputs.TemplateDirectory / RuntimeExecutable,
                                  directory / inputs.ExecutableFileName, errorMessage))
                return false;
            for (const auto& dependency : inputs.NativeDependencies)
                if (!CopyFileRequired(dependency, directory / dependency.filename(), errorMessage))
                    return false;

            for (const auto& file : EngineFiles)
                if (!CopyFileRequired(inputs.TemplateDirectory / EngineDirectory / file,
                                      directory / EngineDirectory / file, errorMessage))
                    return false;

            if (!CopyFileRequired(inputs.Assembly, directory / AssemblyFile, errorMessage)
                || !CopyFileRequired(inputs.Registry, directory / RegistryFile, errorMessage))
                return false;

            if (inputs.IncludeSymbols)
            {
                auto symbols = inputs.Assembly;
                symbols.replace_extension(".pdb");
                if (std::filesystem::exists(symbols)
                    && !CopyFileRequired(symbols, directory / symbols.filename(), errorMessage))
                    return false;
            }
            return CopyDirectoryRecursiveRequired(inputs.Assets, directory / AssetsDirectory, errorMessage);
        }

        void SetStage(BuildSessionStage stage, const std::string& label, float progress)
        {
            auto& session = GetSession();
            session.Stage = stage;
            session.StageLabel = label;
            session.ProgressNormalized = progress;
            session.Log.push_back(label);
            HIMII_CORE_INFO("Build: {0}", label);
        }

        bool ContainsPath(const std::filesystem::path& parent, const std::filesystem::path& child)
        {
            auto current = child;
            while (!current.empty())
            {
                if (current == parent || (std::filesystem::exists(current)
                    && std::filesystem::exists(parent) && std::filesystem::equivalent(current, parent)))
                    return true;
                if (current == current.root_path())
                    break;
                current = current.parent_path();
            }
            return false;
        }

        ProjectBuildPipelineResult PrepareBuild(const BuildProfile& profile)
        {
            auto& session = GetSession();
            auto& inputs = session.Inputs;
            SetStage(BuildSessionStage::Preparing, "Checking project and export template...", 0.05f);
            const auto reason = profile.UnavailableReason();
            if (!reason.empty())
                return MakeFailure(reason);
            if (!Project::GetActive())
                return MakeFailure("Open a project before building.");
            const auto& product = profile.ProductName;
            if (product.empty() || product.find_first_of("<>:\"/\\|?*") != std::string::npos
                || product.back() == '.' || product.back() == ' '
                || std::any_of(product.begin(), product.end(), [](unsigned char value) { return value < 32; }))
                return MakeFailure("Enter a valid Windows executable name without the extension.");
            auto stem = product.substr(0, product.find('.'));
            for (auto& character : stem)
                character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
            if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL"
                || (stem.size() == 4 && (stem.substr(0, 3) == "COM" || stem.substr(0, 3) == "LPT")
                    && std::isdigit(static_cast<unsigned char>(stem.back()))))
                return MakeFailure("This product name is reserved by Windows.");

            std::string error;
            session.StartupScene = profile.ResolveStartupScene();
            if (AssetManager::GetAssetTypeFromExtension(session.StartupScene.extension().u8string()) != AssetType::Scene)
                return MakeFailure("Choose a valid startup scene.");
            if (!ValidateProjectInputs(session.StartupScene, error))
                return MakeFailure(error);
            inputs.Assets = std::filesystem::canonical(Project::GetAssetDirectory());
            inputs.Registry = Project::GetAssetRegistryPath();
            if (!ContainsPath(inputs.Assets, std::filesystem::canonical(inputs.Assets / session.StartupScene)))
                return MakeFailure("Startup scene must be inside the project assets directory.");
            const auto output = profile.ResolveOutputDirectory();
            if (output.empty() || std::filesystem::is_symlink(output))
                return MakeFailure("Choose an output directory that is not a symbolic link.");
            session.OutputDirectory = std::filesystem::weakly_canonical(output);
            const auto& directory = session.OutputDirectory;
            if (directory == directory.root_path() || ContainsPath(inputs.Assets, directory)
                || ContainsPath(directory, inputs.Assets) || ContainsPath(directory, Project::GetProjectDirectory())
                || ContainsPath(directory, Application::Get().GetExecutableDir()))
                return MakeFailure("Choose an output directory separate from the project assets and editor.");
            if (!ValidateOutputDirectoryGate(directory, error)
                || !ResolveExportTemplateDirectory(inputs.TemplateDirectory, error)
                || !CollectNativeDependencyDllPaths(inputs.TemplateDirectory, inputs.NativeDependencies, error))
                return MakeFailure(error);
            if (ContainsPath(directory, inputs.TemplateDirectory) || ContainsPath(inputs.TemplateDirectory, directory))
                return MakeFailure("Choose an output directory separate from the Runtime template.");
            if (PlatformProcess::FindProgram("dotnet").empty())
                return MakeFailure("Install the .NET SDK and make dotnet available on PATH.");
            if (ScriptCompiler::IsCompiling())
                return MakeFailure("Wait for the current script compilation to finish.");

            inputs.ExecutableFileName = std::filesystem::u8path(product + ".exe");
            inputs.TemporaryDirectory = directory;
            inputs.TemporaryDirectory += TemporarySuffix;
            auto backup = directory;
            backup += BackupSuffix;
            if (std::filesystem::exists(inputs.TemporaryDirectory) || std::filesystem::exists(backup))
                return MakeFailure("A temporary or backup directory already exists. Inspect it before rebuilding: "
                    + inputs.TemporaryDirectory.u8string() + " / " + backup.u8string());
            inputs.IncludeSymbols = profile.Configuration == BuildConfiguration::Development;
            const std::string configuration = inputs.IncludeSymbols ? "Debug" : "Release";
            inputs.Assembly = Project::GetProjectDirectory() / "bin" / configuration / AssemblyFile;
            session.Log.push_back("Template: " + inputs.TemplateDirectory.u8string());
            session.Log.push_back("Output: " + directory.u8string());
            if (!ScriptCompiler::RequestBuild(Project::GetProjectDirectory() / ScriptProject, nullptr, configuration))
                return MakeFailure("Could not start GameAssembly compilation.");
            SetStage(BuildSessionStage::CompilingGameAssembly, "Compiling " + configuration + " GameAssembly...", 0.2f);
            session.Active = true;
            return MakeSuccess();
        }

        void AdvanceBuild()
        {
            auto& session = GetSession();
            auto& inputs = session.Inputs;
            std::string error;
            if (session.Stage == BuildSessionStage::CompilingGameAssembly)
            {
                ScriptCompiler::Update();
                if (ScriptCompiler::IsCompiling())
                    return;
                session.Log.push_back(ScriptCompiler::GetLastLog());
                if (ScriptCompiler::GetLastExitCode() != 0 || !std::filesystem::is_regular_file(inputs.Assembly))
                    return FinishSession(MakeFailure("Compilation failed or assembly missing: " + inputs.Assembly.u8string()));
                SetStage(BuildSessionStage::WritingTemporaryPackage, "Preparing publish project...", 0.45f);
                std::filesystem::create_directories(inputs.TemporaryDirectory.parent_path());
                if (!std::filesystem::create_directory(inputs.TemporaryDirectory))
                    return FinishSession(MakeFailure("Temporary directory already exists."));
                session.OwnsTemporaryDirectory = true;
                if (!WritePublishProjectFile(inputs.TemporaryDirectory / ProjectFile, session.StartupScene, error))
                    return FinishSession(MakeFailure(error));
                SetStage(BuildSessionStage::WritingTemporaryPackage, "Copying Runtime, scripts and assets...", 0.6f);
                session.Work = std::async(std::launch::async, [inputs]
                {
                    std::string failure;
                    if (!WriteTemporaryPackageContents(inputs, failure))
                        return failure;
                    return std::string{};
                });
                return;
            }

            if (session.Work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            error = session.Work.get();
            if (session.Stage == BuildSessionStage::CleaningTemporaryDirectory)
                return FinishSession({false, error});
            if (!error.empty())
                return FinishSession(MakeFailure(error));
            if (session.Stage == BuildSessionStage::WritingTemporaryPackage)
            {
                SetStage(BuildSessionStage::CommittingPackage, "Publishing output...", 0.9f);
                session.Work = std::async(std::launch::async, [temporary = inputs.TemporaryDirectory,
                                                              output = session.OutputDirectory]
                {
                    std::string failure;
                    if (!ValidateOutputDirectoryGate(output, failure)
                        || !CommitTemporaryPackage(temporary, output, failure))
                        return failure;
                    return std::string{};
                });
                return;
            }
            session.OwnsTemporaryDirectory = false;
            FinishSession(MakeSuccess());
        }
    }

    std::filesystem::path BuildProfile::ResolveOutputDirectory() const
    {
        if (OutputDirectory.empty())
            return {};
        auto directory = (Project::GetProjectDirectory() / std::filesystem::u8path(OutputDirectory)).lexically_normal();
        if (!directory.has_filename() && directory != directory.root_path())
            directory = directory.parent_path();
        return directory;
    }

    std::filesystem::path BuildProfile::ResolveStartupScene() const
    {
        return StartupScene.empty() ? Project::GetConfig().StartScene : std::filesystem::u8path(StartupScene);
    }

    std::string BuildProfile::UnavailableReason() const
    {
        if (Target == BuildTarget::Linux)
            return "Linux export is not available yet.";
        return WindowsHost ? "" : "Windows export currently requires a Windows host.";
    }

    ProjectBuildPipelineResult ProjectBuildPipeline::BeginSession(const BuildProfile& profile)
    {
        if (IsSessionActive())
            return MakeFailure("A build is already running.");
        GetSession() = BuildSessionState{};
        try
        {
            auto result = PrepareBuild(profile);
            if (!result.Succeeded)
                FinishSession(result);
        }
        catch (const std::exception& exception)
        {
            FinishSession(MakeFailure(exception.what()));
        }
        return IsSessionActive() ? MakeSuccess() : GetSessionResult();
    }

    bool ProjectBuildPipeline::UpdateSession(ProjectBuildPipelineProgress& progress)
    {
        auto& session = GetSession();
        try
        {
            if (session.Active)
                AdvanceBuild();
        }
        catch (const std::exception& exception)
        {
            FinishSession(MakeFailure(exception.what()));
        }
        progress = {session.StageLabel, session.ProgressNormalized};
        return session.Active;
    }

    bool ProjectBuildPipeline::IsSessionActive() { return GetSession().Active; }
    ProjectBuildPipelineResult ProjectBuildPipeline::GetSessionResult() { return GetSession().Result; }
    std::filesystem::path ProjectBuildPipeline::GetSessionOutputDirectory() { return GetSession().OutputDirectory; }
    std::filesystem::path ProjectBuildPipeline::GetSessionExecutable()
    {
        return GetSession().OutputDirectory / GetSession().Inputs.ExecutableFileName;
    }
    const std::vector<std::string>& ProjectBuildPipeline::GetSessionLog() { return GetSession().Log; }
}
