#include "World/Scene/Scene.h"
#include "Module/UserInterface/RectangleLayout.h"
#include "Module/UserInterface/ControlValues.h"
#include "Module/UserInterface/UserInterfaceAsset.h"
#include "World/Scene/Entity.h"
#include "Hepch.h"
#include "World/Scene/Components.h"
#include "World/Scene/SceneInternal.h"
#include "Module/Render/Renderer/Renderer2D.h"
#include "Module/Render/RHI/RenderCommand.h"
#include "Module/Render/Renderer/Font.h"
#include "Module/UserInterface/ControlTextLayout.h"
#include "Module/Script/ScriptEngine.h"
#include "EngineCore/Core/Log.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

namespace Himii
{
    void Scene::SetUserInterfacePointerInput(const UserInterfacePointerFrameInput &input)
    {
        m_UserInterfacePointerInput = input;
    }

    void Scene::ClearUserInterfacePointerTransientState()
    {
        auto buttonView = m_Registry.view<UIButtonComponent>();
        for (entt::entity entityHandle : buttonView)
        {
            auto& button = buttonView.get<UIButtonComponent>(entityHandle);
            button.WasClickedThisFrame = false;
        }
    }

    bool Scene::IsPointInsideResolvedRect(
            const ResolvedRectTransform &resolvedRectTransform,
            const glm::mat4 &designToTargetMatrix,
            const glm::vec2 &pointerInTargetPixels) const
    {
        if (!resolvedRectTransform.Valid)
            return false;

        if (resolvedRectTransform.Clipped)
        {
            const glm::vec2 point(glm::inverse(designToTargetMatrix) * glm::vec4(pointerInTargetPixels, 0, 1));
            const auto clip = resolvedRectTransform.Clip;
            if (point.x < clip.x || point.y < clip.y || point.x >= clip.z || point.y >= clip.w)
                return false;
        }
        const glm::mat4 drawTransform = designToTargetMatrix
                * resolvedRectTransform.WorldTransform
                * glm::scale(glm::mat4(1.0f), glm::vec3(resolvedRectTransform.Size, 1.0f));
        const glm::mat4 inverseDrawTransform = glm::inverse(drawTransform);
        const glm::vec4 localPoint = inverseDrawTransform
                * glm::vec4(pointerInTargetPixels.x, pointerInTargetPixels.y, 0.0f, 1.0f);
        return std::abs(localPoint.x) <= 0.5f && std::abs(localPoint.y) <= 0.5f;
    }

    Entity Scene::HitTestUserInterfaceControl(Entity canvasEntity,
            float targetWidth, float targetHeight, const glm::vec2 &pointerInTargetPixels) const
    {
        if (!canvasEntity)
            return {};

        const glm::mat4 designToTargetMatrix = ScreenMatrixFor(canvasEntity, targetWidth, targetHeight);
        Entity hit;
        const auto visit = [&](auto&& recurse, Entity parent, const ResolvedRectTransform& bounds) -> void
        {
            for (const auto& child : ResolveLayoutChildren(parent, bounds))
            {
                Entity entity = GetEntityByUUID(child.Identifier);
                if (ControlValues::IsInteractive(entity)
                    && IsPointInsideResolvedRect(child.Bounds, designToTargetMatrix, pointerInTargetPixels))
                    hit = entity;
                recurse(recurse, entity, child.Bounds);
            }
        };
        visit(visit, canvasEntity, ResolveRectTransform(canvasEntity, targetWidth, targetHeight));
        return hit;
    }

