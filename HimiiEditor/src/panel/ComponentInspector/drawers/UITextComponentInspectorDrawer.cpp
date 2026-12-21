#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorHeader.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"
#include "InspectorControls.h"

#include "Module/Render/Renderer/Font.h"
#include "World/Scene/Components.h"

#include <imgui.h>

namespace Himii
{
    static void DrawUITextComponentInspectorUI(ComponentInspectorDrawContext& drawContext)
    {
        if (!drawContext.entity.HasComponent<UITextComponent>())
            return;

        auto& component = drawContext.entity.GetComponent<UITextComponent>();
        Ref<Texture2D> icon = drawContext.getComponentIcon ? drawContext.getComponentIcon("Text") : nullptr;

        DrawComponentInspectorHeaderUI(
            drawContext, "UITextComponent", "Text", icon,
            [&]()
            {
                DrawMultilineTextControl("Text", component.TextString, 3);

                DrawColorControl("Color", component.Color);
                DrawFloatControl("Font Size", component.FontSize, 1.0f, 0.0f, 0.0f, nullptr, nullptr,
                                 true, 48.0f);
                if (component.FontSize < 1.0f)
                    component.FontSize = 1.0f;
                DrawFloatControl("Kerning", component.Kerning, 0.01f);
                DrawFloatControl("Line Spacing", component.LineSpacing, 0.01f);

                if (!component.FontAsset)
                {
                    DrawActionButtonRow("Font", [&]()
                    {
                        if (ImGui::Button("Attach Default Font", ImVec2(-1.0f, 0.0f)))
                            component.FontAsset = Font::GetDefault();
                    });
                }

                {
                    static const char* horizontalAlignmentLabels[] = {"Left", "Center", "Right"};
                    int horizontalAlignmentIndex = static_cast<int>(component.HorizontalAlignment);
                    DrawEnumComboControl(
                        "Horizontal", horizontalAlignmentIndex, horizontalAlignmentLabels, 3,
                        [&](int selectedIndex)
                        {
                            component.HorizontalAlignment =
                                static_cast<TextHorizontalAlignment>(selectedIndex);
                        }, true);
                }
                {
                    static const char* verticalAlignmentLabels[] = {"Top", "Middle", "Bottom"};
                    int verticalAlignmentIndex = static_cast<int>(component.VerticalAlignment);
                    DrawEnumComboControl(
                        "Vertical", verticalAlignmentIndex, verticalAlignmentLabels, 3,
                        [&](int selectedIndex)
                        {
                            component.VerticalAlignment =
                                static_cast<TextVerticalAlignment>(selectedIndex);
                        }, true);
                }
            },
            [&]() { drawContext.entity.RemoveComponent<UITextComponent>(); });
    }

    struct UITextComponentInspectorRegistrar
    {
        UITextComponentInspectorRegistrar()
        {
            ComponentInspectorRegistry::Get().RegisterComponentInspector<UITextComponent>(
                "UITextComponent", "Text", "Text", 5, &DrawUITextComponentInspectorUI);
        }
    };

    static UITextComponentInspectorRegistrar s_UITextComponentInspectorRegistrar;
}
