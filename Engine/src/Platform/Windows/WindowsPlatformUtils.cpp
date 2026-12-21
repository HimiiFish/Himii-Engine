#pragma once
#include "Hepch.h"
#include "EngineCore/Core/Application.h"
#include "EngineCore/Utils/PlatformUtils.h"

// 使用windows sdk里提供的头文件
#include <GLFW/glfw3.h>
#include <commdlg.h>
#include <sstream>
#include <mutex>
#include <shlobj.h>
#include <wrl.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// TODO: if def window platform
namespace Himii
{
    // 打开搜索文件的窗口
    std::string FileDialog::OpenFile(const char *filter)
    {
        // 打开搜索文件的窗口, 需要传入一个OPENFILENAMEA对象
        OPENFILENAMEA ofn;
        CHAR szFile[260] = {0};
        CHAR currentDir[256] = {0};
        ZeroMemory(&ofn, sizeof(OPENFILENAME));

        // 填充ofn的信息
        ofn.lStructSize = sizeof(OPENFILENAME);
        ofn.hwndOwner = glfwGetWin32Window((GLFWwindow *)Application::Get().GetWindow().GetNativeWindow());
        ofn.lpstrFile = szFile;
        ofn.nMaxFile = sizeof(szFile);
        if (GetCurrentDirectoryA(256,currentDir))
            ofn.lpstrInitialDir = currentDir;
        ofn.lpstrFilter = filter;
        ofn.nFilterIndex = 1;
        //
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        // 调用win32 api
        if (GetOpenFileNameA(&ofn) == TRUE)
            return ofn.lpstrFile;

        return std::string();
    }

    std::string FileDialog::SaveFile(const char *filter)
    {
        OPENFILENAMEA ofn;
        CHAR szFile[260] = {0};
        CHAR currentDir[256] = {0};
        ZeroMemory(&ofn, sizeof(OPENFILENAME));
        ofn.lStructSize = sizeof(OPENFILENAME);
        ofn.hwndOwner = glfwGetWin32Window((GLFWwindow *)Application::Get().GetWindow().GetNativeWindow());
        ofn.lpstrFile = szFile;
        ofn.nMaxFile = sizeof(szFile);
        if (GetCurrentDirectoryA(256, currentDir))
            ofn.lpstrInitialDir = currentDir;
        ofn.lpstrFilter = filter;
        ofn.nFilterIndex = 1;
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        ofn.lpstrDefExt = strchr(filter, '\0') + 1;
        if (GetSaveFileNameA(&ofn) == TRUE)
            return ofn.lpstrFile;

        return std::string();
    }