    void Scene::ProcessUserInterfacePointer()
    {
        UpdateScreens();
        m_UserInterfacePointerHandled = false;
        ClearUserInterfacePointerTransientState();

        const float targetWidth = static_cast<float>(m_ViewportWidth);
        const float targetHeight = static_cast<float>(m_ViewportHeight);

        if (!m_UserInterfacePointerInput.Enabled || targetWidth <= 0.0f || targetHeight <= 0.0f)
        {
            m_FocusedControl = m_DraggedControl = 0;
            m_ScrollWheel = 0;
            m_TextEvents.clear();
            if (m_UserInterfaceHoverEntityIdentifier != 0)
            {
                Entity previousHover = GetEntityByUUID(m_UserInterfaceHoverEntityIdentifier);
                if (previousHover && previousHover.HasComponent<UIButtonComponent>())
                {
                    previousHover.GetComponent<UIButtonComponent>().IsPointerInside = false;
                    ScriptEngine::OnPointerEvent(previousHover, ScriptEngine::ScriptPointerEventType::Exit);
                }
                m_UserInterfaceHoverEntityIdentifier = 0;
            }
            if (m_UserInterfacePressedEntityIdentifier != 0)
            {
                Entity previousPressed = GetEntityByUUID(m_UserInterfacePressedEntityIdentifier);
                if (previousPressed && previousPressed.HasComponent<UIButtonComponent>())
                {
                    previousPressed.GetComponent<UIButtonComponent>().IsPressed = false;
                    ScriptEngine::OnPointerEvent(previousPressed, ScriptEngine::ScriptPointerEventType::Up);
                }
                m_UserInterfacePressedEntityIdentifier = 0;
            }
            return;
        }

        Entity hitEntity{};
        if (m_UserInterfacePointerInput.HasPosition)
        {
            const auto screens = VisibleScreens();
            for (auto iterator = screens.rbegin(); iterator != screens.rend(); ++iterator)
            {
                hitEntity = HitTestUserInterfaceControl(GetEntityByUUID(iterator->Root), targetWidth, targetHeight, m_UserInterfacePointerInput.PositionInTargetPixels);
                if (hitEntity || iterator->Modal)
                {
                    m_UserInterfacePointerHandled = true;
                    break;
                }
            }
            if (!m_UserInterfacePointerHandled)
                hitEntity = HitTestUserInterfaceControl(FindCanvasEntity(), targetWidth, targetHeight, m_UserInterfacePointerInput.PositionInTargetPixels);
        }

        const Entity focus = GetEntityByUUID(m_FocusedControl);
        const bool popupOpen = focus && focus.HasComponent<UIDropdownComponent>();
        const UUID target = hitEntity ? hitEntity.GetUUID() : UUID(0);
        ProcessControlInput(hitEntity, targetWidth, targetHeight);
        hitEntity = popupOpen ? Entity{} : GetEntityByUUID(target);
        m_TextEvents.clear();
        m_ScrollWheel = 0;
        const UUID hitIdentifier = hitEntity ? hitEntity.GetUUID() : UUID(0);
        if (hitEntity)
            m_UserInterfacePointerHandled = true;

        // Hover enter/exit
        if (hitIdentifier != m_UserInterfaceHoverEntityIdentifier)
        {
            if (m_UserInterfaceHoverEntityIdentifier != 0)
            {
                Entity previousHover = GetEntityByUUID(m_UserInterfaceHoverEntityIdentifier);
                if (previousHover && previousHover.HasComponent<UIButtonComponent>())
                {
                    previousHover.GetComponent<UIButtonComponent>().IsPointerInside = false;
                    ScriptEngine::OnPointerEvent(previousHover, ScriptEngine::ScriptPointerEventType::Exit);
                }
            }
            m_UserInterfaceHoverEntityIdentifier = hitIdentifier;
            if (hitEntity && hitEntity.HasComponent<UIButtonComponent>())
            {
                hitEntity.GetComponent<UIButtonComponent>().IsPointerInside = true;
                ScriptEngine::OnPointerEvent(hitEntity, ScriptEngine::ScriptPointerEventType::Enter);
            }
        }
        else if (hitEntity && hitEntity.HasComponent<UIButtonComponent>())
        {
            hitEntity.GetComponent<UIButtonComponent>().IsPointerInside = true;
        }

        // 模态窗口出现或原界面隐藏时取消按下状态，避免释放事件穿过弹窗。
        if (m_UserInterfacePressedEntityIdentifier != 0)
        {
            const auto found = m_ScreenEntities.find(m_UserInterfacePressedEntityIdentifier);
            const auto screens = VisibleScreens();
            bool blocked = found != m_ScreenEntities.end();
            for (auto iterator = screens.rbegin(); iterator != screens.rend(); ++iterator)
            {
                if (found != m_ScreenEntities.end() && iterator->Root == found->second)
                {
                    blocked = false;
                    break;
                }
                if (iterator->Modal)
                {
                    blocked = true;
                    break;
                }
            }
            if (blocked)
            {
                Entity pressed = GetEntityByUUID(m_UserInterfacePressedEntityIdentifier);
                if (pressed && pressed.HasComponent<UIButtonComponent>())
                    pressed.GetComponent<UIButtonComponent>().IsPressed = false;
                m_UserInterfacePressedEntityIdentifier = 0;
            }
        }
        if (m_UserInterfacePressedEntityIdentifier != 0)
        {
            Entity pressedEntity = GetEntityByUUID(m_UserInterfacePressedEntityIdentifier);
            if (pressedEntity && pressedEntity.HasComponent<UIButtonComponent>())
                pressedEntity.GetComponent<UIButtonComponent>().IsPressed = true;
        }

        if (m_UserInterfacePointerInput.PrimaryButtonPressedThisFrame && hitEntity
            && hitEntity.HasComponent<UIButtonComponent>())
        {
            m_UserInterfacePressedEntityIdentifier = hitIdentifier;
            hitEntity.GetComponent<UIButtonComponent>().IsPressed = true;
            ScriptEngine::OnPointerEvent(hitEntity, ScriptEngine::ScriptPointerEventType::Down);
        }

        if (m_UserInterfacePointerInput.PrimaryButtonReleasedThisFrame)
        {
            Entity pressedEntity = GetEntityByUUID(m_UserInterfacePressedEntityIdentifier);
            if (pressedEntity && pressedEntity.HasComponent<UIButtonComponent>())
            {
                auto& pressedButton = pressedEntity.GetComponent<UIButtonComponent>();
                pressedButton.IsPressed = false;
                ScriptEngine::OnPointerEvent(pressedEntity, ScriptEngine::ScriptPointerEventType::Up);
                if (hitIdentifier == m_UserInterfacePressedEntityIdentifier)
                {
                    pressedButton.WasClickedThisFrame = true;
                    ScriptEngine::OnPointerEvent(pressedEntity, ScriptEngine::ScriptPointerEventType::Click);
                    ScriptEngine::InvokeButtonOnClick(pressedEntity.GetUUID());
                }
            }
            m_UserInterfacePressedEntityIdentifier = 0;
        }
    }

    void Scene::RenderUI(Entity canvasEntity, float viewportWidth, float viewportHeight)
    {
        if (viewportWidth == 0.0f || viewportHeight == 0.0f)
            return;

        if (!canvasEntity)
            return;

        const glm::mat4 projection = glm::ortho(0.0f, viewportWidth, 0.0f, viewportHeight, -1.0f, 1.0f);
        const glm::mat4 view = glm::mat4(1.0f);
        const glm::mat4 canvasToScreen = ScreenMatrixFor(canvasEntity, viewportWidth, viewportHeight);

        RenderCommand::SetDepthTest(false);
        Renderer2D::BeginScene(projection, view);
        RenderUIElements(canvasEntity, canvasToScreen, viewportWidth, viewportHeight);
        Renderer2D::EndScene();
        RenderCommand::SetDepthTest(true);
    }

