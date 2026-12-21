#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorHeader.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"
#include "InspectorControls.h"

#include "World/Scene/Components.h"

namespace Himii
{
    static void DrawLightComponentInspectorUI(ComponentInspectorDrawContext &drawContext)
    {
        if (!drawContext.entity.HasComponent<LightComponent>())
            return;

        auto &component = drawContext.entity.GetComponent<LightComponent>();

        DrawComponentInspectorHeaderUI(
                drawContext, "LightComponent", "Light", nullptr,
                [&]()
                {
                    DrawCheckboxControl("Enabled", component.Enabled, true);

                    const char *lightTypeLabels[] = {"Directional", "Point"};
                    int lightTypeIndex = component.Type == LightType::Point ? 1 : 0;
                    DrawEnumComboControl(
                            "Type", lightTypeIndex, lightTypeLabels, 2,
                            [&](int newIndex)
                            {
                                component.Type =
                                        newIndex == 1 ? LightType::Point : LightType::Directional;
                            },
                            true, 0);
                    DrawInspectorTooltipIfHovered("Lighting uses the first enabled directional light and up to eight enabled point lights.");

                    DrawColorControl("Color", component.Color, glm::vec4(1.0f));
                    DrawFloatControl("Intensity", component.Intensity, 0.05f, 0.0f, 0.0f, nullptr, nullptr, true,
                                     1.0f);

                    if (IsInspectorPropertyMixed("Type"))
                        return;
                    if (component.Type == LightType::Point)
                    {
                        DrawFloatControl("Range", component.Range, 0.1f, 0.01f, 0.0f, nullptr, nullptr, true,
                                         10.0f);
                        DrawInspectorTooltipIfHovered("Range uses world units and ignores Transform scale.");
                    }
                    else
                    {
                        DrawCheckboxControl("Cast Shadows", component.CastShadows, true);
                        DrawFloatControl("Shadow Distance", component.ShadowDistance, 0.5f, 0.1f, 0.0f, nullptr, nullptr,
                                         true, 80.0f);

                        const char *resolutionLabels[] = {"1024", "2048", "4096"};
                        int resolutionIndex = static_cast<int>(component.ShadowMapResolution);
                        if (resolutionIndex < 0 || resolutionIndex > 2)
                        {
                            resolutionIndex = static_cast<int>(Himii::ShadowMapResolution::Pixels2048);
                            component.ShadowMapResolution = Himii::ShadowMapResolution::Pixels2048;
                        }
                        DrawEnumComboControl(
                                "Shadow Map Resolution", resolutionIndex, resolutionLabels, 3,
                                [&](int newIndex)
                                {
                                    component.ShadowMapResolution =
                                            static_cast<Himii::ShadowMapResolution>(newIndex);
                                },
                                true, static_cast<int>(Himii::ShadowMapResolution::Pixels2048));

                        DrawInspectorTooltipIfHovered("Resolution sets the shadow atlas edge length in pixels.");
                    }
                },
                [&]() { drawContext.entity.RemoveComponent<LightComponent>(); });
    }

    struct LightComponentInspectorRegistrar
    {
        LightComponentInspectorRegistrar()
        {
            ComponentInspectorRegistry::Get().RegisterComponentInspector<LightComponent>(
                    "LightComponent", "Light", "Rendering", 45, &DrawLightComponentInspectorUI);
        }
    };

    static LightComponentInspectorRegistrar s_LightComponentInspectorRegistrar;
}
