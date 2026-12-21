#include "Hepch.h"
#include "Module/UserInterface/ControlTextLayout.h"
#include "EngineCore/Core/KeyCodes.h"
#include "EngineCore/Events/KeyEvent.h"
#include "EngineCore/Events/MouseEvent.h"
#include "Module/Script/ScriptEngine.h"

namespace Himii
{
    namespace
    {
        std::string EncodeCharacter(int character)
        {
            if (character < 32 || character > 0x10ffff || (character >= 0xd800 && character <= 0xdfff))
                return {};
            if (character < 128)
                return std::string(1, static_cast<char>(character));
            const int count = character < 0x800 ? 2 : character < 0x10000 ? 3 : 4;
            std::string result(count, '\0');
            for (int index = count - 1; index > 0; --index)
            {
                result[index] = static_cast<char>(0x80 | (character & 63));
                character >>= 6;
            }
            result[0] = static_cast<char>((count == 2 ? 0xc0 : count == 3 ? 0xe0 : 0xf0) | character);
            return result;
        }

        void EditText(UIInputFieldComponent& field, size_t& cursor, int event)
        {
            auto& text = field.Text;
            cursor = std::min(cursor, text.size());
            while (cursor && cursor < text.size() && (text[cursor] & 0xc0) == 0x80)
                --cursor;
            const size_t previous = ControlValues::Previous(text, cursor);
            const size_t next = ControlValues::Next(text, cursor);
            switch (event)
            {
                case -Key::Left: cursor = previous; break;
                case -Key::Right: cursor = next; break;
                case -Key::Home: cursor = 0; break;
                case -Key::End: cursor = text.size(); break;
                case -Key::Backspace:
                    text.erase(previous, cursor - previous);
                    cursor = previous;
                    break;
                case -Key::Delete: text.erase(cursor, next - cursor); break;
                default:
                {
                    const auto character = EncodeCharacter(event);
                    if (field.CharacterLimit > 0 && std::count_if(text.begin(), text.end(),
                        [](unsigned char value) { return (value & 0xc0) != 0x80; }) >= field.CharacterLimit)
                        return;
                    text.insert(cursor, character);
                    cursor += character.size();
                }
            }
        }
    }

    bool Scene::QueueUserInterfaceEvent(Event& event)
    {
        if (event.GetEventType() == EventType::MouseScrolled)
        {
            m_ScrollWheel += static_cast<MouseScrolledEvent&>(event).GetYOffset();
            return m_UserInterfacePointerHandled;
        }
        const auto focus = GetEntityByUUID(m_FocusedControl);
        if (!focus)
            return false;
        // 正数为 Unicode 码点，负数为编辑键，保留同一帧内的事件顺序。
        if (event.GetEventType() == EventType::KeyTyped && focus.HasComponent<UIInputFieldComponent>())
        {
            m_TextEvents.push_back(static_cast<KeyTypedEvent&>(event).GetKeyCode());
            return true;
        }
        if (event.GetEventType() != EventType::KeyPressed)
            return false;
        const int key = static_cast<KeyPressedEvent&>(event).GetKeyCode();
        if (key == Key::Escape || key == Key::Enter || key == Key::Tab || key == Key::Left || key == Key::Right
            || key == Key::Home || key == Key::End || key == Key::Delete || key == Key::Backspace
            || key == Key::Up || key == Key::Down)
            m_TextEvents.push_back(-key);
        return focus.HasComponent<UIInputFieldComponent>() || key == Key::Escape || key == Key::Enter
            || key == Key::Up || key == Key::Down;
    }

