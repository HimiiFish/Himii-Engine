#pragma once

#include "Project/Project.h"
#include "Module/Script/ScriptEngine.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_set>
#include <vector>

namespace Himii::ScriptSource
{
    inline constexpr const char* DragPayload = "HIMII_SCRIPT_SOURCE";

    struct Declaration
    {
        std::string Name;
        std::string FullName;
        size_t Position;
        bool EntityBase;
    };

    inline bool ValidName(const std::string& name)
    {
        static const std::unordered_set<std::string> reserved{
            "abstract","as","base","bool","break","byte","case","catch","char","checked","class",
            "const","continue","decimal","default","delegate","do","double","else","enum","event",
            "explicit","extern","false","finally","fixed","float","for","foreach","goto","if",
            "implicit","in","int","interface","internal","is","lock","long","namespace","new","null",
            "object","operator","out","override","params","private","protected","public","readonly",
            "ref","return","sbyte","sealed","short","sizeof","stackalloc","static","string","struct",
            "switch","this","throw","true","try","typeof","uint","ulong","unchecked","unsafe","ushort",
            "using","virtual","void","volatile","while","record","required","file","var","dynamic",
            "nint","nuint","Entity"
        };
        return !name.empty() && !reserved.count(name) && !std::isdigit(static_cast<unsigned char>(name.front()))
            && std::all_of(name.begin(), name.end(), [](unsigned char character)
                { return std::isalnum(character) || character == '_'; });
    }

    struct Token
    {
        std::string Text;
        size_t Position;
    };

    // 仅定位声明。注释与字符串中的示例代码不能成为绑定或改名目标。
    inline std::vector<Token> Tokens(const std::string& source)
    {
        std::vector<Token> result;
        for (size_t index = 0; index < source.size();)
        {
            const size_t start = index;
            const unsigned char character = source[index++];
            if (std::isspace(character))
                continue;
            if (source.compare(start, 2, "//") == 0 || source.compare(start, 2, "/*") == 0)
            {
                const bool block = source[start + 1] == '*';
                const auto end = source.find(block ? "*/" : "\n", start + 2);
                index = end == std::string::npos ? source.size() : end + (block ? 2 : 1);
                continue;
            }
            if (character == '"' || character == '\'')
            {
                const bool verbatim = start && source[start - 1] == '@';
                if (source.compare(start, 3, "\"\"\"") == 0)
                {
                    while (index < source.size() && source[index] == '"')
                        ++index;
                    const auto delimiter = source.substr(start, index - start);
                    const auto end = source.find(delimiter, index);
                    index = end == std::string::npos ? source.size() : end + delimiter.size();
                    continue;
                }
                while (index < source.size())
                {
                    const auto current = source[index++];
                    if (!verbatim && current == '\\' && index < source.size())
                        ++index;
                    else if (current == character)
                    {
                        if (verbatim && index < source.size() && source[index] == '"')
                            ++index;
                        else
                            break;
                    }
                }
                continue;
            }
            auto identifier = [](unsigned char value) { return std::isalnum(value) || value == '_' || value >= 128; };
            if (identifier(character))
                while (index < source.size() && identifier(source[index]))
                    ++index;
            result.push_back({source.substr(start, index - start), start});
        }
        return result;
    }

    inline std::vector<Declaration> Declarations(const std::vector<Token>& tokens)
    {
        std::vector<Declaration> declarations;
        std::vector<std::string> scopes{""};
        for (size_t index = 0; index < tokens.size(); ++index)
        {
            const auto& word = tokens[index].Text;
            if (word == "namespace")
            {
                std::string prefix = scopes.back();
                while (++index < tokens.size() && tokens[index].Text != "{" && tokens[index].Text != ";")
                    prefix += tokens[index].Text;
                if (index == tokens.size())
                    break;
                if (tokens[index].Text == "{")
                    scopes.push_back(prefix + ".");
                else
                    scopes.back() = prefix + ".";
            }
            else if (word == "{")
                scopes.push_back(scopes.back());
            else if (word == "}" && scopes.size() > 1)
                scopes.pop_back();
            else if (word == "class" && index + 1 < tokens.size())
            {
                const auto& name = tokens[index + 1];
                bool entityBase = false;
                for (size_t next = index + 2; next < tokens.size() && tokens[next].Text != "{" && tokens[next].Text != ";"; ++next)
                    if (tokens[next].Text == "Entity")
                        entityBase = true;
                declarations.push_back({name.Text, scopes.back() + name.Text, name.Position, entityBase});
            }
        }
        return declarations;
    }