    void Scene::RenderGameUserInterface(uint32_t targetWidth, uint32_t targetHeight)
    {
        Entity sceneCanvas = FindCanvasEntity();
        if (sceneCanvas || m_RuntimeScreens)
            PrepareUserInterfaceFonts();
        RenderUI(sceneCanvas, static_cast<float>(targetWidth), static_cast<float>(targetHeight));
        if (m_RuntimeScreens)
        {
            RenderScreens(targetWidth, targetHeight);
            return;
        }

        // Game 编辑预览使用独立实体树，不向编辑场景写入实例，也不执行脚本。
        std::vector<uint64_t> settings;
        for (auto handle : m_Registry.view<UserInterfaceScreenComponent>())
        {
            const auto& screen = m_Registry.get<UserInterfaceScreenComponent>(handle);
            settings.insert(settings.end(), {m_Registry.get<IDComponent>(handle).ID, screen.Screen,
                static_cast<uint64_t>(screen.SortOrder), screen.Visible, screen.Modal});
        }
        if (settings.empty())
        {
            m_ScreenPreview.reset();
            return;
        }
        settings.push_back(UserInterfaceAsset::Revision());
        if (!m_ScreenPreview || m_PreviewSettings != settings)
        {
            m_ScreenPreview = CreateRef<Scene>();
            m_PreviewSettings = settings;
            for (auto handle : m_Registry.view<UserInterfaceScreenComponent>())
            {
                const auto& screen = m_Registry.get<UserInterfaceScreenComponent>(handle);
                auto copy = m_ScreenPreview->CreateEntityWithUUID(m_Registry.get<IDComponent>(handle).ID, "Screen");
                copy.AddComponent<UserInterfaceScreenComponent>(screen);
            }
            m_ScreenPreview->MountScreens();
        }
        m_ScreenPreview->PrepareUserInterfaceFonts();
        m_ScreenPreview->RenderScreens(targetWidth, targetHeight);
    }

    static std::string ControlText(Entity entity)
    {
        if (entity.HasComponent<UIToggleComponent>())
            return entity.GetComponent<UIToggleComponent>().Label;
        if (entity.HasComponent<UIInputFieldComponent>())
        {
            const auto& field = entity.GetComponent<UIInputFieldComponent>();
            return field.Text.empty() ? field.Placeholder : field.Text;
        }
        if (entity.HasComponent<UIDropdownComponent>())
            return entity.GetComponent<UIDropdownComponent>().Options;
        return {};
    }

    void Scene::PrepareUserInterfaceFonts()
    {
        struct FontTextCollection
        {
            Ref<Font> FontAsset;
            std::string CombinedText;
        };

        std::unordered_map<Font*, FontTextCollection> textByFont;
        auto textView = m_Registry.view<RectTransformComponent, UITextComponent>();
        for (entt::entity entityHandle : textView)
        {
            Entity entity{entityHandle, this};
            if (!IsEntityUnderCanvas(entity))
                continue;
            const auto& text = entity.GetComponent<UITextComponent>();
            Ref<Font> fontAsset = text.FontAsset ? text.FontAsset : Font::GetDefault();
            if (!fontAsset)
                continue;

            FontTextCollection& collection = textByFont[fontAsset.get()];
            collection.FontAsset = fontAsset;
            collection.CombinedText += text.TextString;
        }

        std::string controls;
        for (auto handle : m_Registry.view<RectTransformComponent>())
            controls += ControlText(Entity(handle, this));
        if (!controls.empty())
            if (auto font = Font::GetDefault())
            {
                auto& collection = textByFont[font.get()];
                collection.FontAsset = font;
                collection.CombinedText += controls;
            }
        for (auto& [fontPointer, collection] : textByFont)
        {
            (void)fontPointer;
            collection.FontAsset->EnsureGlyphsForText(collection.CombinedText);
        }
    }

    namespace
    {
        enum class UserInterfacePrimitiveType
        {
            None = 0,
            Image,
            Text
        };

        struct ClipState
        {
            bool Enabled = false;
            glm::ivec4 Pixels{0};

            void Apply(const Scene::ResolvedRectTransform& bounds, const glm::mat4& matrix, glm::vec2 ratio)
            {
                if (!bounds.Clipped)
                {
                    Clear();
                    return;
                }
                const auto area = bounds.Clip;
                const glm::vec2 first = glm::vec2(matrix * glm::vec4(area.x, area.y, 0, 1)) * ratio;
                const glm::vec2 last = glm::vec2(matrix * glm::vec4(area.z, area.w, 0, 1)) * ratio;
                const glm::ivec4 pixels(glm::round(first), glm::max(glm::round(last) - glm::round(first), glm::vec2(0)));
                if (Enabled && Pixels == pixels)
                    return;
                Renderer2D::FlushCurrentBatch();
                RenderCommand::SetScissor(true, pixels.x, pixels.y, pixels.z, pixels.w);
                Pixels = pixels;
                Enabled = true;
            }

            void Clear()
            {
                if (!Enabled)
                    return;
                Renderer2D::FlushCurrentBatch();
                RenderCommand::SetScissor(false);
                Enabled = false;
            }
        };

        struct ControlPainter
        {
            glm::mat4 Matrix;
            glm::vec2 Size;
            UserInterfacePrimitiveType& Previous;
            float Opacity;
            const glm::vec4 Background{0.105f, 0.125f, 0.16f, 0.96f};
            const glm::vec4 Foreground{0.94f, 0.96f, 1, 1};

            void Switch(UserInterfacePrimitiveType next)
            {
                if (Previous != next && Previous != UserInterfacePrimitiveType::None)
                    Renderer2D::FlushCurrentBatch();
                Previous = next;
            }

            void Box(glm::vec2 center, glm::vec2 size, glm::vec4 color, float angle = 0)
            {
                if (size.x <= 0 || size.y <= 0)
                    return;
                Switch(UserInterfacePrimitiveType::Image);
                color.a *= Opacity;
                auto transform = glm::translate(Matrix, glm::vec3(center, 0));
                if (angle != 0)
                    transform = glm::rotate(transform, angle, glm::vec3(0, 0, 1));
                Renderer2D::DrawQuad(glm::scale(transform, glm::vec3(size, 1)), color);
            }

            void Label(const std::string& text, float left, float right, glm::vec4 color,
                       size_t cursor = std::string::npos)
            {
                const auto font = Font::GetDefault();
                const float width = Size.x - left - right;
                if (!font || width < 2)
                    return;
                const ControlTextLayout line(text, font, {width, Size.y}, cursor);
                const float start = left - Size.x * 0.5f;
                if (cursor != std::string::npos)
                    Box({start + line.Positions[line.Caret] - line.Positions[line.First], 0}, {1.5f, line.Height * 1.2f}, Foreground);
                if (line.First == line.Last)
                    return;
                Switch(UserInterfacePrimitiveType::Text);
                TextLayoutSettings settings;
                settings.RectangleSize = {width + 0.01f, Size.y};
                settings.FontSize = line.Height;
                settings.HorizontalAlignment = TextHorizontalAlignment::Left;
                settings.VerticalAlignment = TextVerticalAlignment::Middle;
                color.a *= Opacity;
                Renderer2D::DrawStringInRectangle(text.substr(line.Boundaries[line.First], line.Boundaries[line.Last] - line.Boundaries[line.First]),
                    font, glm::translate(Matrix, glm::vec3(start + width * 0.5f, 0, 0)), settings, color, -1);
            }

