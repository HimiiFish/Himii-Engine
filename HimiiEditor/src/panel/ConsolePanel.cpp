#include "Hepch.h"
#include "ConsolePanel.h"
#include "InspectorControls.h"
#include "Module/Script/ScriptCompiler.h"
#include "Module/Script/ScriptIDELauncher.h"
#include "Project/Project.h"

#include <imgui.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <map>
#include <sstream>
#include <tuple>

namespace Himii
{
    namespace
    {
        constexpr const char* SeverityNames[] = {"Messages", "Warnings", "Errors"};

        int Severity(LogLevel level)
        {
            switch (level)
            {
                case LogLevel::Warning:
                case LogLevel::Core_Warning: return 1;
                case LogLevel::Error:
                case LogLevel::Core_Error: return 2;
                default: return 0;
            }
        }

        std::string Lowercase(std::string value)
        {
            for (char& character : value)
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            return value;
        }

        void DrawSeverityIcon(ImVec2 center, int severity, float opacity = 1.0f)
        {
            auto* drawing = ImGui::GetWindowDrawList();
            const auto unit = ImGui::GetFontSize() / 18.0f;
            const ImVec4 colors[] = {{0.82f, 0.84f, 0.87f, 1}, {0.94f, 0.74f, 0.36f, 1}, {0.97f, 0.48f, 0.46f, 1}};
            ImVec4 tint = colors[severity];
            tint.w = opacity;
            const auto color = ImGui::GetColorU32(tint);
            auto point = [&](float x, float y) { return ImVec2(center.x + x * unit, center.y + y * unit); };
            if (severity == 1)
            {
                drawing->AddTriangle(point(0, -8), point(-8, 6.5f), point(8, 6.5f), color, 1.5f * unit);
                drawing->AddLine(point(0, -3), point(0, 1.5f), color, 1.7f * unit);
                drawing->AddCircleFilled(point(0, 4), unit, color);
                return;
            }
            drawing->AddCircle(center, 7 * unit, color, 20, 1.5f * unit);
            if (severity == 2)
            {
                drawing->AddLine(point(-3, -3), point(3, 3), color, 1.7f * unit);
                drawing->AddLine(point(-3, 3), point(3, -3), color, 1.7f * unit);
            }
            else
            {
                drawing->AddCircleFilled(point(0, -3.5f), unit, color);
                drawing->AddLine(point(0, -1), point(0, 4), color, 1.7f * unit);
            }
        }

        bool SeverityButton(int severity, size_t count, bool enabled)
        {
            ImGui::PushID(SeverityNames[severity]);
            const float height = ImGui::GetFrameHeight();
            const auto label = std::to_string(count);
            const float width = height + ImGui::CalcTextSize(label.c_str()).x + 8;
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const bool clicked = ImGui::Button("##Severity", ImVec2(width, height));
            DrawSeverityIcon(ImVec2(origin.x + height * 0.5f, origin.y + height * 0.5f), severity, enabled ? 1.0f : 0.35f);
            ImGui::GetWindowDrawList()->AddText(ImVec2(origin.x + height, origin.y + ImGui::GetStyle().FramePadding.y),
                    ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled), label.c_str());
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("%s %s", enabled ? "Hide" : "Show", SeverityNames[severity]);
            ImGui::PopID();
            return clicked;
        }