    inline std::string Read(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    inline std::string ClassForFile(const std::filesystem::path& path)
    {
        const auto& classes = ScriptEngine::GetEntityClassNames();
        std::string unique;
        size_t count = 0;
        for (const auto& declaration : Declarations(Tokens(Read(path))))
        {
            if (!declaration.EntityBase && std::find(classes.begin(), classes.end(), declaration.FullName) == classes.end())
                continue;
            if (declaration.Name == path.stem().u8string())
                return declaration.FullName;
            unique = declaration.FullName;
            ++count;
        }
        return count == 1 ? unique : std::string{};
    }

    struct RenamePlan
    {
        std::string Original;
        std::string Updated;
        std::string OldClass;
        std::string NewClass;
    };

    inline std::string DroppedClass(const char* path)
    {
        const auto source = std::filesystem::u8path(path);
        if (source.empty() || source.is_absolute() || source.extension() != ".cs")
            return {};
        for (const auto& part : source)
            if (part == "..")
                return {};
        return ClassForFile(Project::GetAssetFileSystemPath(source));
    }

    inline std::filesystem::path FileForClass(const std::string& name)
    {
        const auto& classes = ScriptEngine::GetEntityClassNames();
        const bool exact = std::find(classes.begin(), classes.end(), name) != classes.end();
        std::filesystem::path found;
        std::error_code error;
        std::filesystem::recursive_directory_iterator iterator(Project::GetAssetDirectory(),
                std::filesystem::directory_options::skip_permission_denied, error), end;
        for (; !error && iterator != end; iterator.increment(error))
        {
            const auto& path = iterator->path();
            if (path.extension() != ".cs" || !iterator->is_regular_file(error))
                continue;
            for (const auto& declaration : Declarations(Tokens(Read(path))))
            {
                if (declaration.FullName != name && (exact || declaration.Name != name))
                    continue;
                if (declaration.Name == path.stem().u8string() && declaration.FullName == name)
                    return path;
                if (!found.empty() && found != path)
                    return {};
                found = path;
            }
        }
        return found;
    }
    inline bool PrepareRename(const std::filesystem::path& source, const std::string& name,
                              RenamePlan& plan, std::string& message)
    {
        if (!ValidName(name))
        {
            message = "Choose a valid C# class name.";
            return false;
        }
        plan.Original = Read(source);
        const auto tokens = Tokens(plan.Original);
        const auto declarations = Declarations(tokens);
        const auto oldName = source.stem().u8string();
        const auto match = std::find_if(declarations.begin(), declarations.end(),
                [&](const auto& declaration) { return declaration.Name == oldName; });
        if (match == declarations.end())
            return true;
        if (declarations.size() != 1 || std::any_of(tokens.begin(), tokens.end(), [&](const Token& token)
            { return token.Text == "partial" || token.Text == "#" || token.Text == name; }))
        {
            message = "Use IDE Rename for partial classes, conditional compilation or conflicting names.";
            return false;
        }
        plan.OldClass = match->FullName;
        plan.NewClass = plan.OldClass.substr(0, plan.OldClass.size() - oldName.size()) + name;
        if (ScriptEngine::EntityClassExists(plan.NewClass) || !FileForClass(plan.NewClass).empty())
        {
            message = "A script with this class name already exists.";
            return false;
        }
        plan.Updated = plan.Original;
        for (size_t index = tokens.size(); index > 0; --index)
        {
            const auto& token = tokens[index - 1];
            if (token.Text != oldName)
                continue;
            const bool constructor = index < tokens.size() && tokens[index].Text == "("
                    && index > 1 && (tokens[index - 2].Text == "public" || tokens[index - 2].Text == "private"
                        || tokens[index - 2].Text == "protected" || tokens[index - 2].Text == "internal"
                        || tokens[index - 2].Text == "static" || tokens[index - 2].Text == "~");
            if (token.Position != match->Position && !constructor)
            {
                message = "This class is referenced in its own source. Use IDE Rename to update references.";
                return false;
            }
            plan.Updated.replace(token.Position, oldName.size(), name);
        }
        return true;
    }

    // 资源管理器已经将原文件移至新位置。先在空出的路径写完副本，再替换，失败时原文仍可回滚。
    inline bool CommitRename(const std::filesystem::path& source, const std::filesystem::path& destination,
                             const RenamePlan& plan)
    {
        std::error_code error;
        if (Read(destination) != plan.Original ||
            !std::filesystem::copy_file(destination, source, std::filesystem::copy_options::none, error))
            return false;
        std::ofstream stream(source, std::ios::binary | std::ios::trunc);
        stream << plan.Updated;
        stream.close();
        if (stream && Read(destination) == plan.Original)
        {
            std::filesystem::rename(source, destination, error);
            if (!error)
                return true;
        }
        std::filesystem::remove(source, error);
        return false;
    }
}