            void Draw(Entity entity, bool focused, size_t cursor)
            {
                if (entity.HasComponent<UIToggleComponent>())
                {
                    const auto& toggle = entity.GetComponent<UIToggleComponent>();
                    const float side = std::min({Size.x, Size.y, 24.0f});
                    const glm::vec2 center((side - Size.x) * 0.5f, 0);
                    Box(center, glm::vec2(side), toggle.IsOn ? toggle.Accent : Background);
                    if (toggle.IsOn)
                    {
                        Box(center + glm::vec2(-0.15f, -0.06f) * side, glm::vec2(0.34f, 0.10f) * side, Foreground, -0.78f);
                        Box(center + glm::vec2(0.10f, 0.04f) * side, glm::vec2(0.59f, 0.10f) * side, Foreground, 0.84f);
                    }
                    Label(toggle.Label, side + 8, 0, Foreground);
                }
                else if (entity.HasComponent<UISliderComponent>())
                {
                    const auto& slider = entity.GetComponent<UISliderComponent>();
                    const int axis = slider.Vertical ? 1 : 0;
                    const float range = slider.Maximum - slider.Minimum;
                    const float ratio = range == 0 ? 0 : (ControlValues::SliderValue(slider, slider.Value) - slider.Minimum) / range;
                    const float thumb = std::min({Size.x, Size.y, 16.0f});
                    auto track = Size;
                    track[1 - axis] = thumb * 0.35f;
                    Box({}, track, Background);
                    glm::vec2 center(0);
                    center[axis] = (ratio - 0.5f) * (Size[axis] - thumb);
                    track[axis] = center[axis] + Size[axis] * 0.5f;
                    glm::vec2 fill(0);
                    fill[axis] = (track[axis] - Size[axis]) * 0.5f;
                    Box(fill, track, slider.Accent);
                    Box(center, glm::vec2(thumb), Foreground);
                }
                else if (entity.HasComponent<UIInputFieldComponent>())
                {
                    const auto& field = entity.GetComponent<UIInputFieldComponent>();
                    Box({}, Size, Background);
                    if (focused)
                        Box({0, 1 - Size.y * 0.5f}, {Size.x, 2}, field.Accent);
                    if (field.Text.empty() && !focused)
                        Label(field.Placeholder, 10, 10, glm::vec4(0.65f, 0.68f, 0.74f, 1));
                    else
                        Label(field.Text, 10, 10, Foreground, focused ? cursor : std::string::npos);
                }
                else if (entity.HasComponent<UIDropdownComponent>())
                {
                    const auto& dropdown = entity.GetComponent<UIDropdownComponent>();
                    const auto options = ControlValues::Options(dropdown);
                    Box({}, Size, Background);
                    const float side = std::min({Size.x, Size.y, 30.0f});
                    for (float sign : {-1.0f, 1.0f})
                        Box({Size.x * 0.5f - side * 0.6f + sign * side * 0.1f, 0},
                            {side * 0.32f, side * 0.08f}, dropdown.Accent, sign * (focused ? -0.78f : 0.78f));
                    if (!options.empty())
                        Label(options[ControlValues::Selection(dropdown, dropdown.SelectedIndex)], 10, side, Foreground);
                }
                else if (entity.HasComponent<UIScrollViewComponent>())
                {
                    const auto& scroll = entity.GetComponent<UIScrollViewComponent>();
                    Box({}, Size, glm::vec4(0.08f, 0.09f, 0.12f, 0.38f));
                    if (scroll.ContentHeight > Size.y)
                    {
                        const float ratio = Size.y / scroll.ContentHeight;
                        const float top = Size.y * 0.5f - ratio * ControlValues::ScrollOffset(scroll, Size.y, scroll.Offset);
                        Box({Size.x * 0.5f - 3, top - Size.y * ratio * 0.5f}, {4, Size.y * ratio}, glm::vec4(0.8f, 0.84f, 0.9f, 0.7f));
                    }
                }
            }
        };

        void DrawUserInterfaceItem(Entity entity, const Scene::ResolvedRectTransform& resolvedRectTransform,
                                   const glm::mat4& designToTargetMatrix, UserInterfacePrimitiveType& lastPrimitiveType,
                                   bool focused = false, size_t cursor = 0)
        {
            const auto flushIfPrimitiveTypeChanged =
                    [&](UserInterfacePrimitiveType nextPrimitiveType)
            {
                if (lastPrimitiveType != UserInterfacePrimitiveType::None
                    && lastPrimitiveType != nextPrimitiveType)
                {
                    // 有序命令流：相邻不同类型批次强制分隔，保持 SiblingIndex 顺序。
                    Renderer2D::FlushCurrentBatch();
                }
                lastPrimitiveType = nextPrimitiveType;
            };

            if (entity.HasComponent<UIImageComponent>())
            {
                flushIfPrimitiveTypeChanged(UserInterfacePrimitiveType::Image);
                auto& image = entity.GetComponent<UIImageComponent>();
                const glm::mat4 drawTransform = designToTargetMatrix
                        * resolvedRectTransform.WorldTransform
                        * glm::scale(glm::mat4(1.0f),
                                     glm::vec3(resolvedRectTransform.Size, 1.0f));

                glm::vec4 drawColor = image.Color;
                if (entity.HasComponent<UIButtonComponent>())
                    drawColor = entity.GetComponent<UIButtonComponent>().EvaluateEffectiveColor(
                            image.Color);

                if (image.Texture)
                    Renderer2D::DrawQuad(
                            drawTransform, image.Texture, 1.0f, drawColor, (int)(entt::entity)entity);
                else
                    Renderer2D::DrawQuad(drawTransform, drawColor, (int)(entt::entity)entity);
            }

            ControlPainter painter{designToTargetMatrix * resolvedRectTransform.WorldTransform,
                resolvedRectTransform.Size, lastPrimitiveType, ControlValues::IsInteractive(entity) ? 1.0f : 0.5f};
            painter.Draw(entity, focused, cursor);
            if (entity.HasComponent<UITextComponent>())
            {
                flushIfPrimitiveTypeChanged(UserInterfacePrimitiveType::Text);
                auto& text = entity.GetComponent<UITextComponent>();
                Ref<Font> fontAsset = text.FontAsset ? text.FontAsset : Font::GetDefault();
                if (fontAsset)
                {
                    fontAsset->ProcessCompletedGenerations();
                    const glm::mat4 drawTransform = designToTargetMatrix
                            * resolvedRectTransform.WorldTransform;
                    TextLayoutSettings layoutSettings;
                    layoutSettings.RectangleSize = resolvedRectTransform.Size;
                    layoutSettings.FontSize = std::max(text.FontSize, 1.0f);
                    layoutSettings.Kerning = text.Kerning;
                    layoutSettings.LineSpacing = text.LineSpacing;
                    layoutSettings.HorizontalAlignment = text.HorizontalAlignment;
                    layoutSettings.VerticalAlignment = text.VerticalAlignment;
                    Renderer2D::DrawStringInRectangle(
                            text.TextString, fontAsset, drawTransform,
                            layoutSettings, text.Color,
                            (int)(entt::entity)entity);
                }
            }
        }
    }

