#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Himii
{
    enum class BuildTarget { Windows, Linux };
    enum class BuildConfiguration { Development, Release };

    /// 启动场景相对于资产目录，留空时使用项目设置。输出目录相对于项目目录或为绝对路径。
    struct BuildProfile
    {
        std::string Name;
        std::string ProductName;
        BuildTarget Target = BuildTarget::Windows;
        BuildConfiguration Configuration = BuildConfiguration::Release;
        std::string StartupScene;
        std::string OutputDirectory;

        std::filesystem::path ResolveOutputDirectory() const;
        std::filesystem::path ResolveStartupScene() const;
        std::string UnavailableReason() const;
    };

    struct ProjectBuildPipelineResult
    {
        bool Succeeded = false;
        std::string ErrorMessage;
    };

    struct ProjectBuildPipelineProgress
    {
        std::string StageLabel;
        float ProgressNormalized = 0.0f;
    };

    /// 主线程启动并逐帧推进一个构建任务。后台任务只访问启动时确定的文件路径。
    class ProjectBuildPipeline
    {
    public:
        static ProjectBuildPipelineResult BeginSession(const BuildProfile& profile);
        /// 返回 true 表示仍有工作，结束后结果和日志保留到下一次构建。
        static bool UpdateSession(ProjectBuildPipelineProgress& progress);
        static bool IsSessionActive();
        static ProjectBuildPipelineResult GetSessionResult();
        static std::filesystem::path GetSessionOutputDirectory();
        static std::filesystem::path GetSessionExecutable();
        static const std::vector<std::string>& GetSessionLog();
    };
}
