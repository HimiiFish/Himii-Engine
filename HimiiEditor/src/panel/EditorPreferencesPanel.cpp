#include "Hepch.h"
#include "EditorPreferencesPanel.h"
#include "SettingsLayout.h"
#include "EngineCore/Editor/EditorSettings.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "Module/Script/ScriptIDELauncher.h"
#include "Module/Script/ScriptEngine.h"
#include "Project/Project.h"
#include <imgui.h>
#include <chrono>
#include <cstdio>

namespace Himii
{
    void EditorPreferencesPanel::RefreshEnvironment()
    {
        if (m_EnvironmentQuery.valid())
            return;
        const auto program = ScriptIDELauncher::GetTools().Dotnet;
        m_EnvironmentQuery = std::async(std::launch::async, [program]() -> std::string
        {
            if (program.empty())
                return "dotnet was not found on PATH.";
            std::string kits, runtimes;
            if (!PlatformProcess::StartProgram(program, {"--list-sdks"}, &kits) || kits.empty())
                kits = "No SDK found.\n";
            if (!PlatformProcess::StartProgram(program, {"--list-runtimes"}, &runtimes) || runtimes.empty())
                runtimes = "No runtimes found.\n";
            return program.u8string() + "\n\nInstalled SDKs\n" + kits + "\nInstalled runtimes\n" + runtimes;
        });
    }

    void EditorPreferencesPanel::OnImGuiRender(bool* open)
    {
        auto& settings = EditorSettings::Get();
        SettingsLayout::Draw("Editor Preferences", open, "Stored on this computer", m_Page, m_Search, {
            {"General", "Scene View", "Viewport Display Show Grid Physics Colliders Scene UI User Interface", [&]()
            {
                DrawInspectorSectionHeader("Viewport Display");
                DrawCheckboxControl("Show Grid", settings.ShowGrid, true);
                DrawCheckboxControl("Physics Colliders", settings.ShowPhysicsColliders);
                DrawCheckboxControl("Scene UI", settings.ShowSceneUserInterface, true);
                ImGui::Spacing();
                ImGui::TextDisabled("Applies to the Scene view in all projects.");
            }},
            {"Scripting", "External Tools", "Script Editor IDE Visual Studio VS Code Rider Custom Executable Arguments Scope Global Project",
                [this]() { DrawExternalTools(); }},
            {"Scripting", ".NET Environment", "dotnet SDK Runtime ScriptCore PATH Rescan",
                [this]() { DrawEnvironment(); }}
        }, "Save Preferences", m_Status, [&]() { return settings.Save(); });
    }

