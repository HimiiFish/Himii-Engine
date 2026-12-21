#pragma once

#include "Module/Script/ScriptIDE.h"
#include <filesystem>
#include <map>
#include <glm/vec3.hpp>

namespace Himii
{
    class EditorSettings
    {
    public:
        static EditorSettings& Get();

        /// 场景视口显示偏好由本机所有项目共用。
        bool ShowGrid = true;
        bool ShowPhysicsColliders = false;
        bool ShowSceneUserInterface = true;

        ScriptIDEConfig DefaultScriptIDE;
        /// 以项目目录为键，仅在本机保存编辑器选择。
        std::map<std::string, ScriptIDEConfig> ProjectEditors;

        /// 按工程文件的绝对路径保存编辑视图，不写入游戏场景。
        struct CameraView
        {
            glm::vec3 Position{};
            float Pitch = 0.0f;
            float Yaw = 0.0f;
            float Distance = 10.0f;
        };
        std::map<std::string, CameraView> ProjectViews;

        void Load();
        /// 本机设置写入成功时返回 true。
        bool Save() const;

    private:
        EditorSettings() = default;
        static std::filesystem::path GetSettingsPath();
    };
}
