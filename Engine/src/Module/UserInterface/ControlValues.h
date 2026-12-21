#pragma once

#include "World/Scene/Entity.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Himii::ControlValues
{
    /// 使用完整的 UTF-8 字符边界移动光标和限制长度。
    inline size_t Next(const std::string& text, size_t cursor)
    {
        if (cursor >= text.size())
            return text.size();
        do { ++cursor; } while (cursor < text.size() && (text[cursor] & 0xc0) == 0x80);
        return cursor;
    }

    inline size_t Previous(const std::string& text, size_t cursor)
    {
        if (!cursor)
            return 0;
        do { --cursor; } while (cursor && (text[cursor] & 0xc0) == 0x80);
        return cursor;
    }

    inline void Limit(UIInputFieldComponent& input)
    {
        auto& text = input.Text;
        text.erase(std::remove_if(text.begin(), text.end(), [](char value)
            { return value == '\n' || value == '\r'; }), text.end());
        if (input.CharacterLimit <= 0)
            return;
        size_t cursor = 0;
        for (int index = 0; index < input.CharacterLimit && cursor < text.size(); ++index)
            cursor = Next(text, cursor);
        text.resize(cursor);
    }

    inline std::vector<std::string> Options(const UIDropdownComponent& dropdown)
    {
        std::vector<std::string> options;
        for (size_t start = 0; start < dropdown.Options.size();)
        {
            const auto end = dropdown.Options.find('\n', start);
            auto option = dropdown.Options.substr(start, end - start);
            if (!option.empty() && option.back() == '\r')
                option.pop_back();
            options.push_back(std::move(option));
            if (end == std::string::npos)
                break;
            start = end + 1;
        }
        return options;
    }

    inline int Selection(const UIDropdownComponent& dropdown, int index)
    {
        return std::clamp(index, 0, std::max(0, static_cast<int>(Options(dropdown).size()) - 1));
    }

    inline float SliderValue(const UISliderComponent& slider, float value)
    {
        const auto range = std::minmax(slider.Minimum, slider.Maximum);
        if (slider.WholeNumbers && std::ceil(range.first) <= std::floor(range.second))
            return std::clamp(std::round(value), std::ceil(range.first), std::floor(range.second));
        return std::clamp(value, range.first, range.second);
    }

    /// 弹出列表最多展示六行，优先向下，在下方空间不足时向上展开。
    struct Popup
    {
        int Rows;
        float Direction;
    };

    inline Popup PopupLayout(int count, float center, float rowHeight, float targetHeight)
    {
        const float below = center - rowHeight * 0.5f;
        const float above = targetHeight - center - rowHeight * 0.5f;
        const int desired = std::min(6, count);
        const bool upward = below < desired * rowHeight && above > below;
        const int capacity = static_cast<int>(std::max(0.0f, upward ? above : below) / std::max(rowHeight, 0.01f));
        return {std::min(desired, std::max(1, capacity)), upward ? 1.0f : -1.0f};
    }

    inline bool IsInteractive(Entity entity)
    {
        if (!entity)
            return false;
        if (entity.HasComponent<UIButtonComponent>())
            return entity.GetComponent<UIButtonComponent>().Interactable;
        if (entity.HasComponent<UIToggleComponent>())
            return entity.GetComponent<UIToggleComponent>().Interactable;
        if (entity.HasComponent<UISliderComponent>())
            return entity.GetComponent<UISliderComponent>().Interactable;
        if (entity.HasComponent<UIInputFieldComponent>())
            return entity.GetComponent<UIInputFieldComponent>().Interactable;
        if (entity.HasComponent<UIDropdownComponent>())
            return entity.GetComponent<UIDropdownComponent>().Interactable;
        if (entity.HasComponent<UIScrollViewComponent>())
            return entity.GetComponent<UIScrollViewComponent>().Interactable;
        return false;
    }

    inline float ScrollOffset(const UIScrollViewComponent& scroll, float height, float value)
    {
        return std::clamp(value, 0.0f, std::max(0.0f, scroll.ContentHeight - height));
    }
}
