#pragma once

#include <filesystem>
#include "Module/Script/ScriptIDE.h"
#include <string>

namespace Himii
{
    class FileDialog {
    public:
        // 打开文件对话框，返回选中的文件路径，取消则返回空字符串
        static std::string OpenFile(const char *filter);

        /// 选择当前平台可启动的脚本编辑器，取消时返回空路径。
        static std::filesystem::path OpenProgram();

        // 保存文件对话框，返回选中的文件路径，取消则返回空字符串
        static std::string SaveFile(const char *filter);

        // 打开文件夹对话框，返回选中的文件夹路径，取消则返回空字符串
        static std::string OpenFolder(const char* initialPath = "");
    };

    struct PlayerSettings;

    /// 进程与环境相关的平台能力（实现位于 Platform/**）。
    class PlatformProcess
    {
    public:
        /// 仅搜索当前进程的 PATH 或显式指定的绝对路径。
        static std::filesystem::path FindProgram(const std::filesystem::path& name);
        /// 枚举当前平台可用的脚本编辑器及 .NET 主程序。
        static ScriptToolchain DetectScriptTools();
        /// 参数按独立的 UTF-8 字符串传入。仅传入输出缓冲区时等待短命令结束。
        static bool StartProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments,
                                 std::string* output = nullptr);
        /// 后台线程运行脚本构建，合并标准输出和错误输出，返回进程退出码。
        static int RunScriptBuild(const std::vector<std::string>& arguments, std::string& output);
        /// 引擎退出时终止当前构建及其子进程，禁止再启动新构建。
        static void ShutdownScriptBuild();
        /// 在系统文件管理器中打开已有目录，返回启动是否成功。
        static bool OpenDirectory(const std::filesystem::path& directory);
        /// 请求系统将绝对路径移入回收站。系统无法回收时返回失败，不尝试永久删除。
        static bool MoveToTrash(const std::filesystem::path& path, std::string& errorMessage);
        /// 只修改构建暂存目录中的可执行文件，图标路径为空时保留模板图标。
        static bool WritePlayerResources(const std::filesystem::path& executable, const PlayerSettings& player,
                                         const std::filesystem::path& icon, std::string& error);
        static std::filesystem::path GetExecutableDirectory();
        static void SetDynamicLibrarySearchDirectory(const std::filesystem::path &directory);
        static bool SetEnvironmentVariableValue(const std::string &name, const std::string &value);
    };
}
