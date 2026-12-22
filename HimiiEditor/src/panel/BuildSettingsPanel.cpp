#include "BuildSettingsPanel.h"
#include "SettingsLayout.h"
#include "EngineCore/Core/Log.h"
#include <utility>
#include "EngineCore/Utils/PlatformUtils.h"
#include "Project/Project.h"
#include <yaml-cpp/yaml.h>
#include <fstream>
#include <set>

namespace Himii
{
    namespace
    {
        std::filesystem::path ProfilesPath()
        {
            return Project::GetProjectDirectory() / "BuildProfiles.yaml";
        }

        std::string StoredDirectory(const BuildProfile& profile)
        {
            const auto output = profile.ResolveOutputDirectory();
            const auto relative = output.lexically_relative(Project::GetProjectDirectory());
            if (!relative.empty() && *relative.begin() != "..")
                return relative.generic_u8string();
            return output.generic_u8string();
        }

        constexpr auto TemporaryProfileSuffix = ".tmp";
        constexpr const char* Targets[] = {"Windows", "Linux"};
        constexpr const char* Configurations[] = {"Development", "Release"};
    }

    void BuildSettingsPanel::Reset()
    {
        *this = BuildSettingsPanel{};
    }

    void BuildSettingsPanel::Open()
    {
        m_Open = true;
        if (!m_Loaded)
            Load();
        m_RequestFocus = true;
        m_NextTemplateCheck = 0.0;
    }

    void BuildSettingsPanel::Load()
    {
        m_Profiles.clear();
        m_Selected = 0;
        m_Status.clear();
        try
        {
            if (!std::filesystem::exists(ProfilesPath()))
            {
                for (auto target : {BuildTarget::Windows, BuildTarget::Linux})
                    m_Profiles.push_back({Targets[static_cast<int>(target)], {}, target});
            }
            else
            {
                std::ifstream stream(ProfilesPath());
                if (!stream)
                    throw std::runtime_error("Cannot open BuildProfiles.yaml.");
                const auto document = YAML::Load(stream);
                const auto profiles = document["Profiles"];
                if (!profiles.IsSequence() || profiles.size() == 0)
                    throw std::runtime_error("Expected a non-empty Profiles list.");
                for (const auto& entry : profiles)
                {
                    BuildProfile profile;
                    profile.Name = entry["Name"].as<std::string>();
                    profile.ProductName = entry["ProductName"].as<std::string>();
                    const auto target = entry["Target"].as<std::string>();
                    const auto configuration = entry["Configuration"].as<std::string>();
                    if ((target != Targets[0] && target != Targets[1])
                        || (configuration != Configurations[0] && configuration != Configurations[1]))
                        throw std::runtime_error("Unknown target or configuration in " + profile.Name);
                    profile.Target = target == Targets[0] ? BuildTarget::Windows : BuildTarget::Linux;
                    profile.Configuration = configuration == Configurations[0]
                        ? BuildConfiguration::Development : BuildConfiguration::Release;
                    profile.StartupScene = entry["StartupScene"].as<std::string>();
                    profile.OutputDirectory = entry["OutputDirectory"].as<std::string>();
                    m_Profiles.push_back(profile);
                }
                m_Selected = std::min(document["Selected"].as<size_t>(0), m_Profiles.size() - 1);
            }
            m_Loaded = true;
        }
        catch (const std::exception& exception)
        {
            m_Status = std::string("Cannot load BuildProfiles.yaml: ") + exception.what();
        }
    }

    bool BuildSettingsPanel::Save()
    {
        try
        {
            std::set<std::string> names;
            YAML::Node document;
            document["Selected"] = m_Selected;
            for (const auto& profile : m_Profiles)
            {
                if (profile.Name.find_first_not_of(" \t") == std::string::npos || !names.insert(profile.Name).second)
                    throw std::runtime_error("Each profile needs a unique, non-empty name.");
                YAML::Node entry;
                entry["Name"] = profile.Name;
                entry["ProductName"] = profile.ProductName;
                entry["Target"] = Targets[static_cast<int>(profile.Target)];
                entry["Configuration"] = Configurations[static_cast<int>(profile.Configuration)];
                entry["StartupScene"] = profile.StartupScene;
                entry["OutputDirectory"] = StoredDirectory(profile);
                document["Profiles"].push_back(entry);
            }
            const auto contents = YAML::Dump(document);
            auto temporary = ProfilesPath();
            temporary += TemporaryProfileSuffix;
            if (std::filesystem::exists(temporary))
                throw std::runtime_error("Inspect the existing temporary profile file: " + temporary.u8string());
            std::ofstream stream(temporary);
            stream << contents;
            stream.close();
            if (!stream)
                throw std::runtime_error("Cannot write " + temporary.u8string());
            std::filesystem::rename(temporary, ProfilesPath());
            m_Status = "Profiles saved.";
            return true;
        }
        catch (const std::exception& exception)
        {
            m_Status = exception.what();
            return false;
        }
    }

