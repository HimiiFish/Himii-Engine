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

        ScriptIDEConfig DefaultScriptIDE;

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
        void Save() const;

    private:
        EditorSettings() = default;
        static std::filesystem::path GetSettingsPath();
    };
}