    void Scene::ProcessControlInput(Entity hit, float width, float height)
    {
        const auto& input = m_UserInterfacePointerInput;
        const auto visible = [&](Entity target)
        {
            if (!ControlValues::IsInteractive(target))
                return false;
            const auto found = m_ScreenEntities.find(target.GetUUID());
            const auto screens = VisibleScreens();
            for (auto iterator = screens.rbegin(); iterator != screens.rend(); ++iterator)
            {
                if (found != m_ScreenEntities.end() && found->second == iterator->Root)
                    return true;
                if (iterator->Modal)
                    return false;
            }
            return found == m_ScreenEntities.end() && CanvasFor(target);
        };
        const auto matrixFor = [&](Entity target)
        {
            return ScreenMatrixFor(CanvasFor(target), width, height)
                 * ResolveRectTransform(target, width, height).WorldTransform;
        };
        const auto localPoint = [&](Entity target)
        {
            return glm::vec2(glm::inverse(matrixFor(target)) * glm::vec4(input.PositionInTargetPixels, 0, 1));
        };
        Entity focus = GetEntityByUUID(m_FocusedControl);
        if (!visible(focus))
        {
            m_FocusedControl = 0;
            focus = {};
        }
        if (focus && focus.HasComponent<UIDropdownComponent>())
        {
            auto& dropdown = focus.GetComponent<UIDropdownComponent>();
            const auto options = ControlValues::Options(dropdown);
            const int count = static_cast<int>(options.size());
            const auto bounds = ResolveRectTransform(focus, width, height);
            const auto matrix = matrixFor(focus);
            const auto popup = ControlValues::PopupLayout(count, matrix[3].y,
                glm::length(glm::vec2(matrix[1])) * bounds.Size.y, height);
            m_FirstOption = std::clamp(m_FirstOption - static_cast<int>(std::round(m_ScrollWheel)),
                                       0, count - popup.Rows);
            const auto local = localPoint(focus);
            const int row = static_cast<int>(std::floor(popup.Direction * local.y / bounds.Size.y - 0.5f));
            const bool inside = input.HasPosition && std::abs(local.x) <= bounds.Size.x * 0.5f
                             && row >= 0 && row < popup.Rows;
            bool select = input.PrimaryButtonPressedThisFrame && inside;
            if (select)
                m_HighlightedOption = m_FirstOption + row;
            for (int event : m_TextEvents)
            {
                if (event == -Key::Escape || event == -Key::Tab)
                    m_FocusedControl = 0;
                if (event == -Key::Enter)
                    select = true;
                if (event == -Key::Down || event == -Key::Up)
                {
                    m_HighlightedOption += (event == -Key::Down ? -1 : 1) * static_cast<int>(popup.Direction);
                    m_HighlightedOption = std::clamp(m_HighlightedOption, 0, std::max(0, count - 1));
                    if (popup.Rows)
                        m_FirstOption = std::clamp(m_FirstOption, m_HighlightedOption - popup.Rows + 1, m_HighlightedOption);
                }
            }
            m_UserInterfacePointerHandled = true;
            if (select || input.PrimaryButtonPressedThisFrame)
                m_FocusedControl = 0;
            if (select && count)
            {
                const int next = std::clamp(m_HighlightedOption, 0, count - 1);
                if (next != dropdown.SelectedIndex)
                {
                    dropdown.SelectedIndex = next;
                    ScriptEngine::InvokeControlChanged(focus.GetUUID());
                }
            }
            return;
        }
        if (input.PrimaryButtonPressedThisFrame)
        {
            m_FocusedControl = m_DraggedControl = 0;
            if (hit && hit.HasComponent<UIInputFieldComponent>())
            {
                m_FocusedControl = hit.GetUUID();
                const auto& text = hit.GetComponent<UIInputFieldComponent>().Text;
                const auto size = ResolveRectTransform(hit, width, height).Size;
                if (const auto font = Font::GetDefault())
                {
                    const ControlTextLayout line(text, font, {size.x - 20, size.y},
                                                 focus == hit ? m_TextCursor : std::string::npos);
                    m_TextCursor = line.CursorAt(localPoint(hit).x + size.x * 0.5f - 10);
                }
                else
                    m_TextCursor = text.size();
            }
            else if (hit && hit.HasComponent<UIDropdownComponent>())
            {
                const auto& dropdown = hit.GetComponent<UIDropdownComponent>();
                m_FocusedControl = hit.GetUUID();
                m_HighlightedOption = ControlValues::Selection(dropdown, dropdown.SelectedIndex);
                m_FirstOption = m_HighlightedOption;
            }
            else if (hit && !hit.HasComponent<UIButtonComponent>())
            {
                m_DraggedControl = hit.GetUUID();
                if (hit.HasComponent<UIScrollViewComponent>())
                {
                    const auto& scroll = hit.GetComponent<UIScrollViewComponent>();
                    const auto size = ResolveRectTransform(hit, width, height).Size;
                    const auto point = localPoint(hit);
                    m_DraggingScrollbar = point.x > size.x * 0.5f - 9 && scroll.ContentHeight > size.y;
                    const float offset = ControlValues::ScrollOffset(scroll, size.y, scroll.Offset);
                    m_ScrollGrabPosition = m_DraggingScrollbar
                        ? point.y + offset * size.y / scroll.ContentHeight : point.y - offset;
                }
            }
        }
        focus = GetEntityByUUID(m_FocusedControl);
        if (focus && focus.HasComponent<UIInputFieldComponent>() && !m_TextEvents.empty())
        {
            auto& field = focus.GetComponent<UIInputFieldComponent>();
            const auto before = field.Text;
            for (int event : m_TextEvents)
            {
                if (event == -Key::Escape || event == -Key::Tab || event == -Key::Enter)
                {
                    m_FocusedControl = 0;
                    break;
                }
                EditText(field, m_TextCursor, event);
            }
            if (before != field.Text)
            {
                ScriptEngine::InvokeControlChanged(focus.GetUUID());
                return;
            }
        }
        Entity dragged = GetEntityByUUID(m_DraggedControl);
        if (!visible(dragged))
            dragged = {};
        if (!input.PrimaryButtonHeld || !dragged)
            m_DraggedControl = 0;
        if (dragged && input.HasPosition)
        {
            m_UserInterfacePointerHandled = true;
            if (dragged.HasComponent<UIToggleComponent>() && input.PrimaryButtonReleasedThisFrame && dragged == hit)
            {
                auto& toggle = dragged.GetComponent<UIToggleComponent>();
                toggle.IsOn = !toggle.IsOn;
                ScriptEngine::InvokeControlChanged(dragged.GetUUID());
                return;
            }
            if (dragged.HasComponent<UISliderComponent>())
            {
                auto& slider = dragged.GetComponent<UISliderComponent>();
                const int axis = slider.Vertical ? 1 : 0;
                const auto size = ResolveRectTransform(dragged, width, height).Size;
                const float length = std::max(0.01f, size[axis] - std::min({size.x, size.y, 16.0f}));
                const float ratio = std::clamp(localPoint(dragged)[axis] / length + 0.5f, 0.0f, 1.0f);
                const float value = ControlValues::SliderValue(slider, glm::mix(slider.Minimum, slider.Maximum, ratio));
                if (value != slider.Value)
                {
                    slider.Value = value;
                    ScriptEngine::InvokeControlChanged(dragged.GetUUID());
                }
                return;
            }
        }
        const bool dragging = dragged && dragged.HasComponent<UIScrollViewComponent>() && input.HasPosition;
        if (!dragging && m_ScrollWheel == 0)
            return;
        for (Entity view = dragging ? dragged : hit; view; view = GetParentEntity(view))
        {
            if (!view.HasComponent<UIScrollViewComponent>())
                continue;
            auto& scroll = view.GetComponent<UIScrollViewComponent>();
            if (!scroll.Interactable)
                continue;
            const auto bounds = ResolveRectTransform(view, width, height);
            float position = scroll.Offset - m_ScrollWheel * scroll.ScrollSpeed;
            if (dragging)
            {
                position = localPoint(view).y - m_ScrollGrabPosition;
                if (m_DraggingScrollbar)
                    position *= -scroll.ContentHeight / bounds.Size.y;
            }
            const float next = ControlValues::ScrollOffset(scroll, bounds.Size.y, position);
            if (next != scroll.Offset)
            {
                scroll.Offset = next;
                ScriptEngine::InvokeControlChanged(view.GetUUID());
                return;
            }
            if (dragging)
                return;
        }
    }
}
