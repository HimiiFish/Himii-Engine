#include "Hepch.h"
#include "ProjectSettingsPanel.h"
#include "SettingsLayout.h"
#include "Project/Project.h"
#include <cctype>

namespace Himii
{
    namespace
    {
        void DrawPlayerSettings(ProjectConfig& project, std::vector<std::string>& icons)
        {
            auto& player = project.Player;
            auto field = [](const char* label, std::string& value, const char* fallback)
            {
                DrawPropertyRow(label, [&] { SettingsLayout::EditText(value); }, fallback,
                    !value.empty(), [&] { value.clear(); });
            };
            DrawInspectorSectionHeader("Product");
            field("Product Name", player.ProductName, project.Name.c_str());
            field("Company Name", player.CompanyName, nullptr);
            DrawPropertyRow("Version", [&] { SettingsLayout::EditText(player.Version); },
                "One to four numbers from 0 to 65535, separated by periods.", player.Version != "1.0.0",
                [&] { player.Version = "1.0.0"; });
            DrawPropertyRow("Game Icon", [&]
            {
                ImGui::SetNextItemWidth(-1);
                if (!ImGui::BeginCombo("##Icon", player.Icon.empty() ? "Choose PNG" : player.Icon.c_str()))
                    return;
                if (ImGui::IsWindowAppearing())
                {
                    icons.clear();
                    const auto root = Project::GetAssetDirectory();
                    std::error_code error;
                    for (std::filesystem::recursive_directory_iterator iterator(root,
                        std::filesystem::directory_options::skip_permission_denied, error), end;
                        !error && iterator != end; iterator.increment(error))
                    {
                        const auto& path = iterator->path();
                        auto extension = path.extension().u8string();
                        for (auto& character : extension)
                            character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
                        if (extension == ".png" && !iterator->is_symlink(error) && iterator->is_regular_file(error))
                            icons.push_back(path.lexically_relative(root).generic_u8string());
                    }
                    std::sort(icons.begin(), icons.end());
                }
                if (icons.empty())
                    ImGui::TextDisabled("No PNG files in the asset directory.");
                for (const auto& icon : icons)
                    if (ImGui::Selectable(icon.c_str(), player.Icon == icon))
                        player.Icon = icon;
                ImGui::EndCombo();
            }, "Square PNG in the project asset directory.", !player.Icon.empty(), [&] { player.Icon.clear(); });
            DrawInspectorSectionHeader("Window");
            field("Window Title", player.WindowTitle, project.ProductName().c_str());
            const char* modes[] = { "Windowed", "Fullscreen" };
            int mode = player.Fullscreen ? 1 : 0;
            DrawEnumComboControl("Window Mode", mode, modes, 2, [&](int index) { player.Fullscreen = index == 1; }, true);
            ImGui::BeginDisabled(player.Fullscreen);
            DrawIntControl("Width", player.Width, 1, 320, 16384, true, 1280);
            DrawIntControl("Height", player.Height, 1, 200, 16384, true, 720);
            ImGui::EndDisabled();
            DrawCheckboxControl("VSync", player.VSync, true);
        }

        std::string LayerKeywords(const std::vector<std::string>& names, size_t offset, size_t count)
        {
            std::string keywords = "Layer names";
            for (size_t index = 0; index < count; ++index)
                keywords += " Layer " + std::to_string(index) + " " + names[offset + index];
            return keywords;
        }

        template<typename Layers>
        void DrawLayerNames(Layers& layers, const char* search, const char* category,
                            const std::string* searchNames)
        {
            static const Layers defaults;
            DrawInspectorSectionHeader("Layer Names");
            for (size_t index = 0; index < layers.LayerNames.size(); ++index)
            {
                auto& name = layers.LayerNames[index];
                const std::string label = "Layer " + std::to_string(index);
                if (SettingsLayout::Matches(category, search) || SettingsLayout::Matches(label + " " + searchNames[index], search))
                    DrawPropertyRow(label.c_str(), [&]()
                    {
                        ImGui::SetNextItemWidth(-1);
                        SettingsLayout::EditText(name);
                    }, nullptr, name != defaults.LayerNames[index], [&]() { name = defaults.LayerNames[index]; });
            }
        }

