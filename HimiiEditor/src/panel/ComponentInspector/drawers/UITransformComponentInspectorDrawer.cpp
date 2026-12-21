#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorHeader.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"
#include "InspectorControls.h"
#include "panel/DesignerLayout.h"

#include "World/Scene/Components.h"

#include <cstdio>
#include <glm/gtc/constants.hpp>

namespace Himii
{
    static void DrawRectTransformComponentInspectorUserInterface(
            ComponentInspectorDrawContext& drawContext)
    {
        if (!drawContext.entity.HasComponent<RectTransformComponent>())
            return;

        auto& component = drawContext.entity.GetComponent<RectTransformComponent>();
        Ref<Texture2D> icon =
            drawContext.getComponentIcon ? drawContext.getComponentIcon("Rect Transform") : nullptr;

        DrawComponentInspectorHeaderUI(
            drawContext, "RectTransformComponent", "Rect Transform", icon,
            [&]()
            {
                if (drawContext.entity.HasComponent<CanvasComponent>())
                {
                    if (drawContext.scene && !drawContext.userInterfaceDocument)
                        drawContext.scene->SyncCanvasReferenceResolutionToTransform(drawContext.entity);

                    DrawInspectorSectionHeader("Layout");
                    DrawReadOnlyTextControl(
                        "Driver", drawContext.userInterfaceDocument ? "Designer Preview" : "Game Target Size",
                        "根矩形的逻辑尺寸由目标分辨率和 Canvas 缩放模式决定。");

                    char resolvedSizeBuffer[64];
                    std::snprintf(resolvedSizeBuffer, sizeof(resolvedSizeBuffer), "%.0f x %.0f",
                                  component.ResolvedSize.x, component.ResolvedSize.y);
                    DrawReadOnlyTextControl("Resolved Size", resolvedSizeBuffer,
                                           "当前布局使用的逻辑宽度和高度。");
                    return;
                }

                for (Entity target : drawContext.targets)
                {
                    if (!drawContext.scene || !drawContext.scene->IsLayoutControlled(target))
                        continue;
                    DrawInspectorSectionHeader("Layout");
                    DrawReadOnlyTextControl("Driver", "Parent UI Layout",
                        "Disable the parent layout to edit anchors and position.");
                    if (drawContext.targets.size() == 1)
                    {
                        char dimensions[64];
                        std::snprintf(dimensions, sizeof(dimensions), "%.1f x %.1f",
                                      component.ResolvedSize.x, component.ResolvedSize.y);
                        DrawReadOnlyTextControl("Resolved Size", dimensions, "Size in canvas units.");
                        const auto& layout = drawContext.scene->GetParentEntity(target).GetComponent<UserInterfaceLayoutComponent>();
                        if (layout.Direction != UserInterfaceLayoutComponent::Grid && !(layout.FillWidth && layout.FillHeight))
                        {
                            DrawVec2Control("Size Delta", component.SizeDelta, 1.0f, 0.0f, 0.0f, nullptr, true, glm::vec2(100));
                            DrawInspectorTooltipIfHovered("Used on axes without Fill. Stretch anchors contribute to the preferred size.");
                        }
                    }
                    return;
                }

                const bool single = drawContext.userInterfaceDocument && drawContext.targets.size() == 1;
                Entity parent = single && drawContext.scene ? drawContext.scene->GetParentEntity(drawContext.entity) : Entity{};
                const bool editableLayout = single && parent && parent.HasComponent<RectTransformComponent>();
                DrawInspectorSectionHeader("Anchors");
                if (editableLayout)
                {
                    DrawPropertyRow("Preset", [&]()
                    {
                        auto minimum = component.AnchorMinimum;
                        auto maximum = component.AnchorMaximum;
                        bool alignPivot = false, snap = false;
                        if (DrawAnchorPresetPicker(minimum, maximum, alignPivot, snap))
                            DesignerLayout::ApplyAnchors(component, parent.GetComponent<RectTransformComponent>().ResolvedSize,
                                                         minimum, maximum, alignPivot, snap);
                    });
                }
                DrawVec2AxisControl("Anchor Minimum", component.AnchorMinimum, 0.5f);
                component.AnchorMinimum = glm::clamp(component.AnchorMinimum, glm::vec2(0.0f), glm::vec2(1.0f));
                DrawVec2AxisControl("Anchor Maximum", component.AnchorMaximum, 0.5f);
                component.AnchorMaximum = glm::clamp(component.AnchorMaximum, component.AnchorMinimum, glm::vec2(1.0f));

                DrawInspectorSectionHeader("Transform");
                DrawVec2Control("Pivot", component.Pivot, 0.01f, 0.0f, 1.0f, nullptr, true, glm::vec2(0.5f));
                component.Pivot = glm::clamp(component.Pivot, glm::vec2(0.0f), glm::vec2(1.0f));
                if (editableLayout)
                {
                    for (int axis = 0; axis < 2; ++axis)
                    {
                        auto& offset = component.AnchoredPosition[axis];
                        auto& size = component.SizeDelta[axis];
                        if (component.AnchorMinimum[axis] == component.AnchorMaximum[axis])
                        {
                            DrawFloatControl(axis ? "Position Y" : "Position X", offset, 1.0f);
                            DrawFloatControl(axis ? "Height" : "Width", size, 1.0f, 0.01f, 100000.0f,
                                             nullptr, nullptr, true, 100.0f);
                            continue;
                        }
                        const float pivot = component.Pivot[axis];
                        const float start = offset - pivot * size;
                        const float end = -offset - (1 - pivot) * size;
                        float first = start, last = end;
                        DrawFloatControl(axis ? "Bottom" : "Left", first, 1.0f);
                        DrawFloatControl(axis ? "Top" : "Right", last, 1.0f);
                        if (first != start || last != end)
                        {
                            size = -first - last;
                            offset = first + pivot * size;
                        }
                    }
                }
                else
                {
                    DrawVec2AxisControl("Anchored Position", component.AnchoredPosition, 0.0f);
                    DrawVec2Control("Size Delta", component.SizeDelta, 1.0f, 0.0f, 0.0f, nullptr, true, glm::vec2(100));
                }

                float rotationDegrees = glm::degrees(component.RotationRadians);
                DrawFloatControl("Rotation", rotationDegrees, 0.1f);
                if (rotationDegrees != glm::degrees(component.RotationRadians))
                    component.RotationRadians = glm::radians(rotationDegrees);
            },
            [&]() { drawContext.entity.RemoveComponent<RectTransformComponent>(); });
    }

    struct RectTransformComponentInspectorRegistrar
    {
        RectTransformComponentInspectorRegistrar()
        {
            ComponentInspectorRegistry::Get().RegisterComponentInspector<RectTransformComponent>(
                "RectTransformComponent", "Rect Transform", "Rect Transform", 200,
                &DrawRectTransformComponentInspectorUserInterface);
        }
    };

    static RectTransformComponentInspectorRegistrar
            s_RectTransformComponentInspectorRegistrar;
}