    void BuildSettingsPanel::AddProfile(bool duplicate)
    {
        BuildProfile profile = duplicate ? m_Profiles[m_Selected] : BuildProfile{};
        profile.OutputDirectory.clear();
        const auto prefix = duplicate ? profile.Name + " Copy" : std::string("New Profile");
        profile.Name = prefix;
        for (size_t number = 2; std::any_of(m_Profiles.begin(), m_Profiles.end(),
            [&](const auto& existing) { return existing.Name == profile.Name; }); ++number)
            profile.Name = prefix + " " + std::to_string(number);
        m_Selected = m_Profiles.size();
        m_Profiles.push_back(profile);
    }

    void BuildSettingsPanel::DrawProfile(BuildProfile& profile)
    {
        BeginInspectorPropertiesStyle();
        DrawInspectorSectionHeader("General");
        DrawPropertyRow("Profile Name", [&] { SettingsLayout::EditText(profile.Name); });
        DrawReadOnlyTextControl("Product Name", Project::GetConfig().ProductName().c_str());
        DrawPropertyRow("Executable Name", [&] { SettingsLayout::EditText(profile.ProductName); },
                        "Leave empty to use the product name. Omit the file extension.");
        DrawInspectorSectionHeader("Build");
        int target = static_cast<int>(profile.Target);
        DrawEnumComboControl("Target Platform", target, Targets, 2,
            [&](int index) { profile.Target = static_cast<BuildTarget>(index); });
        int configuration = static_cast<int>(profile.Configuration);
        DrawEnumComboControl("Configuration", configuration, Configurations, 2,
            [&](int index) { profile.Configuration = static_cast<BuildConfiguration>(index); });
        if (m_CheckedTarget != profile.Target || ImGui::GetTime() >= m_NextTemplateCheck)
        {
            m_CheckedTarget = profile.Target;
            m_TemplateError = profile.UnavailableReason();
            m_NextTemplateCheck = ImGui::GetTime() + 1.0;
        }
        DrawReadOnlyTextControl("Runtime Template", m_TemplateError.empty() ? "Release (Ready)" : "Unavailable");
        DrawReadOnlyTextControl("GameAssembly", profile.Configuration == BuildConfiguration::Development
            ? "Debug with available symbols" : "Release");
        DrawInspectorSectionHeader("Content");
        DrawPropertyRow("Startup Scene", [&]
        {
            const auto inherited = "Project: " + Project::GetConfig().StartScene.generic_u8string();
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::BeginCombo("##Scene", profile.StartupScene.empty() ? inherited.c_str() : profile.StartupScene.c_str()))
                return;
            if (ImGui::IsWindowAppearing())
            {
                m_Scenes.clear();
                const auto root = Project::GetAssetDirectory();
                std::error_code error;
                for (std::filesystem::recursive_directory_iterator iterator(root,
                     std::filesystem::directory_options::skip_permission_denied, error), end;
                     !error && iterator != end; iterator.increment(error))
                {
                    const auto& path = iterator->path();
                    if (AssetManager::GetAssetTypeFromExtension(path.extension().u8string()) == AssetType::Scene
                        && !iterator->is_symlink(error) && iterator->is_regular_file(error))
                        m_Scenes.push_back(path.lexically_relative(root).generic_u8string());
                }
                std::sort(m_Scenes.begin(), m_Scenes.end());
            }
            if (ImGui::Selectable(inherited.c_str(), profile.StartupScene.empty()))
                profile.StartupScene.clear();
            for (const auto& scene : m_Scenes)
                if (ImGui::Selectable(scene.c_str(), scene == profile.StartupScene))
                    profile.StartupScene = scene;
            ImGui::EndCombo();
        }, nullptr, !profile.StartupScene.empty(), [&] { profile.StartupScene.clear(); });
        DrawReadOnlyTextControl("Resources", "Game package (HPCK)");
        DrawInspectorSectionHeader("Output");
        DrawPropertyRow("Output Directory", [&]
        {
            const float width = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2;
            ImGui::SetNextItemWidth(-width - ImGui::GetStyle().ItemSpacing.x);
            SettingsLayout::EditText(profile.OutputDirectory);
            ImGui::SameLine();
            if (ImGui::Button("Browse..."))
            {
                auto chosen = FileDialog::OpenFolder(Project::GetProjectDirectory().u8string().c_str());
                if (!chosen.empty())
                {
                    profile.OutputDirectory = chosen;
                    profile.OutputDirectory = StoredDirectory(profile);
                }
            }
        }, "Relative paths start at the project directory.");
        EndInspectorPropertiesStyle();
    }

    void BuildSettingsPanel::DrawBuildProgress()
    {
        const bool running = ProjectBuildPipeline::IsSessionActive();
        if (running && !ImGui::IsPopupOpen("Building Game"))
            ImGui::OpenPopup("Building Game");
        if (!ImGui::BeginPopupModal("Building Game", nullptr,
                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        if (running)
        {
            ImGui::TextUnformatted(m_Progress.StageLabel.c_str());
            ImGui::ProgressBar(m_Progress.ProgressNormalized, {24 * ImGui::GetFontSize(), 0});
        }
        else
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    std::string BuildSettingsPanel::Update()
    {
        if (!m_PendingBuildMessage.empty())
            return std::exchange(m_PendingBuildMessage, {});
        if (!ProjectBuildPipeline::IsSessionActive() || ProjectBuildPipeline::UpdateSession(m_Progress))
            return {};
        const auto result = ProjectBuildPipeline::GetSessionResult();
        if (!result.Succeeded)
            return result.ErrorMessage;
        auto message = "Published to " + ProjectBuildPipeline::GetSessionOutputDirectory().u8string();
        if (m_RunAfterBuild && !PlatformProcess::StartProgram(ProjectBuildPipeline::GetSessionExecutable(), {}))
        {
            message += " (game launch failed)";
            HIMII_CORE_ERROR("{0}", message);
        }
        return message;
    }

    void BuildSettingsPanel::OnImGuiRender(
        const std::function<bool(const std::filesystem::path&, std::string&)>& saveProject)
    {
        if (!m_Open)
            return;
        if (m_RequestFocus)
        {
            ImGui::SetNextWindowFocus();
            m_RequestFocus = false;
        }
        const bool running = ProjectBuildPipeline::IsSessionActive();
        ImGui::SetNextWindowSizeConstraints({740, 570}, {FLT_MAX, FLT_MAX});
        ImGui::SetNextWindowSize({940, 700}, ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Build Settings", running ? nullptr : &m_Open, ImGuiWindowFlags_NoCollapse))
        {
            ImGui::End();
            DrawBuildProgress();
            return;
        }
        if (!m_Loaded)
        {
            ImGui::TextWrapped("%s", m_Status.c_str());
            if (ImGui::Button("Retry"))
                Load();
            ImGui::End();
            return;
        }

        const float line = ImGui::GetFrameHeightWithSpacing();
        const float height = std::max(8 * line, ImGui::GetContentRegionAvail().y - 4 * line);
        const float sidebar = std::min(ImGui::GetContentRegionAvail().x - 390, 225.0f);
        ImGui::BeginDisabled(running);
        ImGui::BeginChild("Profiles", {sidebar, height}, ImGuiChildFlags_Borders);
        DrawInspectorSectionHeader("Build Profiles");
        ImGui::BeginChild("List", {0, -3 * line});
        for (size_t index = 0; index < m_Profiles.size(); ++index)
        {
            ImGui::PushID(static_cast<int>(index));
            const auto& name = m_Profiles[index].Name;
            if (ImGui::Selectable(name.empty() ? "(Unnamed)" : name.c_str(), index == m_Selected))
                m_Selected = index;
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (ImGui::Button("New Profile", {-1, 0}))
            AddProfile(false);
        if (ImGui::Button("Duplicate"))
            AddProfile(true);
        ImGui::SameLine();
        ImGui::BeginDisabled(m_Profiles.size() == 1);
        if (ImGui::Button("Delete"))
            ImGui::OpenPopup("Delete Profile");
        ImGui::EndDisabled();
        if (ImGui::BeginPopupModal("Delete Profile", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Text("Delete profile '%s'?", m_Profiles[m_Selected].Name.c_str());
            if (ImGui::Button("Delete"))
            {
                m_Profiles.erase(m_Profiles.begin() + m_Selected);
                m_Selected = std::min(m_Selected, m_Profiles.size() - 1);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::EndChild();
        ImGui::SameLine();
        auto& profile = m_Profiles[m_Selected];
        ImGui::BeginChild("Properties", {0, height}, ImGuiChildFlags_Borders);
        DrawProfile(profile);
        ImGui::EndChild();
        if (ImGui::Button("Save Profiles"))
            Save();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m_TemplateError.empty());
        const bool build = ImGui::Button("Build");
        ImGui::SameLine();
        const bool run = ImGui::Button("Build & Run");
        ImGui::EndDisabled();
        ImGui::SameLine();
        std::error_code error;
        const auto output = profile.ResolveOutputDirectory();
        ImGui::BeginDisabled(running || output.empty() || !std::filesystem::is_directory(output, error));
        if (ImGui::Button("Open Output Directory") && !PlatformProcess::OpenDirectory(output))
            m_Status = "Could not open the output directory.";
        ImGui::EndDisabled();
        ImGui::EndDisabled();

        if (build || run)
        {
            const bool saved = Save();
            if (!saved || !saveProject(profile.ResolveStartupScene(), m_PendingBuildMessage))
            {
                if (m_PendingBuildMessage.empty())
                    m_PendingBuildMessage = saved ? "Could not save the project." : m_Status;
                HIMII_CORE_ERROR("Build failed: {0}", m_PendingBuildMessage);
            }
            else
            {
                const auto result = ProjectBuildPipeline::BeginSession(profile);
                m_RunAfterBuild = run;
                if (result.Succeeded)
                    m_Progress = {"Starting...", 0.05f};
                else
                    m_PendingBuildMessage = result.ErrorMessage;
            }
            m_Status.clear();
        }
        if (!m_TemplateError.empty())
            ImGui::TextWrapped("%s", m_TemplateError.c_str());
        ImGui::TextWrapped("%s", m_Status.c_str());
        ImGui::End();
        DrawBuildProgress();
    }
}
