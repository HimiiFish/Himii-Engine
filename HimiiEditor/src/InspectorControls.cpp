#include "Hepch.h"
#include "InspectorControls.h"
#include "ScriptSource.h"

#include "Resource/AssetManager.h"
#include "Resource/SpriteSheetUtility.h"
#include "Project/Project.h"
#include "Resource/ResourceSystem.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cfloat>
#include <limits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace Himii
{

    namespace
    {
        constexpr float InspectorFloatResetEpsilon = 0.0001f;
        int inspectorStyleDepth = 0;

        bool IsFloatNear(float left, float right)
        {
            return std::fabs(left - right) <= InspectorFloatResetEpsilon;
        }

        bool IsVec2Near(const glm::vec2& left, const glm::vec2& right)
        {
            return IsFloatNear(left.x, right.x) && IsFloatNear(left.y, right.y);
        }

        bool IsVec3Near(const glm::vec3& left, const glm::vec3& right)
        {
            return IsFloatNear(left.x, right.x) && IsFloatNear(left.y, right.y)
                   && IsFloatNear(left.z, right.z);
        }

        bool IsVec4Near(const glm::vec4& left, const glm::vec4& right)
        {
            return IsFloatNear(left.x, right.x) && IsFloatNear(left.y, right.y)
                   && IsFloatNear(left.z, right.z) && IsFloatNear(left.w, right.w);
        }
    }

    void BeginInspectorPropertiesStyle()
    {
        ++inspectorStyleDepth;
        const ImGuiStyle& style = ImGui::GetStyle();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2(style.ItemSpacing.x, style.ItemSpacing.y * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            ImVec2(style.FramePadding.x, style.FramePadding.y * 0.55f));
    }

    void EndInspectorPropertiesStyle()
    {
        ImGui::PopStyleVar(2);
        --inspectorStyleDepth;
    }

    void DrawInspectorTooltipIfHovered(const char* tooltipText)
    {
        if (!tooltipText || tooltipText[0] == '\0')
            return;

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", tooltipText);
    }

    static InspectorPropertyState* currentProperties = nullptr;
    static std::string currentKey;

    void DrawInspectorProperties(InspectorPropertyState& state, const std::function<void()>& draw)
    {
        auto* previous = currentProperties;
        currentProperties = &state;
        draw();
        currentProperties = previous;
    }

    void SetNextInspectorPropertyKey(const std::string& key)
    {
        if (currentProperties)
            currentProperties->NextKey = key;
    }

    static bool IsMixed(unsigned mask = ~0u)
    {
        if (!currentProperties)
            return false;
        auto iterator = currentProperties->Mixed.find(currentKey);
        return iterator != currentProperties->Mixed.end() && (iterator->second & mask);
    }

    bool IsInspectorPropertyMixed(const std::string& key)
    {
        return currentProperties && currentProperties->Mixed.count(key) != 0;
    }

    static void RecordAssignment(unsigned mask = ~0u)
    {
        if (currentProperties)
            currentProperties->Assigned[currentKey] |= mask;
    }

    void RecordInspectorAssignment()
    {
        RecordAssignment();
    }

    static const char* NumberFormat(const char* identifier, const char* format, unsigned mask = ~0u)
    {
        return IsMixed(mask) && ImGui::GetActiveID() != ImGui::GetID(identifier) ? "—" : format;
    }

    static void DrawPropertyRowWithLabel(const char* label, const std::function<void()>& drawValueColumn,
                                         const char* tooltipText, bool showResetButton,
                                         const std::function<void()>& onReset,
                                         const std::function<void(float)>& drawLabel = {})
    {
        currentKey = label;
        if (currentProperties && !currentProperties->NextKey.empty())
        {
            currentKey.swap(currentProperties->NextKey);
            currentProperties->NextKey.clear();
        }
        if (currentProperties && !currentProperties->Filter.empty()
            && !ImStristr(label, nullptr, currentProperties->Filter.c_str(), nullptr)
            && !ImStristr(currentKey.c_str(), nullptr, currentProperties->Filter.c_str(), nullptr))
            return;

        // 独立编辑器按窗口保留列宽。表格绘制可能扩容 ImGuiStorage，避免跨控件保存内部指针。
        auto* window = ImGui::GetCurrentWindow();
        float* preference = currentProperties ? currentProperties->LabelWidth : nullptr;
        const bool useWindowWidth = !preference && inspectorStyleDepth > 0;
        const float storedWidth = useWindowWidth
            ? window->StateStorage.GetFloat(window->ID, InspectorLabelColumnWidth) : InspectorLabelColumnWidth;
        float windowWidth = storedWidth;
        if (useWindowWidth)
            preference = &windowWidth;
        const float maximum = std::max(54.0f, ImGui::GetContentRegionAvail().x - 160.0f);
        const float width = std::clamp(preference ? *preference : InspectorLabelColumnWidth, 54.0f, maximum);
        ImGui::PushID(currentKey.c_str());
        if (ImGui::BeginTable("##PropertyRow", 3,
                              ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, width);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Reset", ImGuiTableColumnFlags_WidthFixed, InspectorResetColumnWidth);
            ImGui::TableNextColumn();
            const ImVec2 start = ImGui::GetCursorScreenPos();
            const float available = ImGui::GetContentRegionAvail().x;
            const float labelWidth = std::max(1.0f, available - (preference ? 5.0f : 0.0f));
            if (drawLabel && preference)
                drawLabel(labelWidth);
            else
            {
                ImGui::AlignTextToFramePadding();
                if (IsMixed())
                    ImGui::Text("—  %s", label);
                else
                    ImGui::TextUnformatted(label);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            {
                if (IsMixed())
                    ImGui::SetTooltip("%s  (multiple values)", label);
                else if (ImGui::CalcTextSize(label).x > labelWidth)
                    ImGui::SetTooltip("%s", label);
            }
            if (preference)
            {
                ImGui::SetCursorScreenPos(ImVec2(start.x + labelWidth, start.y));
                ImGui::InvisibleButton("##ColumnDivider", ImVec2(7.0f, ImGui::GetFrameHeight()));
                if (ImGui::IsItemActive() || ImGui::IsItemHovered())
                {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                    const float edge = start.x + available + ImGui::GetStyle().CellPadding.x;
                    ImGui::GetWindowDrawList()->AddLine(ImVec2(edge, start.y),
                            ImVec2(edge, start.y + ImGui::GetFrameHeight()), ImGui::GetColorU32(ImGuiCol_CheckMark), 2);
                    if (ImGui::IsItemActive())
                        *preference = std::clamp(width + ImGui::GetIO().MouseDelta.x, 54.0f, maximum);
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        *preference = InspectorLabelColumnWidth;
                }
            }
            ImGui::TableNextColumn();
            drawValueColumn();
            ImGui::TableNextColumn();
            if ((showResetButton || IsMixed()) && onReset)
            {
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 2.0f));
                if (ImGui::SmallButton("↺"))
                {
                    RecordAssignment();
                    onReset();
                }
                ImGui::PopStyleVar();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("Reset");
            }
            ImGui::EndTable();
        }
        if (useWindowWidth && windowWidth != storedWidth)
            window->StateStorage.SetFloat(window->ID, windowWidth);
        DrawInspectorTooltipIfHovered(tooltipText);
        ImGui::PopID();
    }

    void DrawPropertyRow(const char* label, const std::function<void()>& drawValueColumn,
                         const char* tooltipText, bool showResetButton, const std::function<void()>& onReset)
    {
        DrawPropertyRowWithLabel(label, drawValueColumn, tooltipText, showResetButton, onReset);
    }

    template<typename Value>
    static void DrawNumberLabel(const char* label, float width, Value& value, float speed, Value minimum, Value maximum)
    {
        const bool typing = ImGui::TempInputIsActive(ImGui::GetID("##DragLabel"));
        if (!typing)
        {
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
        }
        ImGui::SetNextItemWidth(width);
        const auto type = std::is_same_v<Value, float> ? ImGuiDataType_Float : ImGuiDataType_S32;
        if (ImGui::DragScalar("##DragLabel", type, &value, speed, &minimum, &maximum))
            RecordAssignment();
        if (typing)
            return;
        ImGui::PopStyleColor(4);
        const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        const ImVec2 start = ImGui::GetItemRectMin();
        const ImVec2 end = ImGui::GetItemRectMax();
        auto* drawing = ImGui::GetWindowDrawList();
        drawing->PushClipRect(start, end, true);
        const std::string text = IsMixed() ? std::string("—  ") + label : label;
        drawing->AddText(ImVec2(start.x, start.y + ImGui::GetStyle().FramePadding.y),
                         ImGui::GetColorU32(hovered ? ImGuiCol_CheckMark : ImGuiCol_Text), text.c_str());
        drawing->PopClipRect();
    }

    void DrawScriptProperty(const ScriptInspectorField& field, const std::function<void()>& draw)
    {
        if (field.Hidden || (currentProperties && !currentProperties->Filter.empty()
            && !ImStristr(field.Name.c_str(), nullptr, currentProperties->Filter.c_str(), nullptr)))
            return;
        if (field.Space > 0)
            ImGui::Dummy(ImVec2(0, field.Space));
        if (!field.Header.empty())
            DrawInspectorSectionHeader(field.Header.c_str());
        const auto start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::BeginDisabled(field.ReadOnly);
        draw();
        ImGui::EndDisabled();
        if (!field.Tooltip.empty() && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
            && ImGui::IsMouseHoveringRect(start, ImVec2(start.x + width, ImGui::GetCursorScreenPos().y)))
            ImGui::SetTooltip("%s", field.Tooltip.c_str());
    }

    template<typename Value>
    static void DrawBoundedNumber(const ScriptInspectorField& field, Value& value)
    {
        constexpr bool integer = std::is_same_v<Value, int>;
        constexpr Value lowest = std::numeric_limits<Value>::lowest();
        constexpr Value highest = std::numeric_limits<Value>::max();
        auto bound = [](double number) { return static_cast<Value>(std::clamp(number,
                static_cast<double>(std::numeric_limits<Value>::lowest()),
                static_cast<double>(std::numeric_limits<Value>::max()))); };
        const Value minimum = std::isfinite(field.Minimum)
                ? bound(integer ? std::ceil(field.Minimum) : field.Minimum) : lowest;
        const Value maximum = std::isfinite(field.Maximum)
                ? std::max(minimum, bound(integer ? std::floor(field.Maximum) : field.Maximum)) : highest;
        const bool slider = std::isfinite(field.Maximum) && minimum < maximum
                            && minimum >= lowest / 2 && maximum <= highest / 2;
        const auto type = integer ? ImGuiDataType_S32 : ImGuiDataType_Float;
        const float speed = integer ? 1.0f : 0.1f;
        const Value reset = std::clamp(Value{}, minimum, maximum);
        const Value previous = value;
        DrawPropertyRowWithLabel(field.Name.c_str(), [&]()
        {
            ImGui::SetNextItemWidth(-1);
            const char* format = NumberFormat("##Value", integer ? "%d" : "%.3f");
            const bool changed = slider
                ? ImGui::SliderScalar("##Value", type, &value, &minimum, &maximum, format, ImGuiSliderFlags_AlwaysClamp)
                : ImGui::DragScalar("##Value", type, &value, speed, &minimum, &maximum, format, ImGuiSliderFlags_AlwaysClamp);
            if (changed)
                RecordAssignment();
        }, nullptr, value != reset, [&]() { value = reset; }, [&](float width)
        {
            DrawNumberLabel(field.Name.c_str(), width, value, speed, minimum, maximum);
        });
        if (value != previous)
            value = std::clamp(value, minimum, maximum);
    }

    void DrawScriptNumberControl(const ScriptInspectorField& field, float& value)
    {
        if (std::isfinite(field.Minimum))
            DrawBoundedNumber(field, value);
        else
            DrawFloatControl(field.Name, value);
    }

    void DrawScriptNumberControl(const ScriptInspectorField& field, int& value)
    {
        if (std::isfinite(field.Minimum))
            DrawBoundedNumber(field, value);
        else
            DrawIntControl(field.Name.c_str(), value);
    }

    void DrawScriptReference(std::string& className, const std::vector<std::string>& classes,
                             const Ref<Texture2D>& icon, const std::function<void()>& openSource)
    {
        SetNextInspectorPropertyKey("Class Name");
        DrawPropertyRow("Script", [&]()
        {
            const float height = ImGui::GetFrameHeight();
            const float spacing = ImGui::GetStyle().ItemSpacing.x;
            const bool assigned = !className.empty() && !IsMixed();
            const float editWidth = ImGui::CalcTextSize("Edit").x + 2 * ImGui::GetStyle().FramePadding.x;
            if (icon)
            {
                DrawEditorTextureImageFull(icon->GetRendererID(), ImVec2(height, height));
                ImGui::SameLine();
            }
            const char* preview = IsMixed() ? "—" : assigned ? className.c_str() : "None";
            const float width = std::max(30.0f, ImGui::GetContentRegionAvail().x - editWidth - height - 2 * spacing);
            if (ImGui::Button(preview, ImVec2(width, height)) && !assigned)
                ImGui::OpenPopup("ChooseClass");
            if (ImGui::IsItemHovered() && assigned && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                openSource();
            DrawInspectorTooltipIfHovered("Choose a class, drop a C# file or double-click to edit");
            if (ImGui::BeginDragDropTarget())
            {
                if (const auto* payload = ImGui::AcceptDragDropPayload(ScriptSource::DragPayload))
                {
                    const auto name = ScriptSource::DroppedClass(static_cast<const char*>(payload->Data));
                    if (!name.empty())
                    {
                        className = name;
                        RecordAssignment();
                    }
                    else
                        HIMII_CORE_WARNING("No unique Entity class found. Choose a compiled class from the list.");
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            if (ImGui::ArrowButton("##ChooseType", ImGuiDir_Down))
                ImGui::OpenPopup("ChooseClass");
            DrawInspectorTooltipIfHovered("Search compiled script classes");
            ImGui::SameLine();
            ImGui::BeginDisabled(!assigned);
            if (ImGui::Button("Edit", ImVec2(editWidth, height)))
                openSource();
            ImGui::EndDisabled();
            ImGui::SetNextWindowSizeConstraints(ImVec2(260, 0), ImVec2(540, 360));
            if (ImGui::BeginPopup("ChooseClass"))
            {
                static char search[256]{};
                if (ImGui::IsWindowAppearing())
                {
                    search[0] = 0;
                    ImGui::SetKeyboardFocusHere();
                }
                ImGui::SetNextItemWidth(-1);
                ImGui::InputTextWithHint("##SearchTypes", "Search script classes...", search, sizeof(search));
                bool found = false;
                for (const auto& name : classes)
                {
                    if (*search && !ImStristr(name.c_str(), nullptr, search, nullptr))
                        continue;
                    found = true;
                    if (ImGui::Selectable(name.c_str(), assigned && className == name))
                    {
                        className = name;
                        RecordAssignment();
                    }
                }
                if (!found)
                    ImGui::TextDisabled(classes.empty() ? "No compiled Entity classes" : "No matching classes");
                ImGui::EndPopup();
            }
        }, nullptr, !className.empty(), [&]() { className.clear(); });
    }

    bool DrawAnchorPresetPicker(glm::vec2& minimum, glm::vec2& maximum, bool& alignPivot, bool& snap)
    {
        if (ImGui::Button("Anchors"))
            ImGui::OpenPopup("##AnchorPresets");
        DrawInspectorTooltipIfHovered("Choose fixed or stretched anchors");
        if (!ImGui::BeginPopup("##AnchorPresets"))
            return false;
        static constexpr const char* horizontal[] = {"Left", "Center", "Right", "Stretch"};
        static constexpr const char* vertical[] = {"Top", "Middle", "Bottom", "Stretch"};
        const float side = ImGui::GetFontSize() * 2.7f;
        bool changed = false;
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                if (column)
                    ImGui::SameLine();
                ImGui::PushID(row * 4 + column);
                const glm::vec2 low(column == 3 ? 0 : column * 0.5f, row == 3 ? 0 : 1 - row * 0.5f);
                const glm::vec2 high(column == 3 ? 1 : low.x, row == 3 ? 1 : low.y);
                const bool active = minimum == low && maximum == high;
                if (ImGui::InvisibleButton("##Preset", {side, side}))
                {
                    minimum = low;
                    maximum = high;
                    alignPivot = ImGui::GetIO().KeyShift;
                    snap = ImGui::GetIO().KeyAlt;
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
                const bool hovered = ImGui::IsItemHovered();
                if (hovered)
                    ImGui::SetTooltip("%s / %s", horizontal[column], vertical[row]);
                auto* drawing = ImGui::GetWindowDrawList();
                const auto start = ImGui::GetItemRectMin();
                const auto point = [&](float x, float y) { return ImVec2(start.x + side * x, start.y + side * y); };
                drawing->AddRectFilled(start, ImGui::GetItemRectMax(),
                    ImGui::GetColorU32(hovered ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg), 3);
                drawing->AddRect(point(0.16f, 0.16f), point(0.84f, 0.84f), ImGui::GetColorU32(ImGuiCol_TextDisabled));
                drawing->AddRectFilled(point(0.16f + low.x * 0.44f, 0.16f + (1 - high.y) * 0.44f),
                                        point(0.4f + high.x * 0.44f, 0.4f + (1 - low.y) * 0.44f),
                                        ImGui::GetColorU32(ImGuiCol_CheckMark), 1);
                if (active)
                    drawing->AddRect(start, ImGui::GetItemRectMax(), ImGui::GetColorU32(ImGuiCol_CheckMark), 3, 0, 2);
                ImGui::PopID();
            }
        }
        ImGui::TextDisabled("Shift: Match pivot");
        ImGui::TextDisabled("Alt: Snap to anchors");
        ImGui::EndPopup();
        return changed;
    }

    void DrawFloatControl(const std::string& label, float& value, float speed, float minimum, float maximum,
                          const std::function<void()>& onEditBegin,
                          const std::function<void()>& onEditEnd, bool enableRowReset, float resetValue)
    {
        const bool showReset = enableRowReset && !IsFloatNear(value, resetValue);
        DrawPropertyRowWithLabel(
            label.c_str(),
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                ImGui::DragFloat("##Value", &value, speed, minimum, maximum, NumberFormat("##Value", "%.3f"));
                ImGui::PopItemWidth();
                if (ImGui::IsItemActivated() && onEditBegin)
                    onEditBegin();
                if (ImGui::IsItemDeactivatedAfterEdit() && onEditEnd)
                    onEditEnd();
            },
            nullptr, showReset,
            [&]()
            {
                value = resetValue;
                if (onEditEnd)
                    onEditEnd();
            },
            [&](float width)
            {
                DrawNumberLabel(label.c_str(), width, value, speed, minimum, maximum);
                if (ImGui::IsItemActivated() && onEditBegin)
                    onEditBegin();
                if (ImGui::IsItemDeactivatedAfterEdit() && onEditEnd)
                    onEditEnd();
            });
    }

    void DrawIntControl(const char* label, int& value, float speed, int minimum, int maximum,
                        bool enableRowReset, int resetValue)
    {
        const bool showReset = enableRowReset && value != resetValue;
        DrawPropertyRowWithLabel(
            label,
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                if (minimum != 0 || maximum != 0)
                    ImGui::DragInt("##Value", &value, speed, minimum, maximum, NumberFormat("##Value", "%d"));
                else
                    ImGui::DragInt("##Value", &value, speed, 0, 0, NumberFormat("##Value", "%d"));
                ImGui::PopItemWidth();
            },
            nullptr, showReset, [&]() { value = resetValue; },
            [&](float width) { DrawNumberLabel(label, width, value, speed, minimum, maximum); });
    }

    void DrawColorControl(const std::string& label, glm::vec4& value, const glm::vec4& resetValue)
    {
        const bool showReset = !IsVec4Near(value, resetValue);
        DrawPropertyRow(
            label.c_str(),
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                ImGui::ColorEdit4("##Value", glm::value_ptr(value));
                ImGui::PopItemWidth();
            },
            nullptr, showReset, [&]() { value = resetValue; });
    }

    void DrawVec3Control(const std::string& label, glm::vec3& values, float resetValue,
                         const std::function<void()>& onEditBegin,
                         const std::function<void()>& onEditEnd, bool enableRowReset)
    {
        const glm::vec3 defaultValues(resetValue);
        const bool showReset = enableRowReset && !IsVec3Near(values, defaultValues);
        ImFont* boldFont = ImGui::GetIO().Fonts->Fonts[0];

        DrawPropertyRow(
            label.c_str(),
            [&]()
            {
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0.0f, 0.0f});
                const float lineHeight = GImGui->FontSize + GImGui->Style.FramePadding.y * 2.0f;
                const ImVec2 buttonSize = {lineHeight + 3.0f, lineHeight};
                const float widthEach =
                    (ImGui::GetContentRegionAvail().x - 3.0f * buttonSize.x) / 3.0f;

                auto drawAxis = [&](const char* axisLabel, float& axisValue, const ImVec4& color,
                                    const ImVec4& hoveredColor, const ImVec4& activeColor)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, color);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hoveredColor);
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, activeColor);
                    ImGui::PushFont(boldFont);
                    if (ImGui::Button(axisLabel, buttonSize))
                    {
                        if (onEditBegin)
                            onEditBegin();
                        RecordAssignment(1u << (axisLabel[0] - 'X'));
                        axisValue = resetValue;
                        if (onEditEnd)
                            onEditEnd();
                    }
                    ImGui::PopFont();
                    ImGui::PopStyleColor(3);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(widthEach);
                    std::string inputIdentifier = std::string("##") + axisLabel;
                    const unsigned mask = 1u << (axisLabel[0] - 'X');
                    if (ImGui::DragFloat(inputIdentifier.c_str(), &axisValue, 0.1f, 0.0f, 0.0f,
                                         NumberFormat(inputIdentifier.c_str(), "%.2f", mask)))
                        RecordAssignment(mask);
                    if (ImGui::IsItemActivated() && onEditBegin)
                        onEditBegin();
                    if (ImGui::IsItemDeactivatedAfterEdit() && onEditEnd)
                        onEditEnd();
                };

                drawAxis("X", values.x, ImVec4{0.8f, 0.23f, 0.12f, 1.0f},
                         ImVec4{0.9f, 0.2f, 0.2f, 1.0f}, ImVec4{0.8f, 0.1f, 0.15f, 1.0f});
                ImGui::SameLine();
                drawAxis("Y", values.y, ImVec4{0.12f, 0.7f, 0.2f, 1.0f},
                         ImVec4{0.3f, 0.8f, 0.3f, 1.0f}, ImVec4{0.2f, 0.7f, 0.2f, 1.0f});
                ImGui::SameLine();
                drawAxis("Z", values.z, ImVec4{0.13f, 0.4f, 0.8f, 1.0f},
                         ImVec4{0.2f, 0.35f, 0.9f, 1.0f}, ImVec4{0.1f, 0.25f, 0.8f, 1.0f});
                ImGui::PopStyleVar();
            },
            nullptr, showReset,
            [&]()
            {
                values = defaultValues;
                if (onEditEnd)
                    onEditEnd();
            });
    }

    void DrawVec2AxisControl(const std::string& label, glm::vec2& values, float resetValue,
                             const std::function<void()>& onEditBegin,
                             const std::function<void()>& onEditEnd, bool enableRowReset)
    {
        const glm::vec2 defaultValues(resetValue);
        const bool showReset = enableRowReset && !IsVec2Near(values, defaultValues);
        ImFont* boldFont = ImGui::GetIO().Fonts->Fonts[0];

        DrawPropertyRow(
            label.c_str(),
            [&]()
            {
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0.0f, 0.0f});
                const float lineHeight = GImGui->FontSize + GImGui->Style.FramePadding.y * 2.0f;
                const ImVec2 buttonSize = {lineHeight + 3.0f, lineHeight};
                const float widthEach =
                    (ImGui::GetContentRegionAvail().x - 2.0f * buttonSize.x) / 2.0f;

                auto drawAxis = [&](const char* axisLabel, float& axisValue, const ImVec4& color,
                                    const ImVec4& hoveredColor, const ImVec4& activeColor)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, color);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hoveredColor);
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, activeColor);
                    ImGui::PushFont(boldFont);
                    if (ImGui::Button(axisLabel, buttonSize))
                    {
                        if (onEditBegin)
                            onEditBegin();
                        RecordAssignment(1u << (axisLabel[0] - 'X'));
                        axisValue = resetValue;
                        if (onEditEnd)
                            onEditEnd();
                    }
                    ImGui::PopFont();
                    ImGui::PopStyleColor(3);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(widthEach);
                    std::string inputIdentifier = std::string("##") + axisLabel;
                    const unsigned mask = 1u << (axisLabel[0] - 'X');
                    if (ImGui::DragFloat(inputIdentifier.c_str(), &axisValue, 0.1f, 0.0f, 0.0f,
                                         NumberFormat(inputIdentifier.c_str(), "%.2f", mask)))
                        RecordAssignment(mask);
                    if (ImGui::IsItemActivated() && onEditBegin)
                        onEditBegin();
                    if (ImGui::IsItemDeactivatedAfterEdit() && onEditEnd)
                        onEditEnd();
                };

                drawAxis("X", values.x, ImVec4{0.8f, 0.23f, 0.12f, 1.0f},
                         ImVec4{0.9f, 0.2f, 0.2f, 1.0f}, ImVec4{0.8f, 0.1f, 0.15f, 1.0f});
                ImGui::SameLine();
                drawAxis("Y", values.y, ImVec4{0.12f, 0.7f, 0.2f, 1.0f},
                         ImVec4{0.3f, 0.8f, 0.3f, 1.0f}, ImVec4{0.2f, 0.7f, 0.2f, 1.0f});
                ImGui::PopStyleVar();
            },
            nullptr, showReset,
            [&]()
            {
                values = defaultValues;
                if (onEditEnd)
                    onEditEnd();
            });
    }

    void DrawStdStringControl(const char* label, std::string& value,
                              const std::function<void()>& onEdited, bool enableRowReset,
                              const std::string& resetValue)
    {
        const bool showReset = enableRowReset && value != resetValue;
        DrawPropertyRow(
            label,
            [&]()
            {
                char buffer[256];
                std::memset(buffer, 0, sizeof(buffer));
                std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
                ImGui::PushItemWidth(-1.0f);
                ImGui::InputText("##Value", buffer, sizeof(buffer));
                ImGui::PopItemWidth();
                if (ImGui::IsItemDeactivatedAfterEdit())
                {
                    RecordAssignment();
                    value = buffer;
                    if (onEdited)
                        onEdited();
                }
            },
            nullptr, showReset,
            [&]()
            {
                value = resetValue;
                if (onEdited)
                    onEdited();
            });
    }

    void DrawCheckboxControl(const std::string& label, bool& value, bool resetValue,
                             bool enableRowReset)
    {
        const bool showReset = enableRowReset && value != resetValue;
        DrawPropertyRow(
            label.c_str(), [&]()
            {
                ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, IsMixed());
                ImGui::Checkbox("##Value", &value);
                ImGui::PopItemFlag();
            }, nullptr, showReset,
            [&]() { value = resetValue; });
    }

    void DrawEnumComboControl(const char* label, int& currentIndex, const char* const* labels,
                              int labelCount, const std::function<void(int newIndex)>& onSelectionChanged,
                              bool enableRowReset, int resetIndex)
    {
        const bool showReset =
            enableRowReset && currentIndex != resetIndex && resetIndex >= 0 && resetIndex < labelCount;
        DrawPropertyRow(
            label,
            [&]()
            {
                const char* preview = (currentIndex >= 0 && currentIndex < labelCount)
                                          ? labels[currentIndex]
                                          : "None";
                ImGui::PushItemWidth(-1.0f);
                if (ImGui::BeginCombo("##EnumCombo", IsMixed() ? "—" : preview))
                {
                    for (int index = 0; index < labelCount; ++index)
                    {
                        const bool isSelected = index == currentIndex;
                        if (ImGui::Selectable(labels[index], isSelected))
                        {
                            RecordAssignment();
                            currentIndex = index;
                            onSelectionChanged(index);
                        }
                        if (isSelected)
                            ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
                ImGui::PopItemWidth();
            },
            nullptr, showReset,
            [&]()
            {
                currentIndex = resetIndex;
                onSelectionChanged(resetIndex);
            });
    }

    void DrawRuleTileNeighborMatrixControl(const char* label,
                                           RuleTileNeighborCondition neighborConditions[RuleTileNeighborCount],
                                           const std::function<void()>& onEdited)
    {
        const int visualCellToNeighborIndex[9] = {
                7, 0, 1,
                6, -1, 2,
                5, 4, 3};

        DrawPropertyRow(
                label,
                [&]()
                {
                    const float cellSize = ImGui::GetFrameHeight() * 1.85f;
                    if (!ImGui::BeginTable("##RuleTileNeighborMatrix", 3,
                                           ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX))
                        return;

                    for (int visualCellIndex = 0; visualCellIndex < 9; ++visualCellIndex)
                    {
                        if (visualCellIndex % 3 == 0)
                            ImGui::TableNextRow();
                        ImGui::TableNextColumn();

                        const int neighborIndex = visualCellToNeighborIndex[visualCellIndex];
                        if (neighborIndex < 0)
                        {
                            ImGui::BeginDisabled();
                            ImGui::Button("Tile", ImVec2(cellSize, cellSize));
                            ImGui::EndDisabled();
                            DrawInspectorTooltipIfHovered("Center: this Rule Tile");
                            continue;
                        }

                        ImGui::PushID(neighborIndex);
                        RuleTileNeighborCondition& condition = neighborConditions[neighborIndex];
                        const char* buttonLabel = "·";
                        const char* tooltipText = "Don't Care";
                        ImVec4 buttonColor = ImVec4(0.28f, 0.28f, 0.28f, 1.0f);
                        if (condition == RuleTileNeighborCondition::ThisRuleTile)
                        {
                            buttonLabel = "This";
                            tooltipText = "This Rule Tile";
                            buttonColor = ImVec4(0.18f, 0.52f, 0.28f, 1.0f);
                        }
                        else if (condition == RuleTileNeighborCondition::NotThisRuleTile)
                        {
                            buttonLabel = "Not";
                            tooltipText = "Not This Rule Tile";
                            buttonColor = ImVec4(0.62f, 0.22f, 0.22f, 1.0f);
                        }

                        ImGui::PushStyleColor(ImGuiCol_Button, buttonColor);
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                              ImVec4(buttonColor.x + 0.08f, buttonColor.y + 0.08f,
                                                     buttonColor.z + 0.08f, 1.0f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                                              ImVec4(buttonColor.x - 0.05f, buttonColor.y - 0.05f,
                                                     buttonColor.z - 0.05f, 1.0f));
                        if (ImGui::Button(buttonLabel, ImVec2(cellSize, cellSize)))
                        {
                            if (condition == RuleTileNeighborCondition::Ignore)
                                condition = RuleTileNeighborCondition::ThisRuleTile;
                            else if (condition == RuleTileNeighborCondition::ThisRuleTile)
                                condition = RuleTileNeighborCondition::NotThisRuleTile;
                            else
                                condition = RuleTileNeighborCondition::Ignore;

                            if (onEdited)
                                onEdited();
                        }
                        ImGui::PopStyleColor(3);
                        DrawInspectorTooltipIfHovered(tooltipText);
                        ImGui::PopID();
                    }

                    ImGui::EndTable();
                });
    }

    void DrawUInt32Control(const char* label, uint32_t& value, float speed, bool enableRowReset,
                           uint32_t resetValue)
    {
        const bool showReset = enableRowReset && value != resetValue;
        DrawPropertyRow(
            label,
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                ImGui::DragScalar("##Value", ImGuiDataType_U32, &value, speed, nullptr, nullptr, "%u");
                ImGui::PopItemWidth();
            },
            nullptr, showReset, [&]() { value = resetValue; });
    }

    void DrawIVec2Control(const char* label, glm::ivec2& value, float speed, int minimum, int maximum,
                          bool enableRowReset, glm::ivec2 resetValue)
    {
        const bool showReset = enableRowReset && value != resetValue;
        DrawPropertyRow(
            label,
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                if (minimum != 0 || maximum != 0)
                    ImGui::DragInt2("##Value", &value.x, speed, minimum, maximum);
                else
                    ImGui::DragInt2("##Value", &value.x, speed);
                ImGui::PopItemWidth();
            },
            nullptr, showReset, [&]() { value = resetValue; });
    }

    void DrawVec2Control(const char* label, glm::vec2& value, float speed, float minimum, float maximum,
                         const std::function<void()>& onEdited, bool enableRowReset, glm::vec2 resetValue)
    {
        const bool showReset = enableRowReset && !IsVec2Near(value, resetValue);
        DrawPropertyRow(
            label,
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                if (currentProperties)
                {
                    const float width = (ImGui::CalcItemWidth() - ImGui::GetStyle().ItemInnerSpacing.x) * 0.5f;
                    ImGui::BeginGroup();
                    for (int axis = 0; axis < 2; ++axis)
                    {
                        if (axis)
                            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
                        ImGui::PushID(axis);
                        ImGui::SetNextItemWidth(std::max(1.0f, width));
                        if (ImGui::DragFloat("##Value", &value[axis], speed, minimum, maximum,
                                             NumberFormat("##Value", "%.3f", 1u << axis)))
                            RecordAssignment(1u << axis);
                        ImGui::PopID();
                    }
                    ImGui::EndGroup();
                }
                else
                    ImGui::DragFloat2("##Value", &value.x, speed, minimum, maximum);
                ImGui::PopItemWidth();
                if (onEdited && ImGui::IsItemDeactivatedAfterEdit())
                    onEdited();
            },
            nullptr, showReset,
            [&]()
            {
                value = resetValue;
                if (onEdited)
                    onEdited();
            });
    }

    void DrawIVec4Control(const char* label, glm::ivec4& value, float speed, int minimum, int maximum,
                          const std::function<void()>& onEdited, bool enableRowReset, glm::ivec4 resetValue)
    {
        const bool showReset = enableRowReset && value != resetValue;
        DrawPropertyRow(
            label,
            [&]()
            {
                ImGui::PushItemWidth(-1.0f);
                ImGui::DragInt4("##Value", &value.x, speed, minimum, maximum);
                ImGui::PopItemWidth();
                if (onEdited && ImGui::IsItemDeactivatedAfterEdit())
                    onEdited();
            },
            nullptr, showReset,
            [&]()
            {
                value = resetValue;
                if (onEdited)
                    onEdited();
            });
    }

    void DrawInputTextControl(const char* label, char* buffer, int bufferSize,
                              const std::function<void()>& onEdited)
    {
        DrawPropertyRow(label, [&]()
        {
            ImGui::PushItemWidth(-1.0f);
            ImGui::InputText("##Value", buffer, static_cast<size_t>(bufferSize));
            ImGui::PopItemWidth();
            if (onEdited && ImGui::IsItemDeactivatedAfterEdit())
                onEdited();
        });
    }

    void DrawMultilineTextControl(const char* label, std::string& value, int lineCount,
                                  const std::function<void()>& onEdited)
    {
        if (lineCount < 1)
            lineCount = 1;

        DrawPropertyRow(label, [&]()
        {
            std::string buffer = value;
            auto resize = [](ImGuiInputTextCallbackData* data)
            {
                auto& text = *static_cast<std::string*>(data->UserData);
                text.resize(static_cast<size_t>(data->BufTextLen));
                data->Buf = text.data();
                return 0;
            };
            const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
            const ImVec2 inputSize(-1.0f, lineHeight * static_cast<float>(lineCount));

            ImGui::PushItemWidth(-1.0f);
            const bool edited = ImGui::InputTextMultiline("##MultilineValue", buffer.data(), buffer.capacity() + 1,
                                                          inputSize, ImGuiInputTextFlags_CallbackResize, resize, &buffer);
            ImGui::PopItemWidth();

            if (edited || ImGui::IsItemDeactivatedAfterEdit())
            {
                value = buffer;
                if (onEdited && ImGui::IsItemDeactivatedAfterEdit())
                    onEdited();
            }
        });
    }

    void DrawReadOnlyTextControl(const char* label, const char* text, const char* tooltipText)
    {
        DrawPropertyRow(label, [&]()
        {
            if (text && text[0] != '\0')
                ImGui::TextUnformatted(text);
            else
                ImGui::TextDisabled("None");
        }, tooltipText);
    }

    void DrawInspectorSectionHeader(const char* title, const char* tooltipText)
    {
        auto* window = ImGui::GetCurrentWindow();
        if (window->SkipItems || (currentProperties && !currentProperties->Filter.empty()))
            return;

        ImGui::Spacing();
        const float fontSize = ImGui::GetFontSize();
        const float height = std::max(ImGui::GetFrameHeight(), std::round(fontSize * 1.65f));
        const float inset = std::round(fontSize * 0.7f);
        const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const ImRect bounds(start, ImVec2(start.x + width, start.y + height));
        const ImVec2 textSize = ImGui::CalcTextSize(title);
        // 标题背景铺满可用宽度，自动调整大小的弹窗只按标题文字计算最小宽度。
        ImGui::ItemSize(ImVec2(std::min(width, textSize.x + 2 * inset), height));
        if (!ImGui::ItemAdd(bounds, 0))
            return;

        auto* drawing = window->DrawList;
        drawing->AddRectFilled(bounds.Min, bounds.Max, ImGui::GetColorU32(ImGuiCol_Header),
                               ImGui::GetStyle().FrameRounding);
        const float markerWidth = std::max(2.0f, std::round(fontSize * 0.18f));
        drawing->AddRectFilled(start, ImVec2(start.x + std::min(width, markerWidth), bounds.Max.y),
                               ImGui::GetColorU32(ImGuiCol_CheckMark));
        const float right = bounds.Max.x - inset;
        if (width > 2 * inset)
            ImGui::RenderTextEllipsis(drawing, ImVec2(start.x + inset, start.y + (height - textSize.y) * 0.5f),
                                      ImVec2(right, bounds.Max.y), right, title, nullptr, &textSize);
        if (textSize.x + 2 * inset > width && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
            ImGui::SetTooltip("%s%s%s", title, tooltipText && *tooltipText ? "\n" : "", tooltipText ? tooltipText : "");
        else
            DrawInspectorTooltipIfHovered(tooltipText);
    }

    void DrawActionButtonRow(const char* label, const std::function<void()>& drawButtons)
    {
        DrawPropertyRow(label, drawButtons);
    }

    bool DrawEditorToggleButton(const char* label, bool isActive, const char* tooltipText)
    {
        return DrawEditorToggleButton(label, isActive, ImVec2(0.0f, 0.0f), tooltipText);
    }

    bool DrawEditorToggleButton(const char* label, bool isActive, const ImVec2& buttonSize,
                                const char* tooltipText)
    {
        constexpr int styleColorCount = 3;
        if (isActive)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.28f, 0.28f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.15f, 0.15f, 0.15f, 1.0f));
        }

        const bool clicked = ImGui::Button(label, buttonSize);

        if (isActive)
            ImGui::PopStyleColor(styleColorCount);

        DrawInspectorTooltipIfHovered(tooltipText);
        return clicked;
    }

    bool DrawTableFillButton(const char* label, const char* tooltipText)
    {
        const bool clicked = ImGui::Button(label, ImVec2(-FLT_MIN, 0.0f));
        DrawInspectorTooltipIfHovered(tooltipText);
        return clicked;
    }

    void DrawHorizontalButtonPair(const char* pairIdentifier,
                                  const std::function<void()>& drawLeftColumn,
                                  const std::function<void()>& drawRightColumn)
    {
        ImGui::PushID(pairIdentifier);
        if (ImGui::BeginTable("##HorizontalButtonPair", 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            drawLeftColumn();
            ImGui::TableNextColumn();
            drawRightColumn();
            ImGui::EndTable();
        }
        ImGui::PopID();
    }

    static bool IsImageFileExtension(const std::filesystem::path& filePath)
    {
        std::string extension = filePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp"
               || extension == ".tga";
    }

    bool AssignTextureFromContentBrowserPayload(const ImGuiPayload* payload, Ref<Texture2D>& texture,
                                                AssetHandle& textureHandle)
    {
        if (!payload)
            return false;

        const wchar_t* relativePathWide = static_cast<const wchar_t*>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path textureFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(textureFilePath))
            return false;

        if (!IsImageFileExtension(textureFilePath))
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        AssetHandle importedHandle = assetManager->ImportAsset(relativePath);
        if (importedHandle == 0)
            return false;

        textureHandle = importedHandle;
        Ref<Asset> asset = assetManager->GetAsset(importedHandle);
        texture = asset ? std::static_pointer_cast<Texture2D>(asset) : nullptr;
        assetManager->SerializeAssetRegistry();
        return texture != nullptr;
    }

    bool AssignSpriteFromContentBrowserPayload(const ImGuiPayload* payload, AssetHandle& spriteAssetHandle)
    {
        if (!payload)
            return false;

        const wchar_t* relativePathWide = static_cast<const wchar_t*>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path textureFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(textureFilePath) || !IsImageFileExtension(textureFilePath))
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const AssetHandle textureHandle = assetManager->ImportAsset(relativePath);
        if (textureHandle == 0)
            return false;

        spriteAssetHandle = assetManager->GetDefaultSpriteHandleForTexture(textureHandle);
        return spriteAssetHandle != 0;
    }

    bool AssignAnimationAssetFromContentBrowserPayload(const ImGuiPayload* payload,
                                                       AssetHandle& animationAssetHandle)
    {
        if (!payload)
            return false;

        const wchar_t* relativePathWide = static_cast<const wchar_t*>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path animationFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(animationFilePath))
            return false;

        std::string extension = animationFilePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".anim")
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const AssetHandle importedHandle = assetManager->ImportAsset(relativePath);
        if (importedHandle == 0)
            return false;

        animationAssetHandle = importedHandle;
        return true;
    }

    bool AssignSoundAssetFromContentBrowserPayload(const ImGuiPayload* payload,
                                                   AssetHandle& soundAssetHandle)
    {
        if (!payload)
            return false;

        const wchar_t* relativePathWide = static_cast<const wchar_t*>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path soundFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(soundFilePath))
            return false;

        std::string extension = soundFilePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".wav" && extension != ".ogg" && extension != ".mp3")
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const AssetHandle importedHandle = assetManager->ImportAsset(relativePath);
        if (importedHandle == 0)
            return false;

        soundAssetHandle = importedHandle;
        return true;
    }

    bool AssignParticleEmitterAssetFromContentBrowserPayload(const ImGuiPayload* payload,
                                                             AssetHandle& particleEmitterAssetHandle)
    {
        if (!payload)
            return false;

        const wchar_t* relativePathWide = static_cast<const wchar_t*>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path emitterFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(emitterFilePath))
            return false;

        std::string extension = emitterFilePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".particle")
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const AssetHandle importedHandle = assetManager->ImportAsset(relativePath);
        if (importedHandle == 0)
            return false;

        particleEmitterAssetHandle = importedHandle;
        return true;
    }

    bool AssignMeshAssetFromContentBrowserPayload(const ImGuiPayload *payload, AssetHandle &meshAssetHandle)
    {
        if (!payload)
            return false;

        const wchar_t *relativePathWide = static_cast<const wchar_t *>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path meshFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(meshFilePath))
            return false;

        std::string extension = meshFilePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".hmesh")
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const AssetHandle importedHandle = assetManager->ImportAsset(relativePath);
        if (importedHandle == 0)
            return false;

        meshAssetHandle = importedHandle;
        assetManager->SerializeAssetRegistry();
        return true;
    }

    bool AssignMaterialAssetFromContentBrowserPayload(const ImGuiPayload *payload,
                                                      AssetHandle &materialAssetHandle)
    {
        if (!payload)
            return false;

        const wchar_t *relativePathWide = static_cast<const wchar_t *>(payload->Data);
        std::filesystem::path relativePath(relativePathWide);
        std::filesystem::path materialFilePath = Project::GetAssetDirectory() / relativePath;

        if (!std::filesystem::exists(materialFilePath))
            return false;

        std::string extension = materialFilePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".hmaterial")
            return false;

        auto assetManager = ResourceSystem::GetAssetManager();
        if (!assetManager)
            return false;

        const AssetHandle importedHandle = assetManager->ImportAsset(relativePath);
        if (importedHandle == 0)
            return false;

        materialAssetHandle = importedHandle;
        return true;
    }

    void SetNextInspectorAsset(AssetHandle handle)
    {
        if (currentProperties)
            currentProperties->NextAsset = handle;
    }

    void DrawObjectReferenceField(const char* label, const char* objectDisplayName, bool hasReference,
                                  const Ref<Texture2D>& previewTexture,
                                  const std::function<void()>& onClear,
                                  const std::function<bool(const ImGuiPayload*)>& onAssignPayload,
                                  const std::function<void()>& onOpenEditor, const char* payloadType)
    {
        const AssetHandle handle = currentProperties ? currentProperties->NextAsset : AssetHandle(0);
        if (currentProperties)
            currentProperties->NextAsset = 0;
        const bool showReset = (hasReference || handle != 0) && static_cast<bool>(onClear);
        DrawPropertyRow(
            label,
            [&]()
            {
                const float frameHeight = ImGui::GetFrameHeight();
                const float itemSpacingX = ImGui::GetStyle().ItemSpacing.x;
                std::filesystem::path source;
                bool failed = false;
                const bool assigned = hasReference || handle != 0;
                if (currentProperties && assigned && !IsMixed())
                {
                    auto manager = ResourceSystem::GetAssetManager();
                    if (manager && manager->IsAssetHandleValid(handle))
                    {
                        const auto& registry = manager->GetAssetRegistry();
                        auto entry = registry.find(handle);
                        if (entry != registry.end())
                        {
                            source = Project::GetAssetFileSystemPath(entry->second.FilePath);
                            failed = manager->HasCachedAssetLoadFailure(handle);
                        }
                    }
                }
                bool missing = currentProperties && assigned && !IsMixed() && source.empty();
                if (!source.empty())
                {
                    // 文件可能在外部被删除，按引用定期刷新，避免每帧访问磁盘。
                    ImGui::PushID(source.u8string().c_str());
                    auto* storage = ImGui::GetStateStorage();
                    const auto nextCheck = ImGui::GetID("NextCheck");
                    const auto missingKey = ImGui::GetID("Missing");
                    const float now = static_cast<float>(ImGui::GetTime());
                    if (now >= storage->GetFloat(nextCheck))
                    {
                        std::error_code error;
                        storage->SetBool(missingKey, !std::filesystem::is_regular_file(source, error));
                        storage->SetFloat(nextCheck, now + 1.0f);
                    }
                    missing = storage->GetBool(missingKey);
                    ImGui::PopID();
                }
                const bool reveal = !source.empty() && !missing && currentProperties->RevealAsset;
                const bool showPreview = !IsMixed() && !missing && previewTexture && previewTexture->GetRendererID() != 0;
                const bool showOpenEditor = !IsMixed() && !missing && !failed && assigned && onOpenEditor;
                const float openEditorButtonWidth = showOpenEditor ? frameHeight : 0.0f;

                float availableWidth = ImGui::GetContentRegionAvail().x;
                if (reveal)
                    availableWidth -= frameHeight + itemSpacingX;
                if (showPreview)
                    availableWidth -= frameHeight + itemSpacingX;
                if (showOpenEditor)
                    availableWidth -= openEditorButtonWidth + itemSpacingX;

                const float nameFieldWidth =
                    std::max(40.0f, std::min(InspectorObjectReferenceNameMaxWidth, availableWidth));

                const char* nameText = "None";
                if (hasReference && objectDisplayName && objectDisplayName[0] != '\0')
                    nameText = objectDisplayName;

                if (missing)
                    nameText = "Missing asset";
                else if (failed)
                    nameText = "Load failed";
                if (showPreview)
                {
                    DrawEditorTextureImageFull(previewTexture->GetRendererID(),
                                               ImVec2(frameHeight, frameHeight));
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                    {
                        ImGui::BeginTooltip();
                        const float scale = 160.0f / std::max(1u, std::max(previewTexture->GetWidth(), previewTexture->GetHeight()));
                        DrawEditorTextureImageFull(previewTexture->GetRendererID(),
                                ImVec2(previewTexture->GetWidth() * scale, previewTexture->GetHeight() * scale));
                        ImGui::EndTooltip();
                    }
                    ImGui::SameLine();
                }

                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_FrameBg]);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                     ImGui::GetStyle().Colors[ImGuiCol_FrameBgHovered]);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                                     ImGui::GetStyle().Colors[ImGuiCol_FrameBgActive]);
                if (missing || failed)
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.68f, 0.45f, 1.0f));
                else if (!hasReference)
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);

                ImGui::Button(IsMixed() ? "—" : nameText, ImVec2(nameFieldWidth, frameHeight));

                if (!hasReference || missing || failed)
                    ImGui::PopStyleColor();
                ImGui::PopStyleColor(3);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !IsMixed())
                {
                    if (missing || failed)
                        ImGui::SetTooltip("%s\n%s", missing ? "Missing asset" : "Could not load asset",
                                          source.empty() ? "Assign another asset or clear this reference." : source.u8string().c_str());
                    else if (!source.empty())
                        ImGui::SetTooltip("%s", source.u8string().c_str());
                }

                if (ImGui::IsItemHovered() && showOpenEditor
                    && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                {
                    onOpenEditor();
                }

                if (ImGui::BeginDragDropTarget())
                {
                    if (const ImGuiPayload* payload =
                            ImGui::AcceptDragDropPayload(payloadType))
                    {
                        if (onAssignPayload && onAssignPayload(payload))
                            RecordAssignment();
                    }
                    ImGui::EndDragDropTarget();
                }

                if (reveal)
                {
                    ImGui::SameLine();
                    if (ImGui::Button("##Reveal", ImVec2(frameHeight, frameHeight)))
                        currentProperties->RevealAsset(source);
                    const auto start = ImGui::GetItemRectMin();
                    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
                    const float unit = frameHeight / 20.0f;
                    auto* drawing = ImGui::GetWindowDrawList();
                    drawing->AddCircle(ImVec2(start.x + 8 * unit, start.y + 8 * unit), 4.3f * unit, color, 16, 1.5f);
                    drawing->AddLine(ImVec2(start.x + 11 * unit, start.y + 11 * unit),
                                     ImVec2(start.x + 16 * unit, start.y + 16 * unit), color, 1.5f);
                    DrawInspectorTooltipIfHovered("Show in Content Browser");
                }
                if (showOpenEditor)
                {
                    ImGui::SameLine();
                    if (ImGui::Button("##OpenEditor", ImVec2(openEditorButtonWidth, frameHeight)))
                        onOpenEditor();
                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    const ImVec2 buttonMin = ImGui::GetItemRectMin();
                    const ImVec2 buttonMax = ImGui::GetItemRectMax();
                    const ImVec2 center((buttonMin.x + buttonMax.x) * 0.5f,
                                       (buttonMin.y + buttonMax.y) * 0.5f);
                    const float radius = frameHeight * 0.12f;
                    const ImU32 iconColor = ImGui::GetColorU32(ImGuiCol_Text);
                    drawList->AddCircleFilled(ImVec2(center.x - radius * 2.2f, center.y), radius,
                                              iconColor);
                    drawList->AddCircleFilled(center, radius, iconColor);
                    drawList->AddCircleFilled(ImVec2(center.x + radius * 2.2f, center.y), radius,
                                              iconColor);
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("Open Editor");
                }
            },
            nullptr, showReset, onClear);
    }

    void DrawEditorTextureImageFull(uint64_t textureRendererId, const ImVec2& displaySize)
    {
        const auto& corners = SpriteSheetUtility::FullTextureImGuiUvCorners;
        ImGui::Image((ImTextureID)(intptr_t)textureRendererId, displaySize,
                     ImVec2(corners.TopLeft.x, corners.TopLeft.y),
                     ImVec2(corners.BottomRight.x, corners.BottomRight.y));
    }

    void DrawEditorTextureImageSubRect(uint64_t textureRendererId, const ImVec2& displaySize,
                                       const glm::ivec4& pixelRect, uint32_t textureWidth,
                                       uint32_t textureHeight)
    {
        const auto corners =
                SpriteSheetUtility::PixelRectToImGuiImageUv(pixelRect, textureWidth, textureHeight);
        ImGui::Image((ImTextureID)(intptr_t)textureRendererId, displaySize,
                     ImVec2(corners.TopLeft.x, corners.TopLeft.y),
                     ImVec2(corners.BottomRight.x, corners.BottomRight.y));
    }

} // namespace Himii