    std::string FileDialog::OpenFolder(const char* initialPath)
    {
        std::string result = "";
        IFileOpenDialog* pFileOpen;

        // Need to initialize COM library for this thread if not already done
        // However, as we are in a message loop context often controlled by GLFW, 
        // we assume CoInitialize has been called or we call it safely.
        HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, 
                IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

        if (SUCCEEDED(hr))
        {
            DWORD dwOptions;
            if (SUCCEEDED(pFileOpen->GetOptions(&dwOptions)))
            {
                pFileOpen->SetOptions(dwOptions | FOS_PICKFOLDERS);
            }
            
            if (SUCCEEDED(pFileOpen->Show(NULL)))
            {
                IShellItem* pItem;
                if (SUCCEEDED(pFileOpen->GetResult(&pItem)))
                {
                    PWSTR pszFilePath;
                    if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath)))
                    {
                        // Convert WideChar to std::string (UTF-8)
                        int len = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, NULL, 0, NULL, NULL);
                        if (len > 0) 
                        {
                            std::vector<char> str(len);
                            WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, &str[0], len, NULL, NULL);
                            result = str.data();
                        }
                        CoTaskMemFree(pszFilePath);
                    }
                    pItem->Release();
                }
            }
            pFileOpen->Release();
        }
        return result;
    }

    std::filesystem::path FileDialog::OpenProgram()
    {
        std::vector<wchar_t> filename(32768);
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = glfwGetWin32Window(static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow()));
        dialog.lpstrFile = filename.data();
        dialog.nMaxFile = static_cast<DWORD>(filename.size());
        dialog.lpstrFilter = L"Applications (*.exe)\0*.exe\0";
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&dialog) ? std::filesystem::path(filename.data()) : std::filesystem::path{};
    }

    std::filesystem::path PlatformProcess::FindProgram(const std::filesystem::path& name)
    {
        auto check = [](std::filesystem::path path)
        {
            if (!path.has_extension())
                path += L".exe";
            std::error_code error;
            return path.is_absolute() && _wcsicmp(path.extension().c_str(), L".exe") == 0
                   && std::filesystem::is_regular_file(path, error) ? path : std::filesystem::path{};
        };
        if (name.empty() || name.has_parent_path())
            return check(name);
        const auto* environment = _wgetenv(L"PATH");
        std::wistringstream directories(environment ? environment : L"");
        std::wstring directory;
        while (std::getline(directories, directory, L';'))
        {
            if (directory.size() > 1 && directory.front() == L'"' && directory.back() == L'"')
                directory = directory.substr(1, directory.size() - 2);
            auto result = check(std::filesystem::path(directory) / name);
            if (!result.empty())
                return result;
        }
        return {};
    }

    static std::mutex buildProcessMutex;
    static bool shuttingDownBuilds = false;
    static HANDLE buildJob = nullptr;

    static bool RunProgram(const std::filesystem::path& program, const std::vector<std::string>& arguments,
                           std::string* output, int* buildStatus)
    {
        if (program.empty())
            return false;
        std::wstring command = L"\"" + program.wstring() + L"\"";
        for (const auto& argument : arguments)
        {
            command += L" \"";
            size_t slashes = 0;
            for (wchar_t character : std::filesystem::u8path(argument).wstring())
            {
                if (character == L'\\')
                {
                    ++slashes;
                    continue;
                }
                command.append(character == L'"' ? slashes * 2 + 1 : slashes, L'\\');
                command += character;
                slashes = 0;
            }
            command.append(slashes * 2, L'\\');
            command += L'"';
        }

        std::unique_lock<std::mutex> lock(buildProcessMutex);
        if (buildStatus && shuttingDownBuilds)
            return false;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        HANDLE reader = nullptr, writer = nullptr;
        if (output)
        {
            output->clear();
            SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
            if (!CreatePipe(&reader, &writer, &security, 0))
                return false;
            SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdOutput = startup.hStdError = writer;
        }
        const bool started = CreateProcessW(program.c_str(), command.data(), nullptr, nullptr,
                output != nullptr, (output ? CREATE_NO_WINDOW : 0) | (buildStatus ? CREATE_SUSPENDED : 0),
                nullptr, nullptr, &startup, &process) != FALSE;
        if (writer)
            CloseHandle(writer);
        if (!started)
        {
            if (reader)
                CloseHandle(reader);
            return false;
        }
        if (buildStatus)
        {
            buildJob = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!buildJob || !SetInformationJobObject(buildJob, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
                || !AssignProcessToJobObject(buildJob, process.hProcess) || ResumeThread(process.hThread) == DWORD(-1))
            {
                TerminateProcess(process.hProcess, 1);
                *output = "Could not start the script compiler in a Windows job.\n";
            }
        }
        lock.unlock();
        CloseHandle(process.hThread);
        DWORD status = 0;
        if (output)
        {
            char buffer[4096];
            DWORD count = 0;
            while (ReadFile(reader, buffer, sizeof(buffer), &count, nullptr) && count)
                output->append(buffer, count);
            CloseHandle(reader);
            WaitForSingleObject(process.hProcess, INFINITE);
            GetExitCodeProcess(process.hProcess, &status);
        }
        if (buildStatus)
        {
            lock.lock();
            *buildStatus = static_cast<int>(status);
            if (buildJob)
                CloseHandle(buildJob);
            buildJob = nullptr;
        }
        CloseHandle(process.hProcess);
        return status == 0;
    }

    namespace
    {
        // Shell 在目标卷不支持回收时可能改为永久删除，必须在执行前拒绝该操作。
        class RecycleOnlySink final : public Microsoft::WRL::RuntimeClass<
            Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileOperationProgressSink>
        {
        public:
            HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem*) override
            {
                return (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) ? S_OK : E_ABORT;
            }
            HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT result, IShellItem*) override
            {
                Result = result;
                return S_OK;
            }
            HRESULT Result = E_ABORT;
            HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
            HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
            HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
            HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
        };
    }

    bool PlatformProcess::MoveToTrash(const std::filesystem::path& path, std::string& errorMessage)
    {
        errorMessage = "Windows could not move this item to the Recycle Bin.";
        if (!path.is_absolute() || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
            return false;
        struct Apartment
        {
            ~Apartment() { CoUninitialize(); }
        } apartment;

        Microsoft::WRL::ComPtr<IFileOperation> operation;
        Microsoft::WRL::ComPtr<IShellItem> item;
        auto sink = Microsoft::WRL::Make<RecycleOnlySink>();
        BOOL aborted = FALSE;
        if (!sink || FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&operation)))
            || FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)))
            || FAILED(operation->SetOperationFlags(FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO | FOF_NO_UI))
            || FAILED(operation->DeleteItem(item.Get(), sink.Get()))
            || FAILED(operation->PerformOperations())
            || FAILED(operation->GetAnyOperationsAborted(&aborted)) || aborted || FAILED(sink->Result))
            return false;
        errorMessage.clear();
        return true;
    }

    bool PlatformProcess::OpenDirectory(const std::filesystem::path& directory)
    {
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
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
        if (buildJob)
            TerminateJobObject(buildJob, 1);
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
        tools.Dotnet = FindProgram(L"dotnet");
        add(ScriptIDEType::VisualStudio, L"devenv", "PATH");
        add(ScriptIDEType::VSCode, L"code", "PATH");
        add(ScriptIDEType::Rider, L"rider64", "PATH");
        add(ScriptIDEType::Rider, L"rider", "PATH");
        auto environment = [](const wchar_t* name)
        {
            const auto* value = _wgetenv(name);
            return std::filesystem::path(value ? value : L"");
        };
        const auto installer = environment(L"ProgramFiles(x86)") / L"Microsoft Visual Studio/Installer/vswhere.exe";
        std::string installations;
        if (!FindProgram(installer).empty() && StartProgram(installer,
                {"-products", "*", "-utf8", "-find", "Common7/IDE/devenv.exe"}, &installations))
        {
            std::istringstream lines(installations);
            std::string path;
            while (std::getline(lines, path))
            {
                if (!path.empty() && path.back() == '\r')
                    path.pop_back();
                add(ScriptIDEType::VisualStudio, std::filesystem::u8path(path), "Visual Studio Installer");
            }
        }
        const auto local = environment(L"LOCALAPPDATA");
        const auto programs = environment(L"ProgramFiles");
        add(ScriptIDEType::VSCode, local / L"Programs/Microsoft VS Code/Code.exe", "User installation");
        add(ScriptIDEType::VSCode, programs / L"Microsoft VS Code/Code.exe", "System installation");
        const auto* path = _wgetenv(L"PATH");
        std::wistringstream paths(path ? path : L"");
        std::wstring directory;
        while (std::getline(paths, directory, L';'))
        {
            auto folder = std::filesystem::path(directory);
            std::error_code error;
            if (folder.is_absolute() && std::filesystem::is_regular_file(folder / L"code.cmd", error))
                add(ScriptIDEType::VSCode, folder.parent_path() / L"Code.exe", "PATH");
        }
        auto scan = [&](const std::filesystem::path& root, const char* source)
        {
            if (!root.is_absolute())
                return;
            std::error_code error;
            std::filesystem::recursive_directory_iterator iterator(root,
                    std::filesystem::directory_options::skip_permission_denied, error), end;
            for (; !error && iterator != end; iterator.increment(error))
            {
                if (iterator.depth() >= 4)
                    iterator.disable_recursion_pending();
                if (iterator->path().filename() == L"rider64.exe")
                    add(ScriptIDEType::Rider, iterator->path(), source);
            }
        };
        scan(local / L"JetBrains/Toolbox/apps/Rider", "Toolbox");
        scan(local / L"Programs/Rider", "Toolbox");
        scan(programs / L"JetBrains", "System installation");
        return tools;
    }

    std::filesystem::path PlatformProcess::GetExecutableDirectory()
    {
        char buffer[MAX_PATH];
        GetModuleFileNameA(NULL, buffer, MAX_PATH);
        return std::filesystem::path(buffer).parent_path();
    }

    void PlatformProcess::SetDynamicLibrarySearchDirectory(const std::filesystem::path &directory)
    {
        SetDllDirectoryW(directory.wstring().c_str());
    }

    bool PlatformProcess::SetEnvironmentVariableValue(const std::string &name, const std::string &value)
    {
        return _putenv_s(name.c_str(), value.c_str()) == 0;
    }
} // namespace Himii
