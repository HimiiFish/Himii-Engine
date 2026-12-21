#pragma once

#include "Module/Script/ScriptIDE.h"
#include <filesystem>

namespace Himii
{
    class Project;

    class ScriptIDELauncher
    {
    public:
        /// 仅使用本机设置，项目级选择优先于全局选择。
        static ScriptIDEConfig ResolveConfig();
        /// 缓存当前系统检测结果，用户可显式重新扫描。
        static const ScriptToolchain& GetTools(bool refresh = false);
        /// 以当前项目的规范化目录作为本机设置键。
        static std::string ProjectKey();
        /// 返回当前选择实际使用的可执行文件，缺失时返回空路径。
        static std::filesystem::path ResolveExecutable(const ScriptIDEConfig& selection);
        static bool OpenProject(const std::filesystem::path& projectDir, const std::string& projectName);
        static bool OpenScript(const std::filesystem::path& projectDir, const std::string& projectName,
                               const std::filesystem::path& scriptFile, int line = 0);

    };
}

