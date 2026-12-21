#pragma once

#include <filesystem>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Himii
{
    class ScriptCompiler
    {
    public:
        using CompletionCallback = std::function<void(bool success)>;

        /// @param configuration Dotnet 配置名，默认 Debug（编辑器日常编译）；发布管线传 Release。
        /// @return false 表示未启动（已有编译进行中或正在关闭）。
        static bool RequestBuild(const std::filesystem::path& projectPath,
                                 CompletionCallback onComplete = nullptr,
                                 const std::string& configuration = "Debug");
        static void Update();

        /// 工作线程完成后仍保持忙碌，直到主线程取走本次结果。
        static bool IsCompiling();
        /// 提取编译器输出中的源文件和行号，保留绝对路径或项目相对路径。
        static bool ParseLocation(std::string_view line, std::string& file, int& number);
        static std::string GetLastLog();
        /// 编译结束时更新批次号。仅在批次变化时复制该批次的完整输出和退出码。
        static bool ReadLatestBuild(uint64_t& revision, std::string& output, int& exitCode);
        static int GetLastExitCode();

        /// 等待进行中的编译结束并终止 dotnet 子进程（编辑器退出时调用）。
        static void Shutdown();

    private:
        static void RunBuildThread(const std::filesystem::path projectPath, const std::string configuration);
    };
}
