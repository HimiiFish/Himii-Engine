#pragma once

#include "World/Scene/Scene.h"
#include "World/Scene/Components.h"
#include "Module/UserInterface/ControlValues.h"
#include <glm/gtc/matrix_transform.hpp>

namespace Himii
{
    /// 滚动内容使用独立的布局矩形，裁剪始终取可视窗口与祖先窗口的交集。
    inline Scene::ResolvedRectTransform ResolveScrollContent(const Scene::ResolvedRectTransform& viewport,
                                                              const UIScrollViewComponent& scroll)
    {
        auto bounds = viewport;
        const auto& matrix = viewport.WorldTransform;
        const auto radius = (glm::abs(glm::vec2(matrix[0])) * viewport.Size.x
                           + glm::abs(glm::vec2(matrix[1])) * viewport.Size.y) * 0.5f;
        const glm::vec2 center(matrix[3]);
        auto minimum = center - radius;
        auto maximum = center + radius;
        if (viewport.Clipped)
        {
            minimum = glm::max(minimum, glm::vec2(viewport.Clip));
            maximum = glm::min(maximum, glm::vec2(viewport.Clip.z, viewport.Clip.w));
        }
        bounds.Clip = glm::vec4(minimum, maximum);
        bounds.Clipped = true;
        bounds.Size.y = std::max(viewport.Size.y, scroll.ContentHeight);
        const float shift = ControlValues::ScrollOffset(scroll, viewport.Size.y, scroll.Offset)
                          - (bounds.Size.y - viewport.Size.y) * 0.5f;
        bounds.WorldTransform = glm::translate(matrix, glm::vec3(0, shift, 0));
        return bounds;
    }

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

        result.Clipped = parentResult.Clipped;
        result.Clip = parentResult.Clip;
        result.Valid = true;
        result.Size = resolvedSize;
        result.WorldTransform = parentResult.WorldTransform * localTransform;
        rectTransform.ResolvedSize = resolvedSize;
        rectTransform.CachedWorldTransform = result.WorldTransform;
        rectTransform.WorldTransformDirty = false;
        return result;
    }
}
