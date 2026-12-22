#pragma once
#include <string>
#include "Project/GamePackageLayout.h"
#include <filesystem>
#include <EngineCore/Core/Core.h>
#include "Resource/AssetManager.h"
#include "Resource/ResourceSystem.h"
#include "EngineCore/Core/Log.h"
#include "Module/Script/ScriptIDE.h"
#include "Project/Physics2DLayerSettings.h"
#include "Project/SortingLayerSettings.h"

namespace Himii
{
    struct PlayerSettings
    {
        std::string ProductName = "";
        std::string CompanyName = "";
        std::string Version = "1.0.0";
        std::string Icon = "";
        std::string WindowTitle = "";
        int Width = 1280;
        int Height = 720;
        bool Fullscreen = false;
        bool VSync = true;
    };

    struct ProjectConfig
	{
        std::string Name = "Untitled";
		std::filesystem::path StartScene;
		std::filesystem::path AssetDirectory = GamePackageLayout::Assets;
        std::filesystem::path ScriptModulePath = "bin/Debug/GameAssembly.dll";
        bool Is2D = false;
        PlayerSettings Player;

        /// 产品名称留空时沿用项目名称。
        const std::string& ProductName() const { return Player.ProductName.empty() ? Name : Player.ProductName; }

        ScriptIDEType ScriptIDEOverride = ScriptIDEType::Inherit;
        std::string CustomScriptIDEPath;
        std::string CustomScriptIDEArguments;

        Physics2DLayerSettings Physics2DLayers;
        SortingLayerSettings SortingLayers;
	};

	class Project {
    public:
        static const std::filesystem::path &GetProjectDirectory()
        {
            HIMII_CORE_ASSERT(s_ActiveProject);
            return s_ActiveProject->m_ProjectDirectory;
        }

        static std::filesystem::path GetAssetDirectory()
        {
            HIMII_CORE_ASSERT(s_ActiveProject);
            return GetProjectDirectory() / s_ActiveProject->m_Config.AssetDirectory;
        }

        // TODO(Yan): move to asset manager when we have one
        static std::filesystem::path GetAssetFileSystemPath(const std::filesystem::path &path)
        {
            HIMII_CORE_ASSERT(s_ActiveProject);
            return GetAssetDirectory() / path;
        }

        /// 在绑定活动项目之前读取启动配置。
        const ProjectConfig& Configuration() const { return m_Config; }

        static ProjectConfig &GetConfig()
        {
            return s_ActiveProject->m_Config;
        }

        static Ref<Project> GetActive()
        {
            return s_ActiveProject;
        }

        static Ref<AssetManager> GetAssetManager()
        {
            Ref<AssetManager> boundManager = ResourceSystem::GetAssetManager();
            HIMII_CORE_ASSERT(boundManager);
            return boundManager;
        }

        static Ref<AssetManager> TryGetAssetManager()
        {
            return ResourceSystem::GetAssetManager();
        }

        static std::filesystem::path GetAssetRegistryPath()
        {
            HIMII_CORE_ASSERT(s_ActiveProject);
            // 保存为 ProjectDir/AssetRegistry.yaml
            return s_ActiveProject->m_ProjectDirectory / GamePackageLayout::Registry;
        }

        static Ref<Project> New();
        static Ref<Project> Load(const std::filesystem::path &path);
        static bool SaveActive(const std::filesystem::path &path);

        static void CreateProjectFiles(const std::string &name, const std::filesystem::path &projectDir);

        /// 将引擎生成的旧脚本包含规则迁移为 assets 下任意目录的 C# 脚本。
        /// 仅替换已知旧规则，不覆盖用户自定义的项目配置。
        static bool EnsureGameAssemblyProjectIncludesAllAssetScripts();

        /// 将 ScriptCore.dll / .pdb / .xml 与 Himii 脚本 API 源文件同步到项目目录，供 IDE 智能提示解析
        static void SyncScriptCoreToProjectDirectory(const std::filesystem::path &projectDir);

        /// 缺省时从引擎内容拷贝默认字体（及 3D 天空盒）到项目 assets，并登记 AssetRegistry。
        static void EnsureSeededDefaultAssets();

        /// 玩法默认字体路径（相对 assets）：fonts/msyh.ttc
        static std::filesystem::path GetDefaultGameplayFontRelativePath();

        /// 默认环境 HDR 路径（相对 assets）：environment/default.hdr
        static std::filesystem::path GetDefaultEnvironmentMapRelativePath();

        /// 环境卷积缓存根目录：\<ProjectRoot\>/Saved/EnvironmentBake
        static std::filesystem::path GetEnvironmentBakeCacheDirectory();

        /// 解析工程默认环境贴图 AssetHandle（缺省则 0）。
        static AssetHandle FindDefaultEnvironmentMapHandle();

        /// 从项目 assets 初始化玩法默认字体；缺文件则告警且不回退引擎包。
        static void InitializeGameplayDefaultFont();

    private:
        ProjectConfig m_Config;
        std::filesystem::path m_ProjectDirectory;
        Ref<AssetManager> m_AssetManager;

        inline static Ref<Project> s_ActiveProject;
        friend class ProjectSerializer; 
    };
}