    void Scene::RenderUserInterfacePreview(const std::vector<UserInterfacePreviewItem>& items,
                                            glm::vec2 size, glm::vec2 center, float scale, glm::vec2 pixelRatio,
                                            const glm::vec4& background)
    {
        if (size.x <= 0 || size.y <= 0 || scale <= 0)
            return;
        // 所有文字先准备字形，避免批次中途重建字体图集导致前面控件的纹理坐标失效。
        std::unordered_map<Font*, std::pair<Ref<Font>, std::string>> fonts;
        for (const auto& item : items)
        {
            Entity entity = item.Target;
            const auto label = ControlText(entity);
            if (!label.empty())
                if (auto font = Font::GetDefault())
                {
                    auto& collection = fonts[font.get()];
                    collection.first = font;
                    collection.second += label;
                }
            if (!entity.HasComponent<UITextComponent>())
                continue;
            const auto& text = entity.GetComponent<UITextComponent>();
            auto font = text.FontAsset ? text.FontAsset : Font::GetDefault();
            if (!font)
                continue;
            auto& collection = fonts[font.get()];
            collection.first = font;
            collection.second += text.TextString;
        }
        for (auto& [font, collection] : fonts)
            font->EnsureGlyphsForText(collection.second);

        const auto projection = glm::ortho(0.0f, size.x, 0.0f, size.y, -1.0f, 1.0f);
        const auto matrix = glm::translate(glm::mat4(1), glm::vec3(center, 0))
                          * glm::scale(glm::mat4(1), glm::vec3(scale, scale, 1));
        RenderCommand::SetDepthTest(false);
        Renderer2D::BeginScene(projection, glm::mat4(1));
        Renderer2D::DrawQuad(glm::vec2(size * 0.5f), size, background);
        auto previous = UserInterfacePrimitiveType::Image;
        ClipState clipping;
        for (const auto& item : items)
        {
            clipping.Apply(item.Bounds, matrix, pixelRatio);
            DrawUserInterfaceItem(item.Target, item.Bounds, matrix, previous);
        }
        clipping.Clear();
        Renderer2D::EndScene();
        RenderCommand::SetDepthTest(true);
    }

    void Scene::RenderUIElements(Entity canvasEntity,
            const glm::mat4& designToTargetMatrix, float targetWidth, float targetHeight)
    {
        if (!canvasEntity)
            return;

        UserInterfacePrimitiveType lastPrimitiveType = UserInterfacePrimitiveType::None;
        ClipState clipping;
        Entity dropdown;
        ResolvedRectTransform popupBounds;

        const auto visit = [&](auto&& recurse, Entity parent, const ResolvedRectTransform& bounds) -> void
        {
            for (const auto& child : ResolveLayoutChildren(parent, bounds))
            {
                Entity entity = GetEntityByUUID(child.Identifier);
                clipping.Apply(child.Bounds, designToTargetMatrix, glm::vec2(1));
                const bool focused = child.Identifier == m_FocusedControl;
                DrawUserInterfaceItem(entity, child.Bounds, designToTargetMatrix, lastPrimitiveType, focused, m_TextCursor);
                if (focused && entity.HasComponent<UIDropdownComponent>())
                {
                    dropdown = entity;
                    popupBounds = child.Bounds;
                }
                recurse(recurse, entity, child.Bounds);
            }
        };
        visit(visit, canvasEntity, ResolveRectTransform(canvasEntity, targetWidth, targetHeight));
        clipping.Clear();
        if (dropdown)
        {
            const auto& control = dropdown.GetComponent<UIDropdownComponent>();
            const auto options = ControlValues::Options(control);
            const auto matrix = designToTargetMatrix * popupBounds.WorldTransform;
            const int count = static_cast<int>(options.size());
            const auto popup = ControlValues::PopupLayout(count, matrix[3].y,
                glm::length(glm::vec2(matrix[1])) * popupBounds.Size.y, targetHeight);
            const int start = std::clamp(m_FirstOption, 0, count - popup.Rows);
            for (int row = 0; row < popup.Rows; ++row)
            {
                const auto offset = glm::vec3(0, popup.Direction * (row + 1) * popupBounds.Size.y, 0);
                ControlPainter painter{glm::translate(matrix, offset), popupBounds.Size, lastPrimitiveType, 1.0f};
                painter.Box({}, popupBounds.Size, start + row == m_HighlightedOption ? control.Accent : painter.Background);
                painter.Label(options[start + row], 10, 10, painter.Foreground);
            }
        }
    }

