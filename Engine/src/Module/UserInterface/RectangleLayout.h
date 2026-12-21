#pragma once

#include "World/Scene/Scene.h"
#include "World/Scene/Components.h"
#include <glm/gtc/matrix_transform.hpp>

namespace Himii
{
    /// 父级提供逻辑尺寸和变换，独立 Widget 编辑时无需创建临时 Canvas。
    inline Scene::ResolvedRectTransform ResolveChildRectangle(const RectTransformComponent& rectTransform,
                                                              const Scene::ResolvedRectTransform& parentResult)
    {
        Scene::ResolvedRectTransform result;
        const glm::vec2 anchorMinimum = glm::clamp(
                rectTransform.AnchorMinimum, glm::vec2(0.0f), glm::vec2(1.0f));
        const glm::vec2 anchorMaximum = glm::clamp(
                rectTransform.AnchorMaximum, anchorMinimum, glm::vec2(1.0f));
        const glm::vec2 pivot = glm::clamp(rectTransform.Pivot, glm::vec2(0.0f), glm::vec2(1.0f));

        const glm::vec2 anchorRange = anchorMaximum - anchorMinimum;
        const glm::vec2 resolvedSize =
                glm::max(parentResult.Size * anchorRange + rectTransform.SizeDelta, glm::vec2(0.01f));
        const glm::vec2 anchorReference =
                -parentResult.Size * 0.5f
                + parentResult.Size
                          * (anchorMinimum + anchorRange * pivot);
        const glm::vec2 pivotPosition = anchorReference + rectTransform.AnchoredPosition;
        const glm::vec2 rectCenter = pivotPosition + (glm::vec2(0.5f) - pivot) * resolvedSize;

        const glm::mat4 localTransform =
                glm::translate(glm::mat4(1.0f), glm::vec3(rectCenter, 0.0f))
                * glm::rotate(
                        glm::mat4(1.0f), rectTransform.RotationRadians,
                        glm::vec3(0.0f, 0.0f, 1.0f));

        result.Valid = true;
        result.Size = resolvedSize;
        result.WorldTransform = parentResult.WorldTransform * localTransform;
        rectTransform.ResolvedSize = resolvedSize;
        rectTransform.CachedWorldTransform = result.WorldTransform;
        rectTransform.WorldTransformDirty = false;
        return result;
    }
}