        std::string ElapsedTime(float seconds)
        {
            const auto elapsed = static_cast<unsigned>(seconds);
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%02u:%02u:%02u", elapsed / 3600, elapsed / 60 % 60, elapsed % 60);
            return buffer;
        }
    }

    namespace
    {
        std::string Location(const ConsoleLogEntry& entry)
        {
            return entry.File.empty() ? std::string{} : entry.File + ":" + std::to_string(entry.Line);
        }

        std::string FormatEntry(const ConsoleLogEntry& entry)
        {
            std::string text = ElapsedTime(entry.Timestamp) + " [" + entry.Source + " / " + entry.Category + "] ";
            if (Severity(entry.Level) == 2)
                text += "Error: ";
            else if (Severity(entry.Level) == 1)
                text += "Warning: ";
            text += entry.Message;
            if (!entry.File.empty())
                text += "\n" + Location(entry);
            return text;
        }

        bool ParseStackLocation(const std::string& frame, std::string& file, int& number)
        {
            const auto marker = frame.rfind(":line ");
            const auto start = frame.rfind(" in ", marker);
            if (marker == std::string::npos || start == std::string::npos || start + 4 >= marker)
                return false;
            const auto parsed = std::from_chars(frame.data() + marker + 6, frame.data() + frame.size(), number);
            if (parsed.ec != std::errc{} || number <= 0)
                return false;
            file = frame.substr(start + 4, marker - start - 4);
            return file.size() > 3 && file.compare(file.size() - 3, 3, ".cs") == 0;
        }

        void OpenLocation(const std::string& file, int number)
        {
            if (!Project::GetActive() || file.empty() || number < 1)
                return;
            try
            {
                const auto path = Project::GetProjectDirectory() / std::filesystem::u8path(file);
                std::error_code error;
                if (std::filesystem::is_regular_file(path, error))
                    ScriptIDELauncher::OpenScript(Project::GetProjectDirectory(), Project::GetConfig().Name, path, number);
            }
            catch (const std::filesystem::filesystem_error&)
            {
                return;
            }
        }
    }

    void ConsolePanel::Clear()
    {
        ConsoleLog::Clear();
        m_Entries.clear();
        m_Rows.clear();
        m_Counts.fill(0);
        m_Selected = 0;
        m_Dirty = true;
    }

    void ConsolePanel::OnPlayStarted()
    {
        if (m_ClearOnPlay)
            Clear();
    }

    void ConsolePanel::OnBuildStarted()
    {
        if (m_ClearOnBuild)
            Clear();
        m_ProjectStages.clear();
        m_LastStage.clear();
        RecordBuildStage("Starting project build");
    }

    void ConsolePanel::OnRecompileStarted()
    {
        if (m_ClearOnRecompile)
            Clear();
    }

    void ConsolePanel::RecordBuildStage(const std::string& stage)
    {
        if (stage.empty() || stage == m_LastStage)
            return;
        m_LastStage = stage;
        m_ProjectStages += stage + "\n";
    }

    void ConsolePanel::UpdateRows()
    {
        if (!m_Dirty)
            return;
        m_Dirty = false;
        m_Rows.clear();
        m_Counts.fill(0);
        const auto query = Lowercase(m_Search.data());
        using MessageKey = std::tuple<LogLevel, std::string_view, std::string_view, std::string_view, int, std::string_view>;
        std::map<MessageKey, size_t> groups;
        bool foundSelection = false;
        for (size_t index = 0; index < m_Entries.size(); ++index)
        {
            const auto& entry = m_Entries[index];
            const int severity = Severity(entry.Level);
            if (!m_Sources.at(entry.Source) || !m_Categories.at(entry.Category))
                continue;
            if (!m_ShowEngineDetails && entry.Source == "Engine" && severity == 0)
                continue;
            if (!query.empty() && Lowercase(FormatEntry(entry)).find(query) == std::string::npos)
                continue;
            ++m_Counts[severity];
            if (!m_Levels[severity])
                continue;
            if (m_Collapse)
            {
                const MessageKey key{entry.Level, entry.Source, entry.Category, entry.File, entry.Line, entry.Message};
                const auto [iterator, inserted] = groups.emplace(key, m_Rows.size());
                if (!inserted)
                {
                    auto& row = m_Rows[iterator->second];
                    ++row.Count;
                    if (entry.Sequence == m_Selected)
                    {
                        m_Selected = m_Entries[row.Index].Sequence;
                        foundSelection = true;
                    }
                    continue;
                }
            }
            m_Rows.push_back({index, 1});
            foundSelection |= entry.Sequence == m_Selected;
        }
        if (!foundSelection)
            m_Selected = 0;
    }

    void ConsolePanel::CopyVisible() const
    {
        std::string text;
        for (const auto& row : m_Rows)
        {
            text += FormatEntry(m_Entries[row.Index]);
            if (row.Count > 1)
                text += " (×" + std::to_string(row.Count) + ")";
            text += '\n';
        }
        ImGui::SetClipboardText(text.c_str());
    }

    void ConsolePanel::DrawDetails()
    {
        if (!m_Selected)
            return;
        const auto selected = std::find_if(m_Entries.begin(), m_Entries.end(),
                [&](const ConsoleLogEntry& entry) { return entry.Sequence == m_Selected; });
        if (selected == m_Entries.end())
            return;

        const auto& entry = *selected;
        const bool canOpen = Project::GetActive() && !entry.File.empty() && entry.Line > 0;
        auto copy = [&]() { ImGui::SetClipboardText(FormatEntry(entry).c_str()); };
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput
            && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false))
            copy();
        if (ImGui::BeginPopup("MessageActions"))
        {
            if (ImGui::MenuItem("Copy", "Ctrl+C"))
                copy();
            if (ImGui::MenuItem("Copy Message"))
                ImGui::SetClipboardText(entry.Message.c_str());
            if (ImGui::MenuItem("Copy All Visible"))
                CopyVisible();
            ImGui::Separator();
            if (ImGui::MenuItem("Open in IDE", nullptr, false, canOpen))
                OpenLocation(entry.File, entry.Line);
            if (ImGui::MenuItem("Clear"))
            {
                ImGui::EndPopup();
                Clear();
                return;
            }
            ImGui::EndPopup();
        }
        if (ImGui::GetContentRegionAvail().y < ImGui::GetTextLineHeight())
            return;
        if (ImGui::BeginChild("##Details"))
        {
            ImGui::TextDisabled("%s    %s    %s", ElapsedTime(entry.Timestamp).c_str(),
                                entry.Source.c_str(), entry.Category.c_str());
            ImGui::PushTextWrapPos(0);
            std::istringstream lines(entry.Message);
            std::string frame, file;
            int line = 0;
            int index = 0;
            while (std::getline(lines, frame))
            {
                if (entry.Source == "Game" && ParseStackLocation(frame, file, line))
                {
                    ImGui::PushID(index++);
                    if (ImGui::TextLink(frame.c_str()))
                        OpenLocation(file, line);
                    ImGui::PopID();
                }
                else if (frame.empty())
                    ImGui::NewLine();
                else
                    ImGui::TextUnformatted(frame.c_str());
            }
            ImGui::PopTextWrapPos();
            if (canOpen && ImGui::TextLink(Location(entry).c_str()))
                OpenLocation(entry.File, entry.Line);
        }
        ImGui::EndChild();
    }

    void ConsolePanel::DrawBuildOutput()
    {
        if (ImGui::Button("Copy Output"))
            ImGui::SetClipboardText((m_ProjectStages + m_Output).c_str());
        ImGui::SameLine();
        if (ImGui::Button("Clear Output"))
        {
            m_ProjectStages.clear();
            m_Output.clear();
        }
        if (ImGui::BeginChild("##Output", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
        {
            if (!m_ProjectStages.empty())
            {
                DrawInspectorSectionHeader("Project Build");
                ImGui::TextUnformatted(m_ProjectStages.c_str());
            }
            if (!m_Output.empty())
            {
                DrawInspectorSectionHeader("Latest Script Compilation");
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(m_OutputLines.size()), ImGui::GetTextLineHeightWithSpacing());
                while (clipper.Step())
                {
                    for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index)
                    {
                        const size_t start = m_OutputLines[index];
                        const size_t end = index + 1 < static_cast<int>(m_OutputLines.size())
                                ? m_OutputLines[index + 1] - 1 : m_Output.size();
                        auto line = std::string_view(m_Output).substr(start, end - start);
                        if (!line.empty() && line.back() == '\r')
                            line.remove_suffix(1);
                        if (line.empty())
                            ImGui::Dummy(ImVec2(0, ImGui::GetTextLineHeight()));
                        else
                            ImGui::TextUnformatted(line.data(), line.data() + line.size());
                        if (ImGui::IsItemHovered())
                        {
                            std::string path;
                            int number = 0;
                            if (ScriptCompiler::ParseLocation(line, path, number))
                            {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                                    OpenLocation(path, number);
                            }
                        }
                    }
                }
            }
            if (m_ProjectStages.empty() && m_Output.empty())
                ImGui::TextDisabled("No build output");
        }
        ImGui::EndChild();
    }

    void ConsolePanel::DrawToolbar()
    {
        const auto& style = ImGui::GetStyle();
        const float width = ImGui::GetContentRegionAvail().x;
        const float height = ImGui::GetFrameHeight();
        if (ImGui::Button("Clear"))
            Clear();
        ImGui::SameLine(0, 1);
        if (ImGui::ArrowButton("##ClearOptions", ImGuiDir_Down))
            ImGui::OpenPopup("ClearOptions");
        if (ImGui::BeginPopup("ClearOptions"))
        {
            ImGui::Checkbox("Clear on Play", &m_ClearOnPlay);
            ImGui::Checkbox("Clear on Build", &m_ClearOnBuild);
            ImGui::Checkbox("Clear on Recompile", &m_ClearOnRecompile);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (m_Collapse)
            ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_HeaderActive]);
        const bool toggleCollapse = ImGui::Button("Collapse");
        if (m_Collapse)
            ImGui::PopStyleColor();
        if (toggleCollapse)
        {
            m_Collapse = !m_Collapse;
            m_Dirty = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Filter"))
            ImGui::OpenPopup("Filters");
        if (ImGui::BeginPopup("Filters"))
        {
            DrawInspectorSectionHeader("Source");
            for (auto& [source, visible] : m_Sources)
                m_Dirty |= ImGui::Checkbox(source.c_str(), &visible);
            DrawInspectorSectionHeader("Category");
            ImGui::PushID("Category");
            for (auto& [category, visible] : m_Categories)
                m_Dirty |= ImGui::Checkbox(category.c_str(), &visible);
            ImGui::PopID();
            if (ImGui::Button("Reset filters"))
            {
                for (auto& item : m_Sources) item.second = true;
                for (auto& item : m_Categories) item.second = true;
                m_Levels.fill(true);
                m_Search.fill(0);
                m_Dirty = true;
            }
            ImGui::EndPopup();
        }

        float countersWidth = height + style.ItemSpacing.x;
        for (size_t count : m_Counts)
            countersWidth += height + 8 + ImGui::CalcTextSize(std::to_string(count).c_str()).x + style.ItemSpacing.x;
        if (width > countersWidth + 23 * ImGui::GetFontSize())
            ImGui::SameLine();
        const bool compact = ImGui::GetContentRegionAvail().x < countersWidth + 85;
        ImGui::SetNextItemWidth(compact ? -1.0f : ImGui::GetContentRegionAvail().x - countersWidth);
        m_Dirty |= ImGui::InputTextWithHint("##Search", "Search logs...", m_Search.data(), m_Search.size(),
                                            ImGuiInputTextFlags_EscapeClearsAll);
        for (int level = 0; level < 3; ++level)
        {
            if (!compact || level != 0)
                ImGui::SameLine();
            if (SeverityButton(level, m_Counts[level], m_Levels[level]))
            {
                m_Levels[level] = !m_Levels[level];
                m_Dirty = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("...", ImVec2(height, height)))
            ImGui::OpenPopup("Options");
        if (ImGui::BeginPopup("Options"))
        {
            ImGui::Checkbox("Auto Scroll", &m_AutoScroll);
            ImGui::Checkbox("Show Timestamp", &m_ShowTime);
            ImGui::Checkbox("Show Source", &m_ShowSource);
            m_Dirty |= ImGui::Checkbox("Show Engine Info and Trace", &m_ShowEngineDetails);
            ImGui::EndPopup();
        }
    }

    void ConsolePanel::DrawMessages()
    {
        bool contextRequested = false;
        const float height = ImGui::GetFrameHeight();
        const float available = ImGui::GetContentRegionAvail().y;
        const bool details = m_Selected != 0 && available > 3 * height;
        const float dividerHeight = 5.0f;
        const float detailHeight = details ? std::clamp(m_DetailHeight, height, available - height * 2) : 0;
        const float listHeight = details ? available - detailHeight - dividerHeight : available;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        if (ImGui::BeginChild("##Messages", ImVec2(0, std::max(1.0f, listHeight))))
        {
            const bool follow = m_AutoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
            if (m_Rows.empty())
                ImGui::TextDisabled(m_Entries.empty() ? "No messages" : "No matching messages");
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(m_Rows.size()), height);
            while (clipper.Step())
            {
                for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index)
                {
                    const auto& row = m_Rows[index];
                    const auto& entry = m_Entries[row.Index];
                    const bool selected = m_Selected == entry.Sequence;
                    ImGui::PushID(static_cast<int>(entry.Sequence));
                    const auto origin = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##Message", selected, ImGuiSelectableFlags_AllowDoubleClick,
                                          ImVec2(0, height)))
                    {
                        m_Selected = entry.Sequence;
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                            OpenLocation(entry.File, entry.Line);
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        m_Selected = entry.Sequence;
                        contextRequested = true;
                    }
                    const float right = ImGui::GetItemRectMax().x;
                    const float top = origin.y + (height - ImGui::GetFontSize()) * 0.5f;
                    DrawSeverityIcon(ImVec2(origin.x + height * 0.5f, origin.y + height * 0.5f), Severity(entry.Level));
                    auto* drawing = ImGui::GetWindowDrawList();
                    const ImU32 muted = ImGui::GetColorU32(ImGuiCol_Text, 0.65f);
                    float left = origin.x + height + 3;
                    float end = right - 6;
                    if (row.Count > 1)
                    {
                        const std::string count = "×" + std::to_string(row.Count);
                        end -= ImGui::CalcTextSize(count.c_str()).x;
                        drawing->AddText(ImVec2(end, top), muted, count.c_str());
                        end -= 8;
                    }
                    if (m_ShowTime && end - left > 160)
                    {
                        const auto time = ElapsedTime(entry.Timestamp);
                        drawing->AddText(ImVec2(left, top), muted, time.c_str());
                        left += ImGui::CalcTextSize("00:00:00").x + 12;
                    }
                    if (m_ShowSource && end - left > 180)
                    {
                        drawing->AddText(ImVec2(left, top), muted, entry.Source.c_str());
                        left += ImGui::GetFontSize() * 5;
                    }
                    const char* start = entry.Message.c_str();
                    const size_t lineEnd = entry.Message.find_first_of("\r\n");
                    const char* stop = start + std::min(lineEnd, entry.Message.size());
                    drawing->PushClipRect(ImVec2(left, origin.y), ImVec2(std::max(left, end), origin.y + height), true);
                    drawing->AddText(ImVec2(left, top), ImGui::GetColorU32(ImGuiCol_Text), start, stop);
                    drawing->PopClipRect();
                    ImGui::PopID();
                }
            }
            if (follow && m_NewMessages && !m_Rows.empty())
                ImGui::SetScrollY(static_cast<float>(m_Rows.size()) * height);
        }
        ImGui::EndChild();
        m_NewMessages = false;
        if (details)
        {
            ImGui::InvisibleButton("##ResizeDetails", ImVec2(-1, dividerHeight));
            const bool active = ImGui::IsItemActive() || ImGui::IsItemHovered();
            if (active)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            if (ImGui::IsItemActive())
                m_DetailHeight = std::clamp(detailHeight - ImGui::GetIO().MouseDelta.y, height, available - 2 * height);
            const auto minimum = ImGui::GetItemRectMin();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(minimum.x, minimum.y + 2),
                    ImVec2(ImGui::GetItemRectMax().x, minimum.y + 2),
                    ImGui::GetColorU32(active ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator));
        }
        ImGui::PopStyleVar();
        if (contextRequested)
            ImGui::OpenPopup("MessageActions");
        DrawDetails();
    }

    void ConsolePanel::OnImGuiRender(bool* open)
    {
        ImGui::SetNextWindowSize(ImVec2(680, 320), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Console", open))
        {
            ImGui::End();
            return;
        }
        if (ScriptCompiler::ReadLatestBuild(m_BuildRevision, m_Output, m_ExitCode))
        {
            m_OutputLines.clear();
            for (size_t start = 0; start < m_Output.size();)
            {
                m_OutputLines.push_back(start);
                const auto end = m_Output.find('\n', start);
                if (end == std::string::npos)
                    break;
                start = end + 1;
            }
        }
        if (ImGui::BeginTabBar("##ConsoleViews"))
        {
            if (ImGui::BeginTabItem("Messages"))
            {
                const uint64_t last = m_Entries.empty() ? 0 : m_Entries.back().Sequence;
                if (ConsoleLog::Synchronize(m_Entries))
                {
                    for (auto iterator = m_Entries.rbegin(); iterator != m_Entries.rend() && iterator->Sequence > last; ++iterator)
                    {
                        if (iterator->Source == "Game" && iterator->Message.find(":line ") != std::string::npos)
                        {
                            std::istringstream frames(iterator->Message);
                            std::string frame, path;
                            int number = 0;
                            while (std::getline(frames, frame))
                            {
                                if (ParseStackLocation(frame, path, number))
                                {
                                    iterator->File = path;
                                    iterator->Line = number;
                                    break;
                                }
                            }
                        }
                        m_Sources.try_emplace(iterator->Source, true);
                        m_Categories.try_emplace(iterator->Category, true);
                    }
                    m_Dirty = true;
                    m_NewMessages = true;
                }
                UpdateRows();
                DrawToolbar();
                UpdateRows();
                ImGui::Separator();
                DrawMessages();
                ImGui::EndTabItem();
            }
            const auto outputFlags = m_OpenOutput ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
            m_OpenOutput = false;
            if (ImGui::BeginTabItem("Build Output", nullptr, outputFlags))
            {
                DrawBuildOutput();
                ImGui::EndTabItem();
            }
            if (ScriptCompiler::IsCompiling())
                m_OpenOutput = ImGui::TabItemButton("Compiling...", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip);
            else if (m_BuildRevision != 0)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, m_ExitCode == 0 ? ImVec4(0.55f, 0.81f, 0.58f, 1) :
                                                                       ImVec4(0.97f, 0.48f, 0.46f, 1));
                m_OpenOutput = ImGui::TabItemButton(m_ExitCode == 0 ? "Compiled" : "Compile failed", ImGuiTabItemFlags_Trailing);
                ImGui::PopStyleColor();
            }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }
}
