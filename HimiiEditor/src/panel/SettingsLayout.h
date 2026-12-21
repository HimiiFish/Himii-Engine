#pragma once

#include "InspectorControls.h"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <string>
#include <vector>

namespace Himii::SettingsLayout
{
    struct Page
    {
        const char* Group;
        const char* Title;
        std::string Keywords;
        std::function<void()> Draw;
    };

    inline bool Matches(const std::string& text, const char* query)
    {
        return std::search(text.begin(), text.end(), query, query + std::char_traits<char>::length(query),
            [](unsigned char left, unsigned char right) { return std::tolower(left) == std::tolower(right); })
            != text.end() || !*query;
    }

    // 设置页切换后原控件不再绘制，文本要在编辑当帧写回。
    inline void EditText(std::string& value)
    {
        ImGui::InputText("##Text", value.data(), value.capacity() + 1, ImGuiInputTextFlags_CallbackResize,
            [](ImGuiInputTextCallbackData* data)
            {
                auto& text = *static_cast<std::string*>(data->UserData);
                text.resize(data->BufTextLen);
                data->Buf = text.data();
                return 0;
            }, &value);
    }

    /// 分类和详情独立滚动，底部操作始终可见。搜索时只临时切换到匹配页面。
    template<size_t Size>
    void Draw(const char* title, bool* open, const char* scope, int& selected, char (&query)[Size],
              const std::vector<Page>& pages, const char* saveLabel, std::string& status,
              const std::function<bool()>& save, bool canSave = true)
    {
        const float unit = ImGui::GetFontSize();
        ImGui::SetNextWindowSizeConstraints({36 * unit, 22 * unit}, {FLT_MAX, FLT_MAX});
        ImGui::SetNextWindowSize({56 * unit, 37 * unit}, ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(title, open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        {
            ImGui::End();
            return;
        }

        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float sidebar = std::clamp(ImGui::GetContentRegionAvail().x * 0.24f, 11 * unit, 16 * unit);
        const float height = std::max(unit, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() - 12);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {spacing, spacing * 1.5f});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_TitleBg));
        ImGui::BeginChild("##Navigation", {sidebar, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleColor();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##Search", "Search settings...", query, Size, ImGuiInputTextFlags_EscapeClearsAll);
        if (*query && ImGui::SmallButton("Clear search"))
            query[0] = 0;

        std::vector<int> visible;
        for (int index = 0; index < static_cast<int>(pages.size()); ++index)
        {
            const auto& page = pages[index];
            if (Matches(std::string(page.Group) + " " + page.Title + " " + page.Keywords, query))
                visible.push_back(index);
        }
        int active = std::find(visible.begin(), visible.end(), selected) != visible.end()
            ? selected : (visible.empty() ? -1 : visible.front());
        std::string group;
        for (int index : visible)
        {
            const auto& page = pages[index];
            if (group != page.Group)
            {
                group = page.Group;
                ImGui::Dummy({0, unit * 0.45f});
                ImGui::TextDisabled("%s", page.Group);
                ImGui::Separator();
            }
            ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0.09f, 0.5f});
            if (ImGui::Selectable(page.Title, active == index, 0, {0, unit * 1.65f}))
                selected = active = index;
            ImGui::PopStyleVar();
            if (active == index)
            {
                const auto origin = ImGui::GetItemRectMin();
                ImGui::GetWindowDrawList()->AddRectFilled(origin, {origin.x + 3, ImGui::GetItemRectMax().y},
                    ImGui::GetColorU32(ImGuiCol_CheckMark));
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::PushID(active);
        ImGui::BeginChild("##Details", {0, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
        if (active < 0)
            ImGui::TextDisabled("No matching settings.");
        else
        {
            const auto& page = pages[active];
            ImGui::TextDisabled("%s  /", page.Group);
            ImGui::SameLine();
            ImGui::TextUnformatted(page.Title);
            ImGui::Spacing();
            BeginInspectorPropertiesStyle();
            page.Draw();
            EndInspectorPropertiesStyle();
        }
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::PopStyleVar();
        ImGui::Separator();
        if (ImGui::IsAnyItemActive() && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
            status.clear();
        const float buttonWidth = ImGui::CalcTextSize(saveLabel).x + 2 * unit;
        const float buttonPosition = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth;
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", status.empty() ? scope : status.c_str());
        ImGui::SameLine();
        ImGui::SetCursorPosX(buttonPosition);
        ImGui::BeginDisabled(!canSave);
        if (ImGui::Button(saveLabel, {buttonWidth, 0}))
            status = save() ? "Saved" : "Save failed";
        ImGui::EndDisabled();
        ImGui::End();
    }
}
