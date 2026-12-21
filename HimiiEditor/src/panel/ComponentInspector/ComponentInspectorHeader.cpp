#include "ComponentInspectorHeader.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>

namespace Himii
{
    void DrawComponentInspectorHeaderUI(
        ComponentInspectorDrawContext& drawContext,
        const std::string& componentTypeKey,
        const std::string& displayName,
        const Ref<Texture2D>& componentIcon,
        const std::function<void()>& drawComponentContent,
        const std::function<void()>& removeComponentAction)
    {
        ImGui::PushID(componentTypeKey.c_str());
        const bool searching = !drawContext.search.empty();
        bool open = searching || !drawContext.expansion
                || drawContext.expansion->try_emplace(componentTypeKey, true).first->second;
        const float fontSize = ImGui::GetFontSize();
        const float height = fontSize * 1.55f;
        const float width = ImGui::GetContentRegionAvail().x;
        const float titleWidth = std::max(1.0f, width - height);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float middle = origin.y + height * 0.5f;
        ImDrawList* drawing = ImGui::GetWindowDrawList();
        const ImU32 textColor = ImGui::GetColorU32(ImGuiCol_Text);
        const float rounding = ImGui::GetStyle().FrameRounding;
        drawing->AddLine(origin, ImVec2(origin.x + width, origin.y), ImGui::GetColorU32(ImGuiCol_Separator));

        if (ImGui::InvisibleButton("##Expand", ImVec2(titleWidth, height)) && !searching && drawContext.expansion)
        {
            open = !open;
            (*drawContext.expansion)[componentTypeKey] = open;
        }
        if (ImGui::IsItemHovered())
        {
            drawing->AddRectFilled(origin, ImGui::GetItemRectMax(),
                                   ImGui::GetColorU32(ImGuiCol_Text, 0.08f), rounding);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("ComponentMenu");
        }

        drawing->PushClipRect(origin, ImGui::GetItemRectMax(), true);
        const float top = middle - fontSize * 0.5f;
        ImGui::RenderArrow(drawing, ImVec2(origin.x + fontSize * 0.23f, top + fontSize * 0.1f), textColor,
                           open ? ImGuiDir_Down : ImGuiDir_Right, 0.8f);
        float labelLeft = origin.x + fontSize * 1.32f;
        const auto icon = !componentIcon && drawContext.getComponentIcon
                ? drawContext.getComponentIcon(displayName) : componentIcon;
        if (icon)
        {
            drawing->AddImage((ImTextureID)icon->GetRendererID(),
                              ImVec2(labelLeft, top), ImVec2(labelLeft + fontSize, top + fontSize),
                              ImVec2(0, 1), ImVec2(1, 0));
            labelLeft += fontSize * 1.32f;
        }
        drawing->AddText(ImVec2(labelLeft, top), textColor, displayName.c_str());
        drawing->PopClipRect();
        if (labelLeft + ImGui::CalcTextSize(displayName.c_str()).x > origin.x + titleWidth
            && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("%s", displayName.c_str());

        ImGui::SameLine(0, 0);
        if (ImGui::InvisibleButton("##Options", ImVec2(height, height),
                                   ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight))
            ImGui::OpenPopup("ComponentMenu");
        if (ImGui::IsItemHovered() || ImGui::IsPopupOpen("ComponentMenu"))
            drawing->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                   ImGui::GetColorU32(ImGuiCol_ButtonHovered), rounding);
        const float center = ImGui::GetItemRectMin().x + height * 0.5f;
        for (int index = -1; index <= 1; ++index)
            drawing->AddCircleFilled(ImVec2(center + index * fontSize * 0.3f, middle), fontSize * 0.085f, textColor);

        if (ImGui::BeginPopup("ComponentMenu"))
        {
            if (drawContext.commandHistory)
            {
                if (ImGui::MenuItem("Reset", nullptr, false, !drawContext.readOnly))
                    drawContext.action = ComponentAction::Reset;
                ImGui::Separator();
                if (ImGui::MenuItem("Copy Component"))
                    drawContext.action = ComponentAction::Copy;
                if (drawContext.targets.size() > 1 && ImGui::IsItemHovered())
                    ImGui::SetTooltip("Copy from %s", drawContext.entity.GetName().c_str());
                if (ImGui::MenuItem("Paste Component Values", nullptr, false, drawContext.canPaste))
                    drawContext.action = ComponentAction::Paste;
                if (ImGui::MenuItem("Paste Component As New", nullptr, false, drawContext.canPasteAsNew))
                    drawContext.action = ComponentAction::PasteAsNew;
                ImGui::Separator();
            }
            if (ImGui::MenuItem("Remove Component", nullptr, false, drawContext.canRemove && removeComponentAction))
                drawContext.action = ComponentAction::Remove;
            ImGui::EndPopup();
        }

        // 编辑模式下延迟到绘制结束后再修改组件存储，避免使绘制器捕获的引用失效。
        if (!drawContext.commandHistory && drawContext.action == ComponentAction::Remove)
            removeComponentAction();
        if (open && drawContext.action == ComponentAction::None && drawComponentContent)
        {
            ImGui::BeginDisabled(drawContext.readOnly);
            drawComponentContent();
            ImGui::EndDisabled();
        }

        ImGui::PopID();
    }
} // namespace Himii

