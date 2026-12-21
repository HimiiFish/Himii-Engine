#pragma once

#include <string>
#include <filesystem>
#include <vector>

namespace Himii
{
    enum class ScriptIDEType
    {
        Inherit = 0,
        VisualStudio,
        VSCode,
        Rider,
        Custom,
        Automatic
    };

    struct ScriptIDEConfig
    {
        ScriptIDEType Type = ScriptIDEType::Automatic;
        std::string CustomExecutable;
        std::string CustomArguments = "{Solution}";
    };

    /// 由当前操作系统识别的可执行文件，来源用于解释自动选择结果。
    struct ScriptEditorInstallation
    {
        ScriptIDEType Type;
        std::filesystem::path Executable;
        std::string Source;
    };

    struct ScriptToolchain
    {
        std::vector<ScriptEditorInstallation> Editors;
        std::filesystem::path Dotnet;
    };

    const char* ScriptIDETypeToString(ScriptIDEType type);
    ScriptIDEType ScriptIDETypeFromString(const std::string& str);
}
