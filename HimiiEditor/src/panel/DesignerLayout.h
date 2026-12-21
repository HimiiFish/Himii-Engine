#pragma once

#include "World/Scene/Components.h"

namespace Himii::DesignerLayout
{
    struct Resolution
    {
        const char* Label;
        int Width;
        int Height;
    };

    inline constexpr Resolution Presets[] = {
        {"1280 x 720", 1280, 720}, {"1920 x 1080", 1920, 1080}, {"2560 x 1440", 2560, 1440},
        {"3840 x 2160", 3840, 2160}, {"1920 x 1200", 1920, 1200}, {"3440 x 1440", 3440, 1440},
        {"5120 x 1440", 5120, 1440}, {"2048 x 1536", 2048, 1536}, {"1080 x 1920", 1080, 1920},
        {"1080 x 2400", 1080, 2400}
    };

    /// 普通切换保留原矩形，贴合时仅在拉伸轴上填满父级。
    inline void ApplyAnchors(RectTransformComponent& value, glm::vec2 parentSize,
                             glm::vec2 minimum, glm::vec2 maximum, bool alignPivot, bool snap)
    {
        const auto previousSize = glm::max(parentSize * (value.AnchorMaximum - value.AnchorMinimum)
                                           + value.SizeDelta, glm::vec2(0.01f));
        const auto center = parentSize * (value.AnchorMinimum + (value.AnchorMaximum - value.AnchorMinimum) * value.Pivot)
                          + value.AnchoredPosition + (0.5f - value.Pivot) * previousSize;
        value.AnchorMinimum = minimum;
        value.AnchorMaximum = maximum;
        if (alignPivot)
            value.Pivot = (minimum + maximum) * 0.5f;
        const auto span = maximum - minimum;
        value.SizeDelta = previousSize - parentSize * span;
        value.AnchoredPosition = center - parentSize * (minimum + span * value.Pivot)
                               - (0.5f - value.Pivot) * previousSize;
        if (snap)
        {
            for (int axis = 0; axis < 2; ++axis)
            {
                if (span[axis] > 0)
                {
                    value.SizeDelta[axis] = 0;
                    value.AnchoredPosition[axis] = 0;
                }
                else
                    value.AnchoredPosition[axis] = (value.Pivot[axis] - minimum[axis]) * previousSize[axis];
            }
        }
        value.WorldTransformDirty = true;
    }
}
