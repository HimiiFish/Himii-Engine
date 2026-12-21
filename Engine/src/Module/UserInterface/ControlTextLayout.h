#pragma once

#include "Module/UserInterface/ControlValues.h"
#include "Module/Render/Renderer/TextLayout.h"

namespace Himii
{
    /// 绘制与鼠标定位共用字形宽度和 UTF-8 字节边界。
    struct ControlTextLayout
    {
        std::vector<float> Positions{0};
        std::vector<size_t> Boundaries{0};
        size_t Caret = 0;
        size_t First = 0;
        size_t Last = 0;
        float Height;

        ControlTextLayout(const std::string& text, const Ref<Font>& font, glm::vec2 size, size_t cursor)
            : Height(std::min(18.0f, size.y * 0.54f))
        {
            const auto characters = TextShaper::DecodeUtf8(text);
            for (size_t index = 0; index < characters.size(); ++index)
            {
                const auto next = index + 1 < characters.size() ? characters[index + 1] : 0;
                Positions.push_back(Positions.back() + font->GetAdvance(characters[index], next) * Height);
                Boundaries.push_back(ControlValues::Next(text, Boundaries.back()));
                if (Boundaries.back() <= cursor)
                    Caret = index + 1;
            }
            if (cursor != std::string::npos)
                while (First < Caret && Positions[Caret] - Positions[First] > size.x - 2)
                    ++First;
            Last = First;
            while (Last < characters.size() && Positions[Last + 1] - Positions[First] <= size.x)
                ++Last;
        }

        size_t CursorAt(float position) const
        {
            for (size_t index = First; index < Last; ++index)
                if (position + Positions[First] < (Positions[index] + Positions[index + 1]) * 0.5f)
                    return Boundaries[index];
            return Boundaries[Last];
        }
    };
}