        void DrawCollisionMatrix(Physics2DLayerSettings& layers)
        {
            DrawInspectorSectionHeader("Collision Matrix");
            ImGui::TextWrapped("Checked pairs can collide. Hover over a cell to see both layer names.");
            const float cell = ImGui::GetFrameHeight() + ImGui::GetStyle().CellPadding.x * 2;
            const float width = std::max(7 * ImGui::GetFontSize(), ImGui::GetContentRegionAvail().x - Physics2DLayerCount * cell);
            if (!ImGui::BeginTable("##Pairs", Physics2DLayerCount + 1,
                ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInner | ImGuiTableFlags_ScrollX |
                ImGuiTableFlags_SizingFixedFit, {0, 0}))
                return;
            ImGui::TableSetupScrollFreeze(1, 1);
            ImGui::TableSetupColumn("Layer", ImGuiTableColumnFlags_WidthFixed, width - 2 * ImGui::GetStyle().CellPadding.x);
            for (int column = 0; column < Physics2DLayerCount; ++column)
                ImGui::TableSetupColumn(std::to_string(column).c_str(), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
            ImGui::TableHeadersRow();
            for (int row = 0; row < Physics2DLayerCount; ++row)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%d   %s", row, layers.LayerNames[row].c_str());
                DrawInspectorTooltipIfHovered(layers.LayerNames[row].c_str());
                for (int column = 0; column <= row; ++column)
                {
                    ImGui::TableSetColumnIndex(column + 1);
                    ImGui::PushID(row * Physics2DLayerCount + column);
                    auto& enabled = layers.CollisionMatrix[row][column];
                    if (ImGui::Checkbox("##Pair", &enabled))
                        layers.CollisionMatrix[column][row] = enabled;
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%d  %s  /  %d  %s", row, layers.LayerNames[row].c_str(),
                                          column, layers.LayerNames[column].c_str());
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }

    void ProjectSettingsPanel::DrawGeneral()
    {
        auto& project = Project::GetConfig();
        DrawInspectorSectionHeader("Project Details");
        DrawReadOnlyTextControl("Project Name", project.Name.c_str());
        DrawReadOnlyTextControl("Project Type", project.Is2D ? "2D" : "3D");
        DrawReadOnlyTextControl("Asset Directory", project.AssetDirectory.generic_u8string().c_str());
        DrawInspectorSectionHeader("Startup");
        auto& start = project.StartScene;
        DrawPropertyRow("Start Scene", [&]()
        {
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::BeginCombo("##Scene", start.empty() ? "Choose a scene" : start.generic_u8string().c_str()))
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
                        m_Scenes.push_back(path.lexically_relative(root));
                }
                std::sort(m_Scenes.begin(), m_Scenes.end());
            }
            if (m_Scenes.empty())
                ImGui::TextDisabled("No scenes found in the asset directory.");
            for (const auto& path : m_Scenes)
                if (ImGui::Selectable(path.generic_u8string().c_str(), path == start))
                    start = path;
            ImGui::EndCombo();
        }, "Loaded when opening the project and launching the game.");
        std::error_code error;
        if (start.empty() || !std::filesystem::is_regular_file(Project::GetAssetFileSystemPath(start), error))
            ImGui::TextWrapped("Choose an existing start scene before building.");
        else
            ImGui::TextDisabled("Used when opening the project and launching the game.");
    }

    void ProjectSettingsPanel::OnImGuiRender(bool* open, const std::filesystem::path& projectFile)
    {
        if (!Project::GetActive())
            return;
        auto& project = Project::GetConfig();
        // 编辑命中的层名时保持搜索结果稳定，避免输入一部分后控件消失。
        if (m_SearchNames.empty() || !ImGui::IsAnyItemActive())
        {
            const auto& physics = project.Physics2DLayers.LayerNames;
            const auto& sorting = project.SortingLayers.LayerNames;
            m_SearchNames.assign(physics.begin(), physics.end());
            m_SearchNames.insert(m_SearchNames.end(), sorting.begin(), sorting.end());
        }
        const auto physicsKeywords = LayerKeywords(m_SearchNames, 0, Physics2DLayerCount);
        SettingsLayout::Draw("Project Settings", open, "Shared project settings", m_Page, m_Search, {
            {"Project", "General", "Project Details Project Name Project Type Asset Directory Startup Start Scene " +
                project.StartScene.generic_u8string(), [this]() { DrawGeneral(); }},
            {"Project", "Player", "Product Name Company Version Game Icon Window Title Mode Width Height VSync",
                [&]() { DrawPlayerSettings(project, m_Icons); }},
            {"Physics 2D", "Physics Layers", physicsKeywords, [&]()
            {
                DrawLayerNames(project.Physics2DLayers, m_Search, "Physics 2D Physics Layers Layer names", m_SearchNames.data());
            }},
            {"Physics 2D", "Collision Matrix", "Collision pairs " + physicsKeywords,
                [&]() { DrawCollisionMatrix(project.Physics2DLayers); }},
            {"Rendering", "Sorting Layers", LayerKeywords(m_SearchNames, Physics2DLayerCount, SortingLayerCount), [&]()
            {
                ImGui::TextWrapped("Lower layers draw first. Renaming a layer keeps its position.");
                DrawLayerNames(project.SortingLayers, m_Search, "Rendering Sorting Layers Layer names",
                               m_SearchNames.data() + Physics2DLayerCount);
            }}
        }, "Save Project", m_Status, [&]() { return Project::SaveActive(projectFile); }, !projectFile.empty());
    }
}
