#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorHeader.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"

#include "World/Scene/Components.h"
#include "InspectorControls.h"

#include <glm/gtc/constants.hpp>

namespace Himii
{
    static void DrawTransformComponentInspectorUI(ComponentInspectorDrawContext& drawContext)
    {
        if (!drawContext.entity.HasComponent<TransformComponent>())
            return;

        TransformComponent& component = drawContext.entity.GetComponent<TransformComponent>();

        const Ref<Texture2D> componentIcon = drawContext.getComponentIcon
                                                   ? drawContext.getComponentIcon("Transform")
                                                   : nullptr;

        DrawComponentInspectorHeaderUI(
            drawContext,
            "TransformComponent",
            "Transform",
            componentIcon,
            [&]()
            {
                DrawVec3Control("Position", component.Position, 0.0f);
                glm::vec3 rotationDegrees = glm::degrees(component.Rotation);
                DrawVec3Control("Rotation", rotationDegrees, 0.0f);
                for (int axis = 0; axis < 3; ++axis)
                    if (rotationDegrees[axis] != glm::degrees(component.Rotation[axis]))
                        component.Rotation[axis] = glm::radians(rotationDegrees[axis]);
                DrawVec3Control("Scale", component.Scale, 1.0f);
            },
            [&]()
            {
                drawContext.entity.RemoveComponent<TransformComponent>();
            });
    }

    struct TransformComponentInspectorDrawerRegistrar
    {
        TransformComponentInspectorDrawerRegistrar()
        {
            ComponentInspectorRegistry::Get().RegisterComponentInspector<TransformComponent>(
                "TransformComponent",
                "Transform",
                "Transform",
                0,
                &DrawTransformComponentInspectorUI);
        }
    };

    static TransformComponentInspectorDrawerRegistrar s_TransformComponentInspectorDrawerRegistrar;
} // namespace Himii

