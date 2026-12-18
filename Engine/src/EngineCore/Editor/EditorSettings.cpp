#include "Hepch.h"
#include "EditorSettings.h"

#include <fstream>
#include <cmath>
#include <limits>
#include <yaml-cpp/yaml.h>

namespace Himii
{
    EditorSettings& EditorSettings::Get()
    {
        static EditorSettings instance;
        return instance;
    }

    std::filesystem::path EditorSettings::GetSettingsPath()
    {
        static const auto path = std::filesystem::current_path() / "editor_settings.yaml";
        return path;
    }

    void EditorSettings::Load()
    {
        auto path = GetSettingsPath();
        if (!std::filesystem::exists(path))
            return;

        try
        {
            YAML::Node data = YAML::LoadFile(path.string());
            auto editorNode = data["Editor"];
            if (!editorNode)
                return;

            if (editorNode["DefaultScriptIDE"])
                DefaultScriptIDE.Type = ScriptIDETypeFromString(editorNode["DefaultScriptIDE"].as<std::string>());

            if (editorNode["CustomScriptIDEPath"])
                DefaultScriptIDE.CustomExecutable = editorNode["CustomScriptIDEPath"].as<std::string>();

            if (editorNode["CustomScriptIDEArguments"])
                DefaultScriptIDE.CustomArguments = editorNode["CustomScriptIDEArguments"].as<std::string>();

            ProjectViews.clear();
            const auto views = editorNode["ProjectViews"];
            if (views && views.IsMap())
            {
                for (const auto &entry : views)
                {
                    const auto values = entry.second;
                    if (!entry.first.IsScalar() || !values.IsSequence() || values.size() != 6)
                        continue;
                    CameraView view;
                    const auto invalid = std::numeric_limits<float>::quiet_NaN();
                    view.Position = {values[0].as<float>(invalid), values[1].as<float>(invalid), values[2].as<float>(invalid)};
                    view.Pitch = values[3].as<float>(invalid);
                    view.Yaw = values[4].as<float>(invalid);
                    view.Distance = values[5].as<float>(invalid);
                    if (std::isfinite(view.Position.x) && std::isfinite(view.Position.y)
                        && std::isfinite(view.Position.z) && std::isfinite(view.Pitch)
                        && std::isfinite(view.Yaw) && std::isfinite(view.Distance) && view.Distance > 0)
                        ProjectViews[entry.first.as<std::string>()] = view;
                }
            }
        }
        catch (const YAML::Exception& e)
        {
            HIMII_CORE_ERROR("Failed to load editor settings: {0}", e.what());
        }
    }

    void EditorSettings::Save() const
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "Editor" << YAML::Value;
        {
            out << YAML::BeginMap;
            out << YAML::Key << "DefaultScriptIDE" << YAML::Value << ScriptIDETypeToString(DefaultScriptIDE.Type);
            out << YAML::Key << "CustomScriptIDEPath" << YAML::Value << DefaultScriptIDE.CustomExecutable;
            out << YAML::Key << "CustomScriptIDEArguments" << YAML::Value << DefaultScriptIDE.CustomArguments;
            out << YAML::Key << "ProjectViews" << YAML::Value << YAML::BeginMap;
            for (const auto &[path, view] : ProjectViews)
            {
                out << YAML::Key << path << YAML::Value << YAML::Flow << YAML::BeginSeq
                    << view.Position.x << view.Position.y << view.Position.z
                    << view.Pitch << view.Yaw << view.Distance << YAML::EndSeq;
            }
            out << YAML::EndMap;
            out << YAML::EndMap;
        }
        out << YAML::EndMap;

        std::ofstream fout(GetSettingsPath());
        if (!(fout << out.c_str()))
            HIMII_CORE_ERROR("Could not save editor settings to {0}", GetSettingsPath().string());
    }
}
