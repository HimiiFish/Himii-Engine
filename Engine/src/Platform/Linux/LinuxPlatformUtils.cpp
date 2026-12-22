#include "Hepch.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "EngineCore/Core/Application.h"

#include <unistd.h>
#include <spawn.h>
#include <mutex>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <cerrno>
#include <thread>
#include <fstream>
#include <iomanip>
#include <cstdlib>

#include <nfd.h>

#include <vector>
#include <sstream>

namespace Himii {

    bool PlatformProcess::WritePlayerResources(const std::filesystem::path&, const PlayerSettings&,
                                               const std::filesystem::path&, std::string& error)
    {
        error = "Windows executable resources require a Windows build host.";
        return false;
    }

	// 解析 Windows 风格的过滤器字符串
	struct NFDFilterSpec {
        std::string name;
        std::string spec;
    };

    static NFDFilterSpec ParseWindowsFilter(const char* filter) {
        NFDFilterSpec result;
        if (!filter) return result;

        std::string filterStr = filter;
        
        //提取 Name
        size_t parenPos = filterStr.find('(');
        if (parenPos != std::string::npos) {
            result.name = filterStr.substr(0, parenPos);
            // 去掉末尾空格
            while (!result.name.empty() && result.name.back() == ' ')
                result.name.pop_back();
        } else {
            result.name = "File";
        }

        // 提取 Spec
        size_t dotPos = filterStr.find('.');
        if (dotPos != std::string::npos) {
            size_t endPos = filterStr.find(')', dotPos);
            if (endPos == std::string::npos) endPos = filterStr.length();
            
            std::string rawSpec = filterStr.substr(dotPos + 1, endPos - dotPos - 1);
            
            std::stringstream ss(rawSpec);
            std::string segment;
            std::string finalSpec;
            
            while(std::getline(ss, segment, ';')) {
                // segment 可能是 *.png 或 *png 或 png
                size_t lastStar = segment.find_last_of('*');
                if (lastStar != std::string::npos) {
                    segment = segment.substr(lastStar + 1);
                }
                // 去掉点
                if (!segment.empty() && segment[0] == '.') {
                    segment = segment.substr(1);
                }
                
                if (!finalSpec.empty()) finalSpec += ",";
                finalSpec += segment;
            }
            result.spec = finalSpec;
        }

        // 如果解析失败，回退为空，NFD 会显示所有文件
        return result;
    }
    // --------------------------------------------------------

	std::string FileDialog::OpenFile(const char* filter)
	{
        NFD_Init();

		nfdchar_t* outPath = nullptr;
        nfdfilteritem_t filterItem[1];
        NFDFilterSpec parsed = ParseWindowsFilter(filter);
        
        // 设置过滤
        if (!parsed.spec.empty()) {
            filterItem[0] = { parsed.name.c_str(), parsed.spec.c_str() };
        }

		nfdresult_t result = NFD_OpenDialog(&outPath, !parsed.spec.empty() ? filterItem : nullptr, parsed.spec.empty() ? 0 : 1, nullptr);

		std::string filePath;
		if (result == NFD_OKAY)
		{
			filePath = outPath;
			NFD_FreePath(outPath);
		}
		else if (result == NFD_CANCEL)
		{
			// 用户取消，返回空字符串
		}
		else
		{
			HIMII_CORE_ERROR("NFD Error: {0}", NFD_GetError());
		}

		return filePath;
	}

	std::string FileDialog::SaveFile(const char* filter)
	{
        NFD_Init();

		nfdchar_t* outPath = nullptr;
        nfdfilteritem_t filterItem[1];
        NFDFilterSpec parsed = ParseWindowsFilter(filter);

        if (!parsed.spec.empty()) {
            filterItem[0] = { parsed.name.c_str(), parsed.spec.c_str() };
        }

		nfdresult_t result = NFD_SaveDialog(&outPath, !parsed.spec.empty() ? filterItem : nullptr, 1, nullptr, nullptr);

		std::string filePath;
		if (result == NFD_OKAY)
		{
			filePath = outPath;
			NFD_FreePath(outPath);
		}
		else if (result == NFD_ERROR)
        {
            HIMII_CORE_ERROR("NFD Error: {0}", NFD_GetError());
        }

		return filePath;
	}

    // 新增的 OpenFolder 实现
	std::string FileDialog::OpenFolder(const char* initialPath)
	{
		NFD_Init();

		nfdchar_t* outPath = nullptr;
		nfdresult_t result = NFD_PickFolder(&outPath, initialPath);

		std::string folderPath;
		if (result == NFD_OKAY)
		{
			folderPath = outPath;
			NFD_FreePath(outPath);
		}
		else if (result == NFD_CANCEL)
		{
			// 用户取消
		}
		else
		{
			HIMII_CORE_ERROR("NFD Error: {0}", NFD_GetError());
		}

		return folderPath;
	}

