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

            ShowGrid = editorNode["ShowGrid"].as<bool>(true);
            ShowPhysicsColliders = editorNode["ShowPhysicsColliders"].as<bool>(false);
            ShowSceneUserInterface = editorNode["ShowSceneUserInterface"].as<bool>(true);

            if (editorNode["DefaultScriptIDE"])
                DefaultScriptIDE.Type = ScriptIDETypeFromString(editorNode["DefaultScriptIDE"].as<std::string>());

            if (editorNode["CustomScriptIDEPath"])
                DefaultScriptIDE.CustomExecutable = editorNode["CustomScriptIDEPath"].as<std::string>();

            if (editorNode["CustomScriptIDEArguments"])
                DefaultScriptIDE.CustomArguments = editorNode["CustomScriptIDEArguments"].as<std::string>();

            ProjectEditors.clear();
            const auto editors = editorNode["ProjectEditors"];
            if (editors && editors.IsMap())
                for (const auto& entry : editors)
                {
                    if (!entry.first.IsScalar() || !entry.second.IsMap())
                        continue;
                    ScriptIDEConfig selection;
                    selection.Type = ScriptIDETypeFromString(entry.second["Type"].as<std::string>("Automatic"));
                    selection.CustomExecutable = entry.second["Executable"].as<std::string>("");
                    selection.CustomArguments = entry.second["Arguments"].as<std::string>(selection.CustomArguments);
                    ProjectEditors[entry.first.as<std::string>()] = selection;
                }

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

    bool EditorSettings::Save() const
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "Editor" << YAML::Value;
        {
            out << YAML::BeginMap;
            out << YAML::Key << "ShowGrid" << YAML::Value << ShowGrid;
            out << YAML::Key << "ShowPhysicsColliders" << YAML::Value << ShowPhysicsColliders;
            out << YAML::Key << "ShowSceneUserInterface" << YAML::Value << ShowSceneUserInterface;
            out << YAML::Key << "DefaultScriptIDE" << YAML::Value << ScriptIDETypeToString(DefaultScriptIDE.Type);
            out << YAML::Key << "CustomScriptIDEPath" << YAML::Value << DefaultScriptIDE.CustomExecutable;
            out << YAML::Key << "CustomScriptIDEArguments" << YAML::Value << DefaultScriptIDE.CustomArguments;
            out << YAML::Key << "ProjectEditors" << YAML::Value << YAML::BeginMap;
            for (const auto& [directory, selection] : ProjectEditors)
            {
                out << YAML::Key << directory << YAML::Value << YAML::BeginMap
                    << YAML::Key << "Type" << YAML::Value << ScriptIDETypeToString(selection.Type)
                    << YAML::Key << "Executable" << YAML::Value << selection.CustomExecutable
                    << YAML::Key << "Arguments" << YAML::Value << selection.CustomArguments << YAML::EndMap;
            }
            out << YAML::EndMap;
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
        fout << out.c_str();
        fout.close();
        if (!fout)
            HIMII_CORE_ERROR("Could not save editor settings to {0}", GetSettingsPath().string());
        return !fout.fail();
    }
}
