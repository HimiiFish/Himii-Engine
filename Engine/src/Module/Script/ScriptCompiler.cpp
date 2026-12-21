#include "Hepch.h"
#include "ScriptCompiler.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "EngineCore/Core/ConsoleLog.h"

#include <atomic>
#include <charconv>
#include <set>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace Himii
{
    namespace
    {
        std::mutex s_LogMutex;
        std::string s_LastLog;
        uint64_t s_BuildRevision = 0;
        std::atomic<bool> s_IsCompiling{false};
        std::atomic<int> s_LastExitCode{-1};
        std::atomic<bool> s_HasPendingResult{false};
        std::atomic<bool> s_PendingSuccess{false};
        std::atomic<bool> s_ShutdownRequested{false};
        ScriptCompiler::CompletionCallback s_PendingCallback;
        std::mutex s_CallbackMutex;
        std::thread s_BuildThread;

        void PublishDiagnostics(const std::filesystem::path& projectPath, const std::string& output, int exitCode)
        {
            // dotnet 会在末尾再次列出诊断。只在本次编译内去重，保留原始输出。
            std::set<std::string> published;
            std::istringstream stream(output);
            std::string line;
            bool reportedError = false;
            while (std::getline(stream, line))
            {
                const auto first = line.find_first_not_of(" \t");
                if (first == std::string::npos)
                    continue;
                line.erase(0, first);
                line.erase(line.find_last_not_of(" \t\r") + 1);
                size_t diagnostic = 0;
                LogLevel level = LogLevel::Info;
                for (size_t position = 0; position < line.size(); ++position)
                {
                    if (position && line[position - 1] != ':')
                        continue;
                    const size_t start = line.find_first_not_of(" \t", position);
                    if (start == std::string::npos)
                        break;
                    if (line.compare(start, 6, "error ") == 0 || line.compare(start, 6, "error:") == 0
                        || line.compare(start, 7, "错误 ") == 0)
                        level = LogLevel::Error;
                    else if (line.compare(start, 8, "warning ") == 0 || line.compare(start, 8, "warning:") == 0
                             || line.compare(start, 7, "警告 ") == 0)
                        level = LogLevel::Warning;
                    else
                        continue;
                    diagnostic = start;
                    break;
                }
                if (level == LogLevel::Info || !published.insert(line).second)
                    continue;

                std::string file;
                int number = 0;
                if (ScriptCompiler::ParseLocation(std::string_view(line).substr(0, diagnostic), file, number))
                {
                    try
                    {
                        file = (projectPath.parent_path() / std::filesystem::u8path(file)).lexically_normal().u8string();
                    }
                    catch (const std::filesystem::filesystem_error&)
                    {
                        file.clear();
                        number = 0;
                    }
                }
                reportedError |= level == LogLevel::Error;
                ConsoleLog::Push(level, file.empty() ? line : line.substr(diagnostic),
                                 "External", "Compilation", file, number);
            }
            if (exitCode != 0 && !reportedError)
                ConsoleLog::Push(LogLevel::Error, "Script compilation failed. See Build Output for details.",
                                 "External", "Compilation");
        }

    }

    bool ScriptCompiler::ParseLocation(std::string_view line, std::string& file, int& number)
    {
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string_view::npos)
            return false;
        line.remove_prefix(first);
        size_t start = 0;
        while ((start = line.find('(', start)) != std::string_view::npos)
        {
            const auto open = start++;
            int parsedLine = 0;
            const auto parsed = std::from_chars(line.data() + start, line.data() + line.size(), parsedLine);
            if (open == 0 || parsed.ec != std::errc{} || parsedLine < 1 || parsed.ptr == line.data() + line.size()
                || (*parsed.ptr != ',' && *parsed.ptr != ')'))
                continue;
            const auto close = line.find(')', start);
            if (close == std::string_view::npos)
                return false;
            const auto colon = line.find_first_not_of(" \t", close + 1);
            if (colon == std::string_view::npos || line[colon] != ':')
                continue;
            file.assign(line.substr(0, open));
            number = parsedLine;
            return true;
        }
        return false;
    }

    bool ScriptCompiler::RequestBuild(const std::filesystem::path& projectPath,
                                      CompletionCallback onComplete,
                                      const std::string& configuration)
    {
        if (s_IsCompiling.load() || s_ShutdownRequested.load())
            return false;

        const std::string resolvedConfiguration = configuration.empty() ? "Debug" : configuration;

        if (s_BuildThread.joinable())
            s_BuildThread.join();

        {
            std::lock_guard<std::mutex> lock(s_CallbackMutex);
            s_PendingCallback = std::move(onComplete);
        }

        s_IsCompiling.store(true);
        s_BuildThread = std::thread(RunBuildThread, projectPath, resolvedConfiguration);
        return true;
    }

    void ScriptCompiler::RunBuildThread(const std::filesystem::path projectPath,
                                        const std::string configuration)
    {
        std::string output;
        int exitCode = -1;

        if (s_ShutdownRequested.load())
        {
            output = "[ScriptCompiler] Build cancelled during shutdown.\n";
            exitCode = -1;
        }
        else
        {
            try
            {
                exitCode = PlatformProcess::RunScriptBuild(
                    {"build", projectPath.u8string(), "-c", configuration, "-v", "minimal",
                     "--disable-build-servers", "-p:UseSharedCompilation=false", "-nodeReuse:false"}, output);
            }
            catch (const std::exception& exception)
            {
                output = exception.what();
            }
        }

        PublishDiagnostics(projectPath, output, exitCode);
        {
            std::lock_guard<std::mutex> lock(s_LogMutex);
            s_LastLog = std::move(output);
            ++s_BuildRevision;
            s_LastExitCode.store(exitCode);
        }

        s_PendingSuccess.store(exitCode == 0);
        s_HasPendingResult.store(true);
    }

    void ScriptCompiler::Update()
    {
        if (!s_HasPendingResult.exchange(false))
            return;

        CompletionCallback callback;
        {
            std::lock_guard<std::mutex> lock(s_CallbackMutex);
            callback = std::move(s_PendingCallback);
            s_PendingCallback = nullptr;
        }

        // 结果交付前仍视为忙碌，防止新构建替换尚未消费的回调。
        const bool success = s_PendingSuccess.load();
        s_IsCompiling.store(false);
        if (callback)
            callback(success);
    }

    void ScriptCompiler::Shutdown()
    {
        s_ShutdownRequested.store(true);

        PlatformProcess::ShutdownScriptBuild();

        if (s_BuildThread.joinable())
            s_BuildThread.join();
        s_IsCompiling.store(false);
        s_HasPendingResult.store(false);
        std::lock_guard<std::mutex> lock(s_CallbackMutex);
        s_PendingCallback = nullptr;
    }

    bool ScriptCompiler::IsCompiling()
    {
        return s_IsCompiling.load();
    }

    std::string ScriptCompiler::GetLastLog()
    {
        std::lock_guard<std::mutex> lock(s_LogMutex);
        return s_LastLog;
    }

    bool ScriptCompiler::ReadLatestBuild(uint64_t& revision, std::string& output, int& exitCode)
    {
        std::lock_guard<std::mutex> lock(s_LogMutex);
        if (revision == s_BuildRevision)
            return false;
        output = s_LastLog;
        exitCode = s_LastExitCode.load();
        revision = s_BuildRevision;
        return true;
    }

    int ScriptCompiler::GetLastExitCode()
    {
        return s_LastExitCode.load();
    }
}
