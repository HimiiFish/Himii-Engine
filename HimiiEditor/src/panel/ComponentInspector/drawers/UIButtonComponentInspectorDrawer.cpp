#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorHeader.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"
#include "InspectorControls.h"

#include "World/Scene/Components.h"

namespace Himii
{
    static void DrawUIButtonComponentInspectorUI(ComponentInspectorDrawContext& drawContext)
    {
        if (!drawContext.entity.HasComponent<UIButtonComponent>())
            return;

        auto& component = drawContext.entity.GetComponent<UIButtonComponent>();
        Ref<Texture2D> icon = drawContext.getComponentIcon ? drawContext.getComponentIcon("Button") : nullptr;

        DrawComponentInspectorHeaderUI(
            drawContext, "UIButtonComponent", "Button", icon,
            [&]()
            {
                DrawCheckboxControl("Interactable", component.Interactable, true);

                DrawColorControl("Normal", component.Colors.NormalColor, UIButtonColorBlock{}.NormalColor);
                DrawColorControl("Highlighted", component.Colors.HighlightedColor, UIButtonColorBlock{}.HighlightedColor);
                DrawColorControl("Pressed", component.Colors.PressedColor, UIButtonColorBlock{}.PressedColor);
                DrawColorControl("Disabled", component.Colors.DisabledColor, UIButtonColorBlock{}.DisabledColor);

                if (!drawContext.entity.HasComponent<UIImageComponent>())
                {
                    DrawReadOnlyTextControl(
                        "Image", "None (invisible hit area)",
                        "未挂 Image 时，Button 仅作为透明点击区域，类似 UE 无刷按钮。");
                }
            },
            [&]() { drawContext.entity.RemoveComponent<UIButtonComponent>(); });
    }

    struct UIButtonComponentInspectorRegistrar
    {
        UIButtonComponentInspectorRegistrar()
        {
            ComponentInspectorRegistry::Get().RegisterComponentInspector<UIButtonComponent>(
                "UIButtonComponent", "Button", "Button", 6, &DrawUIButtonComponentInspectorUI);
        }
    };

    static UIButtonComponentInspectorRegistrar s_UIButtonComponentInspectorRegistrar;
}
