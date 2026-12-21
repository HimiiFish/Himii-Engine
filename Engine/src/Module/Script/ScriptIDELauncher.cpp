#include "Hepch.h"
#include "ScriptIDELauncher.h"
#include "EngineCore/Editor/EditorSettings.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "Project/Project.h"

namespace Himii
{
    const ScriptToolchain& ScriptIDELauncher::GetTools(bool refresh)
    {
        static ScriptToolchain tools = PlatformProcess::DetectScriptTools();
        if (refresh)
            tools = PlatformProcess::DetectScriptTools();
        return tools;
    }

    std::string ScriptIDELauncher::ProjectKey()
    {
        return Project::GetActive() ? Project::GetProjectDirectory().lexically_normal().generic_u8string() : "";
    }

    ScriptIDEConfig ScriptIDELauncher::ResolveConfig()
    {
        const auto& settings = EditorSettings::Get();
        auto found = settings.ProjectEditors.find(ProjectKey());
        if (found != settings.ProjectEditors.end() && found->second.Type != ScriptIDEType::Inherit)
            return found->second;
        return settings.DefaultScriptIDE;
    }

    static const ScriptEditorInstallation* SelectEditor(const ScriptIDEConfig& selection)
    {
        const ScriptEditorInstallation* first = nullptr;
        for (const auto& editor : ScriptIDELauncher::GetTools().Editors)
        {
            if (selection.Type != ScriptIDEType::Automatic && editor.Type != selection.Type)
                continue;
            if (PlatformProcess::FindProgram(editor.Executable).empty())
                continue;
            if (selection.Type != ScriptIDEType::Automatic && editor.Executable.u8string() == selection.CustomExecutable)
                return &editor;
            if (!first)
                first = &editor;
        }
        return first;
    }

    std::filesystem::path ScriptIDELauncher::ResolveExecutable(const ScriptIDEConfig& selection)
    {
        if (selection.Type == ScriptIDEType::Custom)
            return PlatformProcess::FindProgram(std::filesystem::u8path(selection.CustomExecutable));
        const auto* editor = SelectEditor(selection);
        return editor ? editor->Executable : std::filesystem::path{};
    }

    static bool CustomArguments(const std::string& pattern, const std::filesystem::path& directory,
                                const std::string& name, const std::filesystem::path& solution,
                                const std::filesystem::path& file, int line, std::vector<std::string>& arguments)
    {
        // 先分词再替换，路径中的空格、引号和占位符不会改变参数边界。
        const std::pair<std::string, std::string> substitutions[] = {
            {"{ProjectDir}", directory.u8string()}, {"{Solution}", solution.u8string()},
            {"{ProjectName}", name}, {"{File}", file.u8string()}, {"{Line}", std::to_string(line)}
        };
        std::string token;
        bool quoted = false;
        for (size_t index = 0; index < pattern.size();)
        {
            if (pattern[index] == '"')
            {
                quoted = !quoted;
                ++index;
                continue;
            }
            if (!quoted && std::isspace(static_cast<unsigned char>(pattern[index])))
            {
                if (!token.empty())
                    arguments.push_back(token);
                token.clear();
                ++index;
                continue;
            }
            bool substituted = false;
            for (const auto& [key, value] : substitutions)
            {
                if (pattern.compare(index, key.size(), key) != 0)
                    continue;
                token += value;
                index += key.size();
                substituted = true;
                break;
            }
            if (!substituted)
                token += pattern[index++];
        }
        if (!token.empty())
            arguments.push_back(token);
        return !quoted;
    }

    bool ScriptIDELauncher::OpenProject(const std::filesystem::path& directory, const std::string& name)
    {
        return OpenScript(directory, name, {});
    }

    bool ScriptIDELauncher::OpenScript(const std::filesystem::path& directory, const std::string& name,
                                       const std::filesystem::path& file, int line)
    {
        std::error_code error;
        if (directory.empty() || (!file.empty() && !std::filesystem::is_regular_file(file, error)))
        {
            HIMII_CORE_ERROR("Script file or project is unavailable: {0}", file.u8string());
            return false;
        }
        const auto selection = ResolveConfig();
        const auto* editor = selection.Type == ScriptIDEType::Custom ? nullptr : SelectEditor(selection);
        const auto program = editor ? editor->Executable : selection.Type == ScriptIDEType::Custom
                ? PlatformProcess::FindProgram(std::filesystem::u8path(selection.CustomExecutable))
                : std::filesystem::path{};
        if (program.empty())
        {
            HIMII_CORE_ERROR("No usable script editor. Choose an editor in Editor Preferences > External Tools.");
            return false;
        }
        const auto type = editor ? editor->Type : selection.Type;
        const auto solution = directory / std::filesystem::u8path(name + ".sln");
        const auto source = file.empty() ? file : std::filesystem::absolute(file);
        std::vector<std::string> arguments;
        if (type == ScriptIDEType::Custom)
        {
            if (!CustomArguments(selection.CustomArguments, directory, name, solution, source, line, arguments))
            {
                HIMII_CORE_ERROR("Unclosed quote in custom editor arguments.");
                return false;
            }
        }
        else if (type == ScriptIDEType::VSCode)
        {
            arguments = {"--reuse-window", directory.u8string()};
            if (!source.empty())
            {
                arguments.push_back("--goto");
                arguments.push_back(source.u8string() + (line > 0 ? ":" + std::to_string(line) : ""));
            }
        }
        else
        {
            if (std::filesystem::is_regular_file(solution, error))
                arguments.push_back(solution.u8string());
            else if (type == ScriptIDEType::Rider)
                arguments.push_back(directory.u8string());
            else if (source.empty())
            {
                HIMII_CORE_ERROR("Solution not found: {0}", solution.u8string());
                return false;
            }
            if (!source.empty())
            {
                if (line > 0 && type == ScriptIDEType::Rider)
                    arguments.insert(arguments.end(), {"--line", std::to_string(line)});
                arguments.push_back(source.u8string());
                if (line > 0 && type == ScriptIDEType::VisualStudio)
                    arguments.insert(arguments.end(), {"/command", "Edit.GoTo " + std::to_string(line)});
            }
        }
        if (PlatformProcess::StartProgram(program, arguments))
            return true;
        HIMII_CORE_ERROR("Could not start editor: {0}", program.u8string());
        return false;
    }
}
