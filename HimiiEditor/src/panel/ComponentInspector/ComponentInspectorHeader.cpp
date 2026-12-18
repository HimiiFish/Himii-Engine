#include "ComponentInspectorHeader.h"
#include "commands/EditorCommands.h"
#include "commands/EditorCommandHistory.h"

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
        const ImGuiID openState = ImGui::GetID("Expanded");
        bool open = ImGui::GetStateStorage()->GetBool(openState, true);
        const float fontSize = ImGui::GetFontSize();
        const float height = fontSize * 1.65f;
        const float width = ImGui::GetContentRegionAvail().x;
        const float titleWidth = std::max(1.0f, width - height);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float middle = origin.y + height * 0.5f;
        ImDrawList* drawing = ImGui::GetWindowDrawList();
        const ImU32 textColor = ImGui::GetColorU32(ImGuiCol_Text);
        const float rounding = ImGui::GetStyle().FrameRounding;
        drawing->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height),
                               ImGui::GetColorU32(ImGuiCol_FrameBg), rounding);

        if (ImGui::InvisibleButton("##Expand", ImVec2(titleWidth, height)))
        {
            open = !open;
            ImGui::GetStateStorage()->SetBool(openState, open);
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
        ImGui::RenderArrow(drawing, ImVec2(origin.x + fontSize * 0.3f, top), textColor,
                           open ? ImGuiDir_Down : ImGuiDir_Right);
        float labelLeft = origin.x + fontSize * 1.55f;
        if (componentIcon)
        {
            drawing->AddImage((ImTextureID)componentIcon->GetRendererID(),
                              ImVec2(labelLeft, top), ImVec2(labelLeft + fontSize, top + fontSize),
                              ImVec2(0, 1), ImVec2(1, 0));
            labelLeft += fontSize * 1.4f;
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

        bool drawComponentRemoved = false;
        bool clickedRemove = false;
        if (ImGui::BeginPopup("ComponentMenu"))
        {
            clickedRemove = ImGui::MenuItem("Remove Component", nullptr, false, static_cast<bool>(removeComponentAction));
            ImGui::EndPopup();
        }

        if (clickedRemove && removeComponentAction)
        {
            auto command = drawContext.commandHistory
                    ? ComponentPresenceCommand::CaptureRemoval(componentTypeKey, drawContext.scene, drawContext.entity)
                    : nullptr;
            removeComponentAction();
            if (command)
                drawContext.commandHistory->Execute(std::move(command));
            drawComponentRemoved = true;
        }

        if (open && !drawComponentRemoved && drawComponentContent)
            drawComponentContent();

        ImGui::PopID();
    }
} // namespace Himii