    Scene::OrthographicViewBounds Scene::GetPrimaryOrthographicViewBounds() const
    {
        OrthographicViewBounds bounds;
        Entity cameraEntity = const_cast<Scene*>(this)->GetPrimaryCameraEntity();
        if (!cameraEntity || !cameraEntity.HasComponent<CameraComponent>()
            || !cameraEntity.HasComponent<TransformComponent>())
            return bounds;

        auto& cameraComponent = cameraEntity.GetComponent<CameraComponent>();
        if (cameraComponent.Camera.GetProjectionType() != SceneCamera::ProjectionType::Orthographic)
            return bounds;

        const float orthographicSize = cameraComponent.Camera.GetOrthographicSize();
        const float aspectRatio = (m_ViewportHeight > 0)
                                         ? static_cast<float>(m_ViewportWidth) / static_cast<float>(m_ViewportHeight)
                                         : 1.0f;

        bounds.Valid = true;
        bounds.CameraWorldMatrix = GetEntityWorldTransformMatrix(cameraEntity);
        bounds.Left = -orthographicSize * aspectRatio * 0.5f;
        bounds.Right = orthographicSize * aspectRatio * 0.5f;
        bounds.Bottom = -orthographicSize * 0.5f;
        bounds.Top = orthographicSize * 0.5f;
        return bounds;
    }

    Scene::DesignFrameWorldBounds Scene::GetDesignFrameWorldBounds() const
    {
        DesignFrameWorldBounds designBounds;
        Entity canvasEntity = FindCanvasEntity();
        if (!canvasEntity || !canvasEntity.HasComponent<CanvasComponent>())
            return designBounds;

        const float targetWidth = std::max(static_cast<float>(m_ViewportWidth), 1.0f);
        const float targetHeight = std::max(static_cast<float>(m_ViewportHeight), 1.0f);
        const CanvasLayoutContext layoutContext =
                GetCanvasLayoutContext(targetWidth, targetHeight);
        if (!layoutContext.Valid)
            return designBounds;

        float cameraWidth = targetWidth * 0.01f;
        float cameraHeight = targetHeight * 0.01f;
        OrthographicViewBounds cameraBounds = GetPrimaryOrthographicViewBounds();
        if (cameraBounds.Valid)
        {
            cameraWidth = cameraBounds.Right - cameraBounds.Left;
            cameraHeight = cameraBounds.Top - cameraBounds.Bottom;
        }

        const float targetAspectRatio = targetWidth / targetHeight;
        float frameWidth = cameraWidth;
        float frameHeight = frameWidth / targetAspectRatio;
        if (frameHeight > cameraHeight)
        {
            frameHeight = cameraHeight;
            frameWidth = frameHeight * targetAspectRatio;
        }
        const float designToWorldScale =
                frameWidth / std::max(layoutContext.LogicalSize.x, 1.0e-5f);

        designBounds.Valid = true;
        designBounds.DesignToWorldScale = designToWorldScale;
        designBounds.HalfWidth = frameWidth * 0.5f;
        designBounds.HalfHeight = frameHeight * 0.5f;
        return designBounds;
    }

    glm::mat4 Scene::GetDesignToWorldMatrix() const
    {
        DesignFrameWorldBounds designBounds = GetDesignFrameWorldBounds();
        if (!designBounds.Valid)
            return glm::mat4(1.0f);

        // 设计中心原点 (0,0) → 世界原点；XY 平面 z=0。
        return glm::scale(glm::mat4(1.0f),
                          glm::vec3(designBounds.DesignToWorldScale, designBounds.DesignToWorldScale, 1.0f));
    }

    void Scene::DrawPrimaryCameraBounds(const glm::vec4& color) const
    {
        OrthographicViewBounds bounds = GetPrimaryOrthographicViewBounds();
        if (!bounds.Valid)
            return;

        // 画在 z=0 玩法平面，避免主相机在 z=10 时 Edit 拉近后框落到相机背后消失。
        const glm::vec3 cameraTranslation = glm::vec3(bounds.CameraWorldMatrix[3]);
        const glm::vec3 bottomLeft{cameraTranslation.x + bounds.Left, cameraTranslation.y + bounds.Bottom, 0.0f};
        const glm::vec3 bottomRight{cameraTranslation.x + bounds.Right, cameraTranslation.y + bounds.Bottom, 0.0f};
        const glm::vec3 topRight{cameraTranslation.x + bounds.Right, cameraTranslation.y + bounds.Top, 0.0f};
        const glm::vec3 topLeft{cameraTranslation.x + bounds.Left, cameraTranslation.y + bounds.Top, 0.0f};

        Renderer2D::DrawLine(bottomLeft, bottomRight, color);
        Renderer2D::DrawLine(bottomRight, topRight, color);
        Renderer2D::DrawLine(topRight, topLeft, color);
        Renderer2D::DrawLine(topLeft, bottomLeft, color);
    }

    void Scene::DrawCanvasDesignBounds(const glm::vec4& color) const
    {
        DesignFrameWorldBounds designBounds = GetDesignFrameWorldBounds();
        if (!designBounds.Valid)
            return;

        const glm::vec3 bottomLeft{-designBounds.HalfWidth, -designBounds.HalfHeight, 0.0f};
        const glm::vec3 bottomRight{designBounds.HalfWidth, -designBounds.HalfHeight, 0.0f};
        const glm::vec3 topRight{designBounds.HalfWidth, designBounds.HalfHeight, 0.0f};
        const glm::vec3 topLeft{-designBounds.HalfWidth, designBounds.HalfHeight, 0.0f};

        Renderer2D::DrawLine(bottomLeft, bottomRight, color);
        Renderer2D::DrawLine(bottomRight, topRight, color);
        Renderer2D::DrawLine(topRight, topLeft, color);
        Renderer2D::DrawLine(topLeft, bottomLeft, color);
    }

    void Scene::RenderUIInEditor(EditorCamera& editorCamera, bool drawUserInterfaceContent)
    {
        if (drawUserInterfaceContent)
            PrepareUserInterfaceFonts();
        RenderCommand::SetDepthTest(false);
        Renderer2D::BeginScene(editorCamera);

        DrawPrimaryCameraBounds(glm::vec4(0.95f, 0.85f, 0.2f, 0.9f));
        DrawCanvasDesignBounds(glm::vec4(0.35f, 0.85f, 0.95f, 0.9f));

        if (drawUserInterfaceContent && FindCanvasEntity())
            RenderUIElements(FindCanvasEntity(),
                    GetDesignToWorldMatrix(),
                    static_cast<float>(m_ViewportWidth),
                    static_cast<float>(m_ViewportHeight));

        Renderer2D::EndScene();
        RenderCommand::SetDepthTest(true);
    }