    void EditorPreferencesPanel::DrawExternalTools()
    {
        auto& settings = EditorSettings::Get();
        const auto key = ScriptIDELauncher::ProjectKey();
        if (key.empty())
            m_ProjectScope = false;
        DrawInspectorSectionHeader("Script Editor");
        int scope = m_ProjectScope ? 1 : 0;
        const char* choices[] = {"All projects", "This project only"};
        DrawEnumComboControl("Scope", scope, choices, key.empty() ? 1 : 2,
            [&](int index) { m_ProjectScope = index == 1; });
        const bool inherited = settings.ProjectEditors.count(key) == 0;
        bool inherit = inherited;
        if (m_ProjectScope)
        {
            DrawCheckboxControl("Use Global Editor", inherit, true);
            if (inherit != inherited)
            {
                if (inherit)
                    settings.ProjectEditors.erase(key);
                else
                    settings.ProjectEditors[key] = settings.DefaultScriptIDE;
            }
        }
        auto& selection = m_ProjectScope && !inherit ? settings.ProjectEditors.at(key) : settings.DefaultScriptIDE;
        const auto& tools = ScriptIDELauncher::GetTools();
        ImGui::BeginDisabled(m_ProjectScope && inherit);
        auto label = [](ScriptIDEType type)
        {
            switch (type)
            {
                case ScriptIDEType::VSCode: return "VS Code";
                case ScriptIDEType::VisualStudio: return "Visual Studio";
                case ScriptIDEType::Rider: return "JetBrains Rider";
                case ScriptIDEType::Custom: return "Custom";
                default: return "Auto Detect";
            }
        };
        DrawPropertyRow("Editor", [&]()
        {
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::BeginCombo("##Editor", label(selection.Type)))
                return;
            if (ImGui::Selectable("Auto Detect", selection.Type == ScriptIDEType::Automatic))
                selection = {};
            for (const auto& editor : tools.Editors)
            {
                const auto path = editor.Executable.u8string();
                ImGui::PushID(path.c_str());
                if (ImGui::Selectable(label(editor.Type), selection.Type == editor.Type && selection.CustomExecutable == path))
                {
                    selection.Type = editor.Type;
                    selection.CustomExecutable = path;
                }
                ImGui::TextDisabled("%s  |  %s", editor.Source.c_str(), path.c_str());
                ImGui::PopID();
            }
            if (ImGui::Selectable("Custom", selection.Type == ScriptIDEType::Custom))
                selection.Type = ScriptIDEType::Custom;
            ImGui::EndCombo();
        }, nullptr, selection.Type != ScriptIDEType::Automatic, [&]() { selection = {}; });
        if (selection.Type == ScriptIDEType::Custom)
        {
            DrawPropertyRow("Executable", [&]()
            {
                ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Browse").x - ImGui::GetStyle().FramePadding.x * 2
                                        - ImGui::GetStyle().ItemSpacing.x);
                SettingsLayout::EditText(selection.CustomExecutable);
                ImGui::SameLine();
                if (ImGui::Button("Browse"))
                {
                    const auto chosen = FileDialog::OpenProgram();
                    if (!chosen.empty())
                        selection.CustomExecutable = chosen.u8string();
                }
            });
            DrawPropertyRow("Arguments", [&]()
            {
                ImGui::SetNextItemWidth(-1);
                SettingsLayout::EditText(selection.CustomArguments);
            }, nullptr, selection.CustomArguments != ScriptIDEConfig{}.CustomArguments,
                [&]() { selection.CustomArguments = ScriptIDEConfig{}.CustomArguments; });
            ImGui::TextWrapped("{ProjectDir}  {Solution}  {File}  {ProjectName}  {Line}");
        }
        ImGui::EndDisabled();
        DrawInspectorSectionHeader("Active Editor");
        const auto resolved = ScriptIDELauncher::ResolveExecutable(ScriptIDELauncher::ResolveConfig());
        if (!m_ProjectScope && !inherit)
            ImGui::TextWrapped("This project uses its own editor setting.");
        ImGui::TextWrapped("%s", resolved.empty() ? "No editor found. Choose a program or rescan." : resolved.u8string().c_str());
        ImGui::BeginDisabled(key.empty() || resolved.empty());
        if (ImGui::Button("Open Project"))
            m_Status = ScriptIDELauncher::OpenProject(Project::GetProjectDirectory(), Project::GetConfig().Name)
                ? "Launch requested" : "Launch failed";
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Rescan Editors"))
            ScriptIDELauncher::GetTools(true);
    }

    void EditorPreferencesPanel::DrawEnvironment()
    {
        DrawInspectorSectionHeader("Scripting Environment");
        DrawReadOnlyTextControl("ScriptCore", ScriptEngine::IsCoreLoaded() ? "Loaded" : "Not loaded");
        if (m_Environment.empty() && !m_EnvironmentQuery.valid())
            RefreshEnvironment();
        ImGui::BeginDisabled(m_EnvironmentQuery.valid());
        if (ImGui::Button("Rescan Environment"))
        {
            ScriptIDELauncher::GetTools(true);
            RefreshEnvironment();
        }
        ImGui::EndDisabled();
        if (m_EnvironmentQuery.valid() && m_EnvironmentQuery.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            m_Environment = m_EnvironmentQuery.get();
        DrawInspectorSectionHeader(".NET Installation");
        ImGui::TextWrapped("%s", m_EnvironmentQuery.valid() ? "Checking environment..." : m_Environment.c_str());
    }
}
