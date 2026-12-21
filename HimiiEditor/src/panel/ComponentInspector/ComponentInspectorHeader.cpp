#include "ComponentInspectorHeader.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>

namespace Himii
{
    static void DrawComponentSymbol(ImDrawList& drawing, ImVec2 origin, float size,
                                    const std::string& component, ImU32 color)
    {
        const float unit = size / 16.0f;
        const auto point = [&](float x, float y) { return ImVec2(origin.x + x * unit, origin.y + y * unit); };
        const auto line = [&](float x, float y, float endX, float endY)
        {
            drawing.AddLine(point(x, y), point(endX, endY), color, 1.35f * unit);
        };
        if (component == "UITextComponent")
        {
            line(2, 2, 14, 2);
            line(8, 2, 8, 14);
            line(5, 14, 11, 14);
            return;
        }
        if (component == "UISliderComponent")
        {
            line(1, 8, 15, 8);
            drawing.AddRectFilled(point(9, 4), point(12, 12), color, unit);
            return;
        }
        drawing.AddRect(point(1, 2), point(15, 14), color, 2 * unit, 0, 1.25f * unit);
        if (component == "UIToggleComponent")
        {
            line(4, 8, 7, 11);
            line(7, 11, 12, 5);
        }
        else if (component == "UIDropdownComponent")
        {
            line(5, 7, 8, 10);
            line(8, 10, 11, 7);
        }
        else if (component == "UIImageComponent")
        {
            line(2, 12, 7, 7);
            line(7, 7, 13, 13);
            drawing.AddCircleFilled(point(11, 6), 1.4f * unit, color);
        }
        else if (component == "UIInputFieldComponent")
            line(5, 5, 5, 11);
        else if (component == "UIScrollViewComponent")
            line(12, 5, 12, 10);
        else if (component == "UIButtonComponent")
            line(5, 8, 11, 8);
        else
        {
            line(1, 6, 15, 6);
            line(6, 6, 6, 14);
        }
    }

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
        }
        else
            DrawComponentSymbol(*drawing, ImVec2(labelLeft, top), fontSize, componentTypeKey,
                                ImGui::GetColorU32(ImGuiCol_Text, 0.78f));
        labelLeft += fontSize * 1.32f;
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