    bool Scene::IsWorldPositionInsideDesignFrame(const glm::vec2& worldPosition) const
    {
        DesignFrameWorldBounds designBounds = GetDesignFrameWorldBounds();
        if (!designBounds.Valid)
            return false;

        return worldPosition.x >= -designBounds.HalfWidth && worldPosition.x <= designBounds.HalfWidth
               && worldPosition.y >= -designBounds.HalfHeight && worldPosition.y <= designBounds.HalfHeight;
    }

    Entity Scene::FindCanvasEntity() const
    {
        auto canvasView = m_Registry.view<CanvasComponent>();
        for (auto entityHandle : canvasView)
            if (!IsScreenInstanceEntity(m_Registry.get<IDComponent>(entityHandle).ID))
                return Entity{entityHandle, const_cast<Scene*>(this)};
        return {};
    }

    Entity Scene::CanvasFor(Entity entity) const
    {
        if (!entity)
            return {};
        const auto found = m_ScreenEntities.find(entity.GetUUID());
        return found == m_ScreenEntities.end() ? FindCanvasEntity() : GetEntityByUUID(found->second);
    }

    bool Scene::IsEntityUnderCanvas(Entity entity) const
    {
        Entity canvasEntity = CanvasFor(entity);
        if (!entity || !canvasEntity)
            return false;
        if (entity == canvasEntity)
            return true;
        return IsEntityDescendantOf(entity, canvasEntity);
    }

    Scene::CanvasLayoutContext Scene::GetCanvasLayoutContext(
            float targetWidth, float targetHeight) const
    {
        return LayoutFor(FindCanvasEntity(), targetWidth, targetHeight);
    }

    Scene::CanvasLayoutContext Scene::LayoutFor(Entity canvasEntity, float targetWidth, float targetHeight) const
    {
        CanvasLayoutContext context;
        if (!canvasEntity || targetWidth <= 0.0f || targetHeight <= 0.0f)
            return context;

        context.Valid = true;
        context.TargetSize = {targetWidth, targetHeight};
        context.ScaleFactor = ScaleFor(canvasEntity, targetWidth, targetHeight);
        context.LogicalSize = context.TargetSize / std::max(context.ScaleFactor, 1.0e-5f);
        return context;
    }

    static bool DrivesChildren(Entity parent)
    {
        return parent && parent.HasComponent<UserInterfaceLayoutComponent>()
            && parent.GetComponent<UserInterfaceLayoutComponent>().Enabled
            && !parent.HasComponent<UserInterfaceWidgetComponent>();
    }

    bool Scene::IsLayoutControlled(Entity child) const
    {
        return child && DrivesChildren(GetParentEntity(child));
    }

    std::vector<Scene::LayoutChild> Scene::ResolveLayoutChildren(
            Entity parent, const ResolvedRectTransform& viewport) const
    {
        std::vector<LayoutChild> children;
        if (!parent || !viewport.Valid)
            return children;
        const auto bounds = parent.HasComponent<UIScrollViewComponent>()
            ? ResolveScrollContent(viewport, parent.GetComponent<UIScrollViewComponent>()) : viewport;
        const auto& identifiers = GetEntityChildren(parent);
        children.reserve(identifiers.size());
        for (UUID identifier : identifiers)
        {
            Entity child = GetEntityByUUID(identifier);
            if (child && child.HasComponent<RectTransformComponent>())
                children.push_back({identifier, ResolveChildRectangle(child.GetComponent<RectTransformComponent>(), bounds)});
        }
        if (children.empty() || !DrivesChildren(parent))
            return children;

        const auto& layout = parent.GetComponent<UserInterfaceLayoutComponent>();
        const bool grid = layout.Direction == UserInterfaceLayoutComponent::Grid;
        const bool vertical = layout.Direction == UserInterfaceLayoutComponent::Vertical;
        const int mainAxis = vertical ? 1 : 0;
        const int crossAxis = 1 - mainAxis;
        const glm::vec2 start = glm::max(glm::vec2(layout.PaddingLeft, layout.PaddingTop), glm::vec2(0));
        const glm::vec2 end = glm::max(glm::vec2(layout.PaddingRight, layout.PaddingBottom), glm::vec2(0));
        const auto available = glm::max(bounds.Size - start - end, glm::vec2(0));
        const auto spacing = glm::max(layout.Spacing, glm::vec2(0));
        const auto cell = glm::max(layout.CellSize, glm::vec2(1));
        const int alignment = std::clamp(layout.Alignment, 0, 8);
        const glm::vec2 fraction = glm::vec2(alignment % 3, alignment / 3) * 0.5f;
        const int count = static_cast<int>(children.size());
        int columns = vertical ? 1 : count;
        if (grid)
        {
            const float capacity = (available.x + spacing.x) / (cell.x + spacing.x);
            columns = layout.Columns > 0 ? std::min(layout.Columns, count)
                                         : static_cast<int>(std::clamp(capacity, 1.0f, static_cast<float>(count)));
        }
        const int rows = 1 + (count - 1) / columns;
        const glm::vec2 tracks(columns, rows);
        const auto gaps = spacing * (tracks - 1.0f);
        const auto share = glm::max((available - gaps) / tracks, glm::vec2(0.01f));
        glm::vec2 extent(0);
        for (auto& child : children)
        {
            auto& size = child.Bounds.Size;
            if (grid)
                size = cell;
            if (layout.FillWidth)
                size.x = share.x;
            if (layout.FillHeight)
                size.y = share.y;
            if (grid)
                extent = tracks * size;
            else
            {
                extent[mainAxis] += size[mainAxis];
                extent[crossAxis] = std::max(extent[crossAxis], size[crossAxis]);
            }
        }
        extent += gaps;
        // 先按左上原点排版，再转换为父矩形中心原点、向上为正的逻辑坐标。
        const auto origin = start + (available - extent) * fraction;
        float cursor = 0;
        for (int index = 0; index < count; ++index)
        {
            auto& child = children[index];
            const auto size = child.Bounds.Size;
            glm::vec2 offset = origin;
            if (grid)
                offset += glm::vec2(index % columns, index / columns) * (size + spacing);
            else
            {
                offset[mainAxis] += cursor;
                offset[crossAxis] += (extent[crossAxis] - size[crossAxis]) * fraction[crossAxis];
                cursor += size[mainAxis] + spacing[mainAxis];
            }
            auto& transform = GetEntityByUUID(child.Identifier).GetComponent<RectTransformComponent>();
            // 自动布局只接管中心和尺寸，保留已计算的父级变换与子控件旋转。
            const auto center = (offset + (size - bounds.Size) * 0.5f) * glm::vec2(1, -1);
            child.Bounds.WorldTransform[3] = bounds.WorldTransform * glm::vec4(center, 0, 1);
            transform.ResolvedSize = size;
            transform.CachedWorldTransform = child.Bounds.WorldTransform;
        }
        return children;
    }