    std::filesystem::path FileDialog::OpenProgram()
    {
        return PlatformProcess::FindProgram(OpenFile(nullptr));
    }

    std::filesystem::path PlatformProcess::FindProgram(const std::filesystem::path& name)
    {
        auto executable = [](const std::filesystem::path& path)
        {
            std::error_code error;
            return path.is_absolute() && std::filesystem::is_regular_file(path, error)
                   && access(path.c_str(), X_OK) == 0;
        };
        if (name.has_parent_path())
            return executable(name) ? name : std::filesystem::path{};
        const char* environment = std::getenv("PATH");
        std::istringstream paths(environment ? environment : "");
        std::string directory;
        while (std::getline(paths, directory, ':'))
        {
            auto candidate = std::filesystem::path(directory) / name;
            if (executable(candidate))
                return candidate;
        }
        return {};
    }

    static std::mutex buildProcessMutex;
    static bool shuttingDownBuilds = false;
    static pid_t buildProcess = -1;

    static bool RunProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments,
                           std::string* output, int* buildStatus)
    {
        if (program.empty())
            return false;
        std::vector<char*> parameters{const_cast<char*>(program.c_str())};
        for (const auto& argument : arguments)
            parameters.push_back(const_cast<char*>(argument.c_str()));
        parameters.push_back(nullptr);

        std::unique_lock<std::mutex> lock(buildProcessMutex);
        if (buildStatus && shuttingDownBuilds)
            return false;
        int descriptors[2]{};
        posix_spawn_file_actions_t actions;
        if (output)
        {
            output->clear();
            if (pipe2(descriptors, O_CLOEXEC) != 0)
                return false;
            posix_spawn_file_actions_init(&actions);
            posix_spawn_file_actions_addclose(&actions, descriptors[0]);
            posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDOUT_FILENO);
            posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDERR_FILENO);
            posix_spawn_file_actions_addclose(&actions, descriptors[1]);
        }
        posix_spawnattr_t attributes;
        if (buildStatus)
        {
            // 独立进程组只包含本轮构建，退出时不影响编辑器或已经打开的 IDE。
            posix_spawnattr_init(&attributes);
            posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
            posix_spawnattr_setpgroup(&attributes, 0);
        }
        pid_t child;
        const int result = posix_spawn(&child, program.c_str(), output ? &actions : nullptr,
                                       buildStatus ? &attributes : nullptr, parameters.data(), environ);
        if (buildStatus)
        {
            posix_spawnattr_destroy(&attributes);
            if (!result)
                buildProcess = child;
        }
        lock.unlock();
        if (output)
        {
            posix_spawn_file_actions_destroy(&actions);
            close(descriptors[1]);
            char buffer[4096];
            for (;;)
            {
                const ssize_t count = read(descriptors[0], buffer, sizeof(buffer));
                if (count < 0 && errno == EINTR)
                    continue;
                if (count <= 0)
                    break;
                output->append(buffer, static_cast<size_t>(count));
            }
            close(descriptors[0]);
        }
        if (result != 0)
            return false;
        auto wait = [child, buildStatus]()
        {
            int status = 0;
            pid_t completed;
            do
                completed = waitpid(child, &status, 0);
            while (completed < 0 && errno == EINTR);
            if (buildStatus)
            {
                std::lock_guard<std::mutex> guard(buildProcessMutex);
                buildProcess = -1;
                if (completed == child && WIFEXITED(status))
                    *buildStatus = WEXITSTATUS(status);
            }
            return completed == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
        };
        if (output)
            return wait();
        std::thread(wait).detach();
        return true;
    }

    bool PlatformProcess::MoveToTrash(const std::filesystem::path& path, std::string& errorMessage)
    {
        errorMessage.clear();
        const auto program = FindProgram("gio");
        if (!path.is_absolute() || program.empty())
        {
            errorMessage = "Moving files to Trash requires an absolute path and the gio utility.";
            return false;
        }
        if (StartProgram(program, {"trash", "--", path.u8string()}, &errorMessage))
            return true;
        if (errorMessage.empty())
            errorMessage = "The system could not move this item to Trash.";
        return false;
    }

    bool PlatformProcess::OpenDirectory(const std::filesystem::path& directory)
    {
        return StartProgram(FindProgram("xdg-open"), {directory.u8string()});
    }

    bool PlatformProcess::StartProgram(const std::filesystem::path& program,
                                       const std::vector<std::string>& arguments, std::string* output)
    {
        return RunProgram(program, arguments, output, nullptr);
    }

    int PlatformProcess::RunScriptBuild(const std::vector<std::string>& arguments, std::string& output)
    {
        int status = -1;
        RunProgram(FindProgram("dotnet"), arguments, &output, &status);
        if (status < 0 && output.empty())
            output = "Could not start dotnet build. Check the .NET SDK and PATH in External Tools.";
        return status;
    }

    void PlatformProcess::ShutdownScriptBuild()
    {
        std::lock_guard<std::mutex> lock(buildProcessMutex);
        shuttingDownBuilds = true;
        if (buildProcess > 0)
            kill(-buildProcess, SIGKILL);
    }

    ScriptToolchain PlatformProcess::DetectScriptTools()
    {
        ScriptToolchain tools;
        auto add = [&](ScriptIDEType type, const std::filesystem::path& candidate, const char* source)
        {
            const auto path = FindProgram(candidate);
            if (path.empty())
                return;
            for (const auto& editor : tools.Editors)
            {
                std::error_code error;
                if (std::filesystem::equivalent(editor.Executable, path, error))
                    return;
            }
            tools.Editors.push_back({type, path, source});
        };
        tools.Dotnet = FindProgram("dotnet");
        for (auto command : {"code", "code-insiders", "codium"})
            add(ScriptIDEType::VSCode, command, "PATH");
        for (auto command : {"rider", "rider.sh"})
            add(ScriptIDEType::Rider, command, "PATH");

        const auto* home = std::getenv("HOME");
        const auto* userData = std::getenv("XDG_DATA_HOME");
        const auto* systemData = std::getenv("XDG_DATA_DIRS");
        const auto local = userData ? std::filesystem::path(userData)
                                    : std::filesystem::path(home ? home : "") / ".local/share";
        add(ScriptIDEType::Rider, local / "JetBrains/Toolbox/scripts/rider", "Toolbox");
        if (local.is_absolute())
        {
            const auto root = local / "JetBrains/Toolbox/apps";
            std::error_code error;
            std::filesystem::recursive_directory_iterator iterator(root,
                    std::filesystem::directory_options::skip_permission_denied, error), end;
            for (; !error && iterator != end; iterator.increment(error))
            {
                if (iterator.depth() >= 4)
                    iterator.disable_recursion_pending();
                if (iterator->path().filename() == "rider" || iterator->path().filename() == "rider.sh")
                    add(ScriptIDEType::Rider, iterator->path(), "Toolbox");
            }
        }
        add(ScriptIDEType::VSCode, "/snap/bin/code", "Snap");
        add(ScriptIDEType::Rider, "/snap/bin/rider", "Snap");
        auto scan = [&](const std::filesystem::path& root)
        {
            if (!root.is_absolute())
                return;
            std::error_code error;
            std::filesystem::directory_iterator iterator(root / "applications", error), end;
            for (; !error && iterator != end; iterator.increment(error))
            {
                const auto& file = iterator->path();
                if (file.extension() != ".desktop")
                    continue;
                const auto name = file.stem().string();
                const bool rider = name.find("rider") != std::string::npos;
                if (!rider && name != "code" && name != "code-insiders" && name != "codium")
                    continue;
                std::ifstream stream(file);
                std::string line;
                while (std::getline(stream, line))
                {
                    if (line.rfind("Exec=", 0) != 0)
                        continue;
                    std::istringstream command(line.substr(5));
                    std::string executable;
                    command >> std::quoted(executable);
                    const auto filename = std::filesystem::path(executable).filename();
                    if (rider && (filename == "rider" || filename == "rider.sh"))
                        add(ScriptIDEType::Rider, executable, "Desktop");
                    if (!rider && (filename == "code" || filename == "code-insiders" || filename == "codium"))
                        add(ScriptIDEType::VSCode, executable, "Desktop");
                    break;
                }
            }
        };
        scan(local);
        std::istringstream directories(systemData ? systemData : "/usr/local/share:/usr/share");
        std::string directory;
        while (std::getline(directories, directory, ':'))
            scan(directory);
        return tools;
    }

    std::filesystem::path PlatformProcess::GetExecutableDirectory()
    {
        char buffer[1024];
        ssize_t count = readlink("/proc/self/exe", buffer, sizeof(buffer));
        if (count != -1)
            return std::filesystem::path(std::string(buffer, static_cast<size_t>(count))).parent_path();
        return std::filesystem::current_path();
    }

    void PlatformProcess::SetDynamicLibrarySearchDirectory(const std::filesystem::path &directory)
    {
        (void)directory;
        // Linux 主要通过 rpath / LD_LIBRARY_PATH；此处保留空实现以统一 API。
    }

    bool PlatformProcess::SetEnvironmentVariableValue(const std::string &name, const std::string &value)
    {
        return setenv(name.c_str(), value.c_str(), 1) == 0;
    }
}