    Scene::ResolvedRectTransform Scene::ResolveRectTransform(
            Entity entity, float targetWidth, float targetHeight) const
    {
        ResolvedRectTransform result;
        if (!entity || !entity.HasComponent<RectTransformComponent>() || !IsEntityUnderCanvas(entity))
            return result;

        Entity canvasEntity = CanvasFor(entity);
        const CanvasLayoutContext context = LayoutFor(canvasEntity, targetWidth, targetHeight);
        if (!context.Valid)
            return result;

        if (entity == canvasEntity)
        {
            result.Valid = true;
            result.Size = context.LogicalSize;
            result.WorldTransform = glm::mat4(1.0f);
            auto& rectTransform = entity.GetComponent<RectTransformComponent>();
            rectTransform.ResolvedSize = result.Size;
            rectTransform.CachedWorldTransform = result.WorldTransform;
            rectTransform.WorldTransformDirty = false;
            return result;
        }

        Entity parentEntity = GetParentEntity(entity);
        if (!parentEntity || !parentEntity.HasComponent<RectTransformComponent>())
            return result;

        const ResolvedRectTransform parentResult =
                ResolveRectTransform(parentEntity, targetWidth, targetHeight);
        if (!parentResult.Valid)
            return result;

        auto& rectTransform = entity.GetComponent<RectTransformComponent>();
        if (DrivesChildren(parentEntity) || parentEntity.HasComponent<UIScrollViewComponent>())
        {
            for (const auto& child : ResolveLayoutChildren(parentEntity, parentResult))
                if (child.Identifier == entity.GetUUID())
                    return child.Bounds;
            return {};
        }
        return ResolveChildRectangle(rectTransform, parentResult);
    }

    float Scene::ComputeCanvasScaleFactor(float viewportWidth, float viewportHeight) const
    {
        return ScaleFor(FindCanvasEntity(), viewportWidth, viewportHeight);
    }

    float Scene::ScaleFor(Entity canvasEntity, float viewportWidth, float viewportHeight) const
    {
        if (!canvasEntity)
            return 1.0f;

        const auto& canvas = canvasEntity.GetComponent<CanvasComponent>();
        const float referenceWidth = std::max(canvas.ReferenceResolution.x, 1.0f);
        const float referenceHeight = std::max(canvas.ReferenceResolution.y, 1.0f);
        const float scaleWidth = viewportWidth / referenceWidth;
        const float scaleHeight = viewportHeight / referenceHeight;
        if (canvas.ScaleMode == CanvasScaleMode::ConstantPixelSize)
            return 1.0f;
        if (canvas.ScaleMode == CanvasScaleMode::Expand)
            return std::min(scaleWidth, scaleHeight);
        if (canvas.ScaleMode == CanvasScaleMode::Shrink)
            return std::max(scaleWidth, scaleHeight);
        const float match = glm::clamp(canvas.MatchWidthOrHeight, 0.0f, 1.0f);

        // Unity Scale With Screen Size（对数加权）
        const float logWidth = std::log2(std::max(scaleWidth, 1.0e-5f));
        const float logHeight = std::log2(std::max(scaleHeight, 1.0e-5f));
        const float logWeighted = glm::mix(logWidth, logHeight, match);
        return std::pow(2.0f, logWeighted);
    }

    glm::mat4 Scene::GetCanvasToScreenMatrix(float viewportWidth, float viewportHeight) const
    {
        return ScreenMatrixFor(FindCanvasEntity(), viewportWidth, viewportHeight);
    }

    glm::mat4 Scene::ScreenMatrixFor(Entity canvas, float viewportWidth, float viewportHeight) const
    {
        const CanvasLayoutContext context = LayoutFor(canvas, viewportWidth, viewportHeight);
        if (!context.Valid)
            return glm::mat4(1.0f);
        // 设计中心原点 → 屏幕中心；letterbox 由 scaleFactor 保证等比。
        return glm::translate(glm::mat4(1.0f), glm::vec3(viewportWidth * 0.5f, viewportHeight * 0.5f, 0.0f))
               * glm::scale(
                       glm::mat4(1.0f),
                       glm::vec3(context.ScaleFactor, context.ScaleFactor, 1.0f));
    }

    void Scene::SyncCanvasReferenceResolutionToTransform(Entity canvasEntity)
    {
        if (!canvasEntity || !canvasEntity.HasComponent<CanvasComponent>()
            || !canvasEntity.HasComponent<RectTransformComponent>())
            return;

        const auto& canvas = canvasEntity.GetComponent<CanvasComponent>();
        auto& userInterfaceTransform = canvasEntity.GetComponent<RectTransformComponent>();
        // Canvas 根节点锁定在设计空间原点；Size 仅镜像参考分辨率，不参与矩阵。
        userInterfaceTransform.AnchoredPosition = glm::vec2(0.0f);
        userInterfaceTransform.RotationRadians = 0.0f;
        userInterfaceTransform.AnchorMinimum = glm::vec2(0.0f);
        userInterfaceTransform.AnchorMaximum = glm::vec2(1.0f);
        userInterfaceTransform.Pivot = glm::vec2(0.5f);
        userInterfaceTransform.SizeDelta = glm::vec2(0.0f);
        userInterfaceTransform.ResolvedSize = canvas.ReferenceResolution;
        MarkEntityTransformDirty(canvasEntity);
    }

}
